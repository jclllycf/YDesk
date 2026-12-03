// "Studio glass": the optics of Liquid Glass Studio (github.com/iyinchao/
// liquid-glass-studio, its main pass at "step 9"), ported from GLSL to HLSL
// as a custom Direct2D effect, so YDesk's glass can look exactly like the
// web page the user tunes it in (user, 2026-11-07: "liquid-glass-studio就是…
// 最好的效果…ydesk的玻璃效果都能做成它的样式").
//
// The port keeps Studio's formulas and its control units (dips for its CSS
// pixels), so a preset exported from the web page ("Export Preset", JSON)
// drives this effect unchanged. What it does, per pixel:
//  - shape: a rounded rectangle whose corners are superellipses (Studio's
//    "roundness"); the normal is the distance field's gradient (central
//    differences), as in Studio, so its length is not exactly 1 at corners;
//  - refraction: Snell's law on a circular edge profile of the given
//    thickness: theta_i = asin((1 - d/T)^2), theta_t = asin(sin theta_i / n),
//    shift = tan(theta_i - theta_t) x distance x 1414.2 dips, inward. Unlike
//    YDesk's glass field this is NOT bounded: near the rim the picture folds
//    (a compressed mirror of what lies further in), which is Studio's look;
//  - dispersion: red bends (1 + 0.02 x dispersion) times as far, blue
//    (1 - 0.02 x dispersion), so the fringe grows with the bend;
//  - the sharp and the blurred scene mixed (all blurred when "blur edge");
//    Studio's shadow is part of its background, so it is refracted too;
//  - tint, a Fresnel rim mixed towards a lightened tint, and a glare on two
//    opposite diagonals whose colour is what lies beneath, lightened and made
//    more colourful in LCH;
//  - outside: Studio's shadow (exp falloff around the shape, offset), faded
//    out before the surface's edge.
// Studio's light strengths scale with the length of its normal, which on the
// web page depends on the canvas height (1414.2 / height in device pixels);
// here it is the value for Studio's default 600-dip window at the surface's
// own DPI, times [glass] studio_gain (percent, default 100).
//
// Studio's shader: MIT License, Copyright (c) 2024 Charles Yin. Its LCH
// functions come from Rachmanin0xFF/GLSL-Color-Functions (as Studio notes).
// See THIRD_PARTY_NOTICES.md.
#pragma once

#include "log.h"
#include "strings.h"

#include <d2d1_1.h>
#include <d2d1effectauthor.h>
#include <d3dcompiler.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <sstream>
#include <string>
#include <vector>

namespace ydesk {

// Studio's controls, in its own units (its defaults). Shape size and corner
// radius come from YDesk's surfaces; only the corner roundness is taken.
struct StudioPreset {
    float refThickness = 20;        // dips: the bent edge's width
    float refFactor = 1.4f;         // refractive index
    float refDistance = 0.05f;      // how far the edge looks in (x 1414.2 dips at the rim's full bend)
    float refDispersion = 7;        // the colour split, grows with the bend
    float refFresnelRange = 30;
    float refFresnelHardness = 20;  // percent
    float refFresnelFactor = 20;    // percent
    float glareRange = 30;
    float glareHardness = 20;       // percent
    float glareFactor = 90;         // percent
    float glareConvergence = 50;    // percent
    float glareOppositeFactor = 80; // percent
    float glareAngle = -45;         // degrees
    float blurRadius = 1;           // device pixels (Studio's kernel radius; sigma = radius / 3)
    bool blurEdge = true;
    float tint[4] = {255, 255, 255, 0};  // r, g, b (0..255), a (0..1)
    float shadowExpand = 25;        // dips
    float shadowFactor = 15;        // percent
    float shadowPosition[2] = {0, -10};  // dips, Studio's axes (y up)
    float shapeRoundness = 5;       // superellipse exponent of the corners
    float normalGain = 1.0f;        // times the default-window value, see above ([glass] studio_gain, percent)
    bool loaded = false;            // read from a file (else the defaults)
};

// A preset exported from Liquid Glass Studio: {"version":…,"controls":{…}}.
// Only numbers and booleans are read; anything missing keeps its default.
inline bool ReadStudioPreset(std::wstring const& path, StudioPreset& p) {
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    std::string text = ss.str();
    size_t controls = text.find("\"controls\"");
    if (controls == std::string::npos) return false;
    auto valueAfter = [&](size_t from, size_t to, char const* key, float& out) {
        std::string quoted = std::string("\"") + key + "\"";
        size_t at = text.find(quoted, from);
        if (at == std::string::npos || at >= to) return false;
        at = text.find(':', at + quoted.size());
        if (at == std::string::npos || at >= to) return false;
        at++;
        while (at < to && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r' || text[at] == '\n')) at++;
        if (text.compare(at, 4, "true") == 0) {
            out = 1;
            return true;
        }
        if (text.compare(at, 5, "false") == 0) {
            out = 0;
            return true;
        }
        char* end = nullptr;
        float v = std::strtof(text.c_str() + at, &end);
        if (end == text.c_str() + at || !std::isfinite(v)) return false;
        out = v;
        return true;
    };
    size_t all = text.size();
    auto read = [&](char const* key, float& out) { valueAfter(controls, all, key, out); };
    read("refThickness", p.refThickness);
    read("refFactor", p.refFactor);
    read("refDistance", p.refDistance);
    read("refDispersion", p.refDispersion);
    read("refFresnelRange", p.refFresnelRange);
    read("refFresnelHardness", p.refFresnelHardness);
    read("refFresnelFactor", p.refFresnelFactor);
    read("glareRange", p.glareRange);
    read("glareHardness", p.glareHardness);
    read("glareFactor", p.glareFactor);
    read("glareConvergence", p.glareConvergence);
    read("glareOppositeFactor", p.glareOppositeFactor);
    read("glareAngle", p.glareAngle);
    read("blurRadius", p.blurRadius);
    read("shadowExpand", p.shadowExpand);
    read("shadowFactor", p.shadowFactor);
    read("shapeRoundness", p.shapeRoundness);
    float edge = p.blurEdge ? 1.0f : 0.0f;
    read("blurEdge", edge);
    p.blurEdge = edge > 0.5f;
    // Objects: "tint": {"r":…,"g":…,"b":…,"a":…}, "shadowPosition": {"x":…,"y":…}.
    auto object = [&](char const* key, char const* const* names, float* out, int count) {
        std::string quoted = std::string("\"") + key + "\"";
        size_t at = text.find(quoted, controls);
        if (at == std::string::npos) return;
        size_t open = text.find('{', at), close = open == std::string::npos ? std::string::npos : text.find('}', open);
        if (close == std::string::npos) return;
        for (int i = 0; i < count; i++) valueAfter(open, close, names[i], out[i]);
    };
    static char const* const kRgba[] = {"r", "g", "b", "a"};
    static char const* const kXy[] = {"x", "y"};
    object("tint", kRgba, p.tint, 4);
    object("shadowPosition", kXy, p.shadowPosition, 2);
    // Studio's own limits, so a hand-edited file cannot break the shader.
    p.refThickness = std::clamp(p.refThickness, 1.0f, 80.0f);
    p.refFactor = std::clamp(p.refFactor, 1.0f, 4.0f);
    p.refDistance = std::clamp(p.refDistance, 0.0f, 0.2f);
    p.refDispersion = std::clamp(p.refDispersion, 0.0f, 50.0f);
    p.blurRadius = std::clamp(p.blurRadius, 0.0f, 200.0f);
    p.shapeRoundness = std::clamp(p.shapeRoundness, 2.0f, 7.0f);
    p.shadowExpand = std::clamp(p.shadowExpand, 2.0f, 100.0f);
    p.loaded = true;
    return true;
}

// The material lab can point at another preset (--preset).
inline std::wstring& StudioPresetOverride() {
    static std::wstring path;
    return path;
}

// Where the product's preset lives: [glass] studio_preset=<file>, else
// %LOCALAPPDATA%\YDesk\glass-studio.json (drop Studio's exported JSON there).
inline std::wstring StudioPresetPath() {
    if (!StudioPresetOverride().empty()) return StudioPresetOverride();
    wchar_t value[MAX_PATH]{};
    GetPrivateProfileStringW(L"glass", L"studio_preset", L"", value, MAX_PATH, SettingsPath().c_str());
    if (value[0]) return value;
    std::wstring settings = SettingsPath();
    size_t slash = settings.find_last_of(L"\\/");
    return (slash == std::wstring::npos ? std::wstring() : settings.substr(0, slash + 1)) + L"glass-studio.json";
}

// YDesk's material ([glass] material, Settings > Material; user, 2026-11-29: one material, one look everywhere):
// jelly_clear (果冻玻璃 · 清澈, default; old value "jelly"), jelly_volumetric (果冻玻璃 · 立体), frosted (磨砂玻璃),
// optical_liquid (光学玻璃: Claude's 2026-11-07 Studio port) or optical_soft (光学玻璃 · 柔雾: the same, softened).
// Read again at most every 400 ms, so a window that makes its glass again after a change (Settings) takes the new one.
// Moved on by whoever has just changed the material: the next read is not the cached one.
inline std::atomic<unsigned>& MaterialEpoch() { static std::atomic<unsigned> epoch{0}; return epoch; }
// A surface with a material of its own (an Apps collection: 缥缈, 琉璃) names it while it is made and drawn; null: the user's.
inline wchar_t const*& MaterialOverride() {
    static thread_local wchar_t const* name = nullptr;
    return name;
}
struct MaterialScope {
    explicit MaterialScope(wchar_t const* name) : before(MaterialOverride()) { if (name) MaterialOverride() = name; }
    ~MaterialScope() { MaterialOverride() = before; }
    MaterialScope(MaterialScope const&) = delete;
    wchar_t const* before;
};
inline std::wstring YDeskMaterial() {
    if (auto own = MaterialOverride()) return own;
    static thread_local std::wstring cached;
    static thread_local unsigned epoch = 0;
    static thread_local ULONGLONG readAt = 0;
    ULONGLONG now = GetTickCount64();
    if (unsigned e = MaterialEpoch().load(); e != epoch) { epoch = e; cached.clear(); }
    if (cached.empty() || now - readAt > 400) {
        wchar_t value[32]{};
        GetPrivateProfileStringW(L"glass", L"material", L"jelly_clear", value, 32, SettingsPath().c_str());
        std::wstring m = value;
        cached = m == L"jelly_volumetric" || m == L"frosted" || m == L"optical_liquid" || m == L"optical_bright" || m == L"optical_soft" ? m : L"jelly_clear";
        readAt = now;
    }
    return cached;
}
inline bool OpticalMaterial() { auto m = YDeskMaterial(); return m == L"optical_liquid" || m == L"optical_bright" || m == L"optical_soft"; }
// 光学玻璃 · 剔透: the same glass with Studio's own bright, wide edge light (光学玻璃 · 晶莹, optical_liquid, has a fine line).
inline bool BrightOpticalMaterial() { return YDeskMaterial() == L"optical_bright"; }
inline bool FrostedMaterial() { return YDeskMaterial() == L"frosted"; }

// The preset in use (the file read once at start; restart YDesk after changing it), with the material's variant.
inline StudioPreset const& ActiveStudioPreset() {
    static StudioPreset const base = [] {
        StudioPreset p;
        std::wstring path = StudioPresetPath();
        if (ReadStudioPreset(path, p)) Log(L"Studio glass: preset %ls", path.c_str());
        else Log(L"Studio glass: Studio's default controls (no preset at %ls)", path.c_str());
        int gain = GetPrivateProfileIntW(L"glass", L"studio_gain", 100, SettingsPath().c_str());
        p.normalGain = std::clamp(gain / 100.0f, 0.2f, 3.0f);
        // 光学玻璃 is Claude's 2026-11-07 Studio port as it was: Studio's own superellipse corners at each surface's radius.
        // 光学玻璃 · 柔雾: the same optics, the clear body softened (user, 2026-11-29: "把原本全透明的感觉换成模糊柔和").
        return p;
    }();
    // On YDesk's surfaces (many, close together, over windows) Studio's under-glass shadow read as a heavy dark ring
    // (user, 2026-11-29): a lighter, tighter one for both 光学玻璃 materials.
    static StudioPreset const clear = [] {
        StudioPreset p = base;
        if (!p.loaded) { p.shadowFactor = 6; p.shadowExpand = 14; p.shadowPosition[1] = -4; }
        return p;
    }();
    // 光学玻璃 · 柔雾: the same optics, the clear body softened into a light mist (blur and a faint white veil).
    static StudioPreset const soft = [] {
        StudioPreset p = clear;
        p.blurRadius = std::max(p.blurRadius, 18.0f);
        p.tint[0] = p.tint[1] = p.tint[2] = 255;
        p.tint[3] = std::max(p.tint[3], 0.10f);
        return p;
    }();
    return YDeskMaterial() == L"optical_soft" ? soft : clear;
}

// {9A2E4C71-3B5D-4E8F-A1C6-7D0B2E9F5A31} and its pixel shader.
inline constexpr GUID CLSID_YGlassStudio{0x9a2e4c71, 0x3b5d, 0x4e8f, {0xa1, 0xc6, 0x7d, 0x0b, 0x2e, 0x9f, 0x5a, 0x31}};
inline constexpr GUID GUID_YGlassStudioShader{0x9a2e4c72, 0x3b5d, 0x4e8f, {0xa1, 0xc6, 0x7d, 0x0b, 0x2e, 0x9f, 0x5a, 0x31}};

// Must match the shader's cbuffer. Lengths in dips unless said otherwise.
struct GlassStudioConstants {
    float shape[4] = {};    // width, height, corner radius, corner roundness (superellipse exponent)
    float refr[4] = {};     // thickness, refractive index, distance, dispersion
    float fresnel[4] = {};  // range, hardness (0..1), factor (0..1), normal gain
    float glare[4] = {};    // range, hardness (0..1), factor (0..1.2), convergence (0..1)
    float glare2[4] = {};   // opposite side (0..1), angle (radians), blur edge (1/0), view (0 glass, 1 lens map)
    float tint[4] = {};     // r, g, b (0..1), a (0..1)
    float shadow[4] = {};   // offset x, y (dips, y down), expand, factor (0..1)
    float frame[4] = {};    // the shape's sub-pixel origin x, y (px), px per dip, room around the shape (px)
};

inline char const kGlassStudioHlsl[] = R"HLSL(
Texture2D InputTexture0 : register(t0);
SamplerState InputSampler0 : register(s0);
Texture2D InputTexture1 : register(t1);
SamplerState InputSampler1 : register(s1);

cbuffer constants : register(b0) {
    float4 shape;
    float4 refr;
    float4 fresnel;
    float4 glare;
    float4 glare2;
    float4 tint;
    float4 shadow;
    float4 frame;
};

#define PI 3.14159265359

// ---- Studio's shape (lib/sdf.glsl): superellipse corners ----
float CornerSdf(float2 p, float r, float n) {
    p = abs(p);
    return pow(pow(p.x, n) + pow(p.y, n), 1.0 / n) - r;
}
float ShapeSdf(float2 p) {  // dips from the centre, < 0 inside
    float2 h = shape.xy * 0.5;
    float cr = shape.z;
    float2 d = abs(p) - h;
    if (d.x > -cr && d.y > -cr) {
        float2 c = sign(p) * (h - cr);
        return CornerSdf(p - c, cr, shape.w);
    }
    return min(max(d.x, d.y), 0.0) + length(max(d, 0.0));
}

// ---- Studio's colour helpers (lib/color.glsl), D65 ----
static const float3 kWhite = float3(0.95045592705, 1.0, 1.08905775076);
float Uncompand(float a) { return a > 0.04045 ? pow((a + 0.055) / 1.055, 2.4) : a / 12.92; }
float Compand(float a) { return a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 0.41666666666) - 0.055; }
float LabF(float x) { return x > 0.00885645167 ? pow(x, 0.333333333) : 7.78703703704 * x + 0.13793103448; }
float LabFInv(float x) { return x > 0.206897 ? x * x * x : 0.12841854934 * (x - 0.137931034); }
float3 SrgbToLch(float3 c) {
    float3 l = float3(Uncompand(c.r), Uncompand(c.g), Uncompand(c.b));
    float3 xyz = float3(dot(l, float3(0.4124, 0.3576, 0.1805)), dot(l, float3(0.2126, 0.7152, 0.0722)), dot(l, float3(0.0193, 0.1192, 0.9505)));
    float3 s = xyz / kWhite;
    float3 f = float3(LabF(s.x), LabF(s.y), LabF(s.z));
    float3 lab = float3(116.0 * f.y - 16.0, 500.0 * (f.x - f.y), 200.0 * (f.y - f.z));
    float chroma = sqrt(dot(lab.yz, lab.yz));
    float hue = chroma > 1e-5 ? atan2(lab.z, lab.y) * 57.2957795131 : 0.0;
    return float3(lab.x, chroma, hue);
}
float3 LchToSrgb(float3 lch) {
    float h = lch.z * 0.01745329251;
    float3 lab = float3(lch.x, lch.y * cos(h), lch.y * sin(h));
    float w = (lab.x + 16.0) / 116.0;
    float3 xyz = kWhite * float3(LabFInv(w + lab.y / 500.0), LabFInv(w), LabFInv(w - lab.z / 200.0));
    float3 l = float3(dot(xyz, float3(3.2406255, -1.537208, -0.4986286)), dot(xyz, float3(-0.9689307, 1.8757561, 0.0415175)),
                      dot(xyz, float3(0.0557101, -0.2040211, 1.0569959)));
    return float3(Compand(l.r), Compand(l.g), Compand(l.b));
}

// Snell's law on the edge's circular profile (Studio's edgeFactor).
float EdgeFactor(float dIn) {
    if (dIn >= refr.x) return 0.0;
    float x = 1.0 - dIn / refr.x;
    float ti = asin(clamp(x * x, -1.0, 1.0));
    float tt = asin(clamp(sin(ti) / refr.y, -1.0, 1.0));
    return -tan(tt - ti);
}
// Studio's shadow, part of what is behind the glass (and refracted with it).
float ShadowAt(float2 p) {
    float d = ShapeSdf(p - shadow.xy);
    return exp(-abs(d) / max(shadow.z, 0.01)) * 0.6 * shadow.w;
}
// Studio's light falloff from the rim: (1 - d / 1500 (500 / range)^2 + hardness)^5.
float RimFalloff(float dIn, float range, float hardness) {
    float r = 500.0 / max(range, 0.01);
    return saturate(pow(max(1.0 - dIn / 1500.0 * r * r + hardness, 0.0), 5.0));
}

float4 main(float4 pos : SV_POSITION, float4 scene : SCENE_POSITION, float4 uv0 : TEXCOORD0, float4 uv1 : TEXCOORD1) : SV_Target {
    float k = max(frame.z, 0.1);               // px per dip
    float2 px = scene.xy - frame.xy;           // px from the shape's top-left
    float2 p = px / k - shape.xy * 0.5;        // dips from its centre
    float sd = ShapeSdf(p);
    float aa = 1.0 / k;                        // one pixel each side
    float cover = 1.0 - smoothstep(-aa, aa, sd);

    // Outside: the shadow, faded to nothing before the surface ends.
    float2 past = max(max(-px, px - shape.xy * k), 0.0);
    float room = max(frame.w, 1.0);
    float shadowA = ShadowAt(p) * saturate((room - max(past.x, past.y)) / (0.5 * room));
    if (cover <= 0.0) return float4(0.0, 0.0, 0.0, shadowA);

    float dIn = -sd;
    float edge = EdgeFactor(dIn);
    float3 tintC = tint.rgb;
    float3 color;
    float view = glare2.w;
    if (edge <= 0.0) {
        float3 b = InputTexture1.Sample(InputSampler1, uv1.xy).rgb - ShadowAt(p);
        color = lerp(b, tintC, tint.a * 0.8);
        if (view > 0.5) color = float3(0.0, 0.0, 0.0);
    } else {
        // Studio's normal: the distance field's gradient (one pixel either side).
        float e = 1.0 / k;
        float2 grad = float2(ShapeSdf(p + float2(e, 0.0)) - ShapeSdf(p - float2(e, 0.0)),
                             ShapeSdf(p + float2(0.0, e)) - ShapeSdf(p - float2(0.0, e))) / (2.0 * e);
        float nl = length(grad) * fresnel.w;

        // Refraction, inward, per channel (dispersion grows with the bend).
        float2 shift = -grad * edge * refr.z * 1414.2135;  // dips
        float2 sR = shift * (1.0 + 0.02 * refr.w), sG = shift, sB = shift * (1.0 - 0.02 * refr.w);
        float mixRate = glare2.z > 0.5 ? 1.0 : dIn / refr.x;
        float3 sharp, soft;
        sharp.r = InputTexture0.Sample(InputSampler0, uv0.xy + sR * k * uv0.zw).r;
        sharp.g = InputTexture0.Sample(InputSampler0, uv0.xy + sG * k * uv0.zw).g;
        sharp.b = InputTexture0.Sample(InputSampler0, uv0.xy + sB * k * uv0.zw).b;
        soft.r = InputTexture1.Sample(InputSampler1, uv1.xy + sR * k * uv1.zw).r;
        soft.g = InputTexture1.Sample(InputSampler1, uv1.xy + sG * k * uv1.zw).g;
        soft.b = InputTexture1.Sample(InputSampler1, uv1.xy + sB * k * uv1.zw).b;
        float3 under = lerp(sharp, soft, mixRate) - float3(ShadowAt(p + sR), ShadowAt(p + sG), ShadowAt(p + sB));

        color = lerp(under, tintC, tint.a * 0.8);

        // Fresnel: towards the (lightened) tint, on the rim.
        float fr = RimFalloff(dIn, fresnel.x, fresnel.y);
        float3 fLch = SrgbToLch(lerp(float3(1.0, 1.0, 1.0), tintC, tint.a * 0.5));
        fLch.x = clamp(fLch.x + 20.0 * fr * fresnel.z, 0.0, 100.0);
        color = lerp(color, LchToSrgb(fLch), fr * fresnel.z * 0.7 * nl);

        // Glare: two opposite diagonals (angle in Studio's y-up frame), in the
        // colour beneath, lightened and made more colourful.
        float gg = RimFalloff(dIn, glare.x, glare.y);
        float ang = atan2(-grad.y, grad.x);
        if (ang < 0.0) ang += 2.0 * PI;
        float ga = (ang - PI / 4.0 + glare2.y) * 2.0;
        bool farSide = (ga > PI * 1.5 && ga < PI * 3.5) || ga < -PI * 0.5;
        float gaf = (0.5 + sin(ga) * 0.5) * (farSide ? 1.2 * glare2.x : 1.2) * glare.z;
        gaf = saturate(pow(max(gaf, 0.0), 0.1 + glare.w * 2.0));
        float3 gLch = SrgbToLch(saturate(lerp(under, tintC, tint.a * 0.5)));
        gLch.x = clamp(gLch.x + 150.0 * gaf * gg, 0.0, 120.0);
        gLch.y += 30.0 * gaf * gg * saturate(gLch.y / 30.0);  // (a grey has no hue of its own: adding colour to it made speckles)
        color = lerp(color, LchToSrgb(gLch), gaf * gg * nl);

        if (view > 0.5) color = float3(saturate(edge), saturate(fr * nl), saturate(gaf * gg * nl));
    }
    color = saturate(color);
    float a = cover + shadowA * (1.0 - cover);
    return float4(color * cover, a);
}
)HLSL";

// Compiled once with Windows' own HLSL compiler (d3dcompiler_47); empty if
// it cannot be (the glass field draws instead).
inline std::vector<BYTE> const& GlassStudioShader() {
    static std::vector<BYTE> const code = [] {
        std::vector<BYTE> out;
        HMODULE dll = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto compile = dll ? reinterpret_cast<pD3DCompile>(reinterpret_cast<void*>(GetProcAddress(dll, "D3DCompile"))) : nullptr;
        if (!compile) {
            Log(L"Studio glass: HLSL compiler unavailable");
            return out;
        }
        ID3DBlob* blob = nullptr;
        ID3DBlob* errors = nullptr;
        HRESULT hr = compile(kGlassStudioHlsl, sizeof(kGlassStudioHlsl) - 1, "glass_studio.hlsl", nullptr, nullptr, "main", "ps_4_0",
                             D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors);
        if (FAILED(hr) || !blob) {
            Log(L"Studio glass: shader did not compile (%08X) %hs", static_cast<unsigned>(hr),
                errors ? static_cast<char const*>(errors->GetBufferPointer()) : "");
        } else {
            auto const* bytes = static_cast<BYTE const*>(blob->GetBufferPointer());
            out.assign(bytes, bytes + blob->GetBufferSize());
        }
        if (blob) blob->Release();
        if (errors) errors->Release();
        return out;
    }();
    return code;
}

// The furthest a pixel samples from itself (px): the rim's full bend.
inline float StudioMaxShiftPx(GlassStudioConstants const& c) {
    float n = std::max(c.refr[1], 1.0001f);
    float rim = std::tan(1.5707963f - std::asin(std::min(1.0f / n, 1.0f)));  // tan(theta_i - theta_t) at theta_i = 90 degrees
    float slope = 1.3f;  // the gradient's length can exceed 1 a little at superellipse corners
    return rim * c.refr[2] * 1414.2135f * (1 + 0.02f * std::fabs(c.refr[3])) * slope * c.frame[2];
}

class GlassStudioEffect final : public ID2D1EffectImpl, public ID2D1DrawTransform {
public:
    static HRESULT CALLBACK Create(IUnknown** out) {
        if (!out) return E_POINTER;
        auto* effect = new (std::nothrow) GlassStudioEffect();
        if (!effect) return E_OUTOFMEMORY;
        *out = static_cast<ID2D1EffectImpl*>(effect);
        return S_OK;
    }
    static HRESULT CALLBACK SetConstants(IUnknown* effect, BYTE const* data, UINT32 size) {
        if (!effect || !data || size != sizeof(GlassStudioConstants)) return E_INVALIDARG;
        auto* self = static_cast<GlassStudioEffect*>(static_cast<ID2D1EffectImpl*>(effect));
        std::memcpy(&self->m_c, data, size);
        return S_OK;
    }
    static HRESULT CALLBACK GetConstants(IUnknown const* effect, BYTE* data, UINT32 size, UINT32* actual) {
        if (!effect) return E_INVALIDARG;
        auto const* self = static_cast<GlassStudioEffect const*>(static_cast<ID2D1EffectImpl const*>(effect));
        if (actual) *actual = sizeof(GlassStudioConstants);
        if (data) {
            if (size < sizeof(GlassStudioConstants)) return E_NOT_SUFFICIENT_BUFFER;
            std::memcpy(data, &self->m_c, sizeof(GlassStudioConstants));
        }
        return S_OK;
    }

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** out) noexcept override {
        if (!out) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(ID2D1EffectImpl)) {
            *out = static_cast<ID2D1EffectImpl*>(this);
        } else if (riid == __uuidof(ID2D1DrawTransform) || riid == __uuidof(ID2D1Transform) || riid == __uuidof(ID2D1TransformNode)) {
            *out = static_cast<ID2D1DrawTransform*>(this);
        } else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() noexcept override { return ++m_ref; }
    IFACEMETHODIMP_(ULONG) Release() noexcept override {
        ULONG left = --m_ref;
        if (!left) delete this;
        return left;
    }

    // ID2D1EffectImpl
    IFACEMETHODIMP Initialize(ID2D1EffectContext* context, ID2D1TransformGraph* graph) noexcept override {
        auto const& code = GlassStudioShader();
        if (code.empty()) return E_FAIL;
        HRESULT hr = context->LoadPixelShader(GUID_YGlassStudioShader, code.data(), static_cast<UINT32>(code.size()));
        if (FAILED(hr)) return hr;
        return graph->SetSingleTransformNode(static_cast<ID2D1DrawTransform*>(this));
    }
    IFACEMETHODIMP PrepareForRender(D2D1_CHANGE_TYPE) noexcept override {
        if (!m_info) return E_FAIL;
        return m_info->SetPixelShaderConstantBuffer(reinterpret_cast<BYTE const*>(&m_c), sizeof(m_c));
    }
    IFACEMETHODIMP SetGraph(ID2D1TransformGraph*) noexcept override { return E_NOTIMPL; }

    // ID2D1TransformNode / ID2D1Transform / ID2D1DrawTransform
    IFACEMETHODIMP_(UINT32) GetInputCount() const noexcept override { return 2; }
    IFACEMETHODIMP MapOutputRectToInputRects(D2D1_RECT_L const* output, D2D1_RECT_L* inputs, UINT32 count) const noexcept override {
        LONG m = static_cast<LONG>(std::ceil(StudioMaxShiftPx(m_c))) + 4;
        for (UINT32 i = 0; i < count; i++) inputs[i] = {output->left - m, output->top - m, output->right + m, output->bottom + m};
        return S_OK;
    }
    IFACEMETHODIMP MapInputRectsToOutputRect(D2D1_RECT_L const*, D2D1_RECT_L const*, UINT32, D2D1_RECT_L* output, D2D1_RECT_L* opaque) noexcept override {
        *output = Bounds();
        *opaque = {0, 0, 0, 0};
        return S_OK;
    }
    IFACEMETHODIMP MapInvalidRect(UINT32, D2D1_RECT_L, D2D1_RECT_L* output) const noexcept override {
        *output = Bounds();
        return S_OK;
    }
    IFACEMETHODIMP SetDrawInfo(ID2D1DrawInfo* info) noexcept override {
        if (m_info) m_info->Release();
        m_info = info;
        if (m_info) m_info->AddRef();
        return info->SetPixelShader(GUID_YGlassStudioShader, D2D1_PIXEL_OPTIONS_NONE);
    }

private:
    GlassStudioEffect() = default;
    ~GlassStudioEffect() {
        if (m_info) m_info->Release();
    }
    // The glass and its shadow, in the effect's pixels.
    D2D1_RECT_L Bounds() const {
        float pad = m_c.frame[3], k = m_c.frame[2];
        return {static_cast<LONG>(std::floor(m_c.frame[0] - pad)), static_cast<LONG>(std::floor(m_c.frame[1] - pad)),
                static_cast<LONG>(std::ceil(m_c.frame[0] + m_c.shape[0] * k + pad)), static_cast<LONG>(std::ceil(m_c.frame[1] + m_c.shape[1] * k + pad))};
    }

    std::atomic<ULONG> m_ref{1};
    ID2D1DrawInfo* m_info = nullptr;
    GlassStudioConstants m_c{};
};

// Registers the effect with YDesk's Direct2D factory (once). False if the
// shader or the registration fails: callers draw the glass field instead.
inline bool RegisterGlassStudio(ID2D1Factory1* factory, bool verifyFactory = false) {
    static ID2D1Factory1* registered = nullptr;
    static bool ok = false;
    if (!factory) return false;
    if (verifyFactory) {
        // The volume island can replace its compositor and receive a new
        // factory at the old address. Query the live factory in that path.
        winrt::com_ptr<ID2D1Properties> properties;
        if (SUCCEEDED(factory->GetEffectProperties(CLSID_YGlassStudio, properties.put()))) return true;
    } else if (registered == factory) return ok;
    if (!verifyFactory) {
        registered = factory;
        ok = false;
    }
    if (GlassStudioShader().empty()) return false;
    static wchar_t const kXml[] =
        L"<?xml version='1.0'?>"
        L"<Effect>"
        L"<Property name='DisplayName' type='string' value='YDesk studio glass'/>"
        L"<Property name='Author' type='string' value='YDesk'/>"
        L"<Property name='Category' type='string' value='Stylize'/>"
        L"<Property name='Description' type='string' value='Liquid Glass Studio optics'/>"
        L"<Inputs><Input name='Scene'/><Input name='Soft'/></Inputs>"
        L"<Property name='Constants' type='blob'><Property name='DisplayName' type='string' value='Constants'/></Property>"
        L"</Effect>";
    D2D1_PROPERTY_BINDING bindings[] = {{L"Constants", &GlassStudioEffect::SetConstants, &GlassStudioEffect::GetConstants}};
    HRESULT hr = factory->RegisterEffectFromString(CLSID_YGlassStudio, kXml, bindings, 1, &GlassStudioEffect::Create);
    if (FAILED(hr)) {
        Log(L"Studio glass: effect registration failed %08X", static_cast<unsigned>(hr));
        return false;
    }
    if (!verifyFactory) ok = true;
    return true;
}

}  // namespace ydesk
