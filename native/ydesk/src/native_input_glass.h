#pragma once

#include <dwmapi.h>

#include "adaptive_material.h"
#include "behind_windows.h"
#include "hidden_capture.h"
#include "launchpad_material.h"

namespace ydesk {

// An optional companion for the native input switcher. The transparent XAML
// trial profile is separate so the installed switcher always has a material.
class NativeInputGlass {
public:
    NativeInputGlass(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance)
        : m_gpu(gpu), m_wallpaper(wallpaper), m_behind(gpu) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = instance;
        wc.lpszClassName = L"YDeskInputGlass";
        RegisterClassW(&wc);
        m_window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                   wc.lpszClassName, L"YDesk Input Glass", WS_POPUP, 0, 0, 1, 1,
                                   nullptr, nullptr, instance, this);
        if (!m_window) return;
        try {
            auto const& compositor = gpu.Compositor();
            winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
            winrt::check_hresult(winrt::get_unknown(compositor)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
            winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_window, TRUE, winrt::put_abi(m_target)));
            m_root = compositor.CreateContainerVisual();
            m_target.Root(m_root);
        } catch (...) {
            DestroyWindow(m_window);
            m_window = nullptr;
            return;
        }
        s_live = this;
        m_switcher = FindWindowW(kSwitcher, nullptr);
        for (DWORD event : {EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE, EVENT_OBJECT_LOCATIONCHANGE,
                            EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED}) {
            if (auto hook = SetWinEventHook(event, event, nullptr, Event, 0, 0,
                                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS))
                m_hooks.push_back(hook);
        }
        m_behind.onChange = [this] { m_dirty = true; };
        SetTimer(m_window, 1, 250, nullptr);
    }

    ~NativeInputGlass() {
        for (auto hook : m_hooks) UnhookWinEvent(hook);
        if (s_live == this) s_live = nullptr;
        m_behind.onChange = {};
        if (m_window) DestroyWindow(m_window);
    }
    NativeInputGlass(NativeInputGlass const&) = delete;
    NativeInputGlass& operator=(NativeInputGlass const&) = delete;

private:
    static constexpr wchar_t kSwitcher[] = L"Shell_InputSwitchTopLevelWindow";
    static constexpr UINT kFollow = WM_APP + 1;

    static void CALLBACK Event(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG child, DWORD, DWORD) {
        if (!s_live || !window || object != OBJID_WINDOW || child != CHILDID_SELF) return;
        if (window != s_live->m_switcher) {
            wchar_t name[80]{};
            if (!GetClassNameW(window, name, 80) || wcscmp(name, kSwitcher)) return;
            s_live->m_switcher = window;
        }
        if (!s_live->m_pending) s_live->m_pending = PostMessageW(s_live->m_window, kFollow, 0, 0) != FALSE;
    }

    void Hide() {
        bool wasVisible = m_visible || IsWindowVisible(m_window);
        m_visible = false;
        ShowWindow(m_window, SW_HIDE);
        if (wasVisible) m_hiddenCapture.Hide(m_window, m_behind);
        SetTimer(m_window, 1, 250, nullptr);
    }

    void Follow() {
        HWND native = m_switcher;
        RECT r{};
        DWORD cloak = 0;
        if (!native || !IsWindowVisible(native) ||
            (SUCCEEDED(DwmGetWindowAttribute(native, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && cloak) ||
            !GetWindowRect(native, &r) || IsRectEmpty(&r)) {
            if (m_visible) Hide();
            return;
        }
        float scale = std::max(96u, GetDpiForWindow(native)) / 96.0f;
        if (!m_glass || m_scale != scale) {
            if (m_glass) m_root.Children().Remove(m_glass->Visual());
            m_scale = scale;
            m_glass = std::make_unique<LiquidGlass>(m_gpu, m_wallpaper, &m_behind, PanelStyle(24), scale);
            m_root.Children().InsertAtTop(m_glass->Visual());
            m_visible = false;
        }
        const auto now = GetTickCount64();
        bool changed = !EqualRect(&r, &m_bounds);
        bool needsLayout = !m_visible || changed;
        if (needsLayout) {
            if (!m_visible) {
                auto look = SolveGlass(Glass::Tinted, ReadBackdrop(r));
                m_glass->SetAdaptive(look.lo, look.hi, look.shadow);
                m_glass->SetDepth(look.depth);
            }
            const LONG margin = MulDiv(34, static_cast<int>(scale * 96), 96);
            RECT padded{r.left - margin, r.top - margin, r.right + margin, r.bottom + margin};
            float width = static_cast<float>(r.right - r.left), height = static_cast<float>(r.bottom - r.top);
            m_glass->Layout(static_cast<float>(margin), static_cast<float>(margin), width, height, {padded.left, padded.top},
                            width + 2 * margin, 1.0f, static_cast<float>(r.left), static_cast<float>(r.top));
            if (!SetWindowPos(m_window, native, padded.left, padded.top, padded.right - padded.left, padded.bottom - padded.top,
                              SWP_NOACTIVATE | SWP_SHOWWINDOW)) {
                Hide();
                return;
            }
            m_bounds = r;
            m_movedAt = now;
            if (!m_visible) {
                m_hiddenCapture.Resume(m_window, m_behind);
                SetTimer(m_window, 1, 33, nullptr);
            }
            m_visible = true;
        } else if (now - m_movedAt >= 180 && now - m_captureAt >= 400) {
            m_captureAt = now;
            m_behind.Update(m_window, r);
        }
        auto frames = m_wallpaper.Frames();
        if (!needsLayout && (m_dirty || frames != m_wallpaperFrames)) m_glass->Redraw();
        m_wallpaperFrames = frames;
        m_dirty = false;
    }

    static LRESULT CALLBACK Proc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE)
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto* self = reinterpret_cast<NativeInputGlass*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self && msg == WM_TIMER && wp == HiddenCapture::kReleaseTimer) {
            self->m_hiddenCapture.OnTimer(window, self->m_behind);
            return 0;
        }
        if (self && (msg == WM_TIMER || msg == kFollow)) {
            if (msg == kFollow) self->m_pending = false;
            if (self->m_following) return 0;
            self->m_following = true;
            try { self->Follow(); } catch (...) { self->Hide(); }
            self->m_following = false;
            return 0;
        }
        if (msg == WM_NCHITTEST) return HTTRANSPARENT;
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        return DefWindowProcW(window, msg, wp, lp);
    }

    Gpu const& m_gpu;
    WallpaperSource& m_wallpaper;
    BehindWindows m_behind;
    HiddenCapture m_hiddenCapture;
    HWND m_window = nullptr, m_switcher = nullptr;
    RECT m_bounds{};
    float m_scale = 1;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr};
    std::unique_ptr<LiquidGlass> m_glass;
    std::vector<HWINEVENTHOOK> m_hooks;
    bool m_visible = false, m_pending = false, m_following = false, m_dirty = false;
    ULONGLONG m_movedAt = 0, m_captureAt = 0, m_wallpaperFrames = 0;
    static inline NativeInputGlass* s_live = nullptr;
};

}  // namespace ydesk
