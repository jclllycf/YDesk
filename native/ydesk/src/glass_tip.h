// A name on hover, in its own small window: a capsule of the Dock's glass with white words, as the
// dock's app names (dock.h's label). For the tray grid (user, 2026-11-07: "鼠标悬浮显示也和其它的一样
// 做成玻璃质感"), where the name sits under an icon, outside the grid's window.
// Never takes the pointer or the keyboard.
#pragma once

#include "adaptive_material.h"
#include "hidden_capture.h"
#include "glass.h"
#include "launchpad_material.h"
#include "liquid_glass.h"
#include "text_frost.h"

#include <string>

namespace ydesk {

class GlassTip {
public:
    static constexpr wchar_t kClassName[] = L"YDeskGlassTip";

    GlassTip(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance) : m_gpu(gpu) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = [](HWND h, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            if (msg == WM_NCHITTEST) return HTTRANSPARENT;
            if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
            if (msg == WM_TIMER && wp == HiddenCapture::kReleaseTimer) {
                if (auto* tip = reinterpret_cast<GlassTip*>(GetWindowLongPtrW(h, GWLP_USERDATA)))
                    tip->m_hiddenCapture.OnTimer(h, *tip->m_behind);
                return 0;
            }
            return DefWindowProcW(h, msg, wp, lp);
        };
        wc.hInstance = instance;
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, kClassName,
                                 L"YDesk Tip", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
        DWORD corner = 1;  // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        m_scale = GetDpiForWindow(m_hwnd) / 96.0f;
        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)));
        m_root = c.CreateContainerVisual();
        m_target.Root(m_root);
        LiquidStyle style = SurfaceStyle(Material::Dock, 200);
        style.bezel = 22;  // (the dock label's small capsule)
        style.depth = 10;
        style.shadowOpacity = 0;  // (its window ends at the capsule)
        m_behind = std::make_unique<BehindWindows>(gpu);
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        m_glass = std::make_unique<LiquidGlass>(gpu, wallpaper, m_behind.get(), style, m_scale);
        m_root.Children().InsertAtTop(m_glass->Visual());
        m_veil = c.CreateSpriteVisual();
        m_veilBrush = c.CreateColorBrush(Argb(0));
        m_veil.Brush(m_veilBrush);
        m_veilShape = c.CreateRoundedRectangleGeometry();
        m_veil.Clip(c.CreateGeometricClip(m_veilShape));
        m_root.Children().InsertAtTop(m_veil);
        m_frost = std::make_unique<TextFrost>(gpu, m_scale);
        m_frostLayer = c.CreateContainerVisual();
        m_root.Children().InsertAtTop(m_frostLayer);
        m_text = c.CreateSpriteVisual();
        m_root.Children().InsertAtTop(m_text);
    }
    ~GlassTip() {
        if (m_hwnd) DestroyWindow(m_hwnd);
    }
    GlassTip(GlassTip const&) = delete;
    GlassTip& operator=(GlassTip const&) = delete;

    // `text` centred under `at` (screen px: the top centre of the capsule), kept on that screen, in
    // `look` (the grid's own, so every name is the same glass: user 12:25 "不同的应用显示的玻璃也不一样").
    void Show(std::wstring const& text, GlassLook const& look, POINT at) {
        if (text.empty()) return Hide();
        bool again = m_shown && text == m_shownText && at.x == m_at.x && at.y == m_at.y;
        if (again) return;
        float margin = Px(kMargin);
        auto const& c = m_gpu.Compositor();
        // The look for what is behind, read where it will be before it is there.
        if (!m_shown) ShowWindow(m_hwnd, SW_HIDE);
        auto t = m_gpu.MakeText(text, Px(12.5f), D2D1::ColorF(0.99f, 0.99f, 0.99f, 1.0f), DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI Variable Display", 0.22f);
        if (!t.surface) return Hide();
        float w = std::round(t.width + Px(20)), h = std::round(t.height + Px(8));
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &mi);
        LONG left = std::clamp<LONG>(at.x - static_cast<LONG>(w / 2), mi.rcWork.left + static_cast<LONG>(Px(6)),
                                     mi.rcWork.right - static_cast<LONG>(Px(6) + w));
        LONG top = std::min<LONG>(at.y, mi.rcWork.bottom - static_cast<LONG>(h + Px(6)));
        RECT box{left, top, left + static_cast<LONG>(w), top + static_cast<LONG>(h)};
        SetVeil(m_veilBrush, look.veil, false);
        m_glass->SetAdaptive(look.lo, look.hi, look.shadow);
        m_glass->SetDepth(look.depth);
        m_frost->SetAmount(Px(look.frost));
        m_frost->Reset();
        m_text.Brush(c.CreateSurfaceBrush(t.surface));
        m_text.Size({t.width, t.height});
        SetTextHalo(m_text, look.halo, Px(6));
        m_text.Offset({std::round(margin + Px(10)), std::round(margin + Px(4)), 0});
        m_frost->Under(m_text, m_frostLayer);
        m_veil.Offset({margin, margin, 0});
        m_veil.Size({w, h});
        m_veilShape.Size({w, h});
        m_veilShape.CornerRadius({h / 2, h / 2});
        RECT window{box.left - static_cast<LONG>(margin), box.top - static_cast<LONG>(margin), box.right + static_cast<LONG>(margin),
                    box.bottom + static_cast<LONG>(margin)};
        int ww = window.right - window.left, wh = window.bottom - window.top;
        SetWindowPos(m_hwnd, HWND_TOPMOST, window.left, window.top, ww, wh, SWP_NOACTIVATE);
        m_root.Size({static_cast<float>(ww), static_cast<float>(wh)});
        m_hiddenCapture.Resume(m_hwnd, *m_behind);
        m_behind->Update(m_hwnd, box);
        m_glass->Layout(margin, margin, w, h, {window.left, window.top}, static_cast<float>(ww), 1.0f, static_cast<float>(box.left),
                        static_cast<float>(box.top));
        m_glass->Redraw();
        if (!m_shown) ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        m_shown = true;
        m_shownText = text;
        m_at = at;
    }
    void Hide() {
        if (!m_shown) return;
        m_shown = false;
        ShowWindow(m_hwnd, SW_HIDE);
        m_hiddenCapture.Hide(m_hwnd, *m_behind);
    }

private:
    friend struct BehindWindowsLifecycleTest;
    static constexpr float kMargin = 18;  // (room for the capsule's rim light and shadow)
    float Px(float d) const { return d * m_scale; }

    Gpu const& m_gpu;
    HWND m_hwnd = nullptr;
    float m_scale = 1;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr}, m_frostLayer{nullptr};
    std::unique_ptr<BehindWindows> m_behind;
    HiddenCapture m_hiddenCapture;
    std::unique_ptr<LiquidGlass> m_glass;
    std::unique_ptr<TextFrost> m_frost;
    wuc::SpriteVisual m_veil{nullptr}, m_text{nullptr};
    wuc::CompositionColorBrush m_veilBrush{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_veilShape{nullptr};
    bool m_shown = false;
    std::wstring m_shownText;
    POINT m_at{};
};

}  // namespace ydesk
