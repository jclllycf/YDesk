// Rounded corners for maximized windows, with the dock's radius. Windows
// draws maximized windows square, so four small click-through windows at the
// corners of the work area paint the live wallpaper outside a quarter circle:
// whatever fills the work area then looks rounded. They show only while a
// maximized window is on screen (and never over a full-screen app).
#pragma once

#include "glass.h"
#include "log.h"
#include "window_order.h"

#include <dwmapi.h>

#include <functional>
#include <vector>

namespace ydesk {

class ScreenCorners {
public:
    static constexpr wchar_t kClassName[] = L"YDeskCorner";

    ScreenCorners(Gpu const& gpu, WallpaperSource const& wallpaper, HINSTANCE instance, float radiusDips) : m_gpu(gpu), m_wallpaper(wallpaper) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &ScreenCorners::StaticProc;
        wc.hInstance = instance;
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        for (int i = 0; i < 4; i++) {
            Corner corner;
            corner.hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_TOPMOST |
                                              WS_EX_NOACTIVATE,
                                          kClassName, L"YDesk Corner", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
            SetLayeredWindowAttributes(corner.hwnd, 0, 255, LWA_ALPHA);
            DWORD round = 1;  // DWMWCP_DONOTROUND
            DwmSetWindowAttribute(corner.hwnd, 33, &round, sizeof(round));
            if (i == 0) m_radius = static_cast<int>(std::ceil(radiusDips * GetDpiForWindow(corner.hwnd) / 96.0f));
            winrt::check_hresult(desktop->CreateDesktopWindowTarget(corner.hwnd, TRUE, winrt::put_abi(corner.target)));
            corner.wall = c.CreateSurfaceBrush(wallpaper.Surface());
            corner.wall.Stretch(wuc::CompositionStretch::None);
            corner.wall.HorizontalAlignmentRatio(0);
            corner.wall.VerticalAlignmentRatio(0);
            auto mask = c.CreateMaskBrush();
            mask.Source(corner.wall);
            mask.Mask(c.CreateSurfaceBrush(MakeMask(i)));
            corner.visual = c.CreateSpriteVisual();
            corner.visual.Brush(mask);
            corner.visual.Size({static_cast<float>(m_radius), static_cast<float>(m_radius)});
            corner.target.Root(corner.visual);
            m_corners.push_back(corner);
        }
        SetTimer(m_corners[0].hwnd, 1, 250, nullptr);
        Refresh();
    }

    ~ScreenCorners() {
        for (auto& corner : m_corners) DestroyWindow(corner.hwnd);
    }

    // While the dock hides for a full-screen app, or the Apps collection
    // covers the screen, the corners stay away.
    void SetFullscreen(bool fullscreen) {
        m_fullscreen = fullscreen;
        Refresh();
    }
    void SetLauncherOpen(bool open) {
        m_launcher = open;
        Refresh();
    }

private:
    struct Corner {
        HWND hwnd = nullptr;
        wuc::Desktop::DesktopWindowTarget target{nullptr};
        wuc::SpriteVisual visual{nullptr};
        wuc::CompositionSurfaceBrush wall{nullptr};
    };

    // Opaque outside the quarter circle that rounds the corner, with a
    // one-pixel soft edge. 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right.
    wuc::CompositionDrawingSurface MakeMask(int which) const {
        int r = m_radius;
        float cx = (which == 0 || which == 2) ? static_cast<float>(r) : 0.0f;
        float cy = (which == 0 || which == 1) ? static_cast<float>(r) : 0.0f;
        std::vector<uint32_t> pixels(r * r);
        for (int y = 0; y < r; y++) {
            for (int x = 0; x < r; x++) {
                float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
                float alpha = std::clamp(std::sqrt(dx * dx + dy * dy) - r + 0.5f, 0.0f, 1.0f);
                uint32_t a = static_cast<uint32_t>(std::lround(alpha * 255));
                pixels[y * r + x] = (a << 24) | (a << 16) | (a << 8) | a;  // premultiplied white
            }
        }
        auto surface = m_gpu.NewSurface(r, r);
        m_gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
            auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            winrt::com_ptr<ID2D1Bitmap1> bitmap;
            if (SUCCEEDED(dc->CreateBitmap({static_cast<UINT32>(r), static_cast<UINT32>(r)}, pixels.data(), r * 4, &props, bitmap.put()))) {
                dc->DrawBitmap(bitmap.get());
            }
        });
        return surface;
    }

    // A maximized window on the primary monitor, other than our own.
    void Refresh() {
        Busy busy(L"corners: placing");
        HMONITOR monitor = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(monitor, &mi);
        RECT const& w = mi.rcWork;
        // Only around maximized windows; never over a full-screen game or
        // video, even while Start or the dock is up over it.
        bool show = !m_fullscreen && !m_launcher && AnyMaximized(monitor) && !FullscreenWindow(monitor);
        m_wallpaper.NeedSurface(this, show);
        POINT origins[4] = {{w.left, w.top}, {w.right - m_radius, w.top}, {w.left, w.bottom - m_radius}, {w.right - m_radius, w.bottom - m_radius}};
        POINT wo = m_wallpaper.Origin();
        for (int i = 0; i < 4; i++) {
            auto& corner = m_corners[i];
            corner.wall.Offset({static_cast<float>(wo.x - origins[i].x), static_cast<float>(wo.y - origins[i].y)});
            bool visible = IsWindowVisible(corner.hwnd) != FALSE;
            if (show && !visible) {
                // Into the topmost band once; afterwards only moved, so they never cover the dock.
                SetWindowPos(corner.hwnd, HWND_TOPMOST, origins[i].x, origins[i].y, m_radius, m_radius, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                if (onShown) onShown();
            } else if (show) {
                // Every 250 ms: move only when the work area really moved
                // (four needless SetWindowPos calls a tick otherwise).
                RECT at{};
                GetWindowRect(corner.hwnd, &at);
                if (at.left != origins[i].x || at.top != origins[i].y || at.right - at.left != m_radius)
                    SetWindowPos(corner.hwnd, nullptr, origins[i].x, origins[i].y, m_radius, m_radius, SWP_NOACTIVATE | SWP_NOZORDER);
            } else if (visible) {
                ShowWindow(corner.hwnd, SW_HIDE);
            }
        }
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto self = reinterpret_cast<ScreenCorners*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && msg == WM_TIMER && self->m_corners.size() == 4) {
            return Guarded(L"Corners", hwnd, msg, wp, lp, [&] { self->Refresh(); return LRESULT{0}; });
        }
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    Gpu const& m_gpu;
    WallpaperSource const& m_wallpaper;
    std::vector<Corner> m_corners;
    int m_radius = 39;
    bool m_fullscreen = false, m_launcher = false;

public:
    std::function<void()> onShown;  // corners came up (the dock raises itself above them)
};

}  // namespace ydesk
