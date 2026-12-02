// What is really behind the dock: the windows under it, each captured live
// with Windows Graphics Capture (only the few that overlap the dock's band),
// so the glass shows a white page as a white page, not the wallpaper. The
// dock itself is never in it, so the glass cannot see itself, and it still
// appears in screenshots and screen sharing. Content stays on the GPU;
// nothing is read back or stored.
#pragma once

#include "gpu.h"
#include "log.h"

#include <dwmapi.h>

#include <winrt/Windows.Graphics.Capture.h>

#include <functional>
#include <memory>
#include <thread>
#include <unordered_set>
#include <vector>

namespace ydesk {

// How long Explorer (the shell) has been running, in ms.
inline ULONGLONG ShellAgeMs() {
    static thread_local DWORD known = 0;
    static thread_local ULONGLONG born = 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetShellWindow(), &pid);
    if (!pid) return 0;
    if (pid != known) {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        FILETIME created{}, exited{}, kernel{}, user{};
        bool ok = process && GetProcessTimes(process, &created, &exited, &kernel, &user);
        if (process) CloseHandle(process);
        if (!ok) return ~0ull;
        known = pid;
        born = (static_cast<ULONGLONG>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    }
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    ULONGLONG at = (static_cast<ULONGLONG>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    return at > born ? (at - born) / 10000 : 0;
}

class BehindWindows {
public:
    explicit BehindWindows(Gpu const& gpu, bool skipQuickSettings = false) : m_gpu(gpu), m_skipQuickSettings(skipQuickSettings) {}
    ~BehindWindows() {
        for (auto& c : m_captures) Close(*c);
    }

    // A window moved, appeared, left or repainted.
    std::function<void()> onChange;
    // Optional: whether a repaint of a window with these screen bounds can be
    // seen in the owner's glass right now. Frames are still copied (the
    // picture stays current for when more glass shows), but a repaint that
    // only touches glass nobody can see does not ask for a redraw.
    std::function<bool(RECT const&)> relevant;

    // Keep sessions warm across a full-screen switch, but stop copying frames
    // that no visible surface can use. All calls and frame callbacks run on
    // the owning UI thread; closing WGC sessions here could block that thread.
    void SetSuspended(bool suspended) { m_suspended = suspended; }

    // Finds the windows under `band` (screen px) that are below `above` in
    // z-order, and keeps exactly those captured. `above` null: from the top
    // (a panel in a band above every desktop window, e.g. Windows' Quick
    // Settings, whose own window the window list does not show).
    bool Update(HWND above, RECT band, size_t startBudget = kMaxWindows, bool requireAnchor = false) {
        // Never inside itself: starting or closing a capture can wait, and the
        // thread handles messages meanwhile; a second pass would then change
        // the captures under the first.
        if (m_updating || m_suspended) return false;
        m_updating = true;
        struct Done {
            bool& flag;
            ~Done() { flag = false; }
        } done{m_updating};
        Busy busy(L"behind windows: finding windows");
        // A snapshot of the z-order, front to back: walking it live with
        // GetWindow can go round forever while windows reorder.
        std::vector<HWND> stack;
        EnumWindows(&BehindWindows::Collect, reinterpret_cast<LPARAM>(&stack));
        auto below = above ? std::find(stack.begin(), stack.end(), above) : stack.begin();
        if (requireAnchor && (!above || below == stack.end())) {
            // EnumWindows can omit an ApplicationFrameWindow for a packaged
            // input surface. Keep its actual stack position as the anchor.
                // Should that walk fail, the panel still lies above every window listed here: never the bare wallpaper under it.
                std::vector<HWND> under;
                if (SnapshotBelow(above, under)) stack = std::move(under);
                else if (!above || !IsWindow(above)) return false;
                below = stack.begin();
        } else if (above && below != stack.end()) ++below;
        else if (above && m_skipQuickSettings) below = stack.begin();
        std::vector<std::pair<HWND, RECT>> found;  // front to back
        for (; below != stack.end() && found.size() < kMaxWindows; ++below) {
            HWND h = *below;
            RECT r{}, overlap{};
            if (!IsWindowVisible(h) || IsIconic(h) || !GetWindowRect(h, &r) || !IntersectRect(&overlap, &r, &band)) continue;
            // Only windows touching the band need a compositor query and class lookup.
            if (!Counts(h, m_skipQuickSettings)) continue;
            DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r));  // without the invisible resize borders
            if (!IntersectRect(&overlap, &r, &band)) continue;
            found.push_back({h, r});
            // A plain window across the whole band hides everything below it.
            bool layered = (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
            if (!layered && r.left <= band.left && r.right >= band.right && r.top <= band.top && r.bottom >= band.bottom) break;
        }
        auto now = std::chrono::steady_clock::now();
        std::vector<Capture*> order;
        bool changed = false;
        for (auto const& [h, r] : found) {
            auto it = std::find_if(m_captures.begin(), m_captures.end(), [&](auto const& c) { return c->hwnd == h; });
            if (it == m_captures.end()) {
                m_captures.push_back(Reserve(h, r));
                it = std::prev(m_captures.end());
                changed = true;
            }
            Capture& c = **it;
            if (!EqualRect(&c.bounds, &r)) changed = true;
            c.bounds = r;
            c.lastSeen = now;
            order.push_back(&c);
        }
        if (order != m_order) changed = true;
        m_order = std::move(order);
        // While Explorer starts, Windows can keep the first window capture waiting for 8 s, and the Dock with it (2026-11-30): the
        // glass shows the wallpaper until then.
        if (startBudget && ShellAgeMs() < 18000) startBudget = 0;
        for (auto* capture : m_order) {
            if (!startBudget) break;
            if (capture->attempted) continue;
            Start(*capture);
            --startBudget;
        }
        // A window that left the band keeps its capture a little while, so a
        // window sliding in and out (or animating) does not restart it.
        for (auto it = m_captures.begin(); it != m_captures.end();) {
            if (now - (*it)->lastSeen > std::chrono::seconds(3)) {
                Busy closing(L"behind windows: closing a window capture");
                Close(**it);
                it = m_captures.erase(it);
            } else {
                ++it;
            }
        }
        if (changed && onChange) onChange();
        return true;
    }

    // For diagnostics: windows under the band now, and how many of them have a picture yet.
    size_t Count() const { return m_order.size(); }
    // How many of them overlap rea (screen px) by at least minArea square px (the band reaches a little past it).
    size_t Overlapping(RECT const& area, long long minArea = 1) const {
        return static_cast<size_t>(std::count_if(m_order.begin(), m_order.end(), [&](Capture const* c) {
            RECT o{};
            return IntersectRect(&o, &c->bounds, &area) && 1LL * (o.right - o.left) * (o.bottom - o.top) >= minArea;
        }));
    }
    size_t Ready() const { return static_cast<size_t>(std::count_if(m_order.begin(), m_order.end(), [](Capture const* c) { return c->bitmap != nullptr; })); }
    bool HasUnstarted() const {
        return std::any_of(m_order.begin(), m_order.end(), [](auto const* c) { return !c->attempted; });
    }

    // Nothing is behind any more (the panel closed): every capture stopped now.
    void Clear() {
        for (auto& c : m_captures) Close(*c);
        m_captures.clear();
        m_order.clear();
    }

    // Draws them back to front; `originX/Y` (screen px) lands on the target's (0,0).
    void Draw(ID2D1DeviceContext* dc, float originX, float originY) const {
        for (auto it = m_order.rbegin(); it != m_order.rend(); ++it) {
            Capture const& c = **it;
            D2D1_RECT_F dest{c.bounds.left - originX, c.bounds.top - originY, c.bounds.right - originX, c.bounds.bottom - originY};
            if (c.bitmap) {
                dc->DrawBitmap(c.bitmap.get(), dest, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR,
                               D2D1::RectF(0, 0, static_cast<float>(c.width), static_cast<float>(c.height)));
            } else if (c.failed || m_skipQuickSettings) {
                // Notification glass keeps a window's footprint filled until the first frame arrives.
                winrt::com_ptr<ID2D1SolidColorBrush> pane;
                dc->CreateSolidColorBrush(D2D1::ColorF(0.94f, 0.95f, 0.96f, 1.0f), pane.put());
                dc->FillRectangle(dest, pane.get());
            }
        }
    }

private:
    friend struct BehindWindowsLifecycleTest;
    static constexpr size_t kMaxWindows = 6;

    struct Capture {
        HWND hwnd = nullptr;
        uint64_t id = 0;
        RECT bounds{};
        std::chrono::steady_clock::time_point lastSeen{};
        winrt::Windows::Graphics::Capture::GraphicsCaptureItem item{nullptr};
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool pool{nullptr};
        winrt::Windows::Graphics::Capture::GraphicsCaptureSession session{nullptr};
        winrt::event_token token{};
        winrt::com_ptr<ID3D11Texture2D> texture;
        winrt::com_ptr<ID2D1Bitmap1> bitmap;
        int width = 0, height = 0;
        winrt::Windows::Graphics::SizeInt32 poolSize{};
        bool failed = false;
        bool attempted = false;
    };

    // Ordinary visible windows; not the desktop, the (hidden) taskbar, our own
    // windows, click-through overlays, or windows on other virtual desktops.
    static bool Counts(HWND h, bool skipQuickSettings) {
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return false;
        if (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TRANSPARENT) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId()) return false;
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        if (skipQuickSettings && wcscmp(cls, L"ControlCenterWindow") == 0) return false;
        return wcscmp(cls, L"Progman") != 0 && wcscmp(cls, L"WorkerW") != 0 && wcscmp(cls, L"Shell_TrayWnd") != 0 &&
               wcscmp(cls, L"Shell_SecondaryTrayWnd") != 0;
    }

    std::unique_ptr<Capture> Reserve(HWND h, RECT r) {
        auto c = std::make_unique<Capture>();
        c->hwnd = h;
        c->id = ++m_nextId;
        c->bounds = r;
        return c;
    }

    void Start(Capture& capture) {
        Busy busy(L"behind windows: starting a window capture");
        struct SlowOpen {
            ULONGLONG began = GetTickCount64();
            ~SlowOpen() { if (ULONGLONG took = GetTickCount64() - began; took >= 200) Log(L"behind: starting a window capture took %llu ms (UI thread)", took); }
        } slowOpen;
        auto* c = &capture;
        c->attempted = true;
        HWND h = c->hwnd;
        RECT r = c->bounds;
        ULONGLONG slowSteps[4]{};  // (diagnostics for a slow start, logged below)
        try {
            auto factory = winrt::get_activation_factory<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>();
            winrt::com_ptr<interop::IGraphicsCaptureItemInterop> itemInterop;
            winrt::check_hresult(winrt::get_unknown(factory)->QueryInterface(interop::IID_IGraphicsCaptureItemInterop, itemInterop.put_void()));
            ULONGLONG t0 = GetTickCount64();
            winrt::check_hresult(itemInterop->CreateForWindow(h, winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(),
                                                              winrt::put_abi(c->item)));
            ULONGLONG t1 = GetTickCount64();
            c->poolSize = c->item.Size();
            ULONGLONG t2 = GetTickCount64();
            c->pool = winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool::Create(
                m_gpu.Device(), winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, c->poolSize);
            ULONGLONG t3 = GetTickCount64();
            c->session = c->pool.CreateCaptureSession(c->item);
            ULONGLONG t4 = GetTickCount64();
            slowSteps[0] = t1 - t0; slowSteps[1] = t2 - t1; slowSteps[2] = t3 - t2; slowSteps[3] = t4 - t3;
            try { c->session.IsBorderRequired(false); } catch (...) {}
            try { c->session.IsCursorCaptureEnabled(false); } catch (...) {}
            try { c->session.MinUpdateInterval(std::chrono::milliseconds(16)); } catch (...) {}
            // By id, not pointer: a frame still on its way when the capture is
            // closed finds nothing and is dropped.
            c->token = c->pool.FrameArrived([this, id = c->id](auto const& pool, auto const&) {
                auto it = std::find_if(m_captures.begin(), m_captures.end(), [&](auto const& x) { return x->id == id; });
                if (it != m_captures.end()) OnFrame(**it, pool);
                else if (auto stale = pool.TryGetNextFrame()) stale.Close();
            });
            ULONGLONG t5 = GetTickCount64();
            c->session.StartCapture();
            ULONGLONG t6 = GetTickCount64();
            if (t6 - t0 >= 200) {
                wchar_t cls[64]{}, title[64]{};
                GetClassNameW(h, cls, 64);
                GetWindowTextW(h, title, 64);
                Log(L"behind: capture start steps (ms) item=%llu size=%llu pool=%llu session=%llu settings=%llu start=%llu for %ls '%ls'", slowSteps[0],
                    slowSteps[1], slowSteps[2], slowSteps[3], t5 - t0 - slowSteps[0] - slowSteps[1] - slowSteps[2] - slowSteps[3], t6 - t5, cls, title);
            }
            Trace(L"behind: capturing %ls [%d,%d %dx%d]", h, r);
        } catch (winrt::hresult_error const& e) {
            Close(*c);
            c->failed = true;
            Trace(L"behind: cannot capture %ls [%d,%d %dx%d]", h, r);
        }
    }

    // YDESK_TRACE=1: which windows the glass captures, for testing.
    static void Trace(wchar_t const* format, HWND h, RECT r) {
#ifdef YDESK_IN_WINDHAWK
        static bool const on = true;  // (the Windhawk mod: its own small log, control-center.log)
#else
        static bool const on = GetEnvironmentVariableW(L"YDESK_TRACE", nullptr, 0) > 0;
#endif
        if (!on) return;
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        Log(format, cls, r.left, r.top, r.right - r.left, r.bottom - r.top);
    }

    static BOOL CALLBACK Collect(HWND h, LPARAM stack) {
        reinterpret_cast<std::vector<HWND>*>(stack)->push_back(h);
        return TRUE;
    }

    static bool SnapshotBelow(HWND anchor, std::vector<HWND>& stack) {
        stack.clear();
        if (!IsWindow(anchor)) return false;
        // (Only against a walk without end. 512 was too few: with many apps open Windows has some 800 top-level windows, and every
        // panel showed the bare wallpaper; user, 2026-11-30.)
        constexpr size_t windowLimit = 16384;
        std::unordered_set<HWND> seen;
        for (auto next = GetWindow(anchor, GW_HWNDNEXT); next; next = GetWindow(next, GW_HWNDNEXT)) {
            if (next == anchor || stack.size() == windowLimit || !IsWindow(next) ||
                !seen.insert(next).second) return false;
            stack.push_back(next);
        }
        return !stack.empty() && IsWindow(anchor);
    }

    // Closing a window capture can wait on the compositor for a long time (the
    // log shows 0.6 to 3 s inside one Dock message, the whole UI thread, and
    // with it every hook and animation, stopped meanwhile). The handler is
    // detached here, on the UI thread, so no more frames reach us; the slow
    // Close itself then runs on a short-lived worker.
    static void Close(Capture& c) {
        try {
            if (c.pool) c.pool.FrameArrived(c.token);
        } catch (winrt::hresult_error const&) {
        }
        if (c.pool || c.session) {
            std::thread([session = std::move(c.session), pool = std::move(c.pool)] {
                try {
                    winrt::init_apartment(winrt::apartment_type::multi_threaded);
                    ULONGLONG began = GetTickCount64();
                    // The window may be gone already; closing then can fail, harmlessly.
                    if (session) session.Close();
                    if (pool) pool.Close();
                    ULONGLONG took = GetTickCount64() - began;
                    if (took >= 200) Log(L"behind: closing a window capture took %llu ms (off the UI thread)", took);
                } catch (winrt::hresult_error const&) {
                }
            }).detach();
        }
        c.session = nullptr;
        c.pool = nullptr;
        c.item = nullptr;
    }

    void OnFrame(Capture& c, winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool const& pool) {
        Busy busy(L"behind windows: copying a frame");
        PerfScope perf(L"behind-window frame");
        auto frame = pool.TryGetNextFrame();
        if (!frame) return;
        // Drain the pool even while hidden. A recently occluded window stays
        // cached for three seconds, but its frames must not redraw the glass.
        if (m_suspended || std::find(m_order.begin(), m_order.end(), &c) == m_order.end()) return;
        auto size = frame.ContentSize();
        if (size.Width <= 0 || size.Height <= 0) return;
        winrt::com_ptr<interop::IDirect3DDxgiInterfaceAccess> access;
        if (FAILED(winrt::get_unknown(frame.Surface())->QueryInterface(interop::IID_IDirect3DDxgiInterfaceAccess, access.put_void()))) return;
        winrt::com_ptr<ID3D11Texture2D> source;
        if (FAILED(access->GetInterface(__uuidof(ID3D11Texture2D), source.put_void()))) return;
        if (size.Width != c.poolSize.Width || size.Height != c.poolSize.Height) {
            // The window was resized: later frames come at its new size.
            c.poolSize = size;
            pool.Recreate(m_gpu.Device(), winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
        }
        D3D11_TEXTURE2D_DESC sourceDesc{};
        source->GetDesc(&sourceDesc);
        int w = std::min<int>(size.Width, sourceDesc.Width), h = std::min<int>(size.Height, sourceDesc.Height);
        if (!c.texture || w != c.width || h != c.height) {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = static_cast<UINT>(w);
            desc.Height = static_cast<UINT>(h);
            desc.MipLevels = desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            c.texture = nullptr;
            c.bitmap = nullptr;
            if (FAILED(m_gpu.D3D()->CreateTexture2D(&desc, nullptr, c.texture.put()))) return;
            auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            if (FAILED(m_gpu.Dc()->CreateBitmapFromDxgiSurface(c.texture.as<IDXGISurface>().get(), &props, c.bitmap.put()))) return;
            c.width = w;
            c.height = h;
            Trace(L"behind: first frame from %ls [%d,%d %dx%d]", c.hwnd, RECT{0, 0, w, h});
        }
        D3D11_BOX box{0, 0, 0, static_cast<UINT>(w), static_cast<UINT>(h), 1};
        m_gpu.Context()->CopySubresourceRegion(c.texture.get(), 0, 0, 0, 0, source.get(), 0, &box);
        if (onChange && (!relevant || relevant(c.bounds))) onChange();
    }

    Gpu const& m_gpu;
    bool m_skipQuickSettings;
    std::vector<std::unique_ptr<Capture>> m_captures;  // everything being captured
    std::vector<Capture*> m_order;                     // those under the band now, front to back
    uint64_t m_nextId = 0;
    bool m_updating = false;
    bool m_suspended = false;
};

}  // namespace ydesk
