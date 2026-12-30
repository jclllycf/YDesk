#pragma once
// A picture of what is behind Win+N, for the glass inside Win+N's own panel. Win+N runs in ShellExperienceHost, an
// AppContainer sandbox that may not capture the screen (backdrop_beacon.h), so the Control Center mod there has nothing to
// refract. On a panel shortcut or button approach, before either panel is on screen, YDesk copies the right-hand
// strip of the screen (where Win+N opens: wallpaper, the windows behind, the status bar) into the sandbox's own temp
// folder; at each opening the mod loads the newest one as the backdrop of the glass it draws inside the panel, so the
// glass moves, slides and closes with Windows' own panel exactly as Quick Settings' does.
//   file: %LOCALAPPDATA%\Packages\Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy\AC\Temp\ydesk-backdrop.raw
//   layout: uint32 'YDBK', int32 x, y, w, h (screen px of the picture's top-left and its size), uint32 tick, uint32 material
//   (0 = YDesk's clear glass, 1 = the frosted panel glass; [skin] notificationmaterial), then w*h BGRA.
#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "strings.h"

namespace ydesk {

class BackdropSnapshot {
public:
    using Report = std::function<void(HDC, RECT)>;
    BackdropSnapshot(bool publishStill, Report report) : m_publishStill(publishStill), m_report(std::move(report)) {
        wchar_t* base = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
            std::filesystem::path dir = std::filesystem::path(base) / L"Packages" / L"Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy" / L"AC" / L"Temp";
            std::error_code ec;
            if (std::filesystem::is_directory(dir, ec)) m_path = (dir / L"ydesk-backdrop.raw").wstring();
        }
        CoTaskMemFree(base);
        if (m_path.empty()) return;
        if (m_publishStill) {
            OpenLive();  // before LiveBackdropFeed asks for the shared mapping
            MirrorSettings();
        }
        m_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        m_request = CreateEventW(nullptr, FALSE, TRUE, nullptr);  // one initial sample, coalesce subsequent requests
        if (!m_stop || !m_request) return;
        m_thread = std::thread([this] { Run(); });
        if (!m_publishStill) return;
        // Diagnostics only, while %LOCALAPPDATA%\YDesk\panel-frames.on exists: each time Win+A or Win+N appears or disappears, 16
        // frames of the same strip, 50 ms apart, as BMPs in %LOCALAPPDATA%\YDesk\panel-frames (what the retract really looks like).
        std::wstring flag = SettingsPath();
        if (auto cut = flag.find_last_of(L'\\'); cut != std::wstring::npos) {
            m_frames = flag.substr(0, cut) + L"\\panel-frames";
            flag = flag.substr(0, cut) + L"\\panel-frames.on";
            if (GetFileAttributesW(flag.c_str()) != INVALID_FILE_ATTRIBUTES) {
                CreateDirectoryW(m_frames.c_str(), nullptr);
                m_recorder = std::thread([this] { Record(); });
            }
        }
    }
    ~BackdropSnapshot() {
        if (m_thread.joinable()) {
            SetEvent(m_stop);
            m_thread.join();
        }
        if (m_recorder.joinable()) m_recorder.join();
        if (m_request) CloseHandle(m_request);
        if (m_stop) CloseHandle(m_stop);
        if (m_live) UnmapViewOfFile(m_live);
        if (m_liveMap) CloseHandle(m_liveMap);
    }
    BackdropSnapshot(BackdropSnapshot const&) = delete;
    BackdropSnapshot& operator=(BackdropSnapshot const&) = delete;

    // The UI only signals the worker. Neither input nor the message loop waits for a GPU readback.
    void Request() {
        if (m_request) SetEvent(m_request);
    }

private:
    friend struct BackdropSnapshotTest;

    static bool OnScreen(HWND h) {
        if (!h || !IsWindowVisible(h)) return false;
        DWORD cloaked = 0;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        return !cloaked;
    }
    static bool PanelUp() {
        for (auto title : {L"Notification Center", L"通知中心"})
            if (OnScreen(FindWindowW(L"Windows.UI.Core.CoreWindow", title))) return true;
        return OnScreen(FindWindowW(L"ControlCenterWindow", nullptr));
    }

    // A screen-recording tool's full-screen overlay (ShareX's region capture) tints everything behind it grey-blue: a picture taken
    // then would make the glass refract that tint, so none is taken while it is up and the last clean one stands.
    static bool CaptureOverlayUp() {
        struct Search { bool found = false; int monitorArea = 0; } search;
        search.monitorArea = GetSystemMetrics(SM_CXSCREEN) * GetSystemMetrics(SM_CYSCREEN);
        EnumWindows([](HWND window, LPARAM data) -> BOOL {
            auto& search = *reinterpret_cast<Search*>(data);
            if (!IsWindowVisible(window)) return TRUE;
            wchar_t title[64]{};
            if (!GetWindowTextW(window, title, 64) || wcsncmp(title, L"ShareX", 6) != 0) return TRUE;
            RECT r{};
            if (!GetWindowRect(window, &r)) return TRUE;
            long long area = static_cast<long long>(r.right - r.left) * (r.bottom - r.top);
            if (area * 2 >= search.monitorArea) { search.found = true; return FALSE; }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        return search.found;
    }

    // Only the snapshot worker owns this surface. Keep one allocation across
    // successive frames, never a desktop DC or a second copy of the pixels.
    struct Surface {
        Surface() = default;
        Surface(Surface const&) = delete;
        Surface& operator=(Surface const&) = delete;
        ~Surface() { Reset(); }

        void Reset() {
            if (dc) DeleteDC(dc);  // deselect the bitmap before deleting it
            if (bmp) DeleteObject(bmp);
            dc = nullptr;
            bmp = nullptr;
            bits = nullptr;
        }

        bool Prepare(HDC screen, HMONITOR target, int w, int h) {
            if (dc && target == monitor && width == w && height == h) return true;
            Reset();
            dc = CreateCompatibleDC(screen);
            if (!dc) return false;
            BITMAPINFO bi{};
            bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
            bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!bmp || !bits || !SelectObject(dc, bmp)) {
                Reset();
                return false;
            }
            monitor = target;
            width = w;
            height = h;
            return true;
        }

        HDC dc = nullptr;
        HBITMAP bmp = nullptr;
        void* bits = nullptr;
        HMONITOR monitor = nullptr;
        int width = 0, height = 0;
    };

    bool Capture(Surface& surface) {
        if (!m_publishStill) {
            m_report(nullptr, {});
            return true;
        }
        HWND bar = FindWindowW(L"YDeskStatusBar", nullptr);
        MONITORINFO mi{sizeof(mi)};
        auto monitor = bar ? MonitorFromWindow(bar, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        if (!GetMonitorInfoW(monitor, &mi)) return false;
        LONG left = std::max(mi.rcMonitor.left, mi.rcMonitor.right - 880);
        int w = mi.rcMonitor.right - left, h = mi.rcMonitor.bottom - mi.rcMonitor.top;
        if (w < 64 || h < 64) return false;
        HDC screen = GetDC(nullptr);
        if (!screen) return false;
        bool ok = surface.Prepare(screen, monitor, w, h) &&
                  BitBlt(surface.dc, 0, 0, w, h, screen, left, mi.rcMonitor.top, SRCCOPY | CAPTUREBLT) && GdiFlush();
        ReleaseDC(nullptr, screen);
        if (!ok) { surface.Reset(); return false; }
        if (PanelUp()) return false;  // exclude a panel that opened meanwhile
        bool published = Write(surface.bits, left, mi.rcMonitor.top, w, h);
        m_report(surface.dc, {left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom});
        return published;
    }

    struct StillHead { uint32_t magic; int32_t x, y, w, h; uint32_t tick, material; };

    // The native reader requires a fresh tick even when the desktop is motionless.
    // Compare the published image directly to avoid keeping a second private copy.
    static bool RefreshIfIdentical(std::wstring const& path, StillHead const& head, void const* pixels, size_t bytes) {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER length{};
        bool same = false;
        if (GetFileSizeEx(file, &length) && length.QuadPart == static_cast<LONGLONG>(sizeof(head) + bytes)) {
            HANDLE map = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
            if (map) {
                auto previous = static_cast<StillHead const*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0));
                if (previous) {
                    same = !std::memcmp(previous, &head, offsetof(StillHead, tick)) && previous->material == head.material &&
                           !std::memcmp(previous + 1, pixels, bytes);
                    UnmapViewOfFile(previous);
                }
                CloseHandle(map);
            }
        }
        if (same) {
            LARGE_INTEGER tickOffset{};
            tickOffset.QuadPart = offsetof(StillHead, tick);
            DWORD written = 0;
            same = SetFilePointerEx(file, tickOffset, nullptr, FILE_BEGIN) &&
                   WriteFile(file, &head.tick, sizeof(head.tick), &written, nullptr) && written == sizeof(head.tick);
        }
        CloseHandle(file);
        return same;
    }

    bool Write(void const* bits, LONG x, LONG y, int w, int h) {
        wchar_t material[16]{};
        GetPrivateProfileStringW(L"skin", L"notificationmaterial", L"clear", material, 16, SettingsPath().c_str());
        StillHead head{0x4B424459u, x, y, w, h, static_cast<uint32_t>(GetTickCount64()), _wcsicmp(material, L"frosted") == 0 ? 1u : 0u};
        return Publish(m_path, head, bits);
    }

    static bool Publish(std::wstring const& path, StillHead const& head, void const* bits) {
        auto bytes = static_cast<size_t>(head.w) * head.h * 4;
        if (bytes > MAXDWORD) return false;
        if (RefreshIfIdentical(path, head, bits, bytes)) return true;
        // The next changed frame replaces the file. Let Windows keep short-lived
        // data in cache, while preserving the reader's atomic replacement contract.
        std::wstring tmp = path + L".tmp";
        HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        bool ok = WriteFile(file, &head, sizeof(head), &written, nullptr) && written == sizeof(head) &&
                  WriteFile(file, bits, static_cast<DWORD>(bytes), &written, nullptr) && written == bytes;
        if (!CloseHandle(file)) ok = false;
        if (ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        DeleteFileW(tmp.c_str());
        return false;
    }

public:
    // The live feed for Win+N's glass: one fixed-size file beside the still (ydesk-live.raw), mapped by YDesk and by the mod in the
    // sandbox, so a frame written here is in the panel's memory at once. Layout: LiveHead (64 bytes), then w*h BGRA rows of
    // kLiveMaxW px. seq is odd while a frame is being written, even when it is whole.
    struct LiveHead { uint32_t magic; volatile LONG seq; int32_t x, y, w, h; uint32_t tick; uint32_t stride; uint32_t reserved[8]; };
    static constexpr int kLiveMaxW = 1024, kLiveMaxH = 2160;
    LiveHead* Live() { return m_live; }

private:
    // Win+N's sandbox cannot read %LOCALAPPDATA%\YDesk\settings.ini: a copy beside the picture (ydesk-settings.ini), which the mod reads
    // as its settings there, so the glass button (light, dark, automatic) and the other [glass] settings reach Win+N too.
    void MirrorSettings() {
        std::wstring from = SettingsPath(), to = m_path.substr(0, m_path.find_last_of(L'\\') + 1) + L"ydesk-settings.ini";
        WIN32_FILE_ATTRIBUTE_DATA a{};
        if (!GetFileAttributesExW(from.c_str(), GetFileExInfoStandard, &a)) return;
        ULONGLONG stamp = (static_cast<ULONGLONG>(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime;
        if (stamp == m_settingsStamp) return;
        if (CopyFileW(from.c_str(), to.c_str(), FALSE)) m_settingsStamp = stamp;
    }
    ULONGLONG m_settingsStamp = 0;

    void OpenLive() {
        std::wstring path = m_path.substr(0, m_path.find_last_of(L'\\') + 1) + L"ydesk-live.raw";
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        uint64_t size = sizeof(LiveHead) + static_cast<uint64_t>(kLiveMaxW) * kLiveMaxH * 4;
        m_liveMap = CreateFileMappingW(file, nullptr, PAGE_READWRITE, static_cast<DWORD>(size >> 32), static_cast<DWORD>(size), nullptr);
        CloseHandle(file);
        if (!m_liveMap) return;
        m_live = static_cast<LiveHead*>(MapViewOfFile(m_liveMap, FILE_MAP_WRITE, 0, 0, 0));
        if (m_live) { m_live->magic = 0x564C4459u; m_live->stride = kLiveMaxW * 4; }  // 'YDLV'
    }

    // A hover, press, and synthetic chord are usually one gesture. Keep ample
    // headroom for the reader's 2 s age limit, including a long-held Win key.
    struct Sampling {
        ULONGLONG next = 0;
        bool Due(DWORD wake, ULONGLONG now) const {
            return wake == WAIT_OBJECT_0 + 1 && now >= next;
        }
        void Finished(ULONGLONG now, bool published) {
            next = now + (published ? 750 : 80);
        }
    };

    void Run() {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        Surface surface;
        Sampling sampling;
        HANDLE events[]{m_stop, m_request};
        while (true) {
            DWORD wake = WaitForMultipleObjects(2, events, FALSE, m_publishStill ? 1500 : INFINITE);
            if (wake == WAIT_OBJECT_0 || wake == WAIT_FAILED) break;
            try {
                if (m_publishStill) MirrorSettings();
                if (!sampling.Due(wake, GetTickCount64()) || PanelUp()) continue;
                bool published = Capture(surface);
                sampling.Finished(GetTickCount64(), published);
            } catch (...) { sampling.Finished(GetTickCount64(), false); }
        }
    }

    void Record() {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        auto panels = [] {  // which of the two is on screen: A = Quick Settings, N = Notification Center
            bool n = OnScreen(FindWindowW(L"Windows.UI.Core.CoreWindow", L"Notification Center")) || OnScreen(FindWindowW(L"Windows.UI.Core.CoreWindow", L"通知中心"));
            return (OnScreen(FindWindowW(L"ControlCenterWindow", nullptr)) ? 1 : 0) | (n ? 2 : 0);
        };
        int was = panels();
        while (WaitForSingleObject(m_stop, 30) == WAIT_TIMEOUT) {
            int up = panels();
            if (up == was) continue;
            wchar_t const* names[] = {L"none", L"A", L"N", L"AN"};
            SYSTEMTIME t{};
            GetLocalTime(&t);
            wchar_t stamp[48]{};
            swprintf(stamp, 48, L"%02d%02d%02d_%03d_%ls-to-%ls", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, names[was], names[up]);
            was = up;
            // Where Win+N's window is through the transition (its rect, and DWM's frame bounds): does the slide move the window?
            // (one line per frame, logged as the frame is taken: the frame's name ends with the same number)
            FILE* rects = _wfopen((m_frames + L"\\" + stamp + L"_rects.txt").c_str(), L"w");
            for (int i = 0; i < 16 && WaitForSingleObject(m_stop, i ? 50 : 0) == WAIT_TIMEOUT; ++i) {
                if (rects) {
                    HWND n = FindWindowW(L"Windows.UI.Core.CoreWindow", L"Notification Center");
                    if (!n) n = FindWindowW(L"Windows.UI.Core.CoreWindow", L"通知中心");
                    RECT r{}, frame{};
                    DWORD cloaked = 0;
                    if (n) {
                        GetWindowRect(n, &r);
                        DwmGetWindowAttribute(n, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame));
                        DwmGetWindowAttribute(n, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
                    }
                    fwprintf(rects, L"%llu %02d panels %d rect %ld,%ld,%ld,%ld frame %ld,%ld,%ld,%ld visible %d cloaked %lu\n", GetTickCount64(), i, panels(), r.left, r.top,
                             r.right, r.bottom, frame.left, frame.top, frame.right, frame.bottom, n ? IsWindowVisible(n) : -1, cloaked);
                }
                MONITORINFO mi{sizeof(mi)};
                if (!GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi)) break;
                LONG left = std::max(mi.rcMonitor.left, mi.rcMonitor.right - 880);
                int w = mi.rcMonitor.right - left, h = mi.rcMonitor.bottom - mi.rcMonitor.top, sw = w / 2, sh = h / 2;
                HDC screen = GetDC(nullptr);
                HDC dc = CreateCompatibleDC(screen);
                BITMAPINFO bi{};
                bi.bmiHeader = {sizeof(BITMAPINFOHEADER), sw, -sh, 1, 32, BI_RGB};
                void* bits = nullptr;
                HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (bmp && bits) {
                    HGDIOBJ old = SelectObject(dc, bmp);
                    SetStretchBltMode(dc, HALFTONE);
                    StretchBlt(dc, 0, 0, sw, sh, screen, left, mi.rcMonitor.top, w, h, SRCCOPY | CAPTUREBLT);
                    GdiFlush();
                    SelectObject(dc, old);
                    wchar_t name[MAX_PATH]{};
                    swprintf(name, MAX_PATH, L"%ls\\%ls_%02d.bmp", m_frames.c_str(), stamp, i);
                    if (FILE* f = _wfopen(name, L"wb")) {
                        DWORD size = static_cast<DWORD>(sw) * sh * 4;
                        BITMAPFILEHEADER fh{0x4D42, static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + size), 0, 0,
                                            static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER))};
                        fwrite(&fh, sizeof(fh), 1, f);
                        fwrite(&bi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, f);
                        fwrite(bits, 1, size, f);
                        fclose(f);
                    }
                }
                if (bmp) DeleteObject(bmp);
                DeleteDC(dc);
                ReleaseDC(nullptr, screen);
            }
            if (rects) fclose(rects);
        }  // (a change during a burst starts the next one)
    }

    HANDLE m_liveMap = nullptr;
    LiveHead* m_live = nullptr;
    std::wstring m_path, m_frames;
    bool m_publishStill;
    Report m_report;
    HANDLE m_stop = nullptr, m_request = nullptr;
    std::thread m_thread, m_recorder;
};

}  // namespace ydesk
