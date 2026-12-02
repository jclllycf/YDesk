// Rounded corners for maximized windows, with the dock's radius. Windows
// draws maximized windows square, so four small click-through windows at the
// corners of the work area paint the live wallpaper outside a quarter circle:
// whatever fills the work area then looks rounded. They show only while a
// maximized window is on screen (and never over a full-screen app).
#pragma once

#include "glass.h"
#include "log.h"

#include <dwmapi.h>

#include <array>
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
        SetTimer(m_corners[0].hwnd, kAuditTimer, 100, nullptr);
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
    void UseWindowEvents(bool available) {
        m_windowEvents = available;
        SetTimer(m_corners[0].hwnd, kAuditTimer, available ? 1000 : 100, nullptr);
    }

    void WindowArrangementChanged() {
        if (!m_windowEvents || m_fullscreen || m_launcher) return;
        auto elapsed = GetTickCount64() - m_lastCheck;
        QueueCheck(elapsed >= 100 ? 1 : static_cast<UINT>(100 - elapsed));
    }

private:
    static constexpr UINT_PTR kAuditTimer = 1, kChangeTimer = 2;

    void QueueCheck(UINT delay) {
        if (!m_checkQueued)
            m_checkQueued = SetTimer(m_corners[0].hwnd, kChangeTimer, delay, nullptr) != 0;
    }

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

    static bool Covers(RECT const& frame, RECT const& target) {
        constexpr LONG tolerance = 2;
        return frame.left <= target.left + tolerance && frame.top <= target.top + tolerance &&
               frame.right >= target.right - tolerance && frame.bottom >= target.bottom - tolerance;
    }

    struct CornerTarget {
        HWND window = nullptr;
        unsigned mask = 0;
    };

    CornerTarget VisibleWorkCorners(HMONITOR monitor, MONITORINFO const& mi,
                                    std::array<POINT, 4> const& origins) const {
        if (m_fullscreen || m_launcher || EqualRect(&mi.rcWork, &mi.rcMonitor)) return {};

        unsigned exposed = 0xF;
        // Walk the desktop's Z order. A floating window can obscure a corner,
        // while the other corners still belong to the maximized window below it.
        unsigned visited = 0;
        for (HWND window = GetTopWindow(nullptr); window && exposed && visited < 256;
             window = GetWindow(window, GW_HWNDNEXT), ++visited) {
            if (!IsWindowVisible(window) || IsIconic(window) ||
                (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TRANSPARENT)) continue;
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            if (!pid || pid == GetCurrentProcessId()) continue;
            DWORD cloaked = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) continue;
            RECT frame{};
            if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) &&
                !GetWindowRect(window, &frame)) continue;
            if (Covers(frame, mi.rcMonitor)) return {};
            if (IsZoomed(window) && MonitorFromWindow(window, MONITOR_DEFAULTTONULL) == monitor &&
                Covers(frame, mi.rcWork)) return {window, exposed};
            for (unsigned i = 0; i < origins.size(); ++i) {
                RECT patch{origins[i].x, origins[i].y, origins[i].x + m_radius, origins[i].y + m_radius};
                RECT intersection{};
                if (IntersectRect(&intersection, &patch, &frame)) exposed &= ~(1u << i);
            }
        }
        return {};
    }

    void Refresh() {
        Busy busy(L"corners: placing");
        m_lastCheck = GetTickCount64();
        HMONITOR monitor = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{sizeof(mi)};
        bool monitorReady = GetMonitorInfoW(monitor, &mi) != FALSE;
        RECT const& w = mi.rcWork;
        std::array<POINT, 4> origins{{{w.left, w.top}, {w.right - m_radius, w.top},
                                      {w.left, w.bottom - m_radius}, {w.right - m_radius, w.bottom - m_radius}}};
        auto target = monitorReady ? VisibleWorkCorners(monitor, mi, origins) : CornerTarget{};
        auto now = GetTickCount64();
        if (target.window != m_observed) {
            m_observed = target.window;
            m_observedAt = now;
        }
        auto age = now - m_observedAt;
        if (m_windowEvents && target.window && age < 120)
            QueueCheck(static_cast<UINT>(std::min<ULONGLONG>(100, 120 - age)));
        unsigned mask = target.window && age >= 120 ? target.mask : 0;
        if (!mask) {
            if (std::exchange(m_visibleCorners, 0)) {
                for (auto& corner : m_corners) ShowWindow(corner.hwnd, SW_HIDE);
                m_wallpaper.NeedSurface(this, false);
            }
            return;
        }
        if (m_visibleCorners == mask && EqualRect(&m_work, &w)) return;
        POINT wo = m_wallpaper.Origin();
        auto group = BeginDeferWindowPos(4);
        for (int i = 0; i < 4; i++) {
            auto& corner = m_corners[i];
            corner.wall.Offset({static_cast<float>(wo.x - origins[i].x), static_cast<float>(wo.y - origins[i].y)});
            if (!group) return;
            bool show = (mask & (1u << i)) != 0;
            bool wasVisible = (m_visibleCorners & (1u << i)) != 0;
            UINT flags = SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : SWP_HIDEWINDOW);
            if (wasVisible || !show) flags |= SWP_NOZORDER;
            group = DeferWindowPos(group, corner.hwnd, HWND_TOPMOST, origins[i].x, origins[i].y, m_radius, m_radius, flags);
        }
        if (!group || !EndDeferWindowPos(group)) return;
        m_work = w;
        m_wallpaper.NeedSurface(this, true);
        if (!std::exchange(m_visibleCorners, mask) && onShown) onShown();
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto self = reinterpret_cast<ScreenCorners*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && self->m_corners.size() == 4 && hwnd == self->m_corners[0].hwnd) {
            if (msg == WM_TIMER && (wp == kAuditTimer || wp == kChangeTimer)) {
                return Guarded(L"Corners", hwnd, msg, wp, lp, [&] {
                    if (self->m_checkQueued) {
                        KillTimer(hwnd, kChangeTimer);
                        self->m_checkQueued = false;
                    }
                    self->Refresh();
                    return LRESULT{0};
                });
            }
            if (msg == WM_DISPLAYCHANGE || msg == WM_SETTINGCHANGE) self->WindowArrangementChanged();
        }
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    Gpu const& m_gpu;
    WallpaperSource const& m_wallpaper;
    std::vector<Corner> m_corners;
    int m_radius = 39;
    bool m_fullscreen = false, m_launcher = false;
    bool m_windowEvents = false, m_checkQueued = false;
    ULONGLONG m_lastCheck = 0;
    unsigned m_visibleCorners = 0;
    HWND m_observed = nullptr;
    ULONGLONG m_observedAt = 0;
    RECT m_work{};

public:
    std::function<void()> onShown;  // corners came up (the dock raises itself above them)
};

}  // namespace ydesk
