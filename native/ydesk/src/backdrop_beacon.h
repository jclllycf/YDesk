#pragma once
// Win+N (Windows' notification centre) runs in ShellExperienceHost, an AppContainer sandbox: it may
// not read the screen nor capture the wallpaper (2026-11-07 06:14 log: every reading 0, "no capture
// bitmap"), so YDesk's control-centre mod there cannot tell light from dark nor take the wallpaper's
// colour. YDesk can: once a second it reads how light the screen is in the right-hand column where
// Win+N opens (not while Win+N itself covers it) and writes that, with the wallpaper colour the
// Win+A mod keeps (HKCU\Software\YDesk ControlCenterTheme), into a small file in the sandbox's own
// temp folder, which the sandbox may read.
//   file: %LOCALAPPDATA%\Packages\Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy\AC\Temp\ydesk-backdrop.txt
//   line: "<mean> <bright> <busy> <theme ARGB hex> <unix seconds> <work area top> <work area bottom>" (px)
#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

#include "adaptive_material.h"

namespace ydesk {

class BackdropBeacon {
public:
    BackdropBeacon() {
        wchar_t* base = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
            std::filesystem::path dir = std::filesystem::path(base) / L"Packages" / L"Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy" / L"AC" / L"Temp";
            std::error_code ec;
            if (std::filesystem::is_directory(dir, ec)) m_path = (dir / L"ydesk-backdrop.txt").wstring();
        }
        CoTaskMemFree(base);
        if (m_path.empty()) return;
        m_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        m_thread = std::thread([this] { Run(); });
    }
    ~BackdropBeacon() {
        if (m_thread.joinable()) {
            SetEvent(m_stop);
            m_thread.join();
        }
        if (m_stop) CloseHandle(m_stop);
    }
    BackdropBeacon(BackdropBeacon const&) = delete;
    BackdropBeacon& operator=(BackdropBeacon const&) = delete;

private:
    static HWND NotificationCenter() {
        for (auto title : {L"Notification Center", L"通知中心"})
            if (HWND h = FindWindowW(L"Windows.UI.Core.CoreWindow", title)) return h;
        return nullptr;
    }
    static bool OnScreen(HWND h) {
        if (!h || !IsWindowVisible(h)) return false;
        DWORD cloaked = 0;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        return !cloaked;
    }

    // Every 2 s (it only needs to be fresh when Win+N opens), and the file is
    // rewritten only when the reading really changed: the timestamp in it is
    // informational (the mod logs its age), so it alone never causes a write.
    void Run() {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        while (WaitForSingleObject(m_stop, 2000) == WAIT_TIMEOUT) {
            HWND n = NotificationCenter();
            if (OnScreen(n)) continue;  // (it would read itself: the last reading stands)
            RECT column{};
            if (n) GetWindowRect(n, &column);
            MONITORINFO mi{sizeof(mi)};
            GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
            if (column.right - column.left < 100) column = {mi.rcWork.right - 540, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom};
            column.top = std::max(column.top, mi.rcWork.top);
            column.bottom = std::min(column.bottom, mi.rcWork.bottom);
            Backdrop b = ReadBackdrop(column);
            if (!b.valid) continue;
            DWORD theme = 0, size = sizeof(theme);
            RegGetValueW(HKEY_CURRENT_USER, L"Software\\YDesk", L"ControlCenterTheme", RRF_RT_REG_DWORD, nullptr, &theme, &size);
            wchar_t line[160];
            LONG anchorRight = mi.rcWork.right;
            if (HWND bar = FindWindowW(L"YDeskStatusBar", nullptr))
                if (auto right = GetPropW(bar, L"YDesk.NotificationsAnchorRight")) anchorRight = static_cast<LONG>(reinterpret_cast<INT_PTR>(right));
            // The work area with YDesk's bar and dock in it (while a game is full screen YDesk gives
            // its strips up and the work area is the whole screen: the last one with them is kept).
            if (mi.rcWork.top != mi.rcMonitor.top || mi.rcWork.bottom != mi.rcMonitor.bottom) m_workTop = mi.rcWork.top, m_workBottom = mi.rcWork.bottom;
            // What decides a rewrite: readings rounded to 0.02 (the mod's light/dark
            // threshold and shades do not move for less), theme and geometry.
            wchar_t key[96];
            swprintf(key, 96, L"%d %d %d %08lX %ld %ld %ld", static_cast<int>(b.mean * 50 + 0.5f), static_cast<int>(b.bright * 50 + 0.5f),
                     static_cast<int>(b.busy * 50 + 0.5f), theme, m_workTop, m_workBottom, anchorRight);
            if (key == m_last) continue;
            m_last = key;
            swprintf(line, 160, L"%.3f %.3f %.3f %08lX %lld %ld %ld %ld\n", b.mean, b.bright, b.busy, theme, static_cast<long long>(time(nullptr)),
                     m_workTop, m_workBottom, anchorRight);
            std::wstring temp = m_path + L".tmp";
            if (FILE* f = _wfopen(temp.c_str(), L"w")) {
                fputws(line, f);
                fclose(f);
                MoveFileExW(temp.c_str(), m_path.c_str(), MOVEFILE_REPLACE_EXISTING);
            }
        }
    }

    std::wstring m_path, m_last;
    long m_workTop = 0, m_workBottom = 0;  // (0 0: none seen yet; the mod then keeps its own)
    HANDLE m_stop = nullptr;
    std::thread m_thread;
};

}  // namespace ydesk
