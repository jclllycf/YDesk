// What Apps lies on: the live wallpaper through one wide, smooth blur, after the order macOS builds its materials in
// (sample at a quarter of the resolution, Gaussian, saturate, fit the brightness): the picture's colours stay, its shapes go.
//
// Measured on 2026-11-30 (2560x1600, RTX 4060, a wallpaper, sigma 45 px, against a float Gaussian at full resolution):
//   Gaussian at full resolution                58.6 dB  4.65 ms
//   Gaussian at 1/4 + cubic B-spline           57.6 dB  0.17 ms   (this)
//   dual Kawase, its best settings             50.6 dB  0.23 ms
//   one box                                    40.6 dB  3.05 ms
// An 8-bit picture this smooth shows bands (one value runs 9.5 px on average): the half-float passes are dithered once, at the
// very end, which leaves 2.0 px.
//
// No grey veil dims it: the brightness is fitted by a curve and the colour goes with it, so it never turns to fog. White stays
// under sRGB 0.46, where white words keep 4.5:1.
#pragma once

#include "adaptive_material.h"
#include "glass_field.h"
#include "wallpaper_source.h"

#include <future>

namespace ydesk {

// [apps] blur (dips, 0..80), saturation (percent), brightness (percent): read when Apps opens.
struct AppsTone {
    float blur = 30;          // dips, standard deviation
    float saturation = 1.55f;
    float lo = 0.025f;        // black comes through as this
    float cap = 0.56f;        // the brightness the curve approaches (white itself reaches about 0.46)
    float gain = 0.92f;       // the curve's slope in the dark: dark pictures keep theirs
    bool raise = false;       // black words: the same curve from the other end
};

inline AppsTone SolveAppsTone(GlassMode mode) {
    AppsTone t;
    auto read = [](wchar_t const* key, int otherwise, int from, int to) {
        return static_cast<float>(std::clamp(static_cast<int>(GetPrivateProfileIntW(L"apps", key, otherwise, SettingsPath().c_str())), from, to));
    };
    t.blur = read(L"blur", 30, 0, 80);
    t.saturation = read(L"saturation", 155, 50, 250) / 100;
    float brightness = read(L"brightness", 100, 50, 150) / 100;
    t.raise = BlackInk() && mode != GlassMode::Dark;
    if (mode == GlassMode::Light) { t.cap = 0.66f; t.gain = 1.0f; }
    if (mode == GlassMode::Dark) { t.cap = 0.42f; t.gain = 0.78f; }
    if (!t.raise) { t.cap = std::clamp(t.cap * brightness, 0.2f, 0.95f); t.gain *= std::min(1.0f, brightness); }
    return t;
}

// The curve, as the shader has it (tests read it here): encoded brightness in, encoded brightness out.
inline float AppsCurve(AppsTone const& t, float y) {
    if (t.raise) y = 1 - y;
    float room = std::max(t.cap - t.lo, 0.05f);
    float out = t.lo + room * (1 - std::exp(-t.gain * y / room));
    return t.raise ? 1 - out : out;
}

class AppsBackdrop {
public:
    AppsBackdrop(Gpu const& gpu, WallpaperSource const& wallpaper) : m_gpu(gpu), m_wallpaper(wallpaper), m_soft(gpu) {
        m_visual = gpu.Compositor().CreateSpriteVisual();
        m_visual.IsVisible(false);
        // Compiling takes some tens of ms: not on the UI thread, and done long before Apps first opens.
        m_compiled = std::async(std::launch::async, [] { return Compile(); }).share();
    }

    wuc::SpriteVisual Visual() const { return m_visual; }
    // The blurred picture itself, for the glass that lies on it (it must bend what is really behind it).
    WallpaperSource& Soft() { return m_soft; }
    bool Drawn() const { return m_drawn; }
    void SetTone(AppsTone const& tone) { m_tone = tone; }
    AppsTone const& Tone() const { return m_tone; }

    void Place(RECT screen, float scale) {
        m_screen = screen;
        m_scale = scale;
        m_visual.Size({static_cast<float>(screen.right - screen.left), static_cast<float>(screen.bottom - screen.top)});
    }

    // Draws it. `progress`: 0 the wallpaper as it is, only softened a little .. 1 the whole material (it arrives as Apps opens).
    bool Render(float progress) {
        Busy busy(L"apps: drawing the backdrop");
        PerfScope perf(L"AppsBackdrop::Render");
        auto* wall = m_wallpaper.Bitmap();
        int width = m_screen.right - m_screen.left, height = m_screen.bottom - m_screen.top;
        if (!wall || width < 8 || height < 8 || !EnsureDevice() || !EnsureTargets(width, height)) return false;
        winrt::com_ptr<IDXGISurface> dxgi;
        if (FAILED(wall->GetSurface(dxgi.put()))) return false;
        auto texture = dxgi.try_as<ID3D11Texture2D>();
        if (!texture) return false;
        if (texture.get() != m_wallTexture.get() || !m_wallView) {
            m_wallView = nullptr;
            m_wallTexture = texture;
            if (FAILED(m_gpu.D3D()->CreateShaderResourceView(texture.get(), nullptr, m_wallView.put()))) return false;
        }
        progress = std::clamp(progress, 0.0f, 1.0f);
        auto size = wall->GetPixelSize();
        auto origin = m_wallpaper.Origin();
        auto* c = m_gpu.Context();
        // The quarter's own box filter and the B-spline each blur a little already (variances 1.25 px and a third of 4 x 4 px).
        float sigmaPx = std::max(1.0f, m_tone.blur * m_scale * (0.3f + 0.7f * progress));
        float sigma = std::max(0.35f, std::sqrt(std::max(0.2f, sigmaPx * sigmaPx - 1.25f - 16.0f / 3)) / 4);

        Constants k{};
        k.uvScale[0] = static_cast<float>(width) / size.width;
        k.uvScale[1] = static_cast<float>(height) / size.height;
        k.uvOffset[0] = static_cast<float>(m_screen.left - origin.x) / size.width;
        k.uvOffset[1] = static_cast<float>(m_screen.top - origin.y) / size.height;
        k.texel[0] = 1.0f / size.width;
        k.texel[1] = 1.0f / size.height;
        // Only this screen's part of the picture: past its edge the nearest pixel counts, so nothing of another screen (or black) bleeds in.
        k.uvMin[0] = k.uvOffset[0] + 0.5f * k.texel[0];
        k.uvMin[1] = k.uvOffset[1] + 0.5f * k.texel[1];
        k.uvMax[0] = k.uvOffset[0] + k.uvScale[0] - 0.5f * k.texel[0];
        k.uvMax[1] = k.uvOffset[1] + k.uvScale[1] - 0.5f * k.texel[1];
        Pass(m_reduce.get(), m_wallView.get(), m_quarter[0], k);
        k = {};
        k.texel[0] = 1.0f / m_quarter[0].width;
        k.texel[1] = 1.0f / m_quarter[0].height;
        k.sigma = sigma;
        k.reach = std::ceil(sigma * 3);
        k.direction[0] = 1;
        Pass(m_gauss.get(), m_quarter[0].view.get(), m_quarter[1], k);
        k.direction[0] = 0;
        k.direction[1] = 1;
        Pass(m_gauss.get(), m_quarter[1].view.get(), m_quarter[0], k);
        k.tone[0] = m_tone.lo;
        k.tone[1] = m_tone.cap;
        k.tone[2] = m_tone.gain;
        k.tone[3] = m_tone.saturation;
        k.look[0] = progress;
        k.look[1] = m_tone.raise ? 1.0f : 0.0f;
        k.look[2] = m_tone.raise ? 0.0f : 0.10f;  // the corners a little deeper: the eye stays in the middle
        Pass(m_finish.get(), m_quarter[0].view.get(), m_full, k);
        Unbind();

        winrt::com_ptr<interop::ICompositionDrawingSurfaceInterop> drawing;
        if (FAILED(winrt::get_unknown(m_surface)->QueryInterface(interop::IID_ICompositionDrawingSurfaceInterop, drawing.put_void()))) return false;
        winrt::com_ptr<IDXGISurface> target;
        POINT at{};
        if (FAILED(drawing->BeginDraw(nullptr, __uuidof(IDXGISurface), target.put_void(), &at))) return false;
        if (auto to = target.try_as<ID3D11Texture2D>()) {
            D3D11_BOX box{0, 0, 0, static_cast<UINT>(width), static_cast<UINT>(height), 1};
            c->CopySubresourceRegion(to.get(), 0, at.x, at.y, 0, m_full.texture.get(), 0, &box);
        }
        if (FAILED(drawing->EndDraw())) return false;
        m_soft.UseStill(m_softBitmap, {m_screen.left, m_screen.top});  // (an open menu redraws its glass)
        m_drawn = true;
        m_visual.IsVisible(true);
        return true;
    }

    // Without it (no shader, reduced transparency) the glass on top still needs something to bend: the wallpaper as it is.
    void PassThrough() {
        Release();
        m_soft.UseStill(m_wallpaper.BitmapPtr(), m_wallpaper.Origin());
    }

    // Apps is closed: nothing of it stays on the GPU.
    void Release() {
        m_visual.IsVisible(false);
        m_visual.Brush(nullptr);
        m_drawn = false;
        m_soft.UseStill(nullptr, {});
        m_softBitmap = nullptr;
        m_surface = nullptr;
        m_full = {};
        m_quarter[0] = {};
        m_quarter[1] = {};
        m_wallView = nullptr;
        m_wallTexture = nullptr;
    }

private:
    struct Target {
        winrt::com_ptr<ID3D11Texture2D> texture;
        winrt::com_ptr<ID3D11ShaderResourceView> view;
        winrt::com_ptr<ID3D11RenderTargetView> target;
        UINT width = 0, height = 0;
    };
    struct Constants {
        float uvScale[2], uvOffset[2];
        float texel[2], sigma, reach;
        float direction[2], pad[2];
        float uvMin[2], uvMax[2];
        float tone[4];
        float look[4];
    };
    struct Code {
        std::vector<BYTE> vertex, reduce, gauss, finish;
        bool ok = false;
    };

    static constexpr char kHlsl[] = R"HLSL(
Texture2D source : register(t0);
SamplerState smooth : register(s0);
cbuffer K : register(b0) {
    float2 uvScale, uvOffset;
    float2 texel; float sigma, reach;
    float2 direction, pad;
    float2 uvMin, uvMax;
    float4 tone;   // lo, cap, gain, saturation
    float4 look;   // progress, raise, corners
};
struct V { float4 at : SV_POSITION; float2 uv : TEXCOORD0; };

V Vertex(uint i : SV_VertexID) {
    V o;
    o.uv = float2((i << 1) & 2, i & 2);
    o.at = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

// A quarter of the resolution, each pixel the mean of the sixteen it stands for (four bilinear taps): nothing shimmers.
float3 Wall(float2 uv) { return source.SampleLevel(smooth, clamp(uv, uvMin, uvMax), 0).rgb; }
float4 Reduce(V v) : SV_Target {
    float2 uv = uvOffset + v.uv * uvScale;
    float3 sum = Wall(uv + texel * float2(-1, -1)) + Wall(uv + texel * float2(1, -1)) +
                 Wall(uv + texel * float2(-1, 1)) + Wall(uv + texel * float2(1, 1));
    return float4(sum * 0.25, 1);
}

// One direction of the Gaussian, two pixels a tap.
float4 Gauss(V v) : SV_Target {
    float3 sum = source.SampleLevel(smooth, v.uv, 0).rgb;
    float weight = 1;
    int n = (int)reach;
    [loop] for (int i = 1; i <= n; i += 2) {
        float a = exp(-0.5 * i * i / (sigma * sigma)), b = exp(-0.5 * (i + 1) * (i + 1) / (sigma * sigma));
        float both = a + b;
        float2 off = direction * texel * (i + b / max(both, 1e-6));
        sum += both * (source.SampleLevel(smooth, v.uv + off, 0).rgb + source.SampleLevel(smooth, v.uv - off, 0).rgb);
        weight += 2 * both;
    }
    return float4(sum / weight, 1);
}

// Back to the screen's resolution with a cubic B-spline (four bilinear taps).
float3 Spline(float2 uv) {
    float2 p = uv / texel - 0.5, f = frac(p), b = floor(p);
    float2 w0 = (1 - f) * (1 - f) * (1 - f) / 6, w1 = (4 - 6 * f * f + 3 * f * f * f) / 6, w3 = f * f * f / 6, w2 = 1 - w0 - w1 - w3;
    float2 g0 = w0 + w1, g1 = w2 + w3;
    float2 h0 = (b - 0.5 + w1 / g0) * texel, h1 = (b + 1.5 + w3 / g1) * texel;
    return (source.SampleLevel(smooth, h0, 0).rgb * g0.x + source.SampleLevel(smooth, float2(h1.x, h0.y), 0).rgb * g1.x) * g0.y +
           (source.SampleLevel(smooth, float2(h0.x, h1.y), 0).rgb * g0.x + source.SampleLevel(smooth, h1, 0).rgb * g1.x) * g1.y;
}

float4 Finish(V v) : SV_Target {
    float3 plain = Spline(v.uv);
    float3 c = plain;
    float y = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = max(y + (c - y) * tone.w, 0);
    float room = max(tone.y - tone.x, 0.05);
    if (look.y > 0.5) {
        // Black words: raised from below, by the same curve.
        float dark = 1 - y;
        float share = room * (1 - exp(-tone.z * dark / room)) / max(dark, 1e-3);
        c = 1 - tone.x - (1 - c) * share;
    } else {
        float share = room * (1 - exp(-tone.z * y / room)) / max(y, 1e-3);
        c = tone.x + c * share;
        // A strong colour may not run past the brightness its words need: it pales towards its own grey instead of clipping.
        float grey = tone.x + y * share, peak = max(c.r, max(c.g, c.b)), most = min(1.0, tone.y + 0.22);
        if (peak > most && peak > grey + 1e-4) c = grey + (c - grey) * saturate((most - grey) / (peak - grey));
    }
    float2 d = (v.uv - 0.5) * float2(1.0, 0.9);
    c *= 1 - look.z * smoothstep(0.10, 0.52, dot(d, d));
    c = lerp(plain, c, look.x);
    // One 8-bit step of still noise (interleaved gradient): no bands in the smooth parts.
    float noise = frac(52.9829189 * frac(dot(v.at.xy, float2(0.06711056, 0.00583715)))) - 0.5;
    return float4(saturate(c + noise / 255.0), 1);
}
)HLSL";

    static Code Compile() {
        Code code;
        HMODULE dll = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto compile = dll ? reinterpret_cast<pD3DCompile>(reinterpret_cast<void*>(GetProcAddress(dll, "D3DCompile"))) : nullptr;
        if (!compile) return code;
        auto make = [&](char const* entry, char const* target, std::vector<BYTE>& out) {
            winrt::com_ptr<ID3DBlob> blob, errors;
            HRESULT hr = compile(kHlsl, sizeof(kHlsl) - 1, "apps_backdrop.hlsl", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, blob.put(), errors.put());
            if (FAILED(hr) || !blob) {
                Log(L"Apps backdrop: %hs did not compile (%08X) %hs", entry, static_cast<unsigned>(hr),
                    errors ? static_cast<char const*>(errors->GetBufferPointer()) : "");
                return false;
            }
            auto const* bytes = static_cast<BYTE const*>(blob->GetBufferPointer());
            out.assign(bytes, bytes + blob->GetBufferSize());
            return true;
        };
        code.ok = make("Vertex", "vs_4_0", code.vertex) && make("Reduce", "ps_4_0", code.reduce) && make("Gauss", "ps_4_0", code.gauss) &&
                  make("Finish", "ps_4_0", code.finish);
        return code;
    }

    bool EnsureDevice() {
        if (m_finish) return true;
        if (m_failed) return false;
        auto const& code = m_compiled.get();
        auto* d = m_gpu.D3D();
        D3D11_SAMPLER_DESC sampler{};
        sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.MaxLOD = D3D11_FLOAT32_MAX;
        D3D11_BUFFER_DESC buffer{sizeof(Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        m_failed = !code.ok || FAILED(d->CreateVertexShader(code.vertex.data(), code.vertex.size(), nullptr, m_vertex.put())) ||
                   FAILED(d->CreatePixelShader(code.reduce.data(), code.reduce.size(), nullptr, m_reduce.put())) ||
                   FAILED(d->CreatePixelShader(code.gauss.data(), code.gauss.size(), nullptr, m_gauss.put())) ||
                   FAILED(d->CreateSamplerState(&sampler, m_sampler.put())) || FAILED(d->CreateBuffer(&buffer, nullptr, m_constants.put())) ||
                   FAILED(d->CreatePixelShader(code.finish.data(), code.finish.size(), nullptr, m_finish.put()));
        if (m_failed) {
            m_finish = nullptr;
            Log(L"Apps backdrop unavailable: the plain blur draws");
        }
        return !m_failed;
    }

    bool Make(Target& t, UINT width, UINT height, DXGI_FORMAT format) {
        t = {};
        D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
        t.width = width;
        t.height = height;
        auto* d = m_gpu.D3D();
        return SUCCEEDED(d->CreateTexture2D(&desc, nullptr, t.texture.put())) && SUCCEEDED(d->CreateShaderResourceView(t.texture.get(), nullptr, t.view.put())) &&
               SUCCEEDED(d->CreateRenderTargetView(t.texture.get(), nullptr, t.target.put()));
    }

    bool EnsureTargets(int width, int height) {
        auto w = static_cast<UINT>(width), h = static_cast<UINT>(height);
        if (m_full.texture && m_surface && m_softBitmap && m_full.width == w && m_full.height == h) return true;
        UINT qw = std::max(2u, (w + 3) / 4), qh = std::max(2u, (h + 3) / 4);
        if (!Make(m_quarter[0], qw, qh, DXGI_FORMAT_R16G16B16A16_FLOAT) || !Make(m_quarter[1], qw, qh, DXGI_FORMAT_R16G16B16A16_FLOAT) ||
            !Make(m_full, w, h, DXGI_FORMAT_B8G8R8A8_UNORM) || !ShareSoft()) {
            Release();
            return false;
        }
        m_surface = m_gpu.NewSurface(width, height);
        auto brush = m_gpu.Compositor().CreateSurfaceBrush(m_surface);
        brush.Stretch(wuc::CompositionStretch::None);
        brush.HorizontalAlignmentRatio(0);
        brush.VerticalAlignmentRatio(0);
        m_visual.Brush(brush);
        return true;
    }

    bool ShareSoft() {
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        m_softBitmap = nullptr;
        return SUCCEEDED(m_gpu.Dc()->CreateBitmapFromDxgiSurface(m_full.texture.as<IDXGISurface>().get(), &props, m_softBitmap.put()));
    }

    void Pass(ID3D11PixelShader* shader, ID3D11ShaderResourceView* from, Target const& to, Constants const& k) {
        auto* c = m_gpu.Context();
        c->UpdateSubresource(m_constants.get(), 0, nullptr, &k, 0, 0);
        Unbind();
        ID3D11RenderTargetView* target = to.target.get();
        c->OMSetRenderTargets(1, &target, nullptr);
        D3D11_VIEWPORT view{0, 0, static_cast<float>(to.width), static_cast<float>(to.height), 0, 1};
        c->RSSetViewports(1, &view);
        c->RSSetState(nullptr);
        c->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        c->OMSetDepthStencilState(nullptr, 0);
        c->IASetInputLayout(nullptr);
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        c->VSSetShader(m_vertex.get(), nullptr, 0);
        c->GSSetShader(nullptr, nullptr, 0);
        c->PSSetShader(shader, nullptr, 0);
        ID3D11SamplerState* sampler = m_sampler.get();
        c->PSSetSamplers(0, 1, &sampler);
        ID3D11Buffer* constants = m_constants.get();
        c->PSSetConstantBuffers(0, 1, &constants);
        c->PSSetShaderResources(0, 1, &from);
        c->Draw(3, 0);
    }
    void Unbind() {
        ID3D11ShaderResourceView* none = nullptr;
        m_gpu.Context()->PSSetShaderResources(0, 1, &none);
        m_gpu.Context()->OMSetRenderTargets(0, nullptr, nullptr);
    }

    Gpu const& m_gpu;
    WallpaperSource const& m_wallpaper;
    WallpaperSource m_soft;  // never captures: it only hands the blurred picture to the glass
    AppsTone m_tone{};
    RECT m_screen{};
    winrt::com_ptr<ID2D1Bitmap1> m_softBitmap;
    float m_scale = 1;
    bool m_drawn = false, m_failed = false;
    wuc::SpriteVisual m_visual{nullptr};
    wuc::CompositionDrawingSurface m_surface{nullptr};
    Target m_quarter[2], m_full;
    winrt::com_ptr<ID3D11Texture2D> m_wallTexture;
    winrt::com_ptr<ID3D11ShaderResourceView> m_wallView;
    winrt::com_ptr<ID3D11VertexShader> m_vertex;
    winrt::com_ptr<ID3D11PixelShader> m_reduce, m_gauss, m_finish;
    winrt::com_ptr<ID3D11SamplerState> m_sampler;
    winrt::com_ptr<ID3D11Buffer> m_constants;
    std::shared_future<Code> m_compiled;
};

}  // namespace ydesk
