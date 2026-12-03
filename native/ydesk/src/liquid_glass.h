// "Y Liquid Glass": the dock's material, after Apple's Liquid Glass. Clear
// rather than frosted: whatever is really behind the shelf (the live
// wallpaper and the windows under it) stays sharp, only lightly softened, and
// bends at the rounded edge as if seen through a thick lens, under a thin
// specular rim and a soft, light shadow. There is no dark outline: the shape
// comes from the bent edge and the light on it.
// Drawn with Direct2D into one composition surface whenever what is behind
// changes or the shelf moves.
#pragma once

#include "behind_windows.h"
#include "glass.h"
#include "glass_field.h"
#include "glass_studio.h"
#include "log.h"
#include "strings.h"

#include <d2d1effects.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ydesk {

// What a surface is for (the field engine's material role): the dock and
// its small label stay clear; panels with rows of text soften what is
// behind a little so words read (the frost under words does the rest).
enum class GlassRole { Compact, Readable };

// Which renderer draws the glass:
//  - Field (default): the continuous glass field (glass_field.h);
//  - Classic: the displacement-map engine as it was before 2026-11-06;
//  - Repaired: Classic with the research's fixes (no clipped colour rim, no
//    clear-look scatter/fringe multipliers, a lens that cannot fold, no
//    outer rim from the host), kept as a comparison in the material lab.
//  - Studio: Liquid Glass Studio's optics (glass_studio.h), driven by a
//    preset exported from its web page.
// [glass] engine=field|classic|repaired|studio in settings.ini (read once at start).
enum class GlassEngine { Field = 0, Classic = 1, Repaired = 2, Studio = 3 };
inline GlassEngine ParseGlassEngine(wchar_t const* value, GlassEngine otherwise) {
    if (_wcsicmp(value, L"field") == 0) return GlassEngine::Field;
    if (_wcsicmp(value, L"classic") == 0) return GlassEngine::Classic;
    if (_wcsicmp(value, L"repaired") == 0) return GlassEngine::Repaired;
    if (_wcsicmp(value, L"studio") == 0) return GlassEngine::Studio;
    return otherwise;
}
inline GlassEngine ConfiguredGlassEngine() {
    static GlassEngine const chosen = [] {
        wchar_t value[16]{};
        GetPrivateProfileStringW(L"glass", L"engine", L"field", value, 16, SettingsPath().c_str());
        return ParseGlassEngine(value, GlassEngine::Field);
    }();
    // 光学玻璃 (Settings > Material): every surface on Studio's optics; followed live (the material is read again).
    if (OpticalMaterial() && chosen != GlassEngine::Classic) return GlassEngine::Studio;
    return chosen;
}
// Interaction branch baseline (user 2026-11-09): keep the original jelly field.
// [glass] dock=field (default)|studio|classic|repaired. engine=classic still turns
// every surface classic. The name label and tips keep the default engine:
// at their size (about 32 dips tall) Studio's 20-dip edge and ~70-dip bend
// cover the whole capsule, and the name on it would not read (lab, 2026-11-07).
// Set at run time by a preset change (`ydesk.exe --preset ...`); -1: the configured one.
inline std::atomic<int>& DockEngineOverride() {
    static std::atomic<int> value{-1};
    return value;
}
inline GlassEngine ConfiguredDockGlassEngine();
inline GlassEngine DockGlassEngine() {
    int over = DockEngineOverride().load();
    return over >= 0 ? static_cast<GlassEngine>(over) : ConfiguredDockGlassEngine();
}
inline GlassEngine ConfiguredDockGlassEngine() {
    static GlassEngine const engine = [] {
        if (ConfiguredGlassEngine() == GlassEngine::Classic) return GlassEngine::Classic;
        if (OpticalMaterial()) return GlassEngine::Studio;  // (光学玻璃: the Dock too)
        wchar_t value[16]{};
        GetPrivateProfileStringW(L"glass", L"dock", L"field", value, 16, SettingsPath().c_str());
        return ParseGlassEngine(value, GlassEngine::Field);
    }();
    return engine;
}
inline wchar_t const* EngineName(GlassEngine e) {
    return e == GlassEngine::Field ? L"field" : e == GlassEngine::Classic ? L"classic" : e == GlassEngine::Studio ? L"studio" : L"repaired";
}

struct LiquidStyle {
    GlassRole role = GlassRole::Compact;
    bool transparentBody = false;  // use the desktop compositor for the centre
    float radius = 26;          // dips
    float radiusPercent = 0;    // >0: the corner as Liquid Glass Studio sizes it, this share of half the shorter side (radius used otherwise)
    float cornerSmoothing = -1; // 0..1: Studio's current "Smoothing (%)" continuous corner on the Studio engine (<0: the preset's superellipse)
    float lens = 1.0f;          // the glass field's bent band and its depth, as a share of the role's own (the dock and the bar: 1.4, "折射感再增加一些", 2026-11-06)
    float bezel = 28;           // dips: width of the bent band along the edge
    float depth = 12;           // dips: how far inward the edge looks at most (under bezel / 2, so it never folds)
    float blur = 0.5f;          // dips: almost unsoftened, clear like iOS liquid glass
    float saturation = 1.15f;
    float lift = 0.02f;         // brightens the glass a hair for legibility
    float shadowBlur = 12;      // dips (standard deviation)
    float shadowOffset = 6;     // dips, downwards
    float shadowOpacity = 0.12f;
    float specular = 0.32f;     // the rim light from the light source (top left), on top of the crisp rim line
    float lightBand = 5;        // dips: how far in from the rim that light reaches
    float rimGlow = 0.12f;      // light caught in the bent band (strongest where it bends most, towards the light): the edge's thickness on any background
    // Two looks, by how much the glass dims what is behind (SetDepth: 0 clear
    // .. 1 dimmed, as the glass button's Light and Dark):
    //  - clear (the dock always; panels over darker or colourful things): as
    //    an iPhone's glass, the depth is the edge itself: a crisp hairline in
    //    the colours beneath, the bent band smearing and a little brightening
    //    those colours, and a spectral fringe where it bends most. No white
    //    glow, no sheen, no dark shade: those read as fog.
    //  - dimmed (over a white page): a soft shade on both sides and along the
    //    bottom, under the white rim light.
    float shadeDimmed = 0.15f;    // the shade's strength on dimmed glass (none on clear)
    float lightClear = 0.35f;     // the white rim light and glow (built 1.3x the style's) on clear glass...
    float lightDimmed = 0.55f;    // ...and on dimmed glass
    float rimTint = 0.85f;        // the hairline in the colours beneath, on clear glass (0.35 of it on dimmed)
    float caustic = 1.3f;         // how much the bent band brightens the colours it smears, on clear glass
    float clearScatter = 3.0f;    // the edge's smear on clear glass, as a share of `scatter`
    float clearDispersion = 2.2f; // the colour fringe on clear glass, as a share of `dispersion`
    // Subtle depth, after Apple's glass (and Figma's reading of it): light
    // leaves the glass at the far edge too, almost as bright as where it
    // enters (only the two sides at right angles to it stay unlit); the edge
    // scatters light a little, softening towards the rim; and the bend splits
    // colour a hair, so a faint fringe shows where it bends most and nowhere else.
    float opposite = 0.85f;     // the far edge's light, as a share of the lit edge's
    float scatter = 0.5f;       // dips: blur in the edge, growing towards the rim (none in the clear middle)
    float dispersion = 0.035f;  // red bends this share less and blue more ([glass] rainbow, percent, scales it; 0: none)
    float highlightKnee = 0.0f; // field transmission above this value is compressed
    float highlightSlope = 1.0f;
};

// [glass] rainbow: percent of each surface's colour fringe (default 100, 0 off).
inline float RainbowScale() {
    static float const scale = std::clamp(GetPrivateProfileIntW(L"glass", L"rainbow", 100, SettingsPath().c_str()) / 100.0f, 0.0f, 3.0f);
    return scale;
}

class LiquidGlass {
public:
    // `behind` (optional) adds the windows under the shelf to the wallpaper.
    LiquidGlass(Gpu const& gpu, WallpaperSource const& wallpaper, BehindWindows const* behind, LiquidStyle const& style, float scale,
                GlassEngine engine = ConfiguredGlassEngine(), bool verifyStudioFactory = false)
        : m_gpu(gpu), m_wallpaper(wallpaper), m_behind(behind), m_style(style), m_scale(scale), m_engine(engine) {
        // 磨砂玻璃 (Settings > Material): the panel glass frosted, as the saved Win+N look (blur 3), wherever it is made.
        if (FrostedMaterial() && m_style.role == GlassRole::Readable && m_style.blur < 2.0f) m_style.blur = 3.0f;
        m_visual = gpu.Compositor().CreateSpriteVisual();
        m_baseShadow = style.shadowOpacity;
        if (engine == GlassEngine::Repaired) {
            // The research's route B, each fix on its own: no clear-look
            // multipliers on scatter, brightening or fringe; no fringe at all
            // for now; a lens that cannot fold; no brightened colour rim.
            m_style.clearScatter = 1;
            m_style.caustic = 1;
            m_style.clearDispersion = 1;
            m_style.dispersion = 0;
            m_style.depth = std::min(m_style.depth, 0.3f * m_style.bezel);
            m_style.rimTint = 0;
        }
        auto* dc = gpu.Dc();
        m_ready = SUCCEEDED(dc->CreateEffect(interop::CLSID_DisplacementMap, m_bend.put())) &&
                  SUCCEEDED(dc->CreateEffect(interop::CLSID_GaussianBlur, m_soften.put())) &&
                  SUCCEEDED(dc->CreateEffect(interop::CLSID_Saturation, m_lively.put())) &&
                  SUCCEEDED(dc->CreateEffect(interop::CLSID_ColorMatrix, m_tone.put()));
        if (!m_ready) {
            Log(L"Liquid glass: Direct2D effects unavailable, using a plain translucent shelf");
            m_engine = GlassEngine::Classic;
            return;
        }
        auto bendBy = [&](ID2D1Effect* bend, float share) {
            bend->SetValue(D2D1_DISPLACEMENTMAP_PROP_SCALE, 2 * Px(m_style.depth) * share);
            bend->SetValue(D2D1_DISPLACEMENTMAP_PROP_X_CHANNEL_SELECT, D2D1_CHANNEL_SELECTOR_R);
            bend->SetValue(D2D1_DISPLACEMENTMAP_PROP_Y_CHANNEL_SELECT, D2D1_CHANNEL_SELECTOR_G);
        };
        bendBy(m_bend.get(), 1.0f);
        // Dispersion: red bends a hair less, blue a hair more. Each channel is
        // shifted in proportion to the bend itself, so the fringe is widest
        // where the edge bends most and is nothing in the flat middle; only
        // edges in what is behind show it at all. Three bends, one channel kept
        // from each, added back together.
        ID2D1Effect* bent = m_bend.get();
        float dispersion = m_style.dispersion * RainbowScale();
        m_dispersion = dispersion;  // (each look scales it: ApplyDepth)
        if (dispersion > 0.001f && SUCCEEDED(dc->CreateEffect(interop::CLSID_DisplacementMap, m_bendRed.put())) &&
            SUCCEEDED(dc->CreateEffect(interop::CLSID_DisplacementMap, m_bendBlue.put())) &&
            SUCCEEDED(dc->CreateEffect(interop::CLSID_ColorMatrix, m_keepRed.put())) &&
            SUCCEEDED(dc->CreateEffect(interop::CLSID_ColorMatrix, m_keepGreen.put())) &&
            SUCCEEDED(dc->CreateEffect(interop::CLSID_ColorMatrix, m_keepBlue.put())) &&
            SUCCEEDED(dc->CreateEffect(interop::CLSID_ArithmeticComposite, m_joinRedGreen.put())) &&
            SUCCEEDED(dc->CreateEffect(interop::CLSID_ArithmeticComposite, m_joinAll.put()))) {
            bendBy(m_bendRed.get(), 1 - dispersion);
            bendBy(m_bendBlue.get(), 1 + dispersion);
            auto keep = [](ID2D1Effect* pick, ID2D1Effect* from, D2D1_MATRIX_5X4_F const& m) {
                pick->SetInputEffect(0, from);
                pick->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, m);
                // Applied to the premultiplied values as they are: a lone channel survives.
                pick->SetValue(D2D1_COLORMATRIX_PROP_ALPHA_MODE, D2D1_COLORMATRIX_ALPHA_MODE_STRAIGHT);
            };
            keep(m_keepRed.get(), m_bendRed.get(), D2D1::Matrix5x4F(1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0));
            keep(m_keepGreen.get(), m_bend.get(), D2D1::Matrix5x4F(0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0));
            keep(m_keepBlue.get(), m_bendBlue.get(), D2D1::Matrix5x4F(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0));
            D2D1_VECTOR_4F add{0, 1, 1, 0};  // C1*A*B + C2*A + C3*B + C4
            m_joinRedGreen->SetInputEffect(0, m_keepRed.get());
            m_joinRedGreen->SetInputEffect(1, m_keepGreen.get());
            m_joinRedGreen->SetValue(D2D1_ARITHMETICCOMPOSITE_PROP_COEFFICIENTS, add);
            m_joinAll->SetInputEffect(0, m_joinRedGreen.get());
            m_joinAll->SetInputEffect(1, m_keepBlue.get());
            m_joinAll->SetValue(D2D1_ARITHMETICCOMPOSITE_PROP_COEFFICIENTS, add);
            bent = m_joinAll.get();
        } else {
            m_bendRed = m_bendBlue = nullptr;
        }
        m_soften->SetInputEffect(0, bent);
        m_soften->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, Px(style.blur));
        m_soften->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
        // Scattering in the edge: the same view, a little more blurred, laid
        // over the clear one through a mask that is strongest at the rim and
        // nothing a bezel's width in (the mask is set as the shelf is laid out).
        // On clear glass the smear is wider and brightens the colours it
        // carries (light gathered in the bend: a red icon under the edge
        // glows red along it), as an iPhone's edge does.
        if (style.scatter > 0 && SUCCEEDED(dc->CreateEffect(interop::CLSID_GaussianBlur, m_scatter.put())) &&
            SUCCEEDED(dc->CreateEffect(interop::CLSID_ColorMatrix, m_scatterGain.put())) &&
            SUCCEEDED(dc->CreateEffect(interop::CLSID_AlphaMask, m_scatterMask.put())) &&
            SUCCEEDED(dc->CreateEffect(interop::CLSID_Composite, m_scatterOver.put()))) {
            m_scatter->SetInputEffect(0, bent);
            m_scatter->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
            m_scatterGain->SetInputEffect(0, m_scatter.get());
            m_scatterMask->SetInputEffect(0, m_scatterGain.get());
            m_scatterOver->SetInputEffect(0, m_soften.get());
            m_scatterOver->SetInputEffect(1, m_scatterMask.get());
        } else {
            m_scatter = m_scatterGain = m_scatterMask = m_scatterOver = nullptr;
        }
        m_lively->SetInputEffect(0, m_soften.get());
        m_lively->SetValue(0, style.saturation);  // D2D1_SATURATION_PROP_SATURATION
        m_tone->SetInputEffect(0, m_lively.get());
        // The hairline rim: what the glass shows there, brightened, so the
        // edge takes the colour of what lies beneath it.
        if (SUCCEEDED(dc->CreateEffect(interop::CLSID_ColorMatrix, m_rimTint.put()))) {
            m_rimTint->SetInputEffect(0, m_tone.get());
            m_rimTint->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX,
                                D2D1::Matrix5x4F(1.45f, 0, 0, 0, 0, 1.45f, 0, 0, 0, 0, 1.45f, 0, 0, 0, 0, 1, 0.10f, 0.10f, 0.10f, 0));
            m_rimTint->SetValue(D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT, TRUE);
        }
        m_lo = style.lift;
        UpdateTone();
        ApplyDepth();
        // Studio's glass: the same two inputs as the field (the scene and a
        // soft copy), its own shader. Without it the glass field draws.
        if (engine == GlassEngine::Studio) {
            if (RegisterGlassStudio(gpu.D2DFactory(), verifyStudioFactory) && SUCCEEDED(dc->CreateEffect(CLSID_YGlassStudio, m_field.put())) &&
                SUCCEEDED(dc->CreateEffect(interop::CLSID_GaussianBlur, m_fieldSoft.put()))) {
                m_fieldSoft->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
                m_field->SetInputEffect(1, m_fieldSoft.get());
                ActiveStudioPreset();  // (logs which preset)
            } else {
                m_field = m_fieldSoft = nullptr;
                m_engine = engine = GlassEngine::Field;
                static bool logged = false;
                if (!logged) Log(L"Studio glass unavailable: the glass field draws");
                logged = true;
            }
        }
        // The glass field (the default engine): one effect and the soft copy
        // of the scene it mixes in. Without it the classic engine draws.
        if (engine == GlassEngine::Field) {
            if (RegisterGlassField(gpu.D2DFactory()) && SUCCEEDED(dc->CreateEffect(CLSID_YGlassField, m_field.put())) &&
                SUCCEEDED(dc->CreateEffect(interop::CLSID_GaussianBlur, m_fieldSoft.put()))) {
                m_fieldSoft->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
                m_field->SetInputEffect(1, m_fieldSoft.get());
            } else {
                m_field = m_fieldSoft = nullptr;
                m_engine = GlassEngine::Classic;
                static bool logged = false;
                if (!logged) Log(L"Glass field unavailable: the classic glass draws");
                logged = true;
            }
        }
    }

    GlassEngine Engine() const { return m_engine; }
    // The glass field can take a new shape every frame (an opening, a page change).
    bool LiveShape() const { return m_field != nullptr; }
    // The field engine (and the repaired classic one) draws the glass's whole
    // edge itself: hosts must not lay a second rim over it.
    bool OwnsRim() const { return m_engine != GlassEngine::Classic; }
    // Diagnostics (material lab): 0 the glass, 1 transmission only, 2 light only, 3 the lens map.
    void SetView(int view) { m_view = view; }

    // The look's effect settings: the colour fringe, the edge's smear and
    // how much it brightens, clear glass having more of each.
    void ApplyDepth() {
        if (!m_ready) return;
        float clear = 1 - m_depth;
        if (m_bendRed && m_bendBlue) {
            float d = m_dispersion * (1 + (m_style.clearDispersion - 1) * clear);
            m_bendRed->SetValue(D2D1_DISPLACEMENTMAP_PROP_SCALE, 2 * Px(m_style.depth) * (1 - d));
            m_bendBlue->SetValue(D2D1_DISPLACEMENTMAP_PROP_SCALE, 2 * Px(m_style.depth) * (1 + d));
        }
        if (m_scatter) {
            float spread = m_style.scatter * (1 + (m_style.clearScatter - 1) * clear);
            m_scatter->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, Px(m_style.blur + spread));
            float g = 1 + (m_style.caustic - 1) * clear;
            m_scatterGain->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, D2D1::Matrix5x4F(g, 0, 0, 0, 0, g, 0, 0, 0, 0, g, 0, 0, 0, 0, 1, 0, 0, 0, 0));
            m_scatterGain->SetValue(D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT, TRUE);
        }
    }

    wuc::SpriteVisual Visual() const { return m_visual; }

    // What the backdrop asks of the glass (see adaptive_material.h): the range
    // its brightness is fitted into (a white page shows as light grey under
    // white text, a black one lifts a little so the glass still reads) and
    // how strong its shadow is. The glass stays clear (frost belongs only
    // under text, see text_frost.h) and its own light is never dimmed.
    // Takes effect on the next Redraw. `shadowShare`: of the style's own shadow.
    // How much the glass dims what is behind (0 clear .. 1 dimmed, see
    // SolveGlass): picks between the clear look (the edge in the colours
    // beneath) and the dimmed one (soft shade). True when it changed (the
    // caller redraws).
    bool SetDepth(float dimmed) {
        dimmed = std::clamp(dimmed, 0.0f, 1.0f);
        if (std::fabs(dimmed - m_depth) < 0.02f) return false;
        m_depth = dimmed;
        ApplyDepth();
        return true;
    }

    // How much what is behind is softened (dips; 2 and more is the frosted look). A reading window (Settings) turns it
    // up while another window is behind it, whose words would read through, and back down over the bare desktop.
    // True when it changed (the caller redraws).
    bool SetBlur(float blur) {
        blur = std::max(0.0f, blur);
        if (std::fabs(blur - m_style.blur) < 0.05f) return false;
        m_style.blur = blur;
        m_runtimeBlur = true;
        if (m_soften) m_soften->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, Px(blur));
        ApplyDepth();
        return true;
    }

    void SetWallpaperOnly(bool enabled) { m_wallpaperOnly = enabled; }

    void SetAdaptive(float lo, float hi, float shadowShare) {
        float shadowOpacity = m_baseShadow * std::clamp(shadowShare, 0.3f, 2.0f);
        lo = std::clamp(lo, 0.0f, 0.7f);  // (raised for black words)
        hi = std::clamp(hi, std::min(1.0f, lo + 0.2f), 1.0f);
        if (std::fabs(lo - m_lo) > 0.002f || std::fabs(hi - m_hi) > 0.002f) {
            m_lo = lo;
            m_hi = hi;
            UpdateTone();
        }
        if (std::fabs(shadowOpacity - m_style.shadowOpacity) > 0.005f) {
            m_style.shadowOpacity = shadowOpacity;
            m_shadowDirty = true;
        }
    }

    // The shelf, in window pixels. windowOrigin is the window's screen
    // position, canvasWidth the window's width. When the whole dock is shown
    // scaled (compact), viewScale and viewX/viewY (where the shelf's top-left
    // really is on screen) keep what is behind it lined up.
    void Layout(float x, float y, float width, float height, POINT windowOrigin, float canvasWidth, float viewScale, float viewX, float viewY) {
        if (x == m_x && y == m_y && width == m_w && height == m_h && windowOrigin.x == m_origin.x && windowOrigin.y == m_origin.y &&
            canvasWidth == m_canvasW && viewScale == m_viewScale && viewX == m_viewX && viewY == m_viewY) return;
        m_x = x;
        m_y = y;
        m_w = width;
        m_h = height;
        m_origin = windowOrigin;
        m_canvasW = canvasWidth;
        m_viewScale = viewScale;
        m_viewX = viewX;
        m_viewY = viewY;
        Redraw();
    }

    // The material lab draws with RenderTo only: no composition surface.
    void SetOffscreen(bool offscreen) { m_offscreen = offscreen; }
    bool HasDrawnFrame() const { return m_hasDrawnFrame; }

    // Draws the shelf again, e.g. for a new wallpaper frame.
    void Redraw() {
        m_hasDrawnFrame = false;
        if (m_offscreen) return;
        PerfScope perf(L"LiquidGlass::Redraw (all surfaces)");
        if (m_field) {
            RedrawField();
            return;
        }
        Busy busy(L"liquid glass: drawing");
        if (m_w < 2 || m_h < 2 || m_canvasW < 2) return;
        int pad = Pad();
        int surfaceW = static_cast<int>(std::ceil(m_canvasW)), surfaceH = static_cast<int>(std::ceil(m_h)) + 2 * pad;
        if (!m_surface || surfaceW != m_surfaceW || surfaceH != m_surfaceH) {
            m_surfaceW = surfaceW;
            m_surfaceH = surfaceH;
            m_surface = m_gpu.NewSurface(surfaceW, surfaceH);
            auto brush = m_gpu.Compositor().CreateSurfaceBrush(m_surface);
            brush.Stretch(wuc::CompositionStretch::None);
            brush.HorizontalAlignmentRatio(0);
            brush.VerticalAlignmentRatio(0);
            m_visual.Brush(brush);
            m_visual.Size({static_cast<float>(surfaceW), static_cast<float>(surfaceH)});
            m_map = nullptr;
            m_tileHeight = -1;
        }
        float top = std::round(m_y);
        m_visual.Offset({0, top - pad, 0});
        bool live = PrepareClassic();
        winrt::com_ptr<interop::ICompositionDrawingSurfaceInterop> drawing;
        if (FAILED(winrt::get_unknown(m_surface)->QueryInterface(interop::IID_ICompositionDrawingSurfaceInterop, drawing.put_void()))) return;
        winrt::com_ptr<ID2D1DeviceContext> dc;
        POINT offset{};
        if (FAILED(drawing->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), dc.put_void(), &offset))) return;
        dc->SetDpi(96, 96);
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        PaintClassic(dc.get(), static_cast<float>(offset.x), static_cast<float>(offset.y), live);
        HRESULT hr = drawing->EndDraw();
        m_hasDrawnFrame = SUCCEEDED(hr);
        if (FAILED(hr) && !m_reportedFailure) {
            Log(L"Liquid glass: drawing failed %08X", static_cast<unsigned>(hr));
            m_reportedFailure = true;
        }
    }

    // Draws the glass (and its shadow) into another target, the layout's
    // (0, 0) at (ox, oy) there (the material lab's frames). The target must
    // not be YDesk's own shared context.
    void RenderTo(ID2D1DeviceContext* dc, float ox, float oy) {
        if (m_w < 2 || m_h < 2 || m_canvasW < 2) return;
        if (m_field) {
            auto scene = FieldScene();
            if (scene) PaintField(dc, ox + std::floor(m_x), oy + std::floor(m_y), scene.get());
            return;
        }
        bool live = PrepareClassic();
        PaintClassic(dc, ox, oy + std::round(m_y) - Pad(), live);
    }

private:
    // ---- the glass field -----------------------------------------------------------
    // The scene behind the glass in the field effect's pixel space: the
    // glass's whole-pixel top-left at (0, 0), so its sub-pixel place is the
    // shader's `origin`. Drawn for where the glass is on screen right now.
    winrt::com_ptr<ID2D1CommandList> FieldScene() {
        ID2D1Bitmap1* wall = m_wallpaper.Bitmap();
        if (!wall && !m_style.transparentBody) return nullptr;
        auto* sdc = m_gpu.Dc();
        winrt::com_ptr<ID2D1CommandList> scene;
        if (FAILED(sdc->CreateCommandList(scene.put()))) return nullptr;
        sdc->SetTarget(scene.get());
        sdc->BeginDraw();
        if (m_style.transparentBody) {
            sdc->Clear(D2D1::ColorF(0, 0, 0, 0));
        } else {
            POINT wo = m_wallpaper.Origin();
            auto size = wall->GetPixelSize();
            float s = m_viewScale > 0 ? m_viewScale : 1.0f;
            float fx = m_x - std::floor(m_x), fy = m_y - std::floor(m_y);
            sdc->SetTransform(D2D1::Matrix3x2F::Translation(-m_viewX, -m_viewY) * D2D1::Matrix3x2F::Scale(1 / s, 1 / s) * D2D1::Matrix3x2F::Translation(fx, fy));
            sdc->DrawBitmap(wall, D2D1::RectF(static_cast<float>(wo.x), static_cast<float>(wo.y), static_cast<float>(wo.x + size.width), static_cast<float>(wo.y + size.height)),
                            1.0f, D2D1_INTERPOLATION_MODE_LINEAR, nullptr);
            if (m_behind && !m_wallpaperOnly) m_behind->Draw(sdc, 0, 0);
        }
        HRESULT hr = sdc->EndDraw();
        sdc->SetTarget(nullptr);
        if (FAILED(hr) || FAILED(scene->Close())) return nullptr;
        return scene;
    }

    // The material's numbers for this size, role and look (all in pixels).
    // Starting points from the research's tables (2026-11-05 G2, 2026-11-06
    // section 4.3), not Apple's: a lens that cannot fold, one light, no
    // outer white frame, the dark look dimming what is behind.
    GlassFieldConstants FieldConstants(float fx, float fy) const {
        GlassFieldConstants c{};
        bool readable = m_style.role == GlassRole::Readable;
        bool frosted = m_style.blur >= 2.0f;  // the Apps launcher's folders: frosted on purpose
        float dark = std::clamp(m_depth, 0.0f, 1.0f);
        auto mix = [&](float light, float darkValue) { return light + (darkValue - light) * dark; };
        float r = Radius();
        // The dock (compact) keeps its lens to a narrow rim so the shelf stays
        // crystal clear top to bottom (a 24-dip band covered ~75 % of its height: fog).
        float ls = std::clamp(m_style.lens, 0.5f, 2.0f);
        float band = readable ? std::max(Px(4), std::min({r * 0.92f, std::min(m_w, m_h) * 0.45f, Px(28.0f)}) * std::min(ls, 1.0f / 0.92f))
                              : std::max(Px(4), std::min({r * 0.6f * ls, std::min(m_w, m_h) * 0.24f * ls, Px(15.0f * ls)}));
        band = std::min(band, std::min(m_w, m_h) * 0.48f);  // (never past the middle)
        float disp = 0.4f * RainbowScale();                        // per channel, physical px: R-B 0.8 px at most
        float depth = std::min(band * 0.48f, band * 0.52f - disp);  // profile (1-t)^1.5: the slope 1 - 1.5 (depth + disp) / band stays >= 0.2 in every channel
        c.shape[0] = m_w;
        c.shape[1] = m_h;
        c.shape[2] = r;
        c.shape[3] = band;
        c.lens[0] = std::max(0.0f, depth);
        c.lens[1] = 1.5f;
        c.lens[2] = disp;
        c.lens[3] = frosted ? 0.0f : readable ? 0.24f : 0.0f;
        c.optics[0] = frosted ? 1.0f : readable ? mix(0.16f, 0.26f) : 0.0f;
        c.optics[1] = Px(2.2f);
        c.optics[2] = std::clamp(m_style.saturation, 1.0f, 1.25f);
        c.optics[3] = dark * (readable ? 0.30f : 0.22f);
        c.tone[0] = readable || m_lo > 0.1f ? m_lo : 0.0f;  // (the dock: no lift of the darks, what is behind as it is)
        c.tone[1] = m_hi;
        c.tone[2] = readable ? mix(0.22f, 0.26f) : mix(0.30f, 0.32f);  // the dock: a crisp, brighter hairline...
        c.tone[3] = mix(0.70f, 0.78f);
        c.light[0] = -0.5f;
        c.light[1] = -0.8660254f;
        c.light[2] = 0.55f;
        c.light[3] = readable ? mix(0.05f, 0.065f) : mix(0.02f, 0.03f);
        c.shade[0] = readable ? mix(0.09f, 0.07f) : mix(0.045f, 0.035f);
        c.shade[1] = Px(1.6f);
        c.shade[2] = Px(1.2f);
        c.shade[3] = 0.5f;
        c.shadow[0] = Px(m_style.shadowOffset) * 0.8f;
        c.shadow[1] = Px(m_style.shadowBlur) * 0.75f;
        c.shadow[2] = m_style.shadowOpacity * mix(0.85f, 1.2f);
        c.shadow[3] = -Px(2);
        c.misc[0] = static_cast<float>(m_view);
        c.misc[1] = 1.0f;
        c.misc[2] = 2.2f;
        c.misc[3] = static_cast<float>(Pad());
        c.origin[0] = fx;
        c.origin[1] = fy;
        c.origin[2] = readable ? 0.0f : Px(3.5f);  // ...and its light on a thin rim, the body clear (light over the whole band read as fog)
        c.origin[3] = m_style.transparentBody && m_view == 0 ? 1.0f : 0.0f;
        c.highlight[0] = m_style.highlightKnee;
        c.highlight[1] = m_style.highlightSlope;
        if (m_view == 4) {
            // Identity (lab registration test): what is behind, untouched.
            c.lens[0] = c.lens[2] = c.lens[3] = 0;
            c.optics[0] = c.optics[3] = 0;
            c.optics[2] = 1;
            c.tone[0] = 0;
            c.tone[1] = 1;
            c.shade[0] = 0;
            c.highlight[0] = 0;
            c.misc[0] = 1;
        }
        return c;
    }

    // Studio's controls for this surface: its optics from the preset, the
    // shape (size, corner radius) the surface's own. The dark look (the
    // glass button's Dark) dims through Studio's tint: towards black, at
    // least 30 % of Studio's tint strength.
    GlassStudioConstants StudioConstants(float fx, float fy) const {
        auto const& s = ActiveStudioPreset();
        GlassStudioConstants c{};
        float dark = std::clamp(m_depth, 0.0f, 1.0f);
        c.shape[0] = m_w / m_scale;
        c.shape[1] = m_h / m_scale;
        c.shape[2] = Radius() / m_scale;
        c.shape[3] = s.shapeRoundness;
        // 光学玻璃: every surface's corner is a plain round arc at its own radius, so it lies exactly on what is drawn around it
        // (Windows' cards and tiles, rims, hover plates; user, 2026-11-29: "不契合玻璃的形状"). Only the Dock asks for smoothing.
        float smooth = m_style.cornerSmoothing >= 0 ? m_style.cornerSmoothing : OpticalMaterial() ? 0.0f : -1.0f;
        if (smooth >= 0) {
            // Studio's continuous corner (its page now has "Smoothing (%)" instead of the superellipse we ported on 11-07): the
            // curve starts (1 + smoothing) radii from the corner and eases into the edge; a superellipse over that span, its
            // exponent chosen to meet the round arc at 45 degrees (2: a plain arc at 0 %, ~4.4 at 100 %).
            float sm = std::clamp(smooth, 0.0f, 1.0f);
            c.shape[2] = std::min(c.shape[2] * (1 + sm), std::min(c.shape[0], c.shape[1]) * 0.5f);
            c.shape[3] = 2.0f + 2.37f * sm;
        }
        // Studio's bent edge is 20 dips wide whatever the size: on a bar 37 dips tall (the input candidates) it was all edge and bent
        // everything into a milky white. At most 18 % of the shorter side, so the middle stays clear (user, 2026-11-29: "全透").
        c.refr[0] = std::min(s.refThickness, 0.18f * std::min(c.shape[0], c.shape[1]));
        c.refr[1] = s.refFactor;
        c.refr[2] = s.refDistance;
        c.refr[3] = s.refDispersion * RainbowScale();
        c.fresnel[0] = s.refFresnelRange;
        c.fresnel[1] = s.refFresnelHardness / 100;
        c.fresnel[2] = s.refFresnelFactor / 100;
        c.fresnel[3] = s.normalGain * 1414.2135f / (600 * m_scale);  // as on Studio's page in its default 600-dip window
        c.glare[0] = s.glareRange;
        c.glare[1] = s.glareHardness / 100;
        c.glare[2] = s.glareFactor / 100;
        c.glare[3] = s.glareConvergence / 100;
        c.glare2[0] = s.glareOppositeFactor / 100;
        c.glare2[1] = s.glareAngle * 3.14159265f / 180;
        c.glare2[2] = s.blurEdge ? 1.0f : 0.0f;
        c.glare2[3] = m_view == 3 ? 1.0f : 0.0f;
        // (光学玻璃 follows YDesk's light/dark tone as every material: user, 2026-11-29 "我们的明暗模式也加到光学玻璃中".)
        for (int i = 0; i < 3; i++) c.tint[i] = s.tint[i] / 255 * (1 - dark);
        // The volume and brightness flyout's darkness, on every surface (user, 2026-11-29: "目前音量/亮度面板的暗度比较好"): at most
        // 24 % black, as dark as the tone asks. Words keep their halo and frost. (The shader applies 0.8 of this alpha.)
        c.tint[3] = std::max(s.tint[3], 0.3f * dark);
        if (m_lo > 0.1f) {  // black words: towards white instead
            for (int i = 0; i < 3; i++) c.tint[i] = 1;
            c.tint[3] = std::max(s.tint[3], std::min(1.0f, m_lo / 0.8f));
        }
        c.shadow[0] = s.shadowPosition[0];
        c.shadow[1] = -s.shadowPosition[1];  // Studio's y is up
        c.shadow[2] = s.shadowExpand;
        // As strong as the surface's own shadow asks: none on labels, tips and edge-to-edge panels (it was cut off by their
        // surface's rectangle and lay around them as a grey box; user, 2026-11-29).
        c.shadow[3] = s.shadowFactor / 100 * (OpticalMaterial() ? std::clamp(m_style.shadowOpacity / 0.18f, 0.0f, 1.0f) : 1.0f);
        if (OpticalMaterial() && !BrightOpticalMaterial() && !s.loaded) {
            // A fine line of light: Studio's 30-dip ranges light a band that on small controls is the whole edge
            // (user, 2026-11-29: "边缘亮度都很厚重"). Thinner, softer, less on small shapes and in the dark.
            float small = std::clamp((std::min(c.shape[0], c.shape[1]) - 24) / 136, 0.0f, 1.0f);
            float calm = (0.75f + 0.25f * small) * (1 - 0.15f * dark);
            c.fresnel[0] = 19 + 2 * small;
            c.fresnel[2] = 0.18f * calm;
            c.glare[0] = 19 + 2 * small;
            c.glare[2] = 0.70f * calm;
            c.refr[2] *= 0.35f + 0.65f * small;  // (a small shape looks in no further than itself)
        }
        c.frame[0] = fx;
        c.frame[1] = fy;
        c.frame[2] = m_scale;
        c.frame[3] = static_cast<float>(Pad());
        return c;
    }

    // The glass and its shadow, the glass's whole-pixel top-left at (x, y) of `dc`.
    bool PaintField(ID2D1DeviceContext* dc, float x, float y, ID2D1CommandList* scene) {
        float fx = m_x - std::floor(m_x), fy = m_y - std::floor(m_y);
        m_field->SetInput(0, scene);
        m_fieldSoft->SetInput(0, scene);
        HRESULT set;
        if (m_engine == GlassEngine::Studio) {
            auto c = StudioConstants(fx, fy);
            float sigma = ActiveStudioPreset().blurRadius / 3.0f;  // Studio: sigma = radius / 3 device px
            if (m_runtimeBlur && m_style.blur >= 2.0f) sigma = std::max(sigma, Px(m_style.blur));  // (softened by SetBlur: a reading window over another)
            m_fieldSoft->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, sigma);
            set = m_field->SetValue(0, D2D1_PROPERTY_TYPE_BLOB, reinterpret_cast<BYTE const*>(&c), sizeof(c));
        } else {
            auto c = FieldConstants(fx, fy);
            bool readable = m_style.role == GlassRole::Readable;
            bool frosted = m_style.blur >= 2.0f;  // the Apps folders: frosted as before, at their own blur
            m_fieldSoft->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, frosted ? Px(m_style.blur) : readable ? Px(6.0f) : Px(2.0f));
            set = m_field->SetValue(0, D2D1_PROPERTY_TYPE_BLOB, reinterpret_cast<BYTE const*>(&c), sizeof(c));
        }
        if (FAILED(set)) return false;
        D2D1_MATRIX_3X2_F before{};
        dc->GetTransform(&before);
        dc->SetTransform(D2D1::Matrix3x2F::Translation(x, y) * before);
        dc->DrawImage(m_field.get(), D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
        dc->SetTransform(before);
        m_field->SetInput(0, nullptr);
        m_fieldSoft->SetInput(0, nullptr);
        return true;
    }

    void RedrawField() {
        Busy busy(L"liquid glass: drawing (field)");
        if (m_w < 2 || m_h < 2 || m_canvasW < 2) return;
        int pad = Pad();
        int surfaceW = static_cast<int>(std::ceil(m_canvasW)), needH = static_cast<int>(std::ceil(m_h)) + 2 * pad + 2;
        // Room for the shape to stretch (an opening, a page change) without a new surface every frame.
        if (!m_surface || surfaceW != m_surfaceW || needH > m_surfaceH || needH < m_surfaceH / 2) {
            m_surfaceW = surfaceW;
            m_surfaceH = static_cast<int>(std::ceil(m_h * 1.12f)) + 2 * pad + 2;
            m_surface = m_gpu.NewSurface(m_surfaceW, m_surfaceH);
            auto brush = m_gpu.Compositor().CreateSurfaceBrush(m_surface);
            brush.Stretch(wuc::CompositionStretch::None);
            brush.HorizontalAlignmentRatio(0);
            brush.VerticalAlignmentRatio(0);
            m_visual.Brush(brush);
            m_visual.Size({static_cast<float>(m_surfaceW), static_cast<float>(m_surfaceH)});
        }
        float top = std::floor(m_y);
        m_visual.Offset({0, top - pad, 0});
        auto scene = FieldScene();
        winrt::com_ptr<interop::ICompositionDrawingSurfaceInterop> drawing;
        if (FAILED(winrt::get_unknown(m_surface)->QueryInterface(interop::IID_ICompositionDrawingSurfaceInterop, drawing.put_void()))) return;
        winrt::com_ptr<ID2D1DeviceContext> dc;
        POINT offset{};
        if (FAILED(drawing->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), dc.put_void(), &offset))) return;
        dc->SetDpi(96, 96);
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        bool drawn = false;
        if (scene) {
            drawn = PaintField(dc.get(), offset.x + std::floor(m_x), static_cast<float>(offset.y + pad), scene.get());
        } else {
            // No wallpaper yet: a faint plain shape, as the classic glass shows then.
            winrt::com_ptr<ID2D1SolidColorBrush> plain;
            dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.22f), plain.put());
            float r = Radius(), x = offset.x + m_x, y = offset.y + pad + (m_y - top);
            dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + m_w, y + m_h), r, r), plain.get());
            drawn = true;
        }
        HRESULT hr = drawing->EndDraw();
        m_hasDrawnFrame = SUCCEEDED(hr) && drawn;
        if (!m_hasDrawnFrame) {
            // The field cannot draw here: the classic glass from now on.
            Log(L"Liquid glass: the glass field failed (%08X), classic glass instead", static_cast<unsigned>(hr));
            m_field = m_fieldSoft = nullptr;
            m_engine = GlassEngine::Classic;
            m_surface = nullptr;
            m_map = nullptr;
            m_tileHeight = -1;
            Redraw();
        }
    }

    // ---- the classic engine ------------------------------------------------------------
    // Builds what the classic glass needs for its size and points its
    // effects at the scene behind. False when there is nothing live to show.
    bool PrepareClassic() {
        int surfaceW = static_cast<int>(std::ceil(m_canvasW));
        int h = static_cast<int>(std::lround(m_h)), w = static_cast<int>(std::lround(m_w));
        if (h != m_tileHeight || std::fabs(ShadeBand() - m_shadeBand) > 1.5f) {  // (the shade follows the size)
            BuildTiles(h);
            BuildShadow(h);
            m_mapWidth = -1;
            m_shadowDirty = false;
        } else if (m_shadowDirty) {
            BuildShadow(h);
            m_shadowDirty = false;
        }
        if (!m_map) {
            auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            m_gpu.Dc()->CreateBitmap({static_cast<UINT32>(surfaceW), static_cast<UINT32>(h)}, nullptr, 0, &props, m_map.put());
            m_mapWidth = -1;
        }
        if (w != m_mapWidth && m_map) {
            ComposeMap(std::min(w, surfaceW));
            ComposeLight(std::min(w, surfaceW));
            m_mapWidth = w;
        }

        // What is behind the shelf, with the shelf's top-left at (0, 0): the
        // wallpaper, then the windows under it, back to front.
        ID2D1Bitmap1* wall = m_wallpaper.Bitmap();
        bool live = m_ready && wall && m_map;
        if (live) {
            auto* sdc = m_gpu.Dc();
            winrt::com_ptr<ID2D1CommandList> scene;
            live = SUCCEEDED(sdc->CreateCommandList(scene.put()));
            if (live) {
                // Drawn in screen coordinates, mapped onto the shelf as it really sits on screen.
                POINT wo = m_wallpaper.Origin();
                auto size = wall->GetPixelSize();
                float s = m_viewScale > 0 ? m_viewScale : 1.0f;
                sdc->SetTarget(scene.get());
                sdc->BeginDraw();
                sdc->SetTransform(D2D1::Matrix3x2F::Translation(-m_viewX, -m_viewY) * D2D1::Matrix3x2F::Scale(1 / s, 1 / s));
                sdc->DrawBitmap(wall, D2D1::RectF(static_cast<float>(wo.x), static_cast<float>(wo.y), static_cast<float>(wo.x + size.width),
                                                  static_cast<float>(wo.y + size.height)),
                                1.0f, D2D1_INTERPOLATION_MODE_LINEAR, nullptr);
                if (m_behind && !m_wallpaperOnly) m_behind->Draw(sdc, 0, 0);
                sdc->EndDraw();
                sdc->SetTarget(nullptr);
                scene->Close();
                m_bend->SetInput(0, scene.get());
                m_bend->SetInput(1, m_map.get());
                for (auto* bend : {m_bendRed.get(), m_bendBlue.get()}) {
                    if (!bend) continue;
                    bend->SetInput(0, scene.get());
                    bend->SetInput(1, m_map.get());
                }
                // The edge's scattering, once its mask is laid out for this width.
                bool scatter = m_scatterOver && m_scatterMap;
                if (scatter) m_scatterMask->SetInput(1, m_scatterMap.get());
                m_lively->SetInputEffect(0, scatter ? m_scatterOver.get() : m_soften.get());
            }
        }
        return live;
    }

    // The classic glass, the surface's (0, 0) at (sx, sy) of `dc`.
    void PaintClassic(ID2D1DeviceContext* dc, float sx, float sy, bool live) {
        int pad = Pad();
        D2D1_MATRIX_3X2_F before{};
        dc->GetTransform(&before);
        auto place = [&](float ox, float oy) { dc->SetTransform(D2D1::Matrix3x2F::Translation(ox + sx, oy + sy) * before); };
        DrawShadow(dc, place, pad);
        place(m_x, static_cast<float>(pad));
        float r = Radius();
        auto shape = D2D1::RoundedRect(D2D1::RectF(0, 0, m_w, m_h), r, r);
        winrt::com_ptr<ID2D1ImageBrush> glass, tint;
        if (live) {
            winrt::com_ptr<ID2D1Image> image;
            m_tone->GetOutput(image.put());
            dc->CreateImageBrush(image.get(), D2D1::ImageBrushProperties(D2D1::RectF(0, 0, m_w, m_h)), glass.put());
            if (m_rimTint && m_style.rimTint > 0) {
                winrt::com_ptr<ID2D1Image> bright;
                m_rimTint->GetOutput(bright.put());
                dc->CreateImageBrush(bright.get(), D2D1::ImageBrushProperties(D2D1::RectF(0, 0, m_w, m_h)), tint.put());
            }
        }
        if (glass) {
            dc->FillRoundedRectangle(shape, glass.get());
        } else {
            winrt::com_ptr<ID2D1SolidColorBrush> plain;
            dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.22f), plain.put());
            dc->FillRoundedRectangle(shape, plain.get());
        }
        if (m_view != 1 && m_view != 5) DrawLight(dc, r, tint.get());  // (the lab's lens-only views: no light)
        dc->SetTransform(before);
    }

    // Fits what is seen through into [lo, hi] (colours kept, only their range).
    void UpdateTone() {
        if (!m_ready) return;
        float a = m_hi - m_lo, b = m_lo;
        D2D1_MATRIX_5X4_F tone = D2D1::Matrix5x4F(a, 0, 0, 0, 0, a, 0, 0, 0, 0, a, 0, 0, 0, 0, 1, b, b, b, 0);
        m_tone->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, tone);
    }

    float Px(float dips) const { return dips * m_scale; }
    float Radius() const {
        if (m_style.radiusPercent > 0) return std::min(m_w, m_h) / 2 * std::clamp(m_style.radiusPercent, 1.0f, 100.0f) / 100;
        return std::min(Px(m_style.radius), m_h / 2);
    }
    int Pad() const { return static_cast<int>(std::ceil(3 * Px(m_style.shadowBlur) + Px(m_style.shadowOffset))) + 2; }
    int Cap() const { return static_cast<int>(std::ceil(std::max(Radius(), Px(m_style.bezel)))) + 1; }
    // The shade follows the glass's size: about 3.5% of its smaller side wide (5..16
    // dips), and lighter on narrow glass (a menu) than on a wide panel (Start).
    float ShadeBand() const { return std::clamp(std::min(m_w, m_h) * 0.035f, Px(5), Px(16)); }
    float ShadeScale() const {
        float t = std::clamp((std::min(m_w, m_h) / m_scale - 150) / 350, 0.0f, 1.0f);
        return 0.55f + 0.45f * t * t * (3 - 2 * t);
    }

    // Where a pixel of a rounded rectangle looks through to: inward from the
    // rim, strongest at the very edge and gone a bezel's width in. Encoded
    // for Direct2D's displacement map (red = x, green = y, 0.5 = no shift).
    static uint32_t Texel(float px, float py, float w, float h, float r, float bezel, float depth, bool mirror) {
        float cx = w / 2, cy = h / 2;
        float qx = std::fabs(px - cx) - (cx - r), qy = std::fabs(py - cy) - (cy - r);
        float sx = px < cx ? -1.0f : 1.0f, sy = py < cy ? -1.0f : 1.0f;
        float dist, nx, ny;  // distance inside the rim, outward normal
        if (qx > 0 && qy > 0) {
            float len = std::sqrt(qx * qx + qy * qy);
            dist = r - len;
            nx = sx * qx / len;
            ny = sy * qy / len;
        } else if (qx > qy) {
            dist = r - qx;
            nx = sx;
            ny = 0;
        } else {
            dist = r - qy;
            nx = 0;
            ny = sy;
        }
        float t = std::clamp(dist / bezel, 0.0f, 1.0f);
        float m = depth * EdgeBend(t);
        float dx = -nx * m, dy = -ny * m;
        if (mirror) dx = -dx;
        auto channel = [&](float d) { return static_cast<uint32_t>(std::lround(std::clamp(0.5f + d / (2 * depth), 0.0f, 1.0f) * 255)); };
        return 0xFF000000u | (channel(dx) << 16) | (channel(dy) << 8);
    }

    // How far light is bent at a share `t` of the bezel in from the rim (0..1,
    // 1 at its strongest): Snell's law (glass index 1.5) through a convex edge
    // of height (1 - (1 - t)^3)^(1/3). Between a squircle (^4: the bend only
    // a thin line at the rim) and a circle (^2: spread so evenly that it reads
    // as no edge at all): strongest just inside the rim, so the edge is seen,
    // then fading over the whole band into the clear middle.
    static float EdgeBend(float t) {
        static std::vector<float> const table = [] {
            constexpr int n = 256;
            std::vector<float> d(n + 1);
            auto height = [](float x) { return std::cbrt(std::max(0.0f, 1 - (1 - x) * (1 - x) * (1 - x))); };
            float most = 0;
            for (int i = 0; i <= n; i++) {
                float x = std::clamp(i / static_cast<float>(n), 0.002f, 0.998f), e = 0.001f;
                float slope = (height(std::min(1.0f, x + e)) - height(std::max(0.0f, x - e))) / (2 * e);
                float in = std::atan(std::fabs(slope)), out = std::asin(std::sin(in) / 1.5f);
                d[i] = height(x) * std::tan(in - out);
                most = std::max(most, d[i]);
            }
            for (auto& v : d) v /= std::max(most, 1e-6f);
            return d;
        }();
        float at = std::clamp(t, 0.0f, 1.0f) * (table.size() - 1);
        size_t i = static_cast<size_t>(at);
        if (i + 1 >= table.size()) return table.back();
        return table[i] + (table[i + 1] - table[i]) * (at - i);
    }

    // Light on the rim from a light source at the top left: strongest where
    // the edge faces the light, a softer glint where light leaves the far
    // edge, a faint glow all round; reaching `band` in from the rim, falling
    // off steeply. Plus `glow`: light caught in the whole bent band (`bezel`
    // wide), following how strongly it bends, brighter towards the light, so
    // the edge reads as thick glass even where nothing behind shows the bend.
    // Premultiplied white.
    // `opposite`: the far edge's light as a share of the lit edge's; the two
    // sides at right angles to the light keep only a trace (4%).
    static uint32_t LightTexel(float px, float py, float w, float h, float r, float band, float strength, bool mirror, bool shade = false,
                               float bezel = 0, float glow = 0, float opposite = 0.85f) {
        float cx = w / 2, cy = h / 2;
        float qx = std::fabs(px - cx) - (cx - r), qy = std::fabs(py - cy) - (cy - r);
        float sx = px < cx ? -1.0f : 1.0f, sy = py < cy ? -1.0f : 1.0f;
        float dist, nx, ny;
        if (qx > 0 && qy > 0) {
            float len = std::sqrt(qx * qx + qy * qy);
            dist = r - len;
            nx = sx * qx / len;
            ny = sy * qy / len;
        } else if (qx > qy) {
            dist = r - qx;
            nx = sx;
            ny = 0;
        } else {
            dist = r - qy;
            nx = 0;
            ny = sy;
        }
        if (mirror) nx = -nx;
        float u = dist / band;
        constexpr float lx = -0.70710678f, ly = -0.70710678f;  // towards the light: up and to the left, 45 degrees
        float facing = nx * lx + ny * ly;
        // Lit where the edge faces the light, and almost as much where light
        // leaves the glass at the far edge; a trace on the sides between.
        float lit = std::max(std::pow(std::max(0.0f, facing), 1.6f), opposite * std::pow(std::max(0.0f, -facing), 1.6f));
        if (!shade && bezel > 0 && dist >= 0 && (u < 1 || (glow > 0 && dist < bezel))) {
            float caught = glow > 0 && dist < bezel ? glow * EdgeBend(dist / bezel) * (0.3f + 0.7f * lit) : 0;
            float rim = u < 1 ? strength * std::pow(1 - u, 3.0f) * (0.04f + 0.96f * lit) : 0;
            float a = std::clamp(caught + rim, 0.0f, 1.0f);
            uint32_t v = static_cast<uint32_t>(std::lround(a * 255));
            return (v << 24) | (v << 16) | (v << 8) | v;
        }
        if (u >= 1 || dist < 0) return 0;
        if (shade) {
            // The glass's own shade, as under light from above: on both sides
            // and along the bottom, darkest right at the rim and fading quickly
            // inward, wrapping round the corners (a band further in read as a
            // smudge). A fine darker line follows the whole rim, faintest along
            // the top, where the bright rim light lies over it: on light things
            // the edge needs something darker to be seen.
            float side = std::fabs(nx), down = std::max(0.0f, ny);
            float s = std::clamp((std::max(down, 0.8f * side) - 0.05f) / 0.9f, 0.0f, 1.0f);
            float away = s * s * (3 - 2 * s);
            float body = std::pow(1 - u, 1.6f), line = std::exp(-dist / std::max(0.5f, 0.08f * band));
            float a = std::clamp(strength * (0.7f * away * body + 0.45f * (0.35f + 0.65f * away) * line), 0.0f, 1.0f);
            return static_cast<uint32_t>(std::lround(a * 255)) << 24;  // premultiplied black
        }
        float falloff = std::pow(1 - u, 3.0f);
        float key = std::pow(std::max(0.0f, facing), 1.6f), back = 0.3f * std::pow(std::max(0.0f, -facing), 2.0f);
        float a = std::clamp(strength * falloff * (0.12f + 0.88f * std::max(key, back)), 0.0f, 1.0f);
        uint32_t v = static_cast<uint32_t>(std::lround(a * 255));
        return (v << 24) | (v << 16) | (v << 8) | v;
    }

    // The map depends on the shelf's height only, except for its straight
    // middle, so it is built once as two end caps and one middle column.
    void BuildTiles(int h) {
        m_tileHeight = h;
        m_cap = Cap();
        int cap = m_cap;
        float r = Radius(), bezel = Px(m_style.bezel), depth = Px(m_style.depth);
        float w = static_cast<float>(4 * cap + 8);
        std::vector<uint32_t> left(cap * h), right(cap * h), middle(h);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < cap; x++) {
                left[y * cap + x] = Texel(x + 0.5f, y + 0.5f, w, static_cast<float>(h), r, bezel, depth, false);
                right[y * cap + (cap - 1 - x)] = Texel(x + 0.5f, y + 0.5f, w, static_cast<float>(h), r, bezel, depth, true);
            }
            middle[y] = Texel(cap + 0.5f, y + 0.5f, w, static_cast<float>(h), r, bezel, depth, false);
        }
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        auto make = [&](std::vector<uint32_t> const& pixels, int width, winrt::com_ptr<ID2D1Bitmap1>& out) {
            out = nullptr;
            m_gpu.Dc()->CreateBitmap({static_cast<UINT32>(width), static_cast<UINT32>(h)}, pixels.data(), width * 4, &props, out.put());
        };
        make(left, cap, m_leftTile);
        make(right, cap, m_rightTile);
        make(middle, 1, m_middleTile);
        // The rim light, in the same three pieces.
        float band = std::max(1.0f, Px(m_style.lightBand));
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < cap; x++) {
                left[y * cap + x] = LightTexel(x + 0.5f, y + 0.5f, w, static_cast<float>(h), r, band, m_style.specular * 1.3f, false, false, bezel, m_style.rimGlow * 1.3f,
                                               m_style.opposite);
                right[y * cap + (cap - 1 - x)] = LightTexel(x + 0.5f, y + 0.5f, w, static_cast<float>(h), r, band, m_style.specular * 1.3f, true, false, bezel,
                                                            m_style.rimGlow * 1.3f, m_style.opposite);
            }
            middle[y] = LightTexel(cap + 0.5f, y + 0.5f, w, static_cast<float>(h), r, band, m_style.specular * 1.3f, false, false, bezel, m_style.rimGlow * 1.3f,
                                   m_style.opposite);
        }
        make(left, cap, m_lightLeft);
        make(right, cap, m_lightRight);
        make(middle, 1, m_lightMiddle);
        // The scattering mask, in the same three pieces: (1 - t)^3 of the way
        // across the bezel, strongest at the rim, nothing in the middle.
        auto scatterTexel = [&](float px, float py, bool mirror) -> uint32_t {
            (void)mirror;  // symmetric
            float cx = w / 2, cy = static_cast<float>(h) / 2;
            float qx = std::fabs(px - cx) - (cx - r), qy = std::fabs(py - cy) - (cy - r);
            float dist = qx > 0 && qy > 0 ? r - std::sqrt(qx * qx + qy * qy) : r - std::max(qx, qy);
            if (dist < 0 || dist >= bezel) return 0;
            float t = 1 - dist / bezel;
            uint32_t v = static_cast<uint32_t>(std::lround(std::clamp(t * t * t, 0.0f, 1.0f) * 255));
            return (v << 24) | (v << 16) | (v << 8) | v;
        };
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < cap; x++) {
                left[y * cap + x] = scatterTexel(x + 0.5f, y + 0.5f, false);
                right[y * cap + (cap - 1 - x)] = scatterTexel(x + 0.5f, y + 0.5f, true);
            }
            middle[y] = scatterTexel(cap + 0.5f, y + 0.5f, false);
        }
        make(left, cap, m_scatterLeft);
        make(right, cap, m_scatterRight);
        make(middle, 1, m_scatterMiddle);
        m_scatterMap = nullptr;
        // The shade, in the same three pieces, reaching further in.
        // (Built at full strength; drawn as strong as the glass's lightness asks.)
        float shadeBand = ShadeBand();
        m_shadeBand = shadeBand;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < cap; x++) {
                left[y * cap + x] = LightTexel(x + 0.5f, y + 0.5f, w, static_cast<float>(h), r, shadeBand, 1.0f, false, true);
                right[y * cap + (cap - 1 - x)] = LightTexel(x + 0.5f, y + 0.5f, w, static_cast<float>(h), r, shadeBand, 1.0f, true, true);
            }
            middle[y] = LightTexel(cap + 0.5f, y + 0.5f, w, static_cast<float>(h), r, shadeBand, 1.0f, false, true);
        }
        make(left, cap, m_shadeLeft);
        make(right, cap, m_shadeRight);
        make(middle, 1, m_shadeMiddle);
        m_lightMap = nullptr;
        m_shadeMap = nullptr;
    }

    // The rim light and the edge shade for the shelf's width, from their pieces.
    void ComposeLight(int w) {
        if (!m_lightLeft) return;
        bool grow = m_lightMapWidth < w || !m_lightMap || !m_shadeMap || (m_scatterLeft && !m_scatterMap);
        if (grow) {
            m_lightMap = m_shadeMap = m_scatterMap = nullptr;
            m_lightMapWidth = 0;
        }
        if (!ComposeStrip(w, m_lightMap, m_lightLeft, m_lightMiddle, m_lightRight)) return;
        if (!ComposeStrip(w, m_shadeMap, m_shadeLeft, m_shadeMiddle, m_shadeRight)) return;
        if (m_scatterLeft && !ComposeStrip(w, m_scatterMap, m_scatterLeft, m_scatterMiddle, m_scatterRight)) m_scatterMap = nullptr;
        m_lightMapWidth = std::max(m_lightMapWidth, w);
        m_lightWidth = w;
    }

    bool ComposeStrip(int w, winrt::com_ptr<ID2D1Bitmap1>& target, winrt::com_ptr<ID2D1Bitmap1> const& leftTile,
                      winrt::com_ptr<ID2D1Bitmap1> const& middleTile, winrt::com_ptr<ID2D1Bitmap1> const& rightTile) {
        auto* dc = m_gpu.Dc();
        float h = static_cast<float>(m_tileHeight);
        if (!target) {
            auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            if (FAILED(dc->CreateBitmap({static_cast<UINT32>(w), static_cast<UINT32>(m_tileHeight)}, nullptr, 0, &props, target.put()))) return false;
        }
        int left = std::min(m_cap, w / 2), right = std::min(m_cap, w - left), middle = w - left - right;
        dc->SetTarget(target.get());
        dc->BeginDraw();
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        auto nearest = D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
        dc->DrawBitmap(leftTile.get(), D2D1::RectF(0, 0, static_cast<float>(left), h), 1, nearest, D2D1::RectF(0, 0, static_cast<float>(left), h));
        if (middle > 0) {
            dc->DrawBitmap(middleTile.get(), D2D1::RectF(static_cast<float>(left), 0, static_cast<float>(left + middle), h), 1, nearest,
                           D2D1::RectF(0, 0, 1, h));
        }
        dc->DrawBitmap(rightTile.get(), D2D1::RectF(static_cast<float>(w - right), 0, static_cast<float>(w), h), 1, nearest,
                       D2D1::RectF(static_cast<float>(m_cap - right), 0, static_cast<float>(m_cap), h));
        dc->EndDraw();
        dc->SetTarget(nullptr);
        return true;
    }

    void ComposeMap(int w) {
        auto* dc = m_gpu.Dc();
        float h = static_cast<float>(m_tileHeight);
        int left = std::min(m_cap, w / 2), right = std::min(m_cap, w - left), middle = w - left - right;
        dc->SetTarget(m_map.get());
        dc->BeginDraw();
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        dc->Clear(D2D1::ColorF(128 / 255.0f, 128 / 255.0f, 0, 1));
        auto nearest = D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
        dc->DrawBitmap(m_leftTile.get(), D2D1::RectF(0, 0, static_cast<float>(left), h), 1, nearest, D2D1::RectF(0, 0, static_cast<float>(left), h));
        if (middle > 0) {
            dc->DrawBitmap(m_middleTile.get(), D2D1::RectF(static_cast<float>(left), 0, static_cast<float>(left + middle), h), 1, nearest,
                           D2D1::RectF(0, 0, 1, h));
        }
        dc->DrawBitmap(m_rightTile.get(), D2D1::RectF(static_cast<float>(w - right), 0, static_cast<float>(w), h), 1, nearest,
                       D2D1::RectF(static_cast<float>(m_cap - right), 0, static_cast<float>(m_cap), h));
        dc->EndDraw();
        dc->SetTarget(nullptr);
    }

    // A soft shadow, blurred once into a tile and stretched in three slices.
    void BuildShadow(int h) {
        auto* dc = m_gpu.Dc();
        int pad = Pad(), inner = 2 * m_cap + 1;
        int tw = inner + 2 * pad, th = h + 2 * pad;
        m_shadowTile = nullptr;
        winrt::com_ptr<ID2D1CommandList> shape;
        if (FAILED(dc->CreateCommandList(shape.put()))) return;
        dc->SetTarget(shape.get());
        dc->BeginDraw();
        winrt::com_ptr<ID2D1SolidColorBrush> solid;
        dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), solid.put());
        float inset = Px(2), r = Radius(), drop = Px(m_style.shadowOffset);
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(pad + inset, pad + drop, pad + inner - inset, pad + h + drop - inset), r, r),
                                 solid.get());
        dc->EndDraw();
        shape->Close();
        winrt::com_ptr<ID2D1Effect> shadow;
        if (FAILED(dc->CreateEffect(interop::CLSID_Shadow, shadow.put()))) {
            dc->SetTarget(nullptr);
            return;
        }
        shadow->SetInput(0, shape.get());
        shadow->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, Px(m_style.shadowBlur));
        shadow->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1_VECTOR_4F{0.02f, 0.04f, 0.08f, m_style.shadowOpacity});
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(dc->CreateBitmap({static_cast<UINT32>(tw), static_cast<UINT32>(th)}, nullptr, 0, &props, m_shadowTile.put()))) {
            dc->SetTarget(nullptr);
            return;
        }
        dc->SetTarget(m_shadowTile.get());
        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        dc->DrawImage(shadow.get());
        dc->EndDraw();
        dc->SetTarget(nullptr);
    }

    template <typename Place>
    void DrawShadow(ID2D1DeviceContext* dc, Place&& place, int pad) {
        if (!m_shadowTile) return;
        float slice = static_cast<float>(pad + m_cap), th = static_cast<float>(m_tileHeight + 2 * pad), tw = 2 * slice + 1;
        float x = m_x - pad, w = m_w + 2 * pad;
        float middle = std::max(0.0f, w - 2 * slice);
        place(x, 0);
        auto linear = D2D1_INTERPOLATION_MODE_LINEAR;
        dc->DrawBitmap(m_shadowTile.get(), D2D1::RectF(0, 0, slice, th), 1, linear, D2D1::RectF(0, 0, slice, th));
        if (middle > 0) dc->DrawBitmap(m_shadowTile.get(), D2D1::RectF(slice, 0, slice + middle, th), 1, linear, D2D1::RectF(slice, 0, slice + 1, th));
        dc->DrawBitmap(m_shadowTile.get(), D2D1::RectF(slice + middle, 0, w, th), 1, linear, D2D1::RectF(tw - slice, 0, tw, th));
    }

    // Light on the glass: a crisp rim brightest at the top with glints at two
    // corners, the rim light map, the shade (dimmed glass), and the hairline
    // in the colours beneath (`tint`, clear glass mostly). No sheen: over
    // anything light it was only fog.
    void DrawLight(ID2D1DeviceContext* dc, float r, ID2D1Brush* tint) {
        if (!m_light.inner) MakeLight(dc, r);
        float d = m_depth, clear = 1 - d;
        float shadeOpacity = m_style.shadeDimmed * d * ShadeScale();
        float lightOpacity = m_style.lightClear + (m_style.lightDimmed - m_style.lightClear) * d;
        if (m_lightMap && m_shadeMap && m_lightWidth > 0) {
            float lw = static_cast<float>(m_lightWidth), lh = static_cast<float>(m_tileHeight);
            auto nearest = D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
            if (shadeOpacity > 0.003f) dc->DrawBitmap(m_shadeMap.get(), D2D1::RectF(0, 0, lw, lh), shadeOpacity, nearest, D2D1::RectF(0, 0, lw, lh));
            if (m_style.specular > 0) dc->DrawBitmap(m_lightMap.get(), D2D1::RectF(0, 0, lw, lh), lightOpacity, nearest, D2D1::RectF(0, 0, lw, lh));
        }
        float stroke = std::max(1.0f, Px(1.0f)), half = stroke / 2;
        auto rimShape = D2D1::RoundedRect(D2D1::RectF(half, half, m_w - half, m_h - half), r - half, r - half);
        // The white rim and glints: full on dimmed glass, softer on clear
        // glass, where the coloured hairline carries the edge.
        float white = 0.45f + 0.55f * d;
        m_light.rim->SetEndPoint({0, m_h});
        m_light.rim->SetOpacity(white);
        dc->DrawRoundedRectangle(rimShape, m_light.rim.get(), stroke);
        m_light.glintTop->SetCenter({r * 0.9f, 0});
        m_light.glintTop->SetOpacity(white);
        dc->DrawRoundedRectangle(rimShape, m_light.glintTop.get(), stroke * 1.3f);
        m_light.glintBottom->SetCenter({m_w - r * 0.9f, m_h});
        m_light.glintBottom->SetOpacity(white);
        dc->DrawRoundedRectangle(rimShape, m_light.glintBottom.get(), stroke * 1.3f);
        if (d > 0.01f) {  // the thin white inner edge: dimmed glass only (on clear glass it hazed the rim)
            float in = stroke + Px(1.0f);
            m_light.inner->SetOpacity(d);
            dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(in, in, m_w - in, m_h - in), std::max(0.0f, r - in), std::max(0.0f, r - in)),
                                     m_light.inner.get(), std::max(1.0f, Px(0.8f)));
        }
        // The hairline in the colours beneath, brightened: an iPhone's glass
        // edge, red over a red icon, pale over a pale page, faint over dark.
        if (tint) {
            tint->SetOpacity(m_style.rimTint * (0.35f + 0.65f * clear));
            dc->DrawRoundedRectangle(rimShape, tint, std::max(1.0f, Px(1.1f)));
        }
    }

    // The light's brushes, made once (only their ends move with the shelf).
    void MakeLight(ID2D1DeviceContext* dc, float r) {
        auto gradient = [&](std::initializer_list<std::pair<float, float>> stops) {
            std::vector<D2D1_GRADIENT_STOP> list;
            for (auto [at, alpha] : stops) list.push_back({at, D2D1::ColorF(1, 1, 1, alpha)});
            winrt::com_ptr<ID2D1GradientStopCollection> collection;
            winrt::check_hresult(dc->CreateGradientStopCollection(list.data(), static_cast<UINT32>(list.size()), collection.put()));
            return collection;
        };
        winrt::check_hresult(dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 1}), gradient({{0.0f, 0.05f}, {1.0f, 0.0f}}).get(),
                                                           m_light.sheen.put()));
        winrt::check_hresult(dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 1}),
                                                           gradient({{0.0f, 0.95f}, {0.14f, 0.40f}, {0.5f, 0.12f}, {0.84f, 0.16f}, {1.0f, 0.42f}}).get(),
                                                           m_light.rim.put()));
        winrt::check_hresult(dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({0, 0}, {0, 0}, r * 2.4f, r * 1.4f),
                                                           gradient({{0.0f, 0.42f}, {1.0f, 0.0f}}).get(), m_light.glintTop.put()));
        winrt::check_hresult(dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({0, 0}, {0, 0}, r * 2.4f, r * 1.4f),
                                                           gradient({{0.0f, 0.28f}, {1.0f, 0.0f}}).get(), m_light.glintBottom.put()));
        winrt::check_hresult(dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.07f), m_light.inner.put()));
    }

    struct {
        winrt::com_ptr<ID2D1LinearGradientBrush> sheen, rim;
        winrt::com_ptr<ID2D1RadialGradientBrush> glintTop, glintBottom;
        winrt::com_ptr<ID2D1SolidColorBrush> inner;
    } m_light;
    float m_lo = 0, m_hi = 1;  // the backdrop's brightness range, as asked by the backdrop
    bool m_runtimeBlur = false;  // SetBlur has set the softening (the Studio engine follows it too)
    float m_depth = 0;          // how much the glass dims what is behind (SetDepth): 0 the clear look, 1 the dimmed one
    float m_dispersion = 0;     // the colour fringe as built (before the look scales it)
    bool m_shadowDirty = false;
    float m_baseShadow = 0;
    bool m_wallpaperOnly = false;

    Gpu const& m_gpu;
    WallpaperSource const& m_wallpaper;
    BehindWindows const* m_behind;
    LiquidStyle m_style;
    float m_scale;
    GlassEngine m_engine;
    winrt::com_ptr<ID2D1Effect> m_field, m_fieldSoft;  // the glass field and the soft copy of the scene it mixes in
    int m_view = 0;
    bool m_offscreen = false;
    bool m_hasDrawnFrame = false;
    wuc::SpriteVisual m_visual{nullptr};
    wuc::CompositionDrawingSurface m_surface{nullptr};
    int m_surfaceW = 0, m_surfaceH = 0;
    float m_x = 0, m_y = 0, m_w = 0, m_h = 0, m_canvasW = 0;
    float m_viewScale = 1, m_viewX = 0, m_viewY = 0;
    POINT m_origin{};
    bool m_ready = false;
    winrt::com_ptr<ID2D1Effect> m_bend, m_soften, m_lively, m_tone;
    winrt::com_ptr<ID2D1Effect> m_bendRed, m_bendBlue, m_keepRed, m_keepGreen, m_keepBlue, m_joinRedGreen, m_joinAll;
    winrt::com_ptr<ID2D1Effect> m_scatter, m_scatterGain, m_scatterMask, m_scatterOver, m_rimTint;
    winrt::com_ptr<ID2D1Bitmap1> m_scatterLeft, m_scatterRight, m_scatterMiddle, m_scatterMap;
    winrt::com_ptr<ID2D1Bitmap1> m_leftTile, m_rightTile, m_middleTile, m_map, m_shadowTile;
    winrt::com_ptr<ID2D1Bitmap1> m_lightLeft, m_lightRight, m_lightMiddle, m_lightMap, m_shadeLeft, m_shadeRight, m_shadeMiddle, m_shadeMap;
    int m_lightMapWidth = 0, m_lightWidth = 0;
    float m_shadeBand = 0;  // the shade's width the tiles were built for (px)
    int m_tileHeight = -1, m_mapWidth = -1, m_cap = 0;
    bool m_reportedFailure = false;
};

}  // namespace ydesk
