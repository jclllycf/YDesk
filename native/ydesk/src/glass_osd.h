// The volume / brightness indicator in the Dock's glass (user, 2026-11-18: make the volume and the brightness
// adjustment YDesk's own glass style): a capsule with a glyph, a bar and the number, shown for a moment near the
// bottom centre of the screen the pointer is on. Never takes the pointer or the keyboard.
#pragma once

#include "adaptive_material.h"
#include "behind_windows.h"
#include "glass.h"
#include "launchpad_material.h"
#include "liquid_glass.h"

#include <algorithm>
#include <atomic>
#include <string>
#include <thread>

namespace ydesk {

class GlassOsd {
public:
    static constexpr wchar_t kClassName[] = L"YDeskGlassOsd";
    enum class Kind { Volume, Brightness };

    GlassOsd(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance) : m_gpu(gpu) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = [](HWND h, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            if (msg == WM_NCHITTEST) return HTTRANSPARENT;
            if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
            if (msg == WM_APP + 7) {
                if (auto* self = reinterpret_cast<GlassOsd*>(GetWindowLongPtrW(h, GWLP_USERDATA))) self->Show(Kind::Brightness, static_cast<int>(wp), false);
                return 0;
            }
            if (msg == WM_TIMER) {
                KillTimer(h, 1);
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
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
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
        style.bezel = 26;
        style.depth = 10;
        m_behind = std::make_unique<BehindWindows>(gpu);
        m_glass = std::make_unique<LiquidGlass>(gpu, wallpaper, m_behind.get(), style, m_scale);
        m_root.Children().InsertAtTop(m_glass->Visual());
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
        m_stopWatch = true;
        if (m_watch.joinable()) m_watch.join();
        if (m_hwnd) DestroyWindow(m_hwnd);
    }

    // The built-in screen's brightness changes (the keyboard's keys, Windows' slider): shown here too. A small
    // thread reads the panel's level a few times a second (DeviceIoControl on the LCD device, laptops only).
    void WatchBrightness() {
        if (m_watch.joinable()) return;
        m_watch = std::thread([this] {
            int last = -1;
            while (!m_stopWatch) {
                int level = ReadPanelBrightness();
                if (level >= 0) {
                    if (last >= 0 && level != last) PostMessageW(m_hwnd, kBrightnessMessage, static_cast<WPARAM>(level), 0);
                    last = level;
                }
                for (int i = 0; i < 3 && !m_stopWatch; ++i) Sleep(100);
            }
        });
    }
    GlassOsd(GlassOsd const&) = delete;
    GlassOsd& operator=(GlassOsd const&) = delete;

    // percent 0..100; `look` is the Dock's glass look when known.
    void Show(Kind kind, int percent, bool muted) {
        GlassLook look{};
        if (percent < 0) return;
        percent = std::clamp(percent, 0, 100);
        auto const& c = m_gpu.Compositor();
        float margin = Px(kMargin);
        float w = std::round(Px(268)), h = std::round(Px(52));
        wchar_t const* glyph = kind == Kind::Brightness ? L"\xE706"
                               : (muted || percent == 0) ? L"\xE74F" : percent < 34 ? L"\xE993" : percent < 67 ? L"\xE994" : L"\xE995";
        auto icon = m_gpu.MakeText(glyph, Px(20), D2D1::ColorF(1, 1, 1, 1), DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons", 0.18f);
        auto number = m_gpu.MakeText(std::to_wstring(percent), Px(15), D2D1::ColorF(0.99f, 0.99f, 0.99f, 1), DWRITE_FONT_WEIGHT_SEMI_BOLD, L"Segoe UI Variable Display", 0.22f);
        if (!icon.surface || !number.surface) return;

        POINT cursor{};
        GetCursorPos(&cursor);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &mi);
        LONG left = (mi.rcMonitor.left + mi.rcMonitor.right - static_cast<LONG>(w)) / 2;
        LONG top = mi.rcMonitor.bottom - static_cast<LONG>(h) - static_cast<LONG>(Px(124));  // (above the Dock's icons)
        RECT box{left, top, left + static_cast<LONG>(w), top + static_cast<LONG>(h)};

        // What is behind decides the glass's dimming and the words' halo, read once as it appears (never while it
        // is on screen: it would read itself).
        if (!m_shown) {
            ShowWindow(m_hwnd, SW_HIDE);
            m_look = SolveGlass(Glass::Regular, ReadBackdrop(box));
        }
        look = m_look;
        SetVeil(m_veilBrush, look.veil, false);
        m_glass->SetAdaptive(look.lo, look.hi, look.shadow);
        m_glass->SetDepth(look.depth);
        m_veil.Offset({margin, margin, 0});
        m_veil.Size({w, h});
        m_veilShape.Size({w, h});
        m_veilShape.CornerRadius({h / 2, h / 2});

        m_icon.Brush(c.CreateSurfaceBrush(icon.surface));
        m_icon.Size({icon.width, icon.height});
        SetTextHalo(m_icon, look.halo, Px(6));
        m_icon.Offset({std::round(margin + Px(18)), std::round(margin + (h - icon.height) / 2), 0});
        m_number.Brush(c.CreateSurfaceBrush(number.surface));
        m_number.Size({number.width, number.height});
        SetTextHalo(m_number, look.halo, Px(6));
        m_number.Offset({std::round(margin + w - Px(18) - number.width), std::round(margin + (h - number.height) / 2), 0});

        float barLeft = margin + Px(18) + icon.width + Px(14), barRight = margin + w - Px(18) - Px(34) - Px(14), barH = Px(6), barTop = margin + (h - barH) / 2;
        Place(m_track, barLeft, barTop, std::max(0.0f, barRight - barLeft), barH);
        float fill = muted ? 0 : (barRight - barLeft) * percent / 100.0f;
        Place(m_fill, barLeft, barTop, fill > 0 ? std::max(fill, barH) : 0, barH);

        RECT window{box.left - static_cast<LONG>(margin), box.top - static_cast<LONG>(margin), box.right + static_cast<LONG>(margin), box.bottom + static_cast<LONG>(margin)};
        int ww = window.right - window.left, wh = window.bottom - window.top;
        SetWindowPos(m_hwnd, HWND_TOPMOST, window.left, window.top, ww, wh, SWP_NOACTIVATE);
        m_root.Size({static_cast<float>(ww), static_cast<float>(wh)});
        m_behind->Update(m_hwnd, box);
        m_glass->Layout(margin, margin, w, h, {window.left, window.top}, static_cast<float>(ww), 1.0f, static_cast<float>(box.left), static_cast<float>(box.top));
        m_glass->Redraw();
        if (!m_shown) ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        m_shown = true;
        SetTimer(m_hwnd, 1, 1400, nullptr);
    }
    void Hide() {
        if (!m_shown) return;
        m_shown = false;
        ShowWindow(m_hwnd, SW_HIDE);
        m_behind->Update(m_hwnd, RECT{});
    }

private:
    static constexpr UINT kBrightnessMessage = WM_APP + 7;
    static int ReadPanelBrightness() {
        HANDLE lcd = CreateFileW(L"\\\\.\\LCD", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (lcd == INVALID_HANDLE_VALUE) return -1;
        unsigned char out[3]{};  // DISPLAY_BRIGHTNESS { policy, AC level, DC level }
        DWORD got = 0;
        bool ok = DeviceIoControl(lcd, 0x230498 /*IOCTL_VIDEO_QUERY_DISPLAY_BRIGHTNESS*/, nullptr, 0, out, sizeof(out), &got, nullptr) != FALSE;
        CloseHandle(lcd);
        if (!ok) return -1;
        SYSTEM_POWER_STATUS power{};
        bool onBattery = GetSystemPowerStatus(&power) && power.ACLineStatus == 0;
        return onBattery ? out[2] : out[1];
    }
    static constexpr float kMargin = 18;
    float Px(float d) const { return d * m_scale; }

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
    HWND m_hwnd = nullptr;
    float m_scale = 1;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr};
    std::unique_ptr<BehindWindows> m_behind;
    std::unique_ptr<LiquidGlass> m_glass;
    wuc::SpriteVisual m_veil{nullptr}, m_icon{nullptr}, m_number{nullptr};
    wuc::CompositionColorBrush m_veilBrush{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_veilShape{nullptr};
    BarVisual m_track, m_fill;
    bool m_shown = false;
    GlassLook m_look{};
    std::thread m_watch;
    std::atomic<bool> m_stopWatch{false};
};

}  // namespace ydesk
