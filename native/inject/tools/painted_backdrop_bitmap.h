#pragma once
#include <d2d1_1.h>
#include <winrt/base.h>

namespace ydesk::pinyin {

// All input and hardware glass frames use the same device, BGRA format and alpha mode.
inline winrt::com_ptr<ID2D1Bitmap1> UploadBackdropBitmap(ID2D1DeviceContext* context, ID2D1Bitmap1* previous,
                                                         D2D1_SIZE_U size, const void* pixels, UINT32 pitch) {
    winrt::com_ptr<ID2D1Bitmap1> bitmap;
    if (previous) {
        auto oldSize = previous->GetPixelSize();
        if (oldSize.width == size.width && oldSize.height == size.height &&
            SUCCEEDED(previous->CopyFromMemory(nullptr, pixels, pitch))) {
            bitmap.copy_from(previous);
            return bitmap;
        }
    }
    auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    if (FAILED(context->CreateBitmap(size, pixels, pitch, &properties, bitmap.put()))) return nullptr;
    return bitmap;
}

}  // namespace ydesk::pinyin
