#pragma once
// The live picture behind Win+N, for the glass inside its panel. Win+N's sandbox may not capture the screen, and a screen copy
// while it is open would have the panel itself in it; so, while Win+N is on screen, YDesk draws what is under the panel the way
// Win+A's glass does in its own host: the live wallpaper, and over it a live capture of each window below the panel (not the
// panel, not Quick Settings). Each new picture goes into the live file the mod has mapped (BackdropSnapshot::LiveHead), at most
// every 33 ms and only when something behind changed. A picture is published only once every window behind has a frame of its
// own (no stand-in panes); until then the mod keeps the still it loaded at the opening.
// Runs on YDesk's UI thread (the shared Gpu's device context and the window captures belong to it).
#include <windows.h>
#include <dwmapi.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "backdrop_snapshot.h"
#include "behind_windows.h"
#include "gpu.h"
#include "log.h"
#include "wallpaper_source.h"

namespace ydesk {

// A fixed-size file in a sandboxed host's own temp folder, mapped for writing: the host maps the same file and sees every frame written here
// at once (BackdropSnapshot::LiveHead, then maxW x maxH BGRA rows).
class LiveFile {
public:
    LiveFile(std::wstring const& path, int maxW, int maxH) {
        if (path.empty()) return;
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        uint64_t size = sizeof(BackdropSnapshot::LiveHead) + static_cast<uint64_t>(maxW) * maxH * 4;
        m_map = CreateFileMappingW(file, nullptr, PAGE_READWRITE, static_cast<DWORD>(size >> 32), static_cast<DWORD>(size), nullptr);
        CloseHandle(file);
        if (!m_map) return;
        m_head = static_cast<BackdropSnapshot::LiveHead*>(MapViewOfFile(m_map, FILE_MAP_WRITE, 0, 0, 0));
        if (m_head) { m_head->magic = 0x564C4459u; m_head->stride = static_cast<uint32_t>(maxW) * 4; }
    }
    ~LiveFile() {
        if (m_head) UnmapViewOfFile(m_head);
        if (m_map) CloseHandle(m_map);
    }
    LiveFile(LiveFile const&) = delete;
    LiveFile& operator=(LiveFile const&) = delete;
    BackdropSnapshot::LiveHead* Head() const { return m_head; }

    // A file in the user's temp folder: the input panels' host (TextInputHost) is not sandboxed away from it (it writes there itself).
    static std::wstring InputHostPath(wchar_t const* name) {
        wchar_t temp[MAX_PATH]{};
        DWORD length = GetTempPathW(MAX_PATH, temp);
        return length && length < MAX_PATH ? std::wstring(temp) + name : std::wstring();
    }

private:
    HANDLE m_map = nullptr;
    BackdropSnapshot::LiveHead* m_head = nullptr;
};

class LiveBackdropFeed {
public:
    // Which panel the picture is for, and the screen rectangle it covers: false while there is none on screen.
    using Source = std::function<bool(HWND& anchor, RECT& strip)>;
    static constexpr int kInputMaxWidth = 1920, kInputMaxHeight = 1080;

    // Win+N / Quick Settings: the strip of the screen where they open.
    LiveBackdropFeed(Gpu const& gpu, WallpaperSource& wallpaper, BackdropSnapshot::LiveHead* live)
        : LiveBackdropFeed(gpu, wallpaper, live, BackdropSnapshot::kLiveMaxW, BackdropSnapshot::kLiveMaxH, &NotificationSource, true, L"notification") {}

    LiveBackdropFeed(Gpu const& gpu, WallpaperSource& wallpaper, BackdropSnapshot::LiveHead* live, int maxW, int maxH, Source source,
                     bool skipControlCenter, wchar_t const* label, bool logRoutine = true)
        : m_gpu(gpu), m_wallpaper(wallpaper), m_live(live), m_maxW(maxW), m_maxH(maxH), m_source(std::move(source)), m_label(label),
          m_logRoutine(logRoutine || PerfOn()) {
        if (!m_live) return;
        m_behind = std::make_unique<BehindWindows>(gpu, skipControlCenter);
        m_behind->onChange = [this] { m_dirty = true; };
        s_all.push_back(this);
        if (!s_timer) s_timer = SetTimer(nullptr, 0, 33, &LiveBackdropFeed::OnTimer);
    }
    ~LiveBackdropFeed() {
        std::erase(s_all, this);
        if (s_all.empty() && s_timer) {
            KillTimer(nullptr, s_timer);
            s_timer = 0;
        }
    }
    LiveBackdropFeed(LiveBackdropFeed const&) = delete;
    LiveBackdropFeed& operator=(LiveBackdropFeed const&) = delete;

private:
    friend struct LiveBackdropFeedTest;
    // Request files survive a reboot. Unsigned elapsed time handles tick
    // wrap and rejects a previous boot's timestamp ahead of the current one.
    static constexpr bool FreshRequest(uint32_t tick, uint32_t now) {
        return now - tick <= 600u;
    }

    static bool OnScreen(HWND h) {
        if (!h || !IsWindowVisible(h)) return false;
        DWORD cloaked = 0;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        return !cloaked;
    }
    // Win+N (it refracts the picture), else Quick Settings (Win+A refracts its own live captures, and reads light or dark from this
    // picture, as every YDesk surface reads what is under it): the right 880 px of the screen they open on.
    static bool NotificationSource(HWND& panel, RECT& strip) {
        HWND foreground = GetForegroundWindow();
        wchar_t cls[64]{};
        if (foreground) GetClassNameW(foreground, cls, ARRAYSIZE(cls));
        HWND h = (!wcscmp(cls, L"ControlCenterWindow") ||
                  (!wcscmp(cls, L"Windows.UI.Core.CoreWindow") && GetPropW(foreground, L"YDesk.NotificationSurface"))) &&
                         OnScreen(foreground)
                     ? foreground : nullptr;
        if (!h) h = FindWindowW(L"Windows.UI.Core.CoreWindow", L"Notification Center");
        if (!h) h = FindWindowW(L"Windows.UI.Core.CoreWindow", L"通知中心");
        if (!OnScreen(h)) {
            h = FindWindowW(L"ControlCenterWindow", nullptr);
            if (!OnScreen(h)) return false;
        }
        MONITORINFO mi{sizeof(mi)};
        if (!GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi)) return false;
        panel = h;
        strip = {std::max(mi.rcMonitor.left, mi.rcMonitor.right - 880), mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom};
        return true;
    }

public:
    // The input panels (the Microsoft Pinyin / Japanese candidate bar and its sibling panels, TextInputHost's framed windows that are
    // on screen): the rectangle they occupy, a margin around it, anchored at the top-most of them.
    // What the input host asks for (pinyin_glass_layer.h PictureRequest): the screen rectangle of its glass and its frame's handle.
    template<bool Hardware = false, bool Candidate = false>
    static bool ReadInputWant(RECT& card, uint64_t& frame) {
        struct Want { uint32_t magic; volatile LONG seq; uint32_t tick; int32_t active; int32_t left, top, right, bottom; uint64_t frame; };
        static thread_local Want const* want = nullptr;
        static thread_local uint64_t wantFile = 0;  // the identity (volume and file index) of the file mapped
        static thread_local ULONGLONG checked = 0;
        auto path = [] { return LiveFile::InputHostPath(Hardware ? L"ydesk-hardware-want.raw" :
                                                        Candidate ? L"ydesk-candidate-want.raw" : L"ydesk-input-want.raw"); };
        auto identity = [](HANDLE file) -> uint64_t {
            BY_HANDLE_FILE_INFORMATION info{};
            if (!GetFileInformationByHandle(file, &info)) return 0;
            return (static_cast<uint64_t>(info.dwVolumeSerialNumber) << 48) ^ (static_cast<uint64_t>(info.nFileIndexHigh) << 32) ^ info.nFileIndexLow;
        };
        if (!want) {
            static thread_local ULONGLONG tried = 0;
            if (GetTickCount64() - tried < 500) return false;
            tried = GetTickCount64();
            std::wstring name = path();
            if (name.empty()) return false;
            HANDLE file = CreateFileW(name.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (file == INVALID_HANDLE_VALUE) return false;
            wantFile = identity(file);
            HANDLE map = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
            CloseHandle(file);
            if (!map) return false;
            want = static_cast<Want const*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(Want)));
            CloseHandle(map);
            if (!want) return false;
            checked = GetTickCount64();
        }
        // A restarted input host makes its request file anew (the old one was deleted while still mapped here): this view then never
        // moves again and its panels got no picture (gray, late candidate bar after TextInputHost restarted, 2026-12-01). While the
        // request is idle, once a second, the file under the name is compared with the one mapped; a different one is mapped instead.
        auto stale = [&] {
            auto tick = want->tick;
            return want->magic != 0x544E5744u || !want->active || !FreshRequest(tick, GetTickCount());
        };
        if (stale() && GetTickCount64() - checked >= 1000) {
            checked = GetTickCount64();
            HANDLE file = CreateFileW(path().c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
            uint64_t now = file != INVALID_HANDLE_VALUE ? identity(file) : 0;
            if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
            if (now && now != wantFile) {
                UnmapViewOfFile(want);
                want = nullptr;
                Log(L"Input backdrop: the input host's request file was made anew; reading the new one");
                return false;
            }
        }
        if (want->magic != 0x544E5744u) return false;
        Want copy{};
        for (int attempt = 0; attempt < 4; ++attempt) {
            LONG seq = want->seq;
            copy = *const_cast<Want*>(want);
            if (!(seq & 1) && seq == want->seq) break;
            copy.active = 0;
        }
        if (!copy.active || !FreshRequest(copy.tick, GetTickCount())) return false;
        card = {copy.left, copy.top, copy.right, copy.bottom};
        frame = copy.frame;
        return !IsRectEmpty(&card);
    }

    // The input panels: the rectangle of the host's glass, a margin around it, anchored at its frame.
    static bool HardwarePanelSource(HWND& anchor, RECT& strip) {
        RECT card{}, bounds{};
        uint64_t frame = 0;
        if (!ReadInputWant<true>(card, frame)) return false;
        HWND panel = reinterpret_cast<HWND>(static_cast<UINT_PTR>(frame));
        DWORD pid = 0, shellPid = 0;
        wchar_t name[64]{};
        GetWindowThreadProcessId(GetShellWindow(), &shellPid);
        if (!OnScreen(panel) || !GetWindowThreadProcessId(panel, &pid) || !shellPid || shellPid != pid ||
            !GetClassNameW(panel, name, ARRAYSIZE(name)) || wcscmp(name, L"XamlExplorerHostIslandWindow") ||
            !GetWindowRect(panel, &bounds)) return false;
        RECT within{};
        if (!IntersectRect(&within, &bounds, &card) || !EqualRect(&within, &card)) return false;
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetMonitorInfoW(MonitorFromRect(&card, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
        InflateRect(&card, 40, 26);
        anchor = panel;
        return IntersectRect(&strip, &card, &monitor.rcMonitor);
    }

    static bool InputPanelSource(HWND& anchor, RECT& strip) {
        return InputStrip<false>(anchor, strip);
    }

    static bool CandidatePanelSource(HWND& anchor, RECT& strip) {
        return InputStrip<true>(anchor, strip);
    }

private:
    template<bool Candidate>
    static bool InputStrip(HWND& anchor, RECT& strip) {
        RECT card{};
        uint64_t frame = 0;
        if (!ReadInputWant<false, Candidate>(card, frame)) return false;
        HWND panel = reinterpret_cast<HWND>(static_cast<UINT_PTR>(frame));
        if (!IsWindow(panel)) return false;
        if constexpr (Candidate) {
            // The adapter already verified its in-process CoreWindow before
            // supplying this frame. Explorer owns the frame on this build,
            // and can omit the input view from cross-process enumeration.
            wchar_t cls[48]{};
            if (!GetClassNameW(panel, cls, ARRAYSIZE(cls)) || wcscmp(cls, L"ApplicationFrameWindow")) return false;
        }
        MONITORINFO mi{sizeof(mi)};
        if (!GetMonitorInfoW(MonitorFromRect(&card, MONITOR_DEFAULTTOPRIMARY), &mi)) return false;
        // Leave room for the candidates to grow. If the padded region is wider
        // than the feed, trim its padding while keeping the card and its lens edge.
        RECT padded{card.left - 200, card.top - 48, card.right + 1100, card.bottom + 48};
        if (!IntersectRect(&strip, &padded, &mi.rcMonitor)) return false;
        auto lensRight = std::min(card.right + 4, mi.rcMonitor.right);
        strip.left = std::max(strip.left, lensRight - kInputMaxWidth);
        strip.right = std::min(strip.right, strip.left + kInputMaxWidth);
        anchor = panel;
        return !IsRectEmpty(&strip);
    }

    // TextInputHost.exe in the system's apps folder (the process of the input panels), by the window's process; remembered per pid.
    static bool IsTextInputHost(DWORD pid) {
        static DWORD good = 0, bad = 0;
        if (pid == good) return true;
        if (pid == bad || !pid) return false;
        bool match = false;
        if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            wchar_t path[MAX_PATH]{};
            DWORD size = MAX_PATH;
            if (QueryFullProcessImageNameW(process, 0, path, &size)) {
                wchar_t const* name = wcsrchr(path, L'\\');
                match = name && _wcsicmp(name + 1, L"TextInputHost.exe") == 0;
            }
            CloseHandle(process);
        }
        (match ? good : bad) = pid;
        return match;
    }

    static void CALLBACK OnTimer(HWND, UINT, UINT_PTR id, DWORD) {
        // Starting WGC may pump messages. Finish this pass before processing
        // another timer, so a nested close cannot release in-flight captures.
        static bool ticking = false;
        if (id != s_timer || ticking) return;
        ticking = true;
        for (auto* feed : s_all) {
            try { feed->Tick(); } catch (...) {}
        }
        ticking = false;
    }

    void Tick() {
        constexpr ULONGLONG kSlowFirstPictureMs = 250;
        HWND panel = nullptr;
        RECT strip{};
        bool any = m_source && m_source(panel, strip);
        auto width = static_cast<int64_t>(strip.right) - strip.left;
        auto height = static_cast<int64_t>(strip.bottom) - strip.top;
        ULONGLONG now = GetTickCount64();
        // An unusable request must also age out the previous panel's captures.
        if (!any || width <= 0 || height <= 0 || width > m_maxW || height > m_maxH) {
            if (m_open) {
                auto firstDelay = m_firstAt ? m_firstAt - m_openedAt : 0;
                if (m_logRoutine || !m_published || firstDelay >= kSlowFirstPictureMs)
                    Log(L"live backdrop (%ls): closed, %u picture(s) in %llu ms (first after %lld ms)", m_label, m_published, now - m_openedAt,
                        m_firstAt ? static_cast<long long>(firstDelay) : -1LL);
                m_open = false;
                m_closedAt = now;
            } else if (m_closedAt && now - m_closedAt >= 5000) {
                // Keep the real frames fresh across quick closes (e.g. between
                // keystrokes). Afterwards no reader uses these WGC sessions
                // or either render/readback texture until a new opening.
                m_closedAt = 0;
                m_behind->Clear();
                m_target = nullptr;
                m_texture = nullptr;
                m_staging = nullptr;
            }
            return;
        }
        m_wallpaper.RequestLive();
        if (!m_open) {
            m_open = true;
            m_closedAt = 0;
            m_openedAt = now;
            m_firstAt = 0;
            m_published = 0;
            m_lastFind = 0;
            m_waitSince = 0;
            m_dirty = true;
        }
        int w = static_cast<int>(width), h = static_cast<int>(height);
        if (panel != m_panel || !EqualRect(&strip, &m_strip)) {
            m_panel = panel;
            m_strip = strip;
            m_dirty = true;
            m_lastFind = 0;
            m_waitSince = 0;
        }
        if (now - m_lastFind >= 150) {  // (the windows below: found again now and then, captured live in between)
            m_lastFind = now;
            m_behind->Update(panel, strip, 6, true);
        }
        auto paperFrame = m_wallpaper.Frames();
        if (m_lastPaperFrame != paperFrame) m_dirty = true;
        if (!m_dirty) {
            // Same panel, rectangle, window frames and wallpaper. Refresh the
            // reader's heartbeat without drawing or downloading the same pixels.
            if (m_published && now - m_lastPublish >= 500) {
                InterlockedIncrement(&m_live->seq);
                m_live->tick = static_cast<uint32_t>(now);
                InterlockedIncrement(&m_live->seq);
                m_lastPublish = now;
            }
            return;
        }
        // A picture waits for the windows behind to have a frame of their own, but only so long: a window that cannot be captured (or is slow to
        // start) must not leave the glass without any picture (the plain panel stood in, flat grey, for as long as such a window was behind).
        bool ready = m_behind->Ready() >= m_behind->Count();
        if (!ready) { if (!m_waitSince) m_waitSince = now; }
        else m_waitSince = 0;
        if (!ready && now - m_waitSince < 120) return;
        if (!Target(w, h)) return;
        auto* dc = m_gpu.Dc();
        // (the shared context keeps whatever scale and offset its last user set: plain screen pixels here, put back after)
        D2D1_MATRIX_3X2_F transform{};
        dc->GetTransform(&transform);
        float dpiX = 96, dpiY = 96;
        dc->GetDpi(&dpiX, &dpiY);
        D2D1_UNIT_MODE unit = dc->GetUnitMode();
        dc->SetTarget(m_target.get());
        dc->SetDpi(96, 96);
        dc->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0, 0, 0, 1));
        if (auto* paper = m_wallpaper.Bitmap()) {
            POINT o = m_wallpaper.Origin();
            auto size = paper->GetPixelSize();
            dc->DrawBitmap(paper, D2D1::RectF(static_cast<float>(o.x - strip.left), static_cast<float>(o.y - strip.top),
                                              static_cast<float>(o.x - strip.left + static_cast<LONG>(size.width)),
                                              static_cast<float>(o.y - strip.top + static_cast<LONG>(size.height))));
        }
        m_behind->Draw(dc, static_cast<float>(strip.left), static_cast<float>(strip.top));
        HRESULT drawn = dc->EndDraw();
        dc->SetTarget(nullptr);
        dc->SetTransform(transform);
        dc->SetDpi(dpiX, dpiY);
        dc->SetUnitMode(unit);
        if (FAILED(drawn)) return;
        m_gpu.Context()->CopyResource(m_staging.get(), m_texture.get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_gpu.Context()->Map(m_staging.get(), 0, D3D11_MAP_READ, 0, &mapped))) return;
        InterlockedIncrement(&m_live->seq);  // (odd: being written)
        m_live->x = strip.left;
        m_live->y = strip.top;
        m_live->w = w;
        m_live->h = h;
        auto* to = reinterpret_cast<uint8_t*>(m_live + 1);
        for (int y = 0; y < h; ++y)
            memcpy(to + static_cast<size_t>(y) * m_live->stride, static_cast<uint8_t const*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, static_cast<size_t>(w) * 4);
        m_live->tick = static_cast<uint32_t>(now);
        m_live->reserved[0] = HandleToULong(panel);
        InterlockedIncrement(&m_live->seq);  // (even: whole)
        if (m_published == 0 && (m_logRoutine || now - m_openedAt >= kSlowFirstPictureMs)) {
            auto const* px = to + static_cast<size_t>(h / 2) * m_live->stride + static_cast<size_t>(std::max(0, w - 30)) * 4;
            Log(L"live backdrop (%ls): picture %u seq %ld, %zu/%zu windows, wallpaper %ls, pixel BGR %u,%u,%u", m_label, m_published, m_live->seq, m_behind->Ready(), m_behind->Count(),
                m_wallpaper.Bitmap() ? L"yes" : L"no", px[0], px[1], px[2]);
        }
        m_gpu.Context()->Unmap(m_staging.get(), 0);
        m_dirty = false;
        m_lastPaperFrame = paperFrame;
        m_waitSince = 0;
        m_lastPublish = now;
        if (!m_published++) m_firstAt = now;
    }

    bool Target(int w, int h) {
        if (m_target && m_w == w && m_h == h) return true;
        m_target = nullptr;
        m_texture = nullptr;
        m_staging = nullptr;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(w);
        desc.Height = static_cast<UINT>(h);
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(m_gpu.D3D()->CreateTexture2D(&desc, nullptr, m_texture.put()))) return false;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(m_gpu.D3D()->CreateTexture2D(&desc, nullptr, m_staging.put()))) return false;
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                             D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        if (FAILED(m_gpu.Dc()->CreateBitmapFromDxgiSurface(m_texture.as<IDXGISurface>().get(), &props, m_target.put()))) return false;
        m_w = w;
        m_h = h;
        return true;
    }

    Gpu const& m_gpu;
    WallpaperSource& m_wallpaper;
    BackdropSnapshot::LiveHead* m_live;
    int m_maxW, m_maxH;
    Source m_source;
    wchar_t const* m_label;
    bool m_logRoutine;
    RECT m_strip{};
    HWND m_panel = nullptr;
    std::unique_ptr<BehindWindows> m_behind;
    winrt::com_ptr<ID3D11Texture2D> m_texture, m_staging;
    winrt::com_ptr<ID2D1Bitmap1> m_target;
    int m_w = 0, m_h = 0;
    bool m_open = false, m_dirty = false;
    ULONGLONG m_closedAt = 0;
    UINT64 m_lastPaperFrame = 0;
    ULONGLONG m_openedAt = 0, m_firstAt = 0, m_lastFind = 0, m_lastPublish = 0, m_waitSince = 0;
    unsigned m_published = 0;
    static inline std::vector<LiveBackdropFeed*> s_all;
    static inline UINT_PTR s_timer = 0;
};

}  // namespace ydesk

#include <thread>
#include <atomic>
#include <cstdio>

namespace ydesk {

// Diagnostics, only while %LOCALAPPDATA%\YDesk\panel-frames.on exists: while the input host's glass is on screen, the screen under it is
// recorded about 60 times a second (half size, BMP files in %LOCALAPPDATA%\YDesk\typing-frames, with a line per frame in frames.txt: time,
// the glass rectangle, mean brightness), so what the typing shows can be read frame by frame. At most 900 frames a session.
class TypingRecorder {
public:
    TypingRecorder() {
        wchar_t* base = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base)) && base) m_dir = std::wstring(base) + L"\\YDesk";
        CoTaskMemFree(base);
        if (m_dir.empty() || GetFileAttributesW((m_dir + L"\\panel-frames.on").c_str()) == INVALID_FILE_ATTRIBUTES) return;
        m_frames = m_dir + L"\\typing-frames";
        CreateDirectoryW(m_frames.c_str(), nullptr);
        m_thread = std::thread([this] { Run(); });
    }
    ~TypingRecorder() {
        m_stop = true;
        if (m_thread.joinable()) m_thread.join();
    }
    TypingRecorder(TypingRecorder const&) = delete;
    TypingRecorder& operator=(TypingRecorder const&) = delete;

private:
    void Run() {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        int count = 0;
        ULONGLONG lastSeen = 0, startedAt = 0;
        FILE* log = nullptr;
        while (!m_stop) {
            RECT card{};
            uint64_t frame = 0;
            bool active = LiveBackdropFeed::ReadInputWant(card, frame);
            ULONGLONG now = GetTickCount64();
            if (active) lastSeen = now;
            bool recording = log != nullptr;
            if (!recording && active) {
                count = 0;
                startedAt = now;
                // One folder per appearance of the panel, the last twelve kept (s00 .. s11); the newest is named in latest.txt.
                wchar_t folder[MAX_PATH]{};
                swprintf(folder, MAX_PATH, L"%ls\\s%02d", m_frames.c_str(), m_session++ % 12);
                m_current = folder;
                CreateDirectoryW(m_current.c_str(), nullptr);
                {
                    WIN32_FIND_DATAW found{};
                    if (HANDLE find = FindFirstFileW((m_current + L"\\*").c_str(), &found); find != INVALID_HANDLE_VALUE) {
                        do {
                            if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW((m_current + L"\\" + found.cFileName).c_str());
                        } while (FindNextFileW(find, &found));
                        FindClose(find);
                    }
                }
                if (FILE* latest = _wfopen((m_frames + L"\\latest.txt").c_str(), L"w")) {
                    fwprintf(latest, L"%ls\n", m_current.c_str());
                    fclose(latest);
                }
                log = _wfopen((m_current + L"\\frames.txt").c_str(), L"w");
                recording = log != nullptr;
            }
            if (recording && (now - lastSeen > 1500 || count >= 900)) {
                fclose(log);
                log = nullptr;
                if (count >= 900) Sleep(3000);
                continue;
            }
            if (recording) {
                RECT r = card;
                InflateRect(&r, 24, 24);
                int w = r.right - r.left, h = r.bottom - r.top;
                if (w > 8 && h > 8 && w < 3000 && h < 800) {
                    int sw = w / 2, sh = h / 2;
                    HDC screen = GetDC(nullptr);
                    HDC dc = CreateCompatibleDC(screen);
                    BITMAPINFO bi{};
                    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), sw, -sh, 1, 32, BI_RGB};
                    void* bits = nullptr;
                    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
                    if (bmp && bits) {
                        HGDIOBJ old = SelectObject(dc, bmp);
                        SetStretchBltMode(dc, HALFTONE);
                        StretchBlt(dc, 0, 0, sw, sh, screen, r.left, r.top, w, h, SRCCOPY);  // (no CAPTUREBLT: it made the mouse pointer flicker)
                        GdiFlush();
                        SelectObject(dc, old);
                        double sum = 0;
                        auto const* px = static_cast<uint8_t const*>(bits);
                        for (int i = 0; i < sw * sh; i += 7) sum += (px[i * 4] + px[i * 4 + 1] + px[i * 4 + 2]) / 3.0;
                        fwprintf(log, L"%d %llu %ld,%ld,%ld,%ld %.1f %s\n", count, now - startedAt, card.left, card.top, card.right, card.bottom, sum / ((sw * sh + 6) / 7), active ? L"on" : L"gap");
                        wchar_t name[MAX_PATH]{};
                        swprintf(name, MAX_PATH, L"%ls\\t%03d.bmp", m_current.c_str(), count);
                        if (FILE* f = _wfopen(name, L"wb")) {
                            DWORD size = static_cast<DWORD>(sw) * sh * 4;
                            BITMAPFILEHEADER fh{0x4D42, static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + size), 0, 0,
                                                static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER))};
                            fwrite(&fh, sizeof(fh), 1, f);
                            fwrite(&bi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, f);
                            fwrite(bits, 1, size, f);
                            fclose(f);
                        }
                        ++count;
                    }
                    if (bmp) DeleteObject(bmp);
                    DeleteDC(dc);
                    ReleaseDC(nullptr, screen);
                }
            }
            Sleep(recording ? 8 : 40);
        }
        if (log) fclose(log);
    }

    std::wstring m_dir, m_frames, m_current;
    int m_session = 0;
    std::thread m_thread;
    std::atomic_bool m_stop{false};
};

}  // namespace ydesk
