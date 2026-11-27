// "Glass field": YDesk's liquid glass as one custom Direct2D effect (an
// original HLSL pixel shader), replacing the stack of displacement maps,
// light tiles, rims and glints of the classic engine (research 2026-11-06,
// route A). Everything comes from one continuous shape, evaluated per pixel:
//  - a rounded-rectangle distance field (so the shape can change every frame:
//    squash and stretch, opening; nothing is rebuilt on the CPU);
//  - a bounded refraction: inside a band along the rim the background is
//    sampled from further in, by depth x (1 - t)^1.5; with depth <= ~0.53 band
//    the mapping never folds (its slope 1 - 1.5 depth/band stays >= 0.2), and it is
//    sampled in floating point (no 8-bit displacement map);
//  - one surface normal (with height) from the same profile, giving one light:
//    a Fresnel rim, a crisp hairline and a faint glow in the bent band, lit
//    from the top left and a little from the far side, plus a narrow darker
//    separation just inside the rim away from the light; highlights take a
//    little of the colour beneath and are mixed in (never added), so stacked
//    light cannot turn into a white frame;
//  - transmission: the sharp background with an optional, faint colour split
//    (dispersion, sub-pixel by default), a soft copy mixed in by role (a
//    clear dock, a softened reading panel) and a narrow edge scatter; the
//    legibility range and the dark appearance's dimming apply here only;
//  - an analytic soft shadow outside the shape.
// Inputs: 0 the scene behind the glass, 1 the same scene blurred; both in the
// effect's own pixel space, where (0, 0) is the drawing origin (the shader
// subtracts the sub-pixel origin it is given). The background is drawn
// for where the glass is on screen at this moment, so it never moves with
// the glass (no "picture glued to the panel").
#pragma once

#include "log.h"

#include <d2d1_1.h>
#include <d2d1effectauthor.h>
#include <d3dcompiler.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <new>
#include <vector>

namespace ydesk {

// {6B3C5E0A-8F41-4C2D-9E57-2A7D1B0C4F11} and its pixel shader.
inline constexpr GUID CLSID_YGlassField{0x6b3c5e0a, 0x8f41, 0x4c2d, {0x9e, 0x57, 0x2a, 0x7d, 0x1b, 0x0c, 0x4f, 0x11}};
inline constexpr GUID GUID_YGlassFieldShader{0x6b3c5e0b, 0x8f41, 0x4c2d, {0x9e, 0x57, 0x2a, 0x7d, 0x1b, 0x0c, 0x4f, 0x11}};

// All in pixels unless said otherwise; must match the shader's cbuffer.
struct GlassFieldConstants {
    float shape[4] = {};   // width, height, corner radius, lens band
    float lens[4] = {};    // depth (inward shift at the rim), profile exponent k, dispersion (shift per channel), edge scatter weight
    float optics[4] = {};  // centre soften mix (0..1), edge scatter width, saturation, transmission dim (0..1)
    float tone[4] = {};    // lo, hi (legibility range), hairline strength, rim light strength
    float light[4] = {};   // towards the light (x, y, unit), far side's share, glow in the band
    float shade[4] = {};   // separation strength, its distance in, its width, highlight hue share
    float shadow[4] = {};  // offset down, sigma, opacity, spread
    float misc[4] = {};    // view (0 glass, 1 transmission, 2 light, 3 lens map), edge antialias width, slope at the rim, output pad
    float origin[4] = {};  // sub-pixel origin (x, y), light rim width (0: the lens band), live transparent body
    float highlight[4] = {}; // transmission knee and slope above it (0 knee disables)
};

inline char const kGlassFieldHlsl[] = R"HLSL(
Texture2D InputTexture0 : register(t0);
SamplerState InputSampler0 : register(s0);
Texture2D InputTexture1 : register(t1);
SamplerState InputSampler1 : register(s1);

cbuffer constants : register(b0) {
    float4 shape;
    float4 lens;
    float4 optics;
    float4 tone;
    float4 light;
    float4 shade;
    float4 shadow;
    float4 misc;
    float4 origin;
    float4 highlight;
};

float sdRound(float2 p, float2 h, float r) {
    float2 q = abs(p) - h + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float erfApprox(float x) {
    float s = sign(x), a = abs(x);
    float t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    t *= t;
    return s - s / (t * t);
}

float4 main(float4 pos : SV_POSITION, float4 scene : SCENE_POSITION, float4 uv0 : TEXCOORD0, float4 uv1 : TEXCOORD1) : SV_Target {
    float2 p = scene.xy - origin.xy;
    float2 hs = shape.xy * 0.5;
    float2 local = p - hs;
    float r = min(shape.z, min(hs.x, hs.y));
    float d = sdRound(local, hs, r);
    float cover = saturate(0.5 - d / max(misc.y, 0.5));

    float sigma = max(shadow.y, 0.5);
    float ds = sdRound(local - float2(0.0, shadow.x), max(hs + shadow.w, 1.0), max(r + shadow.w, 0.0));
    float shadowA = shadow.z * 0.5 * (1.0 - erfApprox(ds / (sigma * 1.41421356)));
    if (cover <= 0.0) return float4(0.0, 0.0, 0.0, shadowA);

    // Distance in from the rim and the outward normal of the nearest edge
    // (continuous wherever the lens acts, as the band stays under the radius).
    float dist = max(-d, 0.0);
    float2 q = abs(local) - (hs - r);
    float2 n;
    if (q.x > 0.0 && q.y > 0.0) n = normalize(q);
    else if (q.x > q.y) n = float2(1.0, 0.0);
    else n = float2(0.0, 1.0);
    n *= float2(local.x < 0.0 ? -1.0 : 1.0, local.y < 0.0 ? -1.0 : 1.0);

    // Bounded refraction: sampled further in near the rim, nothing past the band.
    float band = max(shape.w, 1.0);
    float t = saturate(dist / band);
    float k = max(lens.y, 1.0);
    float f = pow(1.0 - t, k);
    float shift = lens.x * f;
    float disp = lens.z * f;
    float2 g = -n;
    float2 pG = g * shift, pR = g * max(shift - disp, 0.0), pB = g * (shift + disp);
    float3 sharp;
    sharp.r = InputTexture0.Sample(InputSampler0, uv0.xy + pR * uv0.zw).r;
    sharp.g = InputTexture0.Sample(InputSampler0, uv0.xy + pG * uv0.zw).g;
    sharp.b = InputTexture0.Sample(InputSampler0, uv0.xy + pB * uv0.zw).b;
    float3 soft = InputTexture1.Sample(InputSampler1, uv1.xy + pG * uv1.zw).rgb;

    // Transmission: what is behind, softened as the role asks and a little
    // more right at the rim; the legibility range; the dark look's dimming.
    float edgeW = lens.w * exp(-dist / max(optics.y, 0.5));
    float3 T = lerp(sharp, soft, saturate(optics.x + edgeW));
    float luma = dot(T, float3(0.2126, 0.7152, 0.0722));
    T = max(lerp(float3(luma, luma, luma), T, optics.z), 0.0);
    T = tone.x + (tone.y - tone.x) * T;
    T *= 1.0 - optics.w;
    if (highlight.x > 0.0) {
        float peak = max(T.r, max(T.g, T.b));
        float rolled = highlight.x + (peak - highlight.x) * highlight.y;
        if (peak > highlight.x) T *= rolled / peak;
    }
    float3 lensOnly = T;

    // One surface, steepest at the rim and flat past the band.
    float tl = origin.z > 0.0 ? saturate(dist / origin.z) : t;  // the light may sit on a narrower rim than the lens
    float slope = misc.z * (1.0 - tl);
    float3 N = normalize(float3(n * slope, 1.0));
    float fres = (1.0 - N.z) * (1.0 - N.z);
    float facing = dot(n, light.xy);
    float lit = max(pow(saturate(facing), 1.4), light.z * pow(saturate(-facing), 1.4));
    float rim = tone.w * fres * (0.12 + 0.88 * lit);
    float hair = tone.z * exp(-dist / 0.8) * (0.30 + 0.70 * lit);
    float glow = light.w * pow(1.0 - tl, 1.5) * (0.25 + 0.75 * lit);
    float R = min(rim + hair + glow, 0.7);

    // A narrow darker separation just inside the rim, away from the light.
    float away = saturate(0.30 + 0.70 * saturate(-facing) + 0.25 * saturate(n.y));
    float sx = (dist - shade.y) / max(shade.z, 0.3);
    float sep = shade.x * exp(-sx * sx) * away;
    if (origin.w > 0.5) {
        // Leave the original desktop visible through the centre. The same
        // field normal gives the rim its highlight and inner separation.
        float highlight = saturate(R * 1.4) * cover;
        float separation = saturate(sep * 2.15) * cover;
        float alpha = highlight + (1.0 - highlight) * separation;
        return float4(highlight, highlight, highlight, alpha + (1.0 - alpha) * shadowA);
    }
    T *= 1.0 - sep;

    // Highlights take a little of the colour beneath (its hue, not clipped to white).
    float mx = max(max(soft.r, soft.g), max(soft.b, 0.02));
    float mn = min(min(soft.r, soft.g), soft.b);
    float chroma = saturate((mx - mn) / mx) * saturate(mx * 3.0);
    float3 hl = lerp(float3(1.0, 1.0, 1.0), saturate(soft / mx), shade.w * chroma);
    float3 color = T * (1.0 - R) + hl * R;

    float view = misc.x;
    if (view > 0.5 && view < 1.5) color = T;
    else if (view > 1.5 && view < 2.5) color = 0.5 * (1.0 - R) * (1.0 - sep) + hl * R;
    else if (view > 2.5 && view < 3.5) color = float3(saturate(shift / max(lens.x, 0.001)), saturate(abs(disp) * 2.0), saturate(edgeW * 3.0));
    else if (view > 4.5) color = lensOnly;  // the refraction and transmission, no light, no separation

    float a = cover + shadowA * (1.0 - cover);
    return float4(color * cover, a);
}
)HLSL";

// The shader, compiled once with the system's HLSL compiler (d3dcompiler_47,
// part of Windows). Empty if it cannot be compiled (the classic engine is used).
inline std::vector<BYTE> const& GlassFieldShader() {
    static std::vector<BYTE> const code = [] {
        std::vector<BYTE> out;
        HMODULE dll = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto compile = dll ? reinterpret_cast<pD3DCompile>(reinterpret_cast<void*>(GetProcAddress(dll, "D3DCompile"))) : nullptr;
        if (!compile) {
            Log(L"Glass field: HLSL compiler unavailable");
            return out;
        }
        ID3DBlob* blob = nullptr;
        ID3DBlob* errors = nullptr;
        HRESULT hr = compile(kGlassFieldHlsl, sizeof(kGlassFieldHlsl) - 1, "glass_field.hlsl", nullptr, nullptr, "main", "ps_4_0",
                             D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors);
        if (FAILED(hr) || !blob) {
            Log(L"Glass field: shader did not compile (%08X) %hs", static_cast<unsigned>(hr),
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

class GlassFieldEffect final : public ID2D1EffectImpl, public ID2D1DrawTransform {
public:
    static HRESULT CALLBACK Create(IUnknown** out) {
        if (!out) return E_POINTER;
        auto* effect = new (std::nothrow) GlassFieldEffect();
        if (!effect) return E_OUTOFMEMORY;
        *out = static_cast<ID2D1EffectImpl*>(effect);
        return S_OK;
    }
    static HRESULT CALLBACK SetConstants(IUnknown* effect, BYTE const* data, UINT32 size) {
        if (!effect || !data || size != sizeof(GlassFieldConstants)) return E_INVALIDARG;
        auto* self = static_cast<GlassFieldEffect*>(static_cast<ID2D1EffectImpl*>(effect));
        std::memcpy(&self->m_c, data, size);
        return S_OK;
    }
    static HRESULT CALLBACK GetConstants(IUnknown const* effect, BYTE* data, UINT32 size, UINT32* actual) {
        if (!effect) return E_INVALIDARG;
        auto const* self = static_cast<GlassFieldEffect const*>(static_cast<ID2D1EffectImpl const*>(effect));
        if (actual) *actual = sizeof(GlassFieldConstants);
        if (data) {
            if (size < sizeof(GlassFieldConstants)) return E_NOT_SUFFICIENT_BUFFER;
            std::memcpy(data, &self->m_c, sizeof(GlassFieldConstants));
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
        auto const& code = GlassFieldShader();
        if (code.empty()) return E_FAIL;
        HRESULT hr = context->LoadPixelShader(GUID_YGlassFieldShader, code.data(), static_cast<UINT32>(code.size()));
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
        LONG m = static_cast<LONG>(std::ceil(std::fabs(m_c.lens[0]) + std::fabs(m_c.lens[2]) + 4));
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
        return info->SetPixelShader(GUID_YGlassFieldShader, D2D1_PIXEL_OPTIONS_NONE);
    }

private:
    GlassFieldEffect() = default;
    ~GlassFieldEffect() {
        if (m_info) m_info->Release();
    }
    // The glass and its shadow, in the effect's pixels.
    D2D1_RECT_L Bounds() const {
        float pad = m_c.misc[3];
        return {static_cast<LONG>(std::floor(m_c.origin[0] - pad)), static_cast<LONG>(std::floor(m_c.origin[1] - pad)),
                static_cast<LONG>(std::ceil(m_c.origin[0] + m_c.shape[0] + pad)), static_cast<LONG>(std::ceil(m_c.origin[1] + m_c.shape[1] + pad))};
    }

    std::atomic<ULONG> m_ref{1};
    ID2D1DrawInfo* m_info = nullptr;
    GlassFieldConstants m_c{};
};

// Registers the effect with YDesk's Direct2D factory (once). False if the
// shader or the registration fails: callers keep the classic engine.
inline bool RegisterGlassField(ID2D1Factory1* factory) {
    if (!factory) return false;
    // The effect belongs to the live factory. A replacement factory can
    // reuse the address of a destroyed one, including across input views.
    winrt::com_ptr<ID2D1Properties> properties;
    if (SUCCEEDED(factory->GetEffectProperties(CLSID_YGlassField, properties.put()))) return true;
    if (GlassFieldShader().empty()) return false;
    static wchar_t const kXml[] =
        L"<?xml version='1.0'?>"
        L"<Effect>"
        L"<Property name='DisplayName' type='string' value='YDesk glass field'/>"
        L"<Property name='Author' type='string' value='YDesk'/>"
        L"<Property name='Category' type='string' value='Stylize'/>"
        L"<Property name='Description' type='string' value='Continuous liquid glass'/>"
        L"<Inputs><Input name='Scene'/><Input name='Soft'/></Inputs>"
        L"<Property name='Constants' type='blob'><Property name='DisplayName' type='string' value='Constants'/></Property>"
        L"</Effect>";
    D2D1_PROPERTY_BINDING bindings[] = {{L"Constants", &GlassFieldEffect::SetConstants, &GlassFieldEffect::GetConstants}};
    HRESULT hr = factory->RegisterEffectFromString(CLSID_YGlassField, kXml, bindings, 1, &GlassFieldEffect::Create);
    if (FAILED(hr)) {
        Log(L"Glass field: effect registration failed %08X", static_cast<unsigned>(hr));
        return false;
    }
    return true;
}

}  // namespace ydesk
