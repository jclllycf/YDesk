// First-party launcher material. The Dock's LiquidStyle defaults stay intact.
// A real displacement lens samples the live wallpaper; content keeps its own
// contrast layer. This does not capture application windows or clipboard data.
#pragma once

#include "liquid_glass.h"

namespace ydesk {

inline constexpr float kPanelRadius = 30.0f;

inline float PanelRadius(float width, float height) {
    return std::clamp(std::min(width, height) * 0.5f, 0.0f, kPanelRadius);
}

// Large glass with text on it (menus, Win+X, Start, the Desktop box): as
// Apple's larger Liquid Glass, a thicker lens (wider bezel, deeper bend), a
// deeper and softer shadow, and a little more colour drawn through. Crystal
// clear: only a hair of softening against jagged edges; the frost is only
// under the text (text_frost.h).
// The 果冻玻璃 · 立体 material (and the sealed PowerToys glass, which keeps it).
inline LiquidStyle ReadablePanelStyle(float radius) {
    LiquidStyle s;
    s.role = GlassRole::Readable;
    s.radius = radius;
    s.bezel = 36;
    s.depth = 16;
    s.rimGlow = 0.16f;  // a little more light in the wider edge of large glass
    // Larger glass: Apple's "softer scattering of light" and more pronounced lensing.
    // (Scattering kept slight and at the rim: more of it reads as fog.)
    s.scatter = 0.7f;
    s.dispersion = 0.045f;
    s.blur = 0.3f;
    s.saturation = 1.22f;
    s.lift = 0.02f;
    s.shadowBlur = 20;
    s.shadowOffset = 9;
    s.shadowOpacity = 0.18f;
    s.specular = 0.42f;
    s.lightBand = 7;
    // Large glass is thicker: a little more of its own shade when dimmed.
    s.shadeDimmed = 0.17f;
    return s;
}

// The two jelly materials a user can pick (Settings > Material, [glass] material; user, 2026-11-29):
//  - "jelly_clear" (果冻玻璃 · 清澈, default; also the old value "jelly"): the Dock's and the status bar's
//    compact jelly: compact role, lens 1.4, near-white highlight compression, the panel's own radius.
//  - "jelly_volumetric" (果冻玻璃 · 立体): the former readable panel glass (ReadablePanelStyle).
// Read at each call, so a surface made after the change takes the new material.
inline bool VolumetricJelly() {
    return YDeskMaterial() != L"jelly_clear";  // 氤氲, 朦胧 and 光学 all start from the panel glass
}

inline LiquidStyle ClearPanelStyle(float radius) {
    LiquidStyle s{};
    s.role = GlassRole::Compact;
    s.radius = radius;
    s.lens = 1.4f;
    s.highlightKnee = 0.73f;
    s.highlightSlope = 0.32f;
    return s;
}

// The panel material the user picked (call sites may override shadows and blur, as before).
inline LiquidStyle PanelStyle(float radius) {
    return VolumetricJelly() ? ReadablePanelStyle(radius) : ClearPanelStyle(radius);
}

inline bool LauncherGlassAllowed() {
    HIGHCONTRASTW contrast{sizeof(contrast)};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
        (contrast.dwFlags & HCF_HIGHCONTRASTON)) return false;
    if (GetSystemMetrics(SM_REMOTESESSION)) return false;
    // YDesk renders this material itself. Energy Saver can reduce the system's
    // effects without changing the user's YDesk appearance.
    DWORD enabled = 1, size = sizeof(enabled);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &enabled, &size);
    return enabled != 0;
}

struct LauncherMaterial {
    static GlassStyle Backdrop(bool glass) {
        GlassStyle s;
        s.blur = glass ? 12.0f : 0.0f;
        s.saturation = 1.08f;
        s.tint = BlackInk() ? (glass ? 0x90F2F4F8 : 0xFFE9EDF3) : glass ? 0x500B101A : 0xFF151B25;
        s.radius = 0;
        s.rimTop = s.rimSide = s.rimBottom = s.sheenTop = 0;
        s.shadowOpacity = 0;
        return s;
    }
    // The Apps folders and the launcher panel follow YDesk's material (user, 2026-11-29: one material, one look everywhere).
    static LiquidStyle Lens(float radius) {
        // (Before: a frosted lens of its own, blur 2.4, bezel 14. Now the material itself; only the folders' short shadow stays.)
        LiquidStyle s = PanelStyle(radius);
        s.shadowBlur = 6;
        s.shadowOffset = 3;
        s.shadowOpacity = 0.12f;
        return s;
    }
    static constexpr unsigned tileTint = 0x400B101A;
    static constexpr unsigned tileHoverTint = 0x2C0B101A;
    static constexpr unsigned panelTint = 0x500B101A;
    static constexpr unsigned fallback = 0xFF202936;
    // Apps itself: its glass lies on the softened picture and shows as a little more light, never as a grey or blue plate.
    static unsigned AppsTile() { return BlackInk() ? 0x38FFFFFF : 0x16FFFFFF; }
    static unsigned AppsTileHover() { return BlackInk() ? 0x58FFFFFF : 0x2CFFFFFF; }
    static unsigned AppsPanel() { return BlackInk() ? 0x40FFFFFF : 0x1AFFFFFF; }
};

// The two accepted materials, shared by every YDesk surface: the Dock's own
// lens (things that belong to the Dock), and the Apps folders' lens with its
// faint tint and gradient rim (things that belong to the menu bar).
enum class Material { Dock, Folder };

inline LiquidStyle SurfaceStyle(Material m, float radius) {
    // Both follow YDesk's material: 清澈 is the Dock's own clear jelly, 立体 the panel glass.
    LiquidStyle s = m == Material::Folder ? LauncherMaterial::Lens(radius) : PanelStyle(radius);
    s.radius = radius;
    return s;
}
inline unsigned SurfaceTint(Material m) { return m == Material::Folder ? 0x401A1A1C : 0x00000000; }  // neutral grey-black, not navy

inline LiquidStyle InputPanelStyle(float radius) {
    auto style = SurfaceStyle(Material::Dock, radius);
    style.transparentBody = true;
    style.saturation = 1.0f;
    style.shadowOpacity = 0.0f;
    return style;
}

// How light what lies under a screen rectangle is (0 black .. 1 white): a
// tiny halftoned copy of the screen there, taken while the surface itself is
// not on it. The brighter quarter counts, since white text fails on any
// bright patch. Only averaged here; nothing is kept.
inline float BackdropLightness(RECT r) {
    constexpr int n = 8;
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return 0;
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), n, -n, 1, 32, BI_RGB};
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    float result = 0;
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(dc, bmp);
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        if (StretchBlt(dc, 0, 0, n, n, screen, r.left, r.top, w, h, SRCCOPY)) {
            GdiFlush();
            float l[n * n];
            auto const* px = static_cast<uint32_t const*>(bits);
            for (int i = 0; i < n * n; i++) {
                uint32_t p = px[i];
                l[i] = (0.2126f * ((p >> 16) & 0xFF) + 0.7152f * ((p >> 8) & 0xFF) + 0.0722f * (p & 0xFF)) / 255.0f;
            }
            std::sort(l, l + n * n);
            result = l[n * n * 3 / 4];
        }
        SelectObject(dc, old);
        DeleteObject(bmp);
    }
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    return result;
}

// A surface's veil for what is under it: as clear as before over dark
// things, a deep grey-black over light ones (the dock name label's dark look) (as iOS glass darkens over white),
// so white text stays readable. The lens and blur are unchanged.
inline unsigned AdaptiveTint(Material m, float lightness) {
    unsigned base = SurfaceTint(m);
    float t = std::clamp((lightness - 0.35f) / (0.80f - 0.35f), 0.0f, 1.0f);
    float alpha = t * 0.62f;
    if (alpha * 255.0f <= static_cast<float>(base >> 24)) return base;
    return (static_cast<unsigned>(std::lround(alpha * 255.0f)) << 24) | 0x1A1A1C;
}

// The Apps folders' edge: bright along the top, fading down the sides.
struct FolderRim {
    wuc::ShapeVisual visual{nullptr};
    wuc::CompositionRoundedRectangleGeometry shape{nullptr};
    void Make(wuc::Compositor const& c, float stroke) {
        shape = c.CreateRoundedRectangleGeometry();
        auto line = c.CreateSpriteShape(shape);
        auto edge = c.CreateLinearGradientBrush();
        edge.StartPoint({0, 0});
        edge.EndPoint({0, 1});
        edge.ColorStops().Append(c.CreateColorGradientStop(0.0f, Argb(0xD9FFFFFF)));
        edge.ColorStops().Append(c.CreateColorGradientStop(0.45f, Argb(0x2EFFFFFF)));
        edge.ColorStops().Append(c.CreateColorGradientStop(1.0f, Argb(0x59FFFFFF)));
        line.StrokeBrush(edge);
        line.StrokeThickness(stroke);
        m_half = stroke / 2;
        visual = c.CreateShapeVisual();
        visual.Shapes().Append(line);
    }
    void Place(float x, float y, float w, float h, float r) {
        visual.Offset({x, y, 0});
        visual.Size({w, h});
        shape.Offset({m_half, m_half});
        shape.Size({w - 2 * m_half, h - 2 * m_half});
        shape.CornerRadius({r, r});
    }
private:
    float m_half = 0.6f;
};

// A bounded local surface rather than one full-monitor texture per folder.
class LauncherLens {
public:
    // material: null, the user's (Settings); else its own, whatever Settings says.
    LauncherLens(Gpu const& gpu, WallpaperSource const& wallpaper, float radius, float dpi, wchar_t const* material = nullptr)
        : m_material(material), m_scope(std::make_unique<MaterialScope>(material)),
          m_lens(gpu, wallpaper, nullptr, LauncherMaterial::Lens(radius), dpi), m_margin(std::ceil(20 * dpi)) {
        m_scope = nullptr;
        m_root = gpu.Compositor().CreateContainerVisual();
        m_root.Children().InsertAtTop(m_lens.Visual());
    }
    wuc::ContainerVisual Visual() const { return m_root; }
    void SetTone(float lo, float hi, float shadow, float depth) {
        MaterialScope scope(m_material);
        m_lens.SetAdaptive(lo, hi, shadow);
        m_lens.SetDepth(depth);
    }
    void Layout(float x, float y, float w, float h, POINT origin, float scale, float screenX, float screenY) {
        MaterialScope scope(m_material);
        // Room at both sides for the shadow (it was cut off straight there).
        m_root.Offset({x - m_margin, y, 0});
        m_root.Size({w + 2 * m_margin, h});
        m_lens.Layout(m_margin, 0, w, h, origin, w + 2 * m_margin, scale, screenX, screenY);
    }
    void Redraw() {
        MaterialScope scope(m_material);
        m_lens.Redraw();
    }
private:
    wchar_t const* m_material;
    std::unique_ptr<MaterialScope> m_scope;  // only while the lens is made
    wuc::ContainerVisual m_root{nullptr};
    LiquidGlass m_lens;
    float m_margin;
};

}  // namespace ydesk
