// Exercise the producer with an off-screen rectangle and solid GPU bitmaps.
#include <DispatcherQueue.h>
#include "../src/live_backdrop_feed.h"
#include <array>
#include <cassert>

namespace ydesk {
struct LiveBackdropFeedTest {
    static void Run(Gpu const& gpu) {
        static_assert(LiveBackdropFeed::FreshRequest(1000, 1600));
        static_assert(!LiveBackdropFeed::FreshRequest(1000, 1601));
        static_assert(!LiveBackdropFeed::FreshRequest(36000000, 30000));
        static_assert(LiveBackdropFeed::FreshRequest(0xfffffff0u, 584));
        static_assert(!LiveBackdropFeed::FreshRequest(0xfffffff0u, 585));
        constexpr int size = 32;
        struct Buffer {
            BackdropSnapshot::LiveHead header{};
            std::array<uint32_t, size * size> pixels{};
        } first, second;
        first.header.stride = second.header.stride = size * 4;
        WallpaperSource wallpaper(gpu);
        HWND anchor = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP,
                                     -31000, -31000, size, size, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        assert(anchor);
        bool open = true;
        auto source = [&](HWND& panel, RECT& strip) {
            panel = anchor;
            strip = {-31000, -31000, -31000 + size, -31000 + size};
            return open;
        };
        auto paint = [&](uint32_t color) {
            std::array<uint32_t, size * size> pixels;
            pixels.fill(color);
            auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
            winrt::com_ptr<ID2D1Bitmap1> bitmap;
            winrt::check_hresult(gpu.Dc()->CreateBitmap({size, size}, pixels.data(), size * 4, &props, bitmap.put()));
            wallpaper.UseStill(bitmap, {-31000, -31000});
        };
        paint(0xff185786);
        {
            LiveBackdropFeed a(gpu, wallpaper, &first.header, size, size, source, false, L"test");
            auto timer = LiveBackdropFeed::s_timer;
            assert(timer);
            {
                LiveBackdropFeed b(gpu, wallpaper, &second.header, size, size, source, false, L"test");
                assert(LiveBackdropFeed::s_timer == timer);
                LiveBackdropFeed::OnTimer(nullptr, WM_TIMER, timer, 0);
                assert(first.header.seq == 2 && second.header.seq == 2);
                assert(first.pixels[500] == 0xff185786 && first.pixels == second.pixels);
                RECT invalid = b.m_strip;
                ++invalid.right;
                b.m_source = [&](HWND& panel, RECT& strip) { panel = anchor; strip = invalid; return true; };
                b.Tick();
                assert(!b.m_open && b.m_closedAt && b.m_target);
                b.m_closedAt = GetTickCount64() - 5000;
                invalid = {LONG_MIN, 0, LONG_MAX, size};
                b.Tick();
                assert(!b.m_open && !b.m_closedAt && !b.m_target && !b.m_texture && !b.m_staging);
                invalid = {0, 0, size, size + 1};
                b.Tick();
                assert(!b.m_open && !b.m_target && second.header.seq == 2);
                b.m_source = source;
                b.Tick();
                assert(b.m_open && b.m_target && second.header.seq == 4);
                puts("PASS request age and wrap, invalid bounds release and valid reopen");
            }
            a.m_lastPublish = GetTickCount64() - 501;
            a.Tick();
            assert(a.m_published == 1 && first.header.seq == 4 && first.pixels[500] == 0xff185786);
            paint(0xff773322);
            a.Tick();
            assert(a.m_published == 2 && first.header.seq == 6 && first.pixels[500] == 0xff773322);
            open = false;
            a.Tick();
            assert(a.m_target && a.m_closedAt);
            open = true;
            a.Tick();
            assert(!a.m_closedAt && a.m_target && a.m_published == 1 && first.header.seq == 8);
            open = false;
            a.Tick();
            a.m_closedAt = GetTickCount64() - 5000;
            a.Tick();
            assert(!a.m_target && !a.m_texture && !a.m_staging && a.m_behind->Count() == 0);
            open = true;
            paint(0xff82aa11);
            a.Tick();
            assert(a.m_target && first.header.seq == 10 && first.pixels[500] == 0xff82aa11);
        }
        assert(!LiveBackdropFeed::s_timer);
        DestroyWindow(anchor);
    }
};
}

int wmain() {
    ydesk::LabLogPath() = L"NUL";
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options,
        reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    winrt::Windows::UI::Composition::Compositor compositor;
    ydesk::Gpu gpu(compositor);
    ydesk::LiveBackdropFeedTest::Run(gpu);
    puts("PASS shared timer, exact pixels, heartbeat without readback, changed wallpaper, quick reopen, idle release and reallocation");
}
