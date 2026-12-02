// YDesk's own soft icons (native/ydesk/art): milky rounded shapes on creamy tiles, one picture inside the program, cut by name.
#pragma once

#include <windows.h>
#include <wincodec.h>
#include <d2d1_1.h>

#include <map>
#include <string>

#include "gpu.h"
#include "soft_art_names.h"

namespace ydesk {

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
inline constexpr unsigned char kSoftArt[] = {
#embed "../art/settings-art.png"
};
#pragma clang diagnostic pop

inline int SoftArtIndex(std::wstring_view name) {
    for (int i = 0; i < static_cast<int>(std::size(kArtNames)); ++i) if (name == kArtNames[i]) return i;
    return -1;
}

// One icon at `px` pixels, premultiplied; empty when there is none of that name.
inline winrt::com_ptr<IWICBitmapSource> SoftArtPixels(IWICImagingFactory* wic, std::wstring_view name, int px) {
    int index = SoftArtIndex(name);
    if (!wic || index < 0 || px <= 0) return {};
    winrt::com_ptr<IWICStream> stream;
    winrt::com_ptr<IWICBitmapDecoder> decoder;
    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    winrt::com_ptr<IWICFormatConverter> colours;
    winrt::com_ptr<IWICBitmapClipper> cell;
    winrt::com_ptr<IWICBitmapScaler> scaled;
    winrt::com_ptr<IWICBitmap> kept;
    WICRect at{index % kArtColumns * kArtCell, index / kArtColumns * kArtCell, kArtCell, kArtCell};
    if (FAILED(wic->CreateStream(stream.put())) || FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(kSoftArt), sizeof(kSoftArt))) ||
        FAILED(wic->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnDemand, decoder.put())) ||
        FAILED(decoder->GetFrame(0, frame.put())) || FAILED(wic->CreateFormatConverter(colours.put())) ||
        FAILED(colours->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(wic->CreateBitmapClipper(cell.put())) || FAILED(cell->Initialize(colours.get(), &at)) ||
        FAILED(wic->CreateBitmapScaler(scaled.put())) || FAILED(scaled->Initialize(cell.get(), px, px, WICBitmapInterpolationModeFant)) ||
        FAILED(wic->CreateBitmapFromSource(scaled.get(), WICBitmapCacheOnLoad, kept.put()))) return {};
    return kept.as<IWICBitmapSource>();
}

inline wuc::CompositionDrawingSurface SoftArtSurface(Gpu const& gpu, std::wstring_view name, int px) {
    auto pixels = SoftArtPixels(gpu.Wic(), name, px);
    if (!pixels) return nullptr;
    auto surface = gpu.NewSurface(px, px);
    gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
        winrt::com_ptr<ID2D1Bitmap1> bitmap;
        if (SUCCEEDED(dc->CreateBitmapFromWicBitmap(pixels.get(), nullptr, bitmap.put())))
            dc->DrawBitmap(bitmap.get(), D2D1::RectF(0, 0, static_cast<float>(px), static_cast<float>(px)));
    });
    return surface;
}

}  // namespace ydesk
