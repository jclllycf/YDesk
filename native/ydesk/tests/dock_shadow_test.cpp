// Actual GPU pixels, isolated from the live Dock: no HWND, capture or settings
// changes. A transparent render target distinguishes shelf shadow from wallpaper.
#define YDESK_PREVIEW 1
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>
#include "../src/dock_material.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
using namespace ydesk;

winrt::com_ptr<ID2D1Bitmap1> Bitmap(ID2D1DeviceContext* dc, int width, int height,
                                  D2D1_BITMAP_OPTIONS options, void const* data = nullptr) {
    auto props = D2D1::BitmapProperties1(options,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    winrt::com_ptr<ID2D1Bitmap1> bitmap;
    winrt::check_hresult(dc->CreateBitmap({static_cast<UINT32>(width), static_cast<UINT32>(height)},
        data, data ? width * 4 : 0, &props, bitmap.put()));
    return bitmap;
}

std::vector<uint32_t> Readback(ID2D1DeviceContext* dc, ID2D1Bitmap1* source) {
    auto size = source->GetPixelSize();
    auto cpu = Bitmap(dc, size.width, size.height, D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW);
    winrt::check_hresult(cpu->CopyFromBitmap(nullptr, source, nullptr));
    D2D1_MAPPED_RECT map{};
    winrt::check_hresult(cpu->Map(D2D1_MAP_OPTIONS_READ, &map));
    std::vector<uint32_t> pixels(static_cast<size_t>(size.width) * size.height);
    for (UINT y = 0; y < size.height; ++y)
        std::memcpy(pixels.data() + static_cast<size_t>(y) * size.width, map.bits + static_cast<size_t>(y) * map.pitch, size.width * 4);
    winrt::check_hresult(cpu->Unmap());
    return pixels;
}

std::vector<uint32_t> Render(Gpu const& gpu, ID2D1DeviceContext* dc, WallpaperSource const& wallpaper,
                             GlassEngine engine, LiquidStyle const& style, float scale, int width, int height) {
    // Keep scenarios independent. FieldScene leaves its sampling transform on
    // the shared drawing context; Classic's shadow construction uses that DC.
    gpu.Dc()->SetTransform(D2D1::Matrix3x2F::Identity());
    LiquidGlass glass(gpu, wallpaper, nullptr, style, scale, engine);
    glass.SetOffscreen(true);
    assert(glass.Engine() == engine);  // a fallback must not masquerade as coverage
    glass.Layout(80 * scale, 90 * scale, 560 * scale, 72 * scale, {0, 0}, static_cast<float>(width),
                 1, 80 * scale, 90 * scale);
    auto target = Bitmap(dc, width, height, D2D1_BITMAP_OPTIONS_TARGET);
    dc->SetTarget(target.get());
    dc->BeginDraw();
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    glass.RenderTo(dc, 0, 0);
    winrt::check_hresult(dc->EndDraw());
    dc->SetTarget(nullptr);
    return Readback(dc, target.get());
}

float ShapeDistance(float x, float y, float scale) {
    const float radius = 26 * scale;
    const float qx = std::fabs(x - 360 * scale) - 280 * scale + radius;
    const float qy = std::fabs(y - 126 * scale) - 36 * scale + radius;
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - radius;
}

void Check(Gpu const& gpu, ID2D1DeviceContext* dc, GlassEngine engine, float scale, bool white) {
    const int width = static_cast<int>(720 * scale), height = static_cast<int>(300 * scale);
    std::vector<uint32_t> background(static_cast<size_t>(width) * height, 0xFFFFFFFFu);
    if (!white) for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        // Broad warm/cool wallpaper regions plus dark diagonal detail.
        int r = 75 + x * 150 / width, g = 45 + y * 120 / height, b = 165 - y * 85 / height;
        if ((x + y / 2) % 190 < 12) { r /= 2; g /= 2; b /= 2; }
        background[static_cast<size_t>(y) * width + x] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
    auto source = Bitmap(dc, width, height, D2D1_BITMAP_OPTIONS_NONE, background.data());
    WallpaperSource wallpaper(gpu);
    wallpaper.UseStill(source, {0, 0});
    auto style = DockShelfStyle();
    assert(style.lens == 1.4f && style.shadowOpacity == 0 && style.shadowOffset == 0);
    const auto pixels = Render(gpu, dc, wallpaper, engine, style, scale, width, height);
    if (engine == GlassEngine::Field) {
        auto withoutCompression = style;
        withoutCompression.highlightKnee = 0.0f;
        auto original = Render(gpu, dc, wallpaper, engine, withoutCompression, scale, width, height);
        size_t center = static_cast<size_t>(126 * scale) * width + static_cast<size_t>(360 * scale);
        auto level = [](uint32_t pixel) { return (pixel >> 8) & 255; };
        if (white) {
            assert(level(original[center]) >= 252);
            assert(level(pixels[center]) >= 202 && level(pixels[center]) <= 214);
            printf("Field highlight at %.1fx: %u -> %u\n", scale, level(original[center]), level(pixels[center]));
        } else {
            assert(original[center] == pixels[center]);
        }
    }
    auto previous = style; previous.shadowOpacity = 0.035f; previous.shadowOffset = 2;
    const auto old = Render(gpu, dc, wallpaper, engine, previous, scale, width, height);
    size_t outside = 0, interior = 0, oldShadow = 0, changedInterior = 0;
    unsigned minInteriorAlpha = 255, maxExteriorAlpha = 0, maxInteriorDifference = 0;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        const auto i = static_cast<size_t>(y) * width + x;
        const float distance = ShapeDistance(x + 0.5f, y + 0.5f, scale);
        const unsigned alpha = pixels[i] >> 24;
        if (distance > 3) {  // exclude the shape's antialiased rim
            ++outside;
            maxExteriorAlpha = std::max(maxExteriorAlpha, alpha);
            oldShadow += (old[i] >> 24) != 0;
        } else if (distance < -8 * scale) {
            ++interior;
            minInteriorAlpha = std::min(minInteriorAlpha, alpha);
            changedInterior += pixels[i] != old[i];
            for (int shift : {0, 8, 16, 24}) {
                const unsigned difference = static_cast<unsigned>(std::abs(
                    static_cast<int>((pixels[i] >> shift) & 255) - static_cast<int>((old[i] >> shift) & 255)));
                maxInteriorDifference = std::max(maxInteriorDifference, difference);
            }
        }
    }
    printf("%ls scale=%.1f background=%s: outside=%zu max-alpha=%u interior=%zu min-alpha=%u old-shadow=%zu interior-changes=%zu max-channel-difference=%u\n",
        EngineName(engine), scale, white ? "white" : "wallpaper", outside, maxExteriorAlpha,
        interior, minInteriorAlpha, oldShadow, changedInterior, maxInteriorDifference);
    assert(outside > 10000 && interior > 10000);
    assert(maxExteriorAlpha == 0 && minInteriorAlpha >= 250);
    assert(oldShadow > 100);  // the regression would fail the previous shelf
    // Different shadow padding can move shader sampling by a subpixel at 150%
    // DPI. Permit one 8-bit quantization step, not a changed interior material.
    assert(maxInteriorDifference <= 1);
}
}

int wmain() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    ydesk::LabSettingsPath() = (std::filesystem::path(ydesk::LogPath()).parent_path() / L"dock-shadow-test-settings.ini").wstring();
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options,
        reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    winrt::Windows::UI::Composition::Compositor compositor;
    ydesk::Gpu gpu(compositor);
    winrt::com_ptr<ID2D1DeviceContext> dc;
    winrt::check_hresult(gpu.D2DDevice()->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc.put()));
    dc->SetDpi(96, 96);
    for (auto engine : {ydesk::GlassEngine::Field, ydesk::GlassEngine::Classic})
        for (float scale : {1.0f, 1.5f})
            for (bool white : {true, false}) Check(gpu, dc.get(), engine, scale, white);
    puts("PASS actual Field/Classic GPU renders: zero exterior shadow alpha, preserved opaque interior at 100%/150% DPI");
}
