// YDesk's adaptive material, after Apple's Liquid Glass ("regular" glass:
// it "blurs and adjusts the luminosity of background content to maintain
// legibility"). The glass itself is never tinted dark; instead, from what is
// actually behind a surface:
//  1. Read the backdrop where the surface will be: its average and its
//     brightest tenth (relative luminance), and how busy it is.
//  2. Fit the backdrop's brightness range into the glass: over a white page
//     the brightest parts come through as light grey, over a black one the
//     darkest lift a little so the glass still reads as a surface. Colours and
//     clarity stay; only the range narrows.
//  3. Frost only under the words (text_frost.h), more over busy backdrops
//     (detail behind text is what hurts reading most); the rest of the glass
//     stays crystal clear.
//  4. A soft dark halo behind the white text, stronger over bright or busy
//     backdrops; the drop shadow stronger over busy content, lighter over a
//     plain light page (Apple's adaptive shadow).
// Large surfaces read the backdrop once, as they open, and keep it (no
// flicker while in use). With Windows' "Transparency effects" off, high
// contrast or battery saver, surfaces are near-solid. In YDesk's settings,
// [glass] strength (percent, default 100) scales the adjustment and
// adaptive=0 turns it off.
#pragma once

#include "launchpad_material.h"
#include "log.h"
#include "strings.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace ydesk {

struct Backdrop {
    float mean = 0, bright = 0, busy = 0;  // relative luminance 0..1; bright: the 90th percentile; busy: standard deviation
    bool valid = false;
};

inline float SrgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
inline float RelativeLuminance(uint32_t bgra) {
    static const auto linear = [] {
        std::array<float, 256> values{};
        for (size_t i = 0; i < values.size(); ++i) values[i] = SrgbToLinear(static_cast<float>(i) / 255.0f);
        return values;
    }();
    float r = linear[(bgra >> 16) & 255], g = linear[(bgra >> 8) & 255], b = linear[bgra & 255];
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}
// WCAG contrast between two relative luminances.
inline float Contrast(float a, float b) { return (std::max(a, b) + 0.05f) / (std::min(a, b) + 0.05f); }

inline Backdrop AnalyzeBackdrop(void const* pixels, size_t pitch, int n) {
    std::vector<float> luminance(n * n);
    double sum = 0;
    for (int y = 0; y < n; ++y) {
        auto row = reinterpret_cast<uint32_t const*>(static_cast<unsigned char const*>(pixels) + y * pitch);
        for (int x = 0; x < n; ++x) sum += luminance[y * n + x] = RelativeLuminance(row[x]);
    }
    double detail = 0;
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
        float value = luminance[y * n + x];
        if (x + 1 < n) detail += std::fabs(value - luminance[y * n + x + 1]);
        if (y + 1 < n) detail += std::fabs(value - luminance[(y + 1) * n + x]);
    }
    auto percentile = luminance.begin() + (n * n * 9 / 10);
    std::nth_element(luminance.begin(), percentile, luminance.end());
    return {static_cast<float>(sum / (n * n)), *percentile, static_cast<float>(detail / (2.0 * n * (n - 1))), true};
}

// A 64 x 64 halftoned copy of the screen under `r`, taken while the surface
// is not on it; only these numbers are kept. "Busy" is fine detail: how much
// neighbouring samples differ (lines of text, pictures), which is what makes
// text on glass hard to read.
inline Backdrop ReadBackdropFromDc(HDC screen, RECT r) {
    constexpr int n = 64;
    Backdrop result;
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return result;
    if (!screen) return result;
    HDC dc = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), n, -n, 1, 32, BI_RGB};
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(dc, bmp);
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        if (StretchBlt(dc, 0, 0, n, n, screen, r.left, r.top, w, h, SRCCOPY)) {
            GdiFlush();
            result = AnalyzeBackdrop(bits, n * sizeof(uint32_t), n);
        }
        SelectObject(dc, old);
        DeleteObject(bmp);
    }
    DeleteDC(dc);
    return result;
}

inline Backdrop ReadBackdrop(RECT r) {
    HDC screen = GetDC(nullptr);
    auto result = ReadBackdropFromDc(screen, r);
    if (screen) ReleaseDC(nullptr, screen);
    return result;
}

// Kinds of glass, by what sits on them.
enum class Glass {
    Compact,  // small, a word or two (the dock's name label): stays clearest
    Regular,  // menus and the Desktop box: rows of text
    Tinted,   // text-heavy panels (Start): a little steadier
};

struct GlassProfile {
    float hiMin;      // over the brightest backdrops, white comes through as this (sRGB value)
    float lift;       // over the darkest, black comes through as this
    float frost;      // blur (dips) under the words over a calm backdrop
    float frostBusy;  // and how much more over a busy one
};
inline GlassProfile ProfileFor(Glass g) {
    switch (g) {
        // (Whites only a little greyed: the text halo carries legibility, and
        // a deeper grey fogged light glass into a flat sheet.)
        // Frost under words: lighter than before (2026-11-06 research G3: 1.5-3 dips
        // calm, up to ~5 busy), the glass field already softens reading panels a little.
        // (The classic engine keeps its own amounts: [glass] engine=classic is a true rollback.)
        case Glass::Compact: return ConfiguredGlassEngine() == GlassEngine::Classic ? GlassProfile{0.88f, 0.07f, 4.0f, 3.0f} : GlassProfile{0.88f, 0.07f, 2.5f, 2.0f};
        case Glass::Regular: return ConfiguredGlassEngine() == GlassEngine::Classic ? GlassProfile{0.84f, 0.08f, 5.0f, 4.0f} : GlassProfile{0.84f, 0.08f, 3.0f, 2.5f};
        case Glass::Tinted: return ConfiguredGlassEngine() == GlassEngine::Classic ? GlassProfile{0.82f, 0.08f, 5.0f, 5.0f} : GlassProfile{0.82f, 0.08f, 3.0f, 2.5f};
    }
    return {0.84f, 0.08f, 5.0f, 4.0f};
}

struct GlassLook {
    float lo = 0.02f, hi = 1;  // the backdrop's brightness range through the glass (LiquidGlass::SetAdaptive)
    float frost = 5;           // blur under the words (TextFrost), dips
    float shadow = 1;          // the drop shadow, as a share of the surface's own
    float halo = 0.22f;        // the soft dark glow behind white text (opacity)
    float depth = 0;           // how much the glass dims (0 clear .. 1 dimmed): LiquidGlass::SetDepth picks the look
    unsigned veil = 0;         // over the glass: clear, near-solid only when transparency is off
    float contrast = 21;       // white text against the brightest part of the backdrop, after fitting (for the log)
};

inline constexpr unsigned kVeilRgb = 0x1A1A1C;

// [glass] strength in percent (default 100): scales every adjustment.
inline float GlassStrength() {
    static float const strength = std::clamp(GetPrivateProfileIntW(L"glass", L"strength", 100, SettingsPath().c_str()) / 100.0f, 0.0f, 2.0f);
    return strength;
}

// [glass] adaptive=0 turns the adjustment off (clear glass as it is).
inline bool AdaptiveGlass() {
    static bool const on = GetPrivateProfileIntW(L"glass", L"adaptive", 1, SettingsPath().c_str()) != 0;
    return on;
}

// [glass] mode: the menu bar's glass button. Automatic reads the backdrop;
// Light treats every backdrop as dark (what is behind shows at full
// brightness, the lightest glass); Dark treats every backdrop as the
// brightest (whites come through as the profile's light grey, strongest text
// halo). Read each time a surface opens, so a change shows on the next open.
enum class GlassMode { Automatic = 0, Light = 1, Dark = 2 };
inline GlassMode DecodeGlassMode(int value) {
    return value == 1 ? GlassMode::Light : value == 2 ? GlassMode::Dark : GlassMode::Automatic;
}
inline GlassMode CurrentGlassMode() {
    return DecodeGlassMode(GetPrivateProfileIntW(L"glass", L"mode", 0, SettingsPath().c_str()));
}
// The two persistent bars use light glass while panels still adapt in Automatic.
inline constexpr GlassMode BarGlassMode(GlassMode global) {
    return global == GlassMode::Automatic ? GlassMode::Light : global;
}
// Bumped whenever the glass button changes the mode (always-shown glass, the
// dock, re-reads it then).
inline std::atomic<int>& GlassModeEpochRef() {
    static std::atomic<int> epoch{0};
    return epoch;
}
inline int GlassModeEpoch() { return GlassModeEpochRef().load(); }
inline void SetGlassMode(GlassMode mode) {
    wchar_t value[4];
    swprintf_s(value, L"%d", static_cast<int>(mode));
    WritePrivateProfileStringW(L"glass", L"mode", value, SettingsPath().c_str());
    ++GlassModeEpochRef();
    if (HWND dock = FindWindowW(L"YDeskDock", nullptr)) PostMessageW(dock, WM_APP + 3, 1, 0);  // Dock::kGlassMessage: read the new mode
}

inline float Smooth(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
inline float LinearToSrgb(float c) { return c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f; }

inline GlassLook SolveGlass(Glass kind, Backdrop const& b, GlassMode mode, bool trace = true) {
    GlassLook look;
    if (!LauncherGlassAllowed()) {  // reduced transparency, high contrast or remote session
        look.veil = 0xE6000000 | kVeilRgb;
        look.halo = 0;
        return look;
    }
    auto p = ProfileFor(kind);
    look.frost = p.frost;
    if (mode == GlassMode::Automatic && (!AdaptiveGlass() || !b.valid)) return look;
    float s = mode == GlassMode::Automatic ? GlassStrength() : 1.0f;
    float bright = b.valid ? LinearToSrgb(b.bright) : 0.0f, mean = b.valid ? LinearToSrgb(b.mean) : 0.5f;
    float busy = b.valid ? Smooth(0.012f, 0.05f, b.busy) : 0.0f;
    // How much the backdrop counts as light (0 dark .. 1 light): from its
    // brightest tenth, or as the glass button says.
    float light = Smooth(0.55f, 0.97f, bright), haloLight = Smooth(0.5f, 0.95f, bright);
    if (mode != GlassMode::Automatic) light = haloLight = mode == GlassMode::Dark ? 1.0f : 0.0f;
    look.hi = 1 - (1 - p.hiMin) * std::min(1.0f, s) * light;
    look.lo = 0.02f + (p.lift - 0.02f) * (1 - Smooth(0.06f, 0.28f, mean));
    look.frost = p.frost + p.frostBusy * busy * std::min(1.0f, s);
    look.halo = std::clamp(0.20f + (0.50f * haloLight + 0.12f * busy) * s, 0.20f, 0.78f);
    look.shadow = (0.85f + 0.55f * busy) * (light > 0.6f && busy < 0.3f ? 0.9f : 1.0f);
    look.contrast = Contrast(1.0f, SrgbToLinear(look.lo + (look.hi - look.lo) * bright));
    // Which look: how much this glass dims what is behind (0 clear .. 1
    // dimmed; the glass button's Light and Dark force it).
    look.depth = light;
    // On dimmed glass the frost behind words smudged the dark text of a page
    // into grey haze: much less of it there (the halo does the work).
    look.frost *= 1 - 0.4f * look.depth;
    if (BlackInk() && mode != GlassMode::Dark) {
        // Black words: a dark backdrop is raised instead of a bright one dimmed.
        float floorAt = 0.56f;
        look.lo = std::clamp((floorAt - mean) / std::max(0.05f, 1 - mean), 0.02f, floorAt);
        if (mode == GlassMode::Light) look.lo = std::max(look.lo, 0.40f);
        look.hi = 1;
        look.depth = 0;
    }
    static wchar_t const* const kModeNames[] = {L"auto", L"light", L"dark"};
    if (trace) Log(L"glass %d (%ls): backdrop bright %.2f mean %.2f detail %.3f -> range %.2f..%.2f, text frost %.1f, halo %.2f, shadow x%.2f, dimmed %.2f",
        static_cast<int>(kind), kModeNames[static_cast<int>(mode)], bright, mean, b.busy, look.lo, look.hi, look.frost, look.halo, look.shadow, look.depth);
    return look;
}
inline GlassLook SolveGlass(Glass kind, Backdrop const& b) {
    return SolveGlass(kind, b, CurrentGlassMode());
}

// Sets a veil brush's colour, fading to it (small surfaces that follow the
// backdrop) or at once (a surface that is just opening).
inline void SetVeil(wuc::CompositionColorBrush const& brush, unsigned argb, bool fade) {
    if (!fade) {
        brush.StopAnimation(L"Color");
        brush.Color(Argb(argb));
        return;
    }
    auto const& c = brush.Compositor();
    auto animation = c.CreateColorKeyFrameAnimation();
    animation.InsertKeyFrame(1.0f, Argb(argb), c.CreateCubicBezierEasingFunction({0.25f, 0.1f}, {0.25f, 1.0f}));
    animation.Duration(std::chrono::milliseconds(280));
    brush.StartAnimation(L"Color", animation);
}

}  // namespace ydesk
