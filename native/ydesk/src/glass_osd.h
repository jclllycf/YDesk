// Dock volume feedback before Explorer's hardware adapter is ready.
#pragma once

#include "adaptive_material.h"
#include "glass.h"
#include "launchpad_material.h"
#include "liquid_glass.h"

#include <algorithm>
#include <string>

namespace ydesk {

class GlassOsd {
public:
    static constexpr wchar_t kClassName[] = L"YDeskGlassOsd";
    GlassOsd(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance)
        : m_gpu(gpu), m_wallpaper(wallpaper), m_backdrop(gpu) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = [](HWND h, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            if (msg == WM_NCHITTEST) return HTTRANSPARENT;
            if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
            if (msg == WM_TIMER && wp == 1) {
                if (auto* self = reinterpret_cast<GlassOsd*>(GetWindowLongPtrW(h, GWLP_USERDATA))) self->Hide();
                return 0;
            }
            return DefWindowProcW(h, msg, wp, lp);
        };
        wc.hInstance = instance;
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, kClassName,
                                 L"YDesk Level", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
        if (!m_hwnd) winrt::throw_last_error();
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        DWORD corner = 1;  // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        auto hr = winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void());
        if (SUCCEEDED(hr)) hr = desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target));
        if (FAILED(hr)) {
            DestroyWindow(m_hwnd);
            winrt::throw_hresult(hr);
        }
        m_root = c.CreateContainerVisual();
        m_target.Root(m_root);
        m_veil = c.CreateSpriteVisual();
        m_veilBrush = c.CreateColorBrush(Argb(0));
        m_veil.Brush(m_veilBrush);
        m_veilShape = c.CreateRoundedRectangleGeometry();
        m_veil.Clip(c.CreateGeometricClip(m_veilShape));
        m_root.Children().InsertAtTop(m_veil);
        m_track = Bar(c, 0.30f);
        m_fill = Bar(c, 0.96f);
        m_icon = c.CreateSpriteVisual();
        m_number = c.CreateSpriteVisual();
        m_root.Children().InsertAtTop(m_icon);
        m_root.Children().InsertAtTop(m_number);
    }
    ~GlassOsd() {
        if (m_hwnd) DestroyWindow(m_hwnd);
    }

    GlassOsd(GlassOsd const&) = delete;
    GlassOsd& operator=(GlassOsd const&) = delete;

    void Show(HWND dock, int percent, bool muted) {
        if (percent < 0) return;
        percent = std::clamp(percent, 0, 100);
        auto const& c = m_gpu.Compositor();
        auto monitor = MonitorFromWindow(dock, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        if (!GetMonitorInfoW(monitor, &mi)) return;
        float scale = GetDpiForWindow(dock) / 96.0f;
        if (scale <= 0) scale = 1.0f;
        auto material = YDeskMaterial();
        if (!m_glass || m_scale != scale || m_material != material) {
            Hide();
            LiquidStyle style = PanelStyle(PanelRadius(kWidth, kHeight));
            style.blur = 0.6f;
            style.shadowOpacity = 0;
            if (m_glass) m_root.Children().Remove(m_glass->Visual());
            m_glass = std::make_unique<LiquidGlass>(m_gpu, m_backdrop, nullptr, style, scale);
            m_root.Children().InsertAtBottom(m_glass->Visual());
            m_material = std::move(material);
            m_scale = scale;
        }
        float margin = Px(kMargin);
        float w = std::round(Px(kWidth)), h = std::round(Px(kHeight));
        bool darkInk = BlackInk();
        wchar_t const* glyph = muted ? L"\xE74F" : percent < 34 ? L"\xE993" : percent < 67 ? L"\xE994" : L"\xE995";
        auto icon = m_gpu.MakeText(glyph, Px(16), D2D1::ColorF(1, 1, 1, 1), DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons", 0.18f);
        auto number = m_gpu.MakeText(std::to_wstring(percent), Px(14), D2D1::ColorF(0.99f, 0.99f, 0.99f, 1), DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI Variable Display", 0.22f);
        if (!icon.surface || !number.surface) return;

        LONG left = (mi.rcMonitor.left + mi.rcMonitor.right - static_cast<LONG>(w)) / 2;
        // Match the native hardware adapter's anchor above the full Dock.
        LONG shelf = static_cast<LONG>(reinterpret_cast<INT_PTR>(GetPropW(dock, L"YDesk.NormalWindowBottom")));
        LONG bottom = shelf ? shelf - std::lround(Px(8)) : mi.rcMonitor.bottom - std::lround(Px(124));
        LONG top = std::max(mi.rcMonitor.top, std::min(bottom, mi.rcMonitor.bottom) - static_cast<LONG>(h));
        RECT box{left, top, left + static_cast<LONG>(w), top + static_cast<LONG>(h)};

        // What is behind decides the glass's dimming and the words' halo, read once as it appears (never while it
        // is on screen: it would read itself).
        bool moved = !EqualRect(&box, &m_box);
        if (moved) Hide();
        bool opening = !m_shown;
        if (opening) {
            m_look = SolveGlass(Glass::Tinted, ReadBackdrop(box));
            m_box = box;
        }
        auto const& look = m_look;
        m_glass->SetAdaptive(look.lo, darkInk ? 1.0f : look.hi, look.shadow);
        float depth = look.hi < 0.999f ? std::max(look.depth, 0.002f) : look.depth;
        m_glass->SetDepth(darkInk ? 0.0f : depth);
        m_veil.Offset({margin, margin, 0});
        m_veil.Size({w, h});
        m_veilShape.Size({w, h});
        m_veilShape.CornerRadius({h / 2, h / 2});

        m_icon.Brush(c.CreateSurfaceBrush(icon.surface));
        m_icon.Size({icon.width, icon.height});
        SetTextHalo(m_icon, look.halo, Px(6));
        m_icon.Offset({std::round(margin + Px(13)), std::round(margin + (h - icon.height) / 2), 0});
        m_number.Brush(c.CreateSurfaceBrush(number.surface));
        m_number.Size({number.width, number.height});
        SetTextHalo(m_number, look.halo, Px(6));
        m_number.Offset({std::round(margin + w - Px(14) - number.width), std::round(margin + (h - number.height) / 2), 0});

        m_track.visual.Brush(c.CreateColorBrush(Argb(darkInk ? 0x500C0C0Du : 0x50FFFFFFu)));
        m_fill.visual.Brush(c.CreateColorBrush(Argb(darkInk ? 0xE60C0C0Du : 0xE6FFFFFFu)));
        float barLeft = margin + Px(43), barRight = margin + w - Px(42), barH = Px(4), barTop = margin + (h - barH) / 2;
        Place(m_track, barLeft, barTop, barRight - barLeft, barH);
        float fill = (barRight - barLeft) * percent / 100.0f;
        Place(m_fill, barLeft, barTop, fill > 0 ? std::max(fill, barH) : 0, barH);

        RECT window{box.left - static_cast<LONG>(margin), box.top - static_cast<LONG>(margin), box.right + static_cast<LONG>(margin), box.bottom + static_cast<LONG>(margin)};
        int ww = window.right - window.left, wh = window.bottom - window.top;
        SetWindowPos(m_hwnd, HWND_TOPMOST, window.left, window.top, ww, wh, SWP_NOACTIVATE);
        m_root.Size({static_cast<float>(ww), static_cast<float>(wh)});
        bool reuseLayout = opening && !moved && m_glass->HasDrawnFrame();
        if (opening) {
            RECT sample{};
            if (IntersectRect(&sample, &window, &mi.rcMonitor)) ReadPicture(sample);
        }
        m_glass->Layout(margin, margin, w, h, {window.left, window.top}, static_cast<float>(ww), 1.0f, static_cast<float>(box.left), static_cast<float>(box.top));
        if (reuseLayout) m_glass->Redraw();
        bool drawn = m_glass->HasDrawnFrame();
        SetVeil(m_veilBrush, drawn ? 0u : (darkInk ? 0x60F2F2F5u : 0x4226262Au), false);
        if (opening) {
            ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
            Log(L"Dock volume before hardware adapter: material=%ls engine=%ls frame=%u",
                m_material.c_str(), EngineName(m_glass->Engine()), static_cast<unsigned>(drawn));
        }
        m_shown = true;
        SetTimer(m_hwnd, 1, 1900, nullptr);
    }
    void Hide() {
        if (!m_shown) return;
        KillTimer(m_hwnd, 1);
        m_shown = false;
        ShowWindow(m_hwnd, SW_HIDE);
        m_backdrop.UseStill(nullptr, {});
    }
    bool Showing() const { return m_shown; }

private:
    static constexpr float kWidth = 194.67f, kHeight = 50, kMargin = 18;
    float Px(float d) const { return d * m_scale; }

    // Sample only the area behind the hidden panel. Starting a window capture
    // session during sign-in can block the Dock on the first wheel step.
    void ReadPicture(RECT rect) {
        int width = rect.right - rect.left, height = rect.bottom - rect.top;
        HDC screen = GetDC(nullptr);
        HDC dc = screen ? CreateCompatibleDC(screen) : nullptr;
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
        void* bits = nullptr;
        HBITMAP dib = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        winrt::com_ptr<ID2D1Bitmap1> picture;
        if (dib && bits) {
            HGDIOBJ old = SelectObject(dc, dib);
            if (BitBlt(dc, 0, 0, width, height, screen, rect.left, rect.top, SRCCOPY)) {
                GdiFlush();
                auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
                m_gpu.Dc()->CreateBitmap({static_cast<UINT32>(width), static_cast<UINT32>(height)},
                    bits, static_cast<UINT32>(width * 4), &properties, picture.put());
            }
            SelectObject(dc, old);
        }
        if (dib) DeleteObject(dib);
        if (dc) DeleteDC(dc);
        if (screen) ReleaseDC(nullptr, screen);
        if (picture) m_backdrop.UseStill(picture, {rect.left, rect.top});
        else m_backdrop.UseStill(m_wallpaper.BitmapPtr(), m_wallpaper.Origin());
    }

    struct BarVisual {
        wuc::SpriteVisual visual{nullptr};
        wuc::CompositionRoundedRectangleGeometry shape{nullptr};
    };
    BarVisual Bar(wuc::Compositor const& c, float alpha) {
        BarVisual b;
        b.visual = c.CreateSpriteVisual();
        b.visual.Brush(c.CreateColorBrush(Argb(static_cast<unsigned>(alpha * 255) << 24 | 0xFFFFFF)));
        b.shape = c.CreateRoundedRectangleGeometry();
        b.visual.Clip(c.CreateGeometricClip(b.shape));
        m_root.Children().InsertAtTop(b.visual);
        return b;
    }
    static void Place(BarVisual& b, float x, float y, float w, float h) {
        b.visual.Offset({x, y, 0});
        b.visual.Size({w, h});
        b.shape.Size({w, h});
        b.shape.CornerRadius({h / 2, h / 2});
    }

    Gpu const& m_gpu;
    WallpaperSource& m_wallpaper;
    WallpaperSource m_backdrop;
    HWND m_hwnd = nullptr;
    float m_scale = 1;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr};
    std::unique_ptr<LiquidGlass> m_glass;
    wuc::SpriteVisual m_veil{nullptr}, m_icon{nullptr}, m_number{nullptr};
    wuc::CompositionColorBrush m_veilBrush{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_veilShape{nullptr};
    BarVisual m_track, m_fill;
    bool m_shown = false;
    RECT m_box{};
    std::wstring m_material;
    GlassLook m_look{};
};

}  // namespace ydesk
