// The status bar's drawn icons: level mapping, every state draws ink inside its box (nothing
// clipped at an edge), and optionally a contact sheet (status_icons_test.exe sheet.png) on the
// bar's light and dark glass tones for a visual check.
#include <windows.h>
#include <wincodec.h>
#include "../src/status_icons.h"

#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

using namespace ydesk;

namespace {
constexpr float kScale = 3.0f;

struct Sheet {
    winrt::com_ptr<ID2D1Factory1> factory;
    winrt::com_ptr<IWICImagingFactory> wic;
};

winrt::com_ptr<IWICBitmap> Render(Sheet const& s, BarIconState const& state, UINT& w, UINT& h) {
    auto box = BarIconBox(state.icon);
    w = static_cast<UINT>(std::ceil(box.width * kScale));
    h = static_cast<UINT>(std::ceil(box.height * kScale));
    winrt::com_ptr<IWICBitmap> bitmap;
    winrt::check_hresult(s.wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    winrt::com_ptr<ID2D1RenderTarget> target;
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    winrt::check_hresult(s.factory->CreateWicBitmapRenderTarget(bitmap.get(), props, target.put()));
    auto dc = target.as<ID2D1DeviceContext>();
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    BarIconPainter(dc.get(), kScale, D2D1::ColorF(1, 1, 1, 1)).Paint(state);
    winrt::check_hresult(dc->EndDraw());
    return bitmap;
}

// Alpha totals: all of it, and along the outermost pixel ring.
void Measure(IWICBitmap* bitmap, UINT w, UINT h, double& ink, double& rim) {
    std::vector<BYTE> px(static_cast<size_t>(w) * h * 4);
    WICRect all{0, 0, static_cast<INT>(w), static_cast<INT>(h)};
    winrt::check_hresult(bitmap->CopyPixels(&all, w * 4, static_cast<UINT>(px.size()), px.data()));
    ink = rim = 0;
    for (UINT y = 0; y < h; y++)
        for (UINT x = 0; x < w; x++) {
            double a = px[(static_cast<size_t>(y) * w + x) * 4 + 3] / 255.0;
            ink += a;
            if (x == 0 || y == 0 || x == w - 1 || y == h - 1) rim = std::max(rim, a);
        }
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    assert(WifiArcs(0) == 0 && WifiArcs(1) == 0 && WifiArcs(2) == 1 && WifiArcs(4) == 3 && WifiArcs(5) == 3);
    assert(CellularBars(0) == 0 && CellularBars(1) == 1 && CellularBars(5) == 4);
    assert(SpeakerWaves(-1, false) == -2 && SpeakerWaves(40, true) == -1 && SpeakerWaves(0, false) == -1);
    assert(SpeakerWaves(10, false) == 1 && SpeakerWaves(50, false) == 2 && SpeakerWaves(100, false) == 3);
    assert(BatteryFill(0) == 0 && BatteryFill(3) == 0.1f && BatteryFill(100) == 1.0f && BatteryFill(150) == 1.0f);
    assert(BatteryLow(15, false) && !BatteryLow(15, true) && !BatteryLow(-1, false) && !BatteryLow(60, false));

    winrt::init_apartment(winrt::apartment_type::single_threaded);
    Sheet s;
    winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, s.factory.put_void()));
    winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(s.wic.put())));

    std::vector<BarIconState> states{
        {BarIcon::TaskManager}, {BarIcon::Folder}, {BarIcon::More},
        {BarIcon::Wifi, 0}, {BarIcon::Wifi, 1}, {BarIcon::Wifi, 2}, {BarIcon::Wifi, 3}, {BarIcon::Offline},
        {BarIcon::Ethernet}, {BarIcon::Cellular, 2}, {BarIcon::Globe},
        {BarIcon::Speaker, -2}, {BarIcon::Speaker, -1}, {BarIcon::Speaker, 0}, {BarIcon::Speaker, 1}, {BarIcon::Speaker, 2}, {BarIcon::Speaker, 3},
        {BarIcon::Battery, 99}, {BarIcon::Battery, 52, true}, {BarIcon::Battery, 12}, {BarIcon::Battery, 4, true},
        {BarIcon::Play}, {BarIcon::Pause}, {BarIcon::Up}, {BarIcon::Down},
    };
    struct Shot { winrt::com_ptr<IWICBitmap> bitmap; UINT w, h; };
    std::vector<Shot> shots;
    for (auto const& state : states) {
        Shot shot;
        shot.bitmap = Render(s, state, shot.w, shot.h);
        double ink = 0, rim = 0;
        Measure(shot.bitmap.get(), shot.w, shot.h, ink, rim);
        if (ink < 20 || rim > 0.35) {
            std::printf("FAIL icon %d level %d: ink %.1f, edge alpha %.2f\n", static_cast<int>(state.icon), state.level, ink, rim);
            return 1;
        }
        shots.push_back(std::move(shot));
    }

    if (argc > 1) {
        // Two rows of every state: on the light bar's pink and on dark glass.
        UINT cell = static_cast<UINT>(30 * kScale), W = cell * static_cast<UINT>(shots.size()), H = cell * 2;
        winrt::com_ptr<IWICBitmap> sheet;
        winrt::check_hresult(s.wic->CreateBitmap(W, H, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, sheet.put()));
        winrt::com_ptr<ID2D1RenderTarget> target;
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        winrt::check_hresult(s.factory->CreateWicBitmapRenderTarget(sheet.get(), props, target.put()));
        target->BeginDraw();
        winrt::com_ptr<ID2D1SolidColorBrush> light, dark;
        target->CreateSolidColorBrush(D2D1::ColorF(0.84f, 0.68f, 0.76f, 1), light.put());
        target->CreateSolidColorBrush(D2D1::ColorF(0.17f, 0.18f, 0.22f, 1), dark.put());
        target->FillRectangle(D2D1::RectF(0, 0, static_cast<float>(W), static_cast<float>(cell)), light.get());
        target->FillRectangle(D2D1::RectF(0, static_cast<float>(cell), static_cast<float>(W), static_cast<float>(H)), dark.get());
        for (size_t i = 0; i < shots.size(); i++) {
            winrt::com_ptr<ID2D1Bitmap> b;
            winrt::check_hresult(target->CreateBitmapFromWicBitmap(shots[i].bitmap.get(), nullptr, b.put()));
            for (int row = 0; row < 2; row++) {
                float x = i * cell + (cell - shots[i].w) / 2.0f, y = row * cell + (cell - shots[i].h) / 2.0f;
                target->DrawBitmap(b.get(), D2D1::RectF(x, y, x + shots[i].w, y + shots[i].h));
            }
        }
        winrt::check_hresult(target->EndDraw());
        winrt::com_ptr<IWICStream> stream;
        winrt::check_hresult(s.wic->CreateStream(stream.put()));
        winrt::check_hresult(stream->InitializeFromFilename(argv[1], GENERIC_WRITE));
        winrt::com_ptr<IWICBitmapEncoder> encoder;
        winrt::check_hresult(s.wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
        winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
        winrt::com_ptr<IWICBitmapFrameEncode> frame;
        winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
        winrt::check_hresult(frame->Initialize(nullptr));
        winrt::check_hresult(frame->WriteSource(sheet.get(), nullptr));
        winrt::check_hresult(frame->Commit());
        winrt::check_hresult(encoder->Commit());
    }
    std::printf("PASS %zu bar icon states draw inside their boxes; level mapping\n", states.size());
    return 0;
}
