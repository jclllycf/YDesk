#include <windows.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <winrt/base.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>
#include "../../inject/tools/painted_backdrop_bitmap.h"
#include "../../inject/tools/expressive_glass_picture.h"

using winrt::check_hresult;
using winrt::com_ptr;
using namespace ydesk::pinyin;

int wmain() {
    com_ptr<ID3D11Device> dx;
    auto hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, dx.put(), nullptr, nullptr);
    if (FAILED(hr)) check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, dx.put(), nullptr, nullptr));
    com_ptr<ID2D1Factory1> factory;
    check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, factory.put_void()));
    com_ptr<ID2D1Device> device;
    check_hresult(factory->CreateDevice(dx.as<IDXGIDevice>().get(), device.put()));
    com_ptr<ID2D1DeviceContext> dc;
    check_hresult(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,dc.put()));
    com_ptr<ID2D1Bitmap1> previous;
    unsigned allocations = 0;
    for (unsigned frame = 0; frame < 120; ++frame) {
        D2D1_SIZE_U size{frame < 60 ? 346u : 582u, frame < 60 ? 74u : 315u};
        unsigned pitch = size.width * 4 + 12;
        std::vector<uint8_t> pixels(size.height * pitch);
        for (unsigned y=0; y<size.height; ++y)
            for (unsigned x=0; x<size.width*4; ++x) pixels[y*pitch + x] = static_cast<uint8_t>(x+y*5+frame*7);
        auto bm = UploadBackdropBitmap(dc.get(), previous.get(), size, pixels.data(), pitch);
        assert(bm);
        allocations += bm != previous;
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE));
        com_ptr<ID2D1Bitmap1> readback;
        check_hresult(dc->CreateBitmap(size,nullptr,0,&props,readback.put()));
        check_hresult(readback->CopyFromBitmap(nullptr,bm.get(),nullptr));
        D2D1_MAPPED_RECT m{};
        check_hresult(readback->Map(D2D1_MAP_OPTIONS_READ,&m));
        for (unsigned y=0;y<size.height;++y) assert(!memcmp(m.bits + y*m.pitch,pixels.data()+y*pitch,size.width*4));
        check_hresult(readback->Unmap());
        previous = std::move(bm);
    }
    assert(allocations == 2);
    // With a 16x16 panel each probe samples a unique pixel. Exercise every possible threshold
    // count and ensure neither pixels outside the panel nor row padding affect the decision.
    RECT picture{-9,-4,19,22}, panel{-6,-2,10,14};
    const int stride = 124;
    for (int light=0; light<=256; ++light) {
        std::vector<uint8_t> pixels(stride*26,255);
        for (int j=0;j<16;++j) for(int i=0;i<16;++i) {
            auto p = pixels.data()+(j+2)*stride+(i+3)*4;
            p[0]=p[1]=14; p[2]=j*16+i<light?15:14;
        }
        assert(ExpressiveBackdropHasDetail(pixels.data(),picture,panel,stride) == (256-light < 256*98/100));
    }
    std::printf("PASS 120 D2D uploads, every BGRA byte equal after readback incl. size transition and row padding; %u bitmap allocations; all 257 expressive threshold cases identical.\n",allocations);
}
