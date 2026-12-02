// Frosted glass only where there are words. The glass itself stays crystal
// clear (the lens, its light and its shadow); under each piece of text a
// soft patch of that same glass is frosted, so whatever busy thing is behind
// (another window's text, a photo) melts away where the words are and stays
// sharp everywhere else. A patch is the text's own extent, feathered out over
// a few dips: it has no edge of its own and is invisible over calm
// backgrounds, where there is nothing to blur.
// Each patch is a composition sprite: the window's own content behind it
// (the glass), blurred, under a feathered mask. It follows its text (place
// and opacity) by expression, so text that moves or fades takes it along.
#pragma once

#include "glass.h"
#include "liquid_glass.h"
#include "log.h"

#include <cmath>
#include <map>
#include <vector>

namespace ydesk {

class TextFrost {
public:
    TextFrost(Gpu const& gpu, float scale) : m_gpu(gpu), m_scale(scale) {
        auto const& c = gpu.Compositor();
        m_amount = Px(5);
        try {
            m_factory = c.CreateEffectFactory(MakeGlassEffect(m_amount, 1.06f), std::vector<winrt::hstring>{L"Blur.BlurAmount"});
            m_backdrop = c.CreateBackdropBrush();
        } catch (winrt::hresult_error const& e) {
            Log(L"Text frost unavailable: %08X", static_cast<unsigned>(e.code()));
            m_factory = nullptr;
        }
    }

    // How far (dips) a patch reaches beyond its words; below 0 the engine's own (PadDips).
    void SetPad(float dips) { m_pad = dips; }

    // How frosted (blur, in pixels), for the patches made and to come.
    void SetAmount(float px) {
        m_amount = std::max(0.0f, px);
        for (auto& p : m_patches) p.blur.Properties().InsertScalar(L"Blur.BlurAmount", m_amount);
        for (auto& b : m_plain) b.Properties().InsertScalar(L"Blur.BlurAmount", m_amount);
    }

    // A frosted fill for a shape that holds text (a search field): the glass
    // behind, blurred as much as the patches. Clip the sprite to the shape.
    wuc::CompositionBrush Fill() {
        if (!m_factory) return m_gpu.Compositor().CreateColorBrush(Argb(0));
        auto blur = m_factory.CreateBrush();
        blur.SetSourceParameter(L"source", m_backdrop);
        blur.Properties().InsertScalar(L"Blur.BlurAmount", m_amount);
        m_plain.push_back(blur);
        return blur;
    }

    // Frosts the glass under `text` (once its brush and size are set; again
    // whenever its words change). The patch goes just under the text in its
    // parent, or at the bottom of `layer` (under hover plates and icons),
    // which must share the parent's coordinates. Without a parent or a layer
    // it waits for the next call.
    void Under(wuc::SpriteVisual const& text, wuc::ContainerVisual const& layer = nullptr) {
        if (!m_factory || !text) return;
        auto parent = text.Parent();
        if (!parent && !layer) return;
        winrt::Windows::Foundation::Numerics::float4 ink{};
        if (!InkOf(text, ink) || ink.z < 1 || ink.w < 1) {
            Remove(text);
            return;
        }
        auto const& c = m_gpu.Compositor();
        Patch* p = Find(text);
        if (!p) {
            Patch made;
            made.text = text;
            made.frost = c.CreateSpriteVisual();
            made.blur = m_factory.CreateBrush();
            made.blur.SetSourceParameter(L"source", m_backdrop);
            made.mask = c.CreateSurfaceBrush();
            made.mask.Stretch(wuc::CompositionStretch::Fill);
            auto masked = c.CreateMaskBrush();
            masked.Source(made.blur);
            masked.Mask(made.mask);
            made.frost.Brush(masked);
            made.follow = c.CreateExpressionAnimation(L"t.Offset + d");
            made.follow.SetReferenceParameter(L"t", text);
            auto fade = c.CreateExpressionAnimation(L"t.Opacity");
            fade.SetReferenceParameter(L"t", text);
            made.frost.StartAnimation(L"Opacity", fade);
            m_patches.push_back(std::move(made));
            p = &m_patches.back();
        }
        if (layer) {
            if (p->frost.Parent() != layer) {
                if (auto old = p->frost.Parent()) old.Children().Remove(p->frost);
                layer.Children().InsertAtBottom(p->frost);
            }
        } else if (p->frost.Parent() != parent) {
            if (auto old = p->frost.Parent()) old.Children().Remove(p->frost);
            parent.Children().InsertBelow(p->frost, text);
        }
        float pad = Px(m_pad >= 0 ? m_pad : PadDips());
        int w = static_cast<int>(std::ceil(ink.z + 2 * pad)), h = static_cast<int>(std::ceil(ink.w + 2 * pad));
        if (w != p->w || h != p->h) {
            p->w = w;
            p->h = h;
            p->mask.Surface(Mask(w, h, pad));
            p->frost.Size({static_cast<float>(w), static_cast<float>(h)});
        }
        p->follow.SetVector3Parameter(L"d", {std::round(ink.x - pad), std::round(ink.y - pad), 0});
        p->frost.StartAnimation(L"Offset", p->follow);
        p->blur.Properties().InsertScalar(L"Blur.BlurAmount", m_amount);
    }

    void Remove(wuc::SpriteVisual const& text) {
        for (size_t i = 0; i < m_patches.size(); i++) {
            if (m_patches[i].text != text) continue;
            Drop(m_patches[i]);
            m_patches.erase(m_patches.begin() + i);
            return;
        }
    }

    // Lets go of the patches whose text has been taken off the screen.
    void Prune() {
        for (size_t i = m_patches.size(); i-- > 0;) {
            if (m_patches[i].text.Parent()) continue;
            Drop(m_patches[i]);
            m_patches.erase(m_patches.begin() + i);
        }
    }

    // Every patch gone (the texts are about to be made again).
    void Reset() {
        for (auto& p : m_patches) Drop(p);
        m_patches.clear();
    }

private:
    // Dips the frost reaches beyond the words, fading out: 5 with the glass field
    // (9 merged dense rows into a fog band), 9 with the classic engine as before.
    static float PadDips() { return ConfiguredGlassEngine() == GlassEngine::Classic ? 9.0f : 5.0f; }

    struct Patch {
        wuc::SpriteVisual text{nullptr}, frost{nullptr};
        wuc::CompositionEffectBrush blur{nullptr};
        wuc::CompositionSurfaceBrush mask{nullptr};
        wuc::ExpressionAnimation follow{nullptr};
        int w = 0, h = 0;
    };

    float Px(float d) const { return d * m_scale; }

    Patch* Find(wuc::SpriteVisual const& text) {
        for (auto& p : m_patches) {
            if (p.text == text) return &p;
        }
        return nullptr;
    }

    static void Drop(Patch& p) {
        p.frost.StopAnimation(L"Offset");
        p.frost.StopAnimation(L"Opacity");
        if (auto parent = p.frost.Parent()) parent.Children().Remove(p.frost);
    }

    // The words' box in the text surface (see Gpu::MarkInk), else the whole sprite.
    static bool InkOf(wuc::SpriteVisual const& text, winrt::Windows::Foundation::Numerics::float4& ink) {
        auto brush = text.Brush().try_as<wuc::CompositionSurfaceBrush>();
        if (!brush || !brush.Surface()) return false;
        if (auto object = brush.Surface().try_as<wuc::CompositionObject>()) {
            if (object.Properties().TryGetVector4(L"ink", ink) == wuc::CompositionGetValueStatus::Succeeded) return true;
        }
        auto size = text.Size();
        ink = {0, 0, size.x, size.y};
        return true;
    }

    // White, opaque over the words' box (rounded into a capsule) and fading
    // smoothly to nothing `pad` beyond it. One per size, kept.
    wuc::CompositionDrawingSurface Mask(int w, int h, float pad) {
        uint64_t key = (static_cast<uint64_t>(w) << 32) | static_cast<uint32_t>(h);
        if (auto it = m_masks.find(key); it != m_masks.end()) return it->second;
        float grow = Px(1.5f), feather = std::max(1.0f, pad - grow);
        float l = pad - grow, t = pad - grow, r = w - pad + grow, b = h - pad + grow;
        float radius = std::max(0.0f, std::min(b - t, r - l) / 2);
        std::vector<uint32_t> pixels(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                float px = x + 0.5f, py = y + 0.5f;
                float cx = std::clamp(px, l + radius, std::max(l + radius, r - radius)), cy = std::clamp(py, t + radius, std::max(t + radius, b - radius));
                float d = std::sqrt((px - cx) * (px - cx) + (py - cy) * (py - cy)) - radius;
                float u = std::clamp(d / feather, 0.0f, 1.0f);
                float a = 1 - u * u * (3 - 2 * u);
                uint32_t v = static_cast<uint32_t>(std::lround(a * 255));
                pixels[static_cast<size_t>(y) * w + x] = (v << 24) | (v << 16) | (v << 8) | v;
            }
        }
        auto surface = m_gpu.NewSurface(w, h);
        m_gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
            auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            winrt::com_ptr<ID2D1Bitmap1> bitmap;
            if (SUCCEEDED(dc->CreateBitmap({static_cast<UINT32>(w), static_cast<UINT32>(h)}, pixels.data(), w * 4, &props, bitmap.put())))
                dc->DrawBitmap(bitmap.get(), D2D1::RectF(0, 0, static_cast<float>(w), static_cast<float>(h)));
        });
        if (m_masks.size() > 400) m_masks.clear();
        m_masks.emplace(key, surface);
        return surface;
    }

    Gpu const& m_gpu;
    float m_scale;
    float m_amount = 0;
    float m_pad = -1;  // SetPad
    wuc::CompositionEffectFactory m_factory{nullptr};
    wuc::CompositionBackdropBrush m_backdrop{nullptr};
    std::vector<Patch> m_patches;
    std::vector<wuc::CompositionEffectBrush> m_plain;
    std::map<uint64_t, wuc::CompositionDrawingSurface> m_masks;
};

}  // namespace ydesk
