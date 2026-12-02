// "Y Glass": the one material every YDesk surface uses. A rounded panel of
// live wallpaper, blurred and saturated on the GPU, under a calm tint, a soft
// top sheen and a thin light rim. Resizable/movable every frame.
#pragma once

#include "effects.h"
#include "wallpaper_source.h"

#include <functional>
#include <utility>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <winrt/Windows.UI.h>

namespace ydesk {

inline winrt::Windows::UI::Color Argb(unsigned v) {
    return {static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
}

// Top-to-bottom gradient: the light falling on a raised piece of glass.
inline winrt::Windows::UI::Composition::CompositionLinearGradientBrush TopLit(winrt::Windows::UI::Composition::Compositor const& c,
                                                                              unsigned top, unsigned bottom) {
    auto brush = c.CreateLinearGradientBrush();
    brush.StartPoint({0.5f, 0});
    brush.EndPoint({0.5f, 1});
    brush.ColorStops().Append(c.CreateColorGradientStop(0.0f, Argb(top)));
    brush.ColorStops().Append(c.CreateColorGradientStop(1.0f, Argb(bottom)));
    return brush;
}

// The selection fill from Start's pinned app tiles.
inline auto SelectionHighlight(winrt::Windows::UI::Composition::Compositor const& c) {
    return TopLit(c, 0x29FFFFFF, 0x12FFFFFF);
}

struct GlassStyle {
    float blur = 30;          // dips
    float saturation = 1.8f;
    unsigned tint = 0x3C101828;   // AARRGGBB, calm deep blue
    unsigned sheenTop = 0x22FFFFFF;
    unsigned rimTop = 0x7AFFFFFF;
    unsigned rimSide = 0x1CFFFFFF;
    unsigned rimBottom = 0x40C4DAFF;
    float rimWidth = 1.0f;    // dips
    float radius = 26;        // dips
    float shadowOpacity = 0.30f;
};

class GlassPanel {
public:
    GlassPanel(Gpu const& gpu, WallpaperSource const& wallpaper, GlassStyle const& style, float scale)
        : m_wallpaper(wallpaper), m_style(style), m_scale(scale) {
        auto const& c = gpu.Compositor();
        m_root = c.CreateContainerVisual();

        m_shadowHost = c.CreateLayerVisual();
        auto shadow = c.CreateDropShadow();
        shadow.BlurRadius(28 * scale);
        shadow.Offset({0, 10 * scale, 0});
        shadow.Color(Argb(0xFF02060E));
        shadow.Opacity(style.shadowOpacity);
        m_shadowHost.Shadow(shadow);
        m_root.Children().InsertAtTop(m_shadowHost);
        // The shadow's shape: an opaque rounded plate under the glass.
        m_shadowPlate = c.CreateSpriteVisual();
        m_shadowPlate.Brush(c.CreateColorBrush(Argb(0xFF1B2433)));  // also the fallback until the first wallpaper frame
        m_shadowGeometry = c.CreateRoundedRectangleGeometry();
        m_shadowPlate.Clip(c.CreateGeometricClip(m_shadowGeometry));
        m_shadowHost.Children().InsertAtTop(m_shadowPlate);

        m_panel = c.CreateContainerVisual();
        m_clipGeometry = c.CreateRoundedRectangleGeometry();
        m_panel.Clip(c.CreateGeometricClip(m_clipGeometry));
        m_root.Children().InsertAtTop(m_panel);

        m_wallBrush = c.CreateSurfaceBrush(wallpaper.Surface());
        m_wallBrush.Stretch(wuc::CompositionStretch::None);
        m_wallBrush.HorizontalAlignmentRatio(0);
        m_wallBrush.VerticalAlignmentRatio(0);
        auto effect = c.CreateEffectFactory(MakeGlassEffect(style.blur * scale, style.saturation)).CreateBrush();
        effect.SetSourceParameter(L"source", m_wallBrush);
        m_glass = c.CreateSpriteVisual();
        m_glass.Brush(effect);
        m_panel.Children().InsertAtTop(m_glass);

        m_tint = c.CreateSpriteVisual();
        m_tint.Brush(c.CreateColorBrush(Argb(style.tint)));
        m_panel.Children().InsertAtTop(m_tint);

        auto sheen = c.CreateLinearGradientBrush();
        sheen.StartPoint({0.5f, 0});
        sheen.EndPoint({0.5f, 1});
        sheen.ColorStops().Append(c.CreateColorGradientStop(0.0f, Argb(style.sheenTop)));
        sheen.ColorStops().Append(c.CreateColorGradientStop(0.5f, Argb(style.sheenTop & 0x07FFFFFF)));
        sheen.ColorStops().Append(c.CreateColorGradientStop(1.0f, Argb(0x00FFFFFF)));
        m_sheen = c.CreateSpriteVisual();
        m_sheen.Brush(sheen);
        m_panel.Children().InsertAtTop(m_sheen);

        auto rim = c.CreateLinearGradientBrush();
        rim.StartPoint({0.5f, 0});
        rim.EndPoint({0.5f, 1});
        rim.ColorStops().Append(c.CreateColorGradientStop(0.0f, Argb(style.rimTop)));
        rim.ColorStops().Append(c.CreateColorGradientStop(0.3f, Argb(style.rimSide)));
        rim.ColorStops().Append(c.CreateColorGradientStop(0.75f, Argb(style.rimSide)));
        rim.ColorStops().Append(c.CreateColorGradientStop(1.0f, Argb(style.rimBottom)));
        m_rimGeometry = c.CreateRoundedRectangleGeometry();
        auto rimShape = c.CreateSpriteShape(m_rimGeometry);
        rimShape.StrokeBrush(rim);
        rimShape.StrokeThickness(style.rimWidth * scale);
        m_rim = c.CreateShapeVisual();
        m_rim.Shapes().Append(rimShape);
        m_root.Children().InsertAtTop(m_rim);
    }

    wuc::ContainerVisual Visual() const { return m_root; }
    void SetTint(unsigned argb) { m_tint.Brush().as<wuc::CompositionColorBrush>().Color(Argb(argb)); }
    // Children placed here sit on the glass, clipped to its shape.
    wuc::VisualCollection Content() const { return m_panel.Children(); }

    // x/y/width/height in window pixels; windowOrigin is the window's screen
    // position, so the wallpaper lines up with what is really behind it.
    void Layout(float x, float y, float width, float height, POINT windowOrigin) {
        float r = std::min(m_style.radius * m_scale, height / 2);
        m_root.Offset({x, y, 0});
        m_root.Size({width, height});
        m_shadowHost.Size({width, height});
        m_shadowPlate.Size({width, height});
        m_shadowGeometry.Size({width, height});
        m_shadowGeometry.CornerRadius({r, r});
        m_panel.Size({width, height});
        m_clipGeometry.Size({width, height});
        m_clipGeometry.CornerRadius({r, r});
        m_glass.Size({width, height});
        m_tint.Size({width, height});
        m_sheen.Size({width, height});
        float inset = 0.5f * m_style.rimWidth * m_scale;
        m_rim.Size({width, height});
        m_rimGeometry.Offset({inset, inset});
        m_rimGeometry.Size({width - 2 * inset, height - 2 * inset});
        m_rimGeometry.CornerRadius({std::max(0.0f, r - inset), std::max(0.0f, r - inset)});
        POINT origin = m_wallpaper.Origin();
        m_wallBrush.Offset({static_cast<float>(origin.x - windowOrigin.x) - x, static_cast<float>(origin.y - windowOrigin.y) - y});
    }

private:
    WallpaperSource const& m_wallpaper;
    GlassStyle m_style;
    float m_scale;
    wuc::ContainerVisual m_root{nullptr};
    wuc::LayerVisual m_shadowHost{nullptr};
    wuc::SpriteVisual m_shadowPlate{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_shadowGeometry{nullptr};
    wuc::ContainerVisual m_panel{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_clipGeometry{nullptr};
    wuc::CompositionSurfaceBrush m_wallBrush{nullptr};
    wuc::SpriteVisual m_glass{nullptr};
    wuc::SpriteVisual m_tint{nullptr};
    wuc::SpriteVisual m_sheen{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_rimGeometry{nullptr};
    wuc::ShapeVisual m_rim{nullptr};
};

// A soft dark glow behind white text (a composition shadow in the shape of
// the glyphs): keeps it readable over light or busy backgrounds without
// darkening the glass. `opacity` 0 removes it.
inline void SetTextHalo(wuc::SpriteVisual const& text, float opacity, float blurPx) {
    if (!text) return;
    auto brush = text.Brush();
    if (!brush || opacity <= 0) {
        text.Shadow(nullptr);
        return;
    }
    auto shadow = text.Shadow().try_as<wuc::DropShadow>();
    if (!shadow) {
        shadow = text.Compositor().CreateDropShadow();
        shadow.Color(Argb(BlackInk() ? 0xFFFFFFFF : 0xFF000000));  // (black words: a light glow)
        text.Shadow(shadow);
    }
    shadow.Mask(brush);
    shadow.BlurRadius(blurPx);
    shadow.Offset({0, blurPx * 0.12f, 0});
    shadow.Opacity(opacity);
}

// Closes the open popup (menu, Desktop box) on a click anywhere outside it or
// when another window comes to the front. Losing activation alone is not
// enough: when Windows refuses the popup the keyboard it never had it, so
// never hears that it lost it. One popup at a time; `message` is posted to it.
class OutsideClick {
public:
    static constexpr WPARAM kMouseOutside = 1, kForegroundChanged = 2;
    static void Watch(HWND popup, UINT message, std::function<bool(POINT)> keepLeftClick = {}) {
        s_popup = popup;
        s_message = message;
        s_keepLeftClick = std::move(keepLeftClick);
        if (!s_mouse) s_mouse = SetWindowsHookExW(WH_MOUSE_LL, &OutsideClick::Mouse, GetModuleHandleW(nullptr), 0);
        if (!s_front) s_front = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &OutsideClick::Front, 0, 0,
                                                WINEVENT_OUTOFCONTEXT);
    }
    static void Stop(HWND popup) {
        if (s_popup != popup) return;
        s_popup = nullptr;
        s_keepLeftClick = {};
        if (s_mouse) UnhookWindowsHookEx(s_mouse);
        if (s_front) UnhookWinEvent(s_front);
        s_mouse = nullptr;
        s_front = nullptr;
    }

private:
    static LRESULT CALLBACK Mouse(int code, WPARAM wp, LPARAM lp) {
        if (code == HC_ACTION && s_popup && (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN)) {
            RECT r{};
            GetWindowRect(s_popup, &r);
            auto at = reinterpret_cast<MSLLHOOKSTRUCT const*>(lp)->pt;
            if (!PtInRect(&r, at) && !(wp == WM_LBUTTONDOWN && s_keepLeftClick && s_keepLeftClick(at)))
                PostMessageW(s_popup, s_message, kMouseOutside, 0);
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    static void CALLBACK Front(HWINEVENTHOOK, DWORD, HWND hwnd, LONG, LONG, DWORD, DWORD) {
        if (s_popup && hwnd && hwnd != s_popup) PostMessageW(s_popup, s_message, kForegroundChanged, 0);
    }
    static inline HHOOK s_mouse = nullptr;
    static inline HWINEVENTHOOK s_front = nullptr;
    static inline HWND s_popup = nullptr;
    static inline UINT s_message = 0;
    static inline std::function<bool(POINT)> s_keepLeftClick;
};

}  // namespace ydesk
