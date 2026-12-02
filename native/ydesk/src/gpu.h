// Shared GPU objects: one D3D11 device, Direct2D/DirectWrite/WIC for drawing
// icons and text into composition surfaces, and the composition graphics
// device that every surface (wallpaper glass, icons, labels) comes from.
#pragma once

#include "interop.h"
#include "strings.h"

#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <d3d11.h>
#include <dwrite.h>
#include <dxgi.h>
#include <wincodec.h>

#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.UI.Composition.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace ydesk {

namespace wuc = winrt::Windows::UI::Composition;

class Gpu {
public:
    explicit Gpu(wuc::Compositor const& compositor) : m_compositor(compositor) {
        winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                               nullptr, 0, D3D11_SDK_VERSION, m_d3d.put(), nullptr, m_context.put()));
        auto dxgi = m_d3d.as<IDXGIDevice>();
        winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, m_d2dFactory.put_void()));
        winrt::check_hresult(m_d2dFactory->CreateDevice(dxgi.get(), m_d2d.put()));
        winrt::check_hresult(m_d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, m_dc.put()));
        winrt::com_ptr<interop::ICompositorInterop> compositorInterop;
        winrt::check_hresult(winrt::get_unknown(compositor)->QueryInterface(interop::IID_ICompositorInterop, compositorInterop.put_void()));
        winrt::check_hresult(compositorInterop->CreateGraphicsDevice(m_d2d.get(), winrt::put_abi(m_graphics)));
        winrt::com_ptr<IInspectable> device;
        winrt::check_hresult(interop::CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), device.put()));
        m_device = device.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
        winrt::check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(m_dwrite.put())));
        winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(m_wic.put())));
    }

    wuc::Compositor const& Compositor() const { return m_compositor; }
    wuc::CompositionGraphicsDevice const& Graphics() const { return m_graphics; }
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice const& Device() const { return m_device; }
    ID3D11DeviceContext* Context() const { return m_context.get(); }
    ID3D11Device* D3D() const { return m_d3d.get(); }
    ID2D1Factory1* D2DFactory() const { return m_d2dFactory.get(); }
    ID2D1Device* D2DDevice() const { return m_d2d.get(); }
    // YDesk's own Direct2D context: bitmaps and effects made here can be drawn
    // into any composition surface (they share the one Direct2D device).
    ID2D1DeviceContext* Dc() const { return m_dc.get(); }
    IDWriteFactory* DWrite() const { return m_dwrite.get(); }
    IWICImagingFactory* Wic() const { return m_wic.get(); }

    wuc::CompositionDrawingSurface NewSurface(int width, int height) const {
        return m_graphics.CreateDrawingSurface2({width, height},
                                                winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                                                winrt::Windows::Graphics::DirectX::DirectXAlphaMode::Premultiplied);
    }

    // Runs draw(dc) on the whole surface in pixel units, cleared to transparent.
    template <typename Draw>
    void Paint(wuc::CompositionDrawingSurface const& surface, Draw&& draw) const {
        winrt::com_ptr<interop::ICompositionDrawingSurfaceInterop> drawing;
        winrt::check_hresult(winrt::get_unknown(surface)->QueryInterface(interop::IID_ICompositionDrawingSurfaceInterop, drawing.put_void()));
        winrt::com_ptr<ID2D1DeviceContext> dc;
        POINT offset{};
        if (FAILED(drawing->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), dc.put_void(), &offset))) return;
        dc->SetDpi(96, 96);
        dc->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(offset.x), static_cast<float>(offset.y)));
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        draw(dc.get());
        drawing->EndDraw();
    }

    // A 32-bit HBITMAP with alpha (as the shell hands out icons) as a surface.
    // `plated`: a small (old-style) icon, set on a soft squircle plate of
    // white glass at about 60% size, so it sits with the large app icons.
    // `darkPlate`: for a pale glyph (white logo), a smoky plate instead of the white one.
    // `glyphShare`: the glyph's size on the plate (0.6 for old small icons, more for full art).
    wuc::CompositionDrawingSurface SurfaceFromBitmap(HBITMAP bitmap, int size, bool plated = false, bool darkPlate = false, float glyphShare = 0.6f,
                                                  RECT const* art = nullptr, float artInset = 0, bool roundArt = false) const {
        // art: the part of the picture that is drawn, as large as it fits; roundArt: a plain square, given the plates' corners.
        auto surface = NewSurface(size, size);
        winrt::com_ptr<IWICBitmap> wic;
        if (FAILED(m_wic->CreateBitmapFromHBITMAP(bitmap, nullptr, WICBitmapUsePremultipliedAlpha, wic.put()))) return surface;
        winrt::com_ptr<IWICFormatConverter> converter;
        m_wic->CreateFormatConverter(converter.put());
        if (FAILED(converter->Initialize(wic.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return surface;
        Paint(surface, [&](ID2D1DeviceContext* dc) {
            winrt::com_ptr<ID2D1Bitmap1> d2dBitmap;
            if (FAILED(dc->CreateBitmapFromWicBitmap(converter.get(), nullptr, d2dBitmap.put()))) return;
            auto s = d2dBitmap->GetPixelSize();
            float full = static_cast<float>(size);
            D2D1_RECT_F dest = D2D1::RectF(0, 0, full, full);
            if (plated) {
                float inset = full * 0.04f, radius = full * 0.235f;
                D2D1_ROUNDED_RECT plate{D2D1::RectF(inset, inset, full - inset, full - inset), radius, radius};
                D2D1_GRADIENT_STOP stops[] = {{0.0f, D2D1::ColorF(1, 1, 1, 0.96f)}, {1.0f, D2D1::ColorF(0.91f, 0.93f, 0.96f, 0.96f)}};
                if (darkPlate) {
                    stops[0] = {0.0f, D2D1::ColorF(0.34f, 0.36f, 0.42f, 0.97f)};
                    stops[1] = {1.0f, D2D1::ColorF(0.16f, 0.17f, 0.22f, 0.97f)};
                }
                winrt::com_ptr<ID2D1GradientStopCollection> collection;
                dc->CreateGradientStopCollection(stops, 2, collection.put());
                winrt::com_ptr<ID2D1LinearGradientBrush> fill;
                dc->CreateLinearGradientBrush({D2D1::Point2F(0, 0), D2D1::Point2F(0, full)}, collection.get(), fill.put());
                dc->FillRoundedRectangle(plate, fill.get());
                winrt::com_ptr<ID2D1SolidColorBrush> edge;
                dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.08f), edge.put());
                dc->DrawRoundedRectangle(plate, edge.get(), std::max(1.0f, full / 96));
                float glyph = full * glyphShare, at = (full - glyph) / 2;
                dest = D2D1::RectF(at, at, at + glyph, at + glyph);
            }
            auto from = D2D1::RectF(0, 0, static_cast<float>(s.width), static_cast<float>(s.height));
            winrt::com_ptr<ID2D1RoundedRectangleGeometry> shape;
            if (art && !plated) {
                float inset = full * artInset, box = full - 2 * inset;
                from = D2D1::RectF(static_cast<float>(art->left), static_cast<float>(art->top), static_cast<float>(art->right), static_cast<float>(art->bottom));
                float aw = from.right - from.left, ah = from.bottom - from.top;
                float w = roundArt ? box : box * aw / std::max(aw, ah), h = roundArt ? box : box * ah / std::max(aw, ah);
                dest = D2D1::RectF((full - w) / 2, (full - h) / 2, (full + w) / 2, (full + h) / 2);
                float radius = box * 0.235f;
                if (roundArt) m_d2dFactory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(dest, radius, radius), shape.put());
            }
            if (shape) dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), shape.get()), nullptr);
            dc->DrawBitmap(d2dBitmap.get(), dest, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, from);
            if (shape) dc->PopLayer();
        });
        return surface;
    }

    // An image file (PNG/JPEG...) scaled to fill a square surface.
    wuc::CompositionDrawingSurface SurfaceFromFile(std::wstring const& path, int size) const {
        auto surface = NewSurface(size, size);
        winrt::com_ptr<IWICBitmapDecoder> decoder;
        if (FAILED(m_wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put()))) return nullptr;
        winrt::com_ptr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0, frame.put()))) return nullptr;
        winrt::com_ptr<IWICFormatConverter> converter;
        m_wic->CreateFormatConverter(converter.put());
        if (FAILED(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return nullptr;
        Paint(surface, [&](ID2D1DeviceContext* dc) {
            winrt::com_ptr<ID2D1Bitmap1> bitmap;
            if (FAILED(dc->CreateBitmapFromWicBitmap(converter.get(), nullptr, bitmap.put()))) return;
            auto s = bitmap->GetPixelSize();
            dc->DrawBitmap(bitmap.get(), D2D1::RectF(0, 0, static_cast<float>(size), static_cast<float>(size)), 1.0f,
                           D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, D2D1::RectF(0, 0, static_cast<float>(s.width), static_cast<float>(s.height)));
        });
        return surface;
    }

    struct TextSurface {
        wuc::CompositionDrawingSurface surface{nullptr};
        float width = 0, height = 0;
    };

    // Where the words really are in a text surface (x, y, width, height in
    // its pixels), kept on the surface so whoever shows it can find it
    // (TextFrost frosts the glass there).
    static void MarkInk(wuc::CompositionDrawingSurface const& surface, float x, float y, float w, float h) {
        if (surface) surface.Properties().InsertVector4(L"ink", {x, y, w, h});
    }

    // White ink, or black when Settings > Appearance > Text colour says so; a colour of its own is kept.
    static D2D1_COLOR_F InkColour(D2D1_COLOR_F c) {
        return BlackInk() && c.r > 0.8f && c.g > 0.8f && c.b > 0.8f ? D2D1::ColorF(0.04f, 0.04f, 0.05f, c.a) : c;
    }

    // Single-line text, measured and drawn in pixels.
    TextSurface MakeText(std::wstring const& text, float sizePx, D2D1_COLOR_F color, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_MEDIUM,
                         wchar_t const* family = L"Segoe UI Variable Display", float shadow = 0.22f, float maxWidth = 0, bool tightInk = false) const {
        TextSurface result;
        color = InkColour(color);
        winrt::com_ptr<IDWriteTextFormat> format;
        if (FAILED(m_dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                              DWRITE_FONT_STRETCH_NORMAL, sizePx, L"", format.put()))) return result;
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        winrt::com_ptr<IDWriteTextLayout> layout;
        float layoutWidth = maxWidth > 0 ? std::max(1.0f, maxWidth - 2) : 4096.0f;
        if (FAILED(m_dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.get(), layoutWidth, 512, layout.put()))) return result;
        if (maxWidth > 0) {
            DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            winrt::com_ptr<IDWriteInlineObject> ellipsis;
            if (SUCCEEDED(m_dwrite->CreateEllipsisTrimmingSign(format.get(), ellipsis.put())))
                layout->SetTrimming(&trimming, ellipsis.get());
        }
        DWRITE_TEXT_METRICS metrics{};
        layout->GetMetrics(&metrics);
        result.width = std::ceil(metrics.widthIncludingTrailingWhitespace) + 2;
        if (maxWidth > 0) result.width = std::min(result.width, std::max(1.0f, std::floor(maxWidth)));
        result.height = std::ceil(metrics.height) + 4;
        result.surface = NewSurface(static_cast<int>(result.width), static_cast<int>(result.height));
        Paint(result.surface, [&](ID2D1DeviceContext* dc) {
            winrt::com_ptr<ID2D1SolidColorBrush> brush;
            dc->CreateSolidColorBrush(color, brush.put());
            dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            // White text on light glass: a faint soft shadow keeps it legible.
            if (shadow > 0 && color.r > 0.8f && color.g > 0.8f && color.b > 0.8f) {
                winrt::com_ptr<ID2D1SolidColorBrush> shade;
                dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, shadow * color.a), shade.put());
                dc->DrawTextLayout(D2D1::Point2F(1, 2), layout.get(), shade.get());
                dc->DrawTextLayout(D2D1::Point2F(1.5f, 2.5f), layout.get(), shade.get());
            }
            dc->DrawTextLayout(D2D1::Point2F(1, 1), layout.get(), brush.get());
        });
        float inkLeft = 1 + metrics.left, inkWidth = metrics.width;
        DWRITE_OVERHANG_METRICS overhang{};
        if (tightInk && SUCCEEDED(layout->GetOverhangMetrics(&overhang))) {
            // Overhangs are relative to the layout's edges, before the draw offset.
            float left = std::clamp(1 - overhang.left, 0.0f, result.width);
            float right = std::clamp(1 + layoutWidth + overhang.right, 0.0f, result.width);
            if (right > left) {
                inkLeft = left;
                inkWidth = right - left;
            }
        }
        MarkInk(result.surface, inkLeft, 1 + metrics.top, inkWidth, metrics.height);
        return result;
    }

    // A colour emoji (Segoe UI Emoji's colour glyphs), one line, no shadow.
    TextSurface MakeEmoji(std::wstring const& text, float sizePx) const {
        TextSurface result;
        winrt::com_ptr<IDWriteTextFormat> format;
        if (FAILED(m_dwrite->CreateTextFormat(L"Segoe UI Emoji", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                              DWRITE_FONT_STRETCH_NORMAL, sizePx, L"", format.put()))) return result;
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        winrt::com_ptr<IDWriteTextLayout> layout;
        if (FAILED(m_dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.get(), 512, 512, layout.put()))) return result;
        DWRITE_TEXT_METRICS metrics{};
        layout->GetMetrics(&metrics);
        result.width = std::ceil(metrics.widthIncludingTrailingWhitespace) + 4;
        result.height = std::ceil(metrics.height) + 4;
        result.surface = NewSurface(static_cast<int>(result.width), static_cast<int>(result.height));
        Paint(result.surface, [&](ID2D1DeviceContext* dc) {
            winrt::com_ptr<ID2D1SolidColorBrush> brush;
            dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), brush.put());
            dc->DrawTextLayout(D2D1::Point2F(2, 2), layout.get(), brush.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        });
        return result;
    }

    // Up to two centred lines in a fixed-width box, trimmed with an ellipsis.
    TextSurface MakeLabel(std::wstring const& text, float sizePx, float boxWidth, D2D1_COLOR_F color, int maxLines = 2) const {
        TextSurface result;
        color = InkColour(color);
        winrt::com_ptr<IDWriteTextFormat> format;
        if (FAILED(m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                              DWRITE_FONT_STRETCH_NORMAL, sizePx, L"", format.put()))) return result;
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        format->SetWordWrapping(maxLines > 1 ? DWRITE_WORD_WRAPPING_EMERGENCY_BREAK : DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        winrt::com_ptr<IDWriteInlineObject> ellipsis;
        m_dwrite->CreateEllipsisTrimmingSign(format.get(), ellipsis.put());
        format->SetTrimming(&trimming, ellipsis.get());
        float lineHeight = std::ceil(sizePx * 1.32f);
        format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, lineHeight, lineHeight * 0.8f);
        winrt::com_ptr<IDWriteTextLayout> layout;
        float boxHeight = lineHeight * maxLines;
        if (FAILED(m_dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.get(), boxWidth, boxHeight, layout.put()))) return result;
        result.width = std::ceil(boxWidth);
        result.height = std::ceil(boxHeight);
        result.surface = NewSurface(static_cast<int>(result.width), static_cast<int>(result.height));
        Paint(result.surface, [&](ID2D1DeviceContext* dc) {
            winrt::com_ptr<ID2D1SolidColorBrush> brush;
            dc->CreateSolidColorBrush(color, brush.put());
            dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            dc->DrawTextLayout(D2D1::Point2F(0, 0), layout.get(), brush.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        });
        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(layout->GetMetrics(&metrics))) {
            float x = std::max(0.0f, metrics.left), y = std::max(0.0f, metrics.top);
            MarkInk(result.surface, x, y, std::min(metrics.width, result.width - x), std::min(metrics.height, result.height - y));
        }
        return result;
    }

private:
    wuc::Compositor m_compositor;
    winrt::com_ptr<ID3D11Device> m_d3d;
    winrt::com_ptr<ID3D11DeviceContext> m_context;
    winrt::com_ptr<ID2D1Factory1> m_d2dFactory;
    winrt::com_ptr<ID2D1Device> m_d2d;
    winrt::com_ptr<ID2D1DeviceContext> m_dc;
    wuc::CompositionGraphicsDevice m_graphics{nullptr};
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice m_device{nullptr};
    winrt::com_ptr<IDWriteFactory> m_dwrite;
    winrt::com_ptr<IWICImagingFactory> m_wic;
};

}  // namespace ydesk
