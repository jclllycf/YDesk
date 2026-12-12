// Isolated WGC fixture: only creates/paints its own small window, no shell hooks.
#define YDESK_PREVIEW 1
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>
#include "../src/behind_windows.h"
#include <cassert>
#include <cstdio>

static LRESULT CALLBACK FixtureProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        RECT r{}; GetClientRect(h, &r);
        auto brush = CreateSolidBrush(RGB((GetTickCount64()/30)%255, 80, 180));
        FillRect(dc, &r, brush); DeleteObject(brush); EndPaint(h, &ps);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

namespace ydesk {
struct BehindWindowsLifecycleTest {
    static void Pump(HWND fixture, DWORD ms) {
        auto until = GetTickCount64() + ms;
        do {
            InvalidateRect(fixture, nullptr, FALSE);
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg); DispatchMessageW(&msg);
            }
            Sleep(16);
        } while (GetTickCount64() < until);
    }
    static void CheckGlassPixels(Gpu const& gpu, BehindWindows& behind, RECT const& r) {
        auto dc = gpu.Dc();
        auto size = D2D1::SizeU(r.right - r.left, r.bottom - r.top);
        auto fmt = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        auto drawProps = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, fmt);
        auto readProps = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, fmt);
        winrt::com_ptr<ID2D1Bitmap1> drawn, read;
        winrt::check_hresult(dc->CreateBitmap(size, nullptr, 0, &drawProps, drawn.put()));
        winrt::check_hresult(dc->CreateBitmap(size, nullptr, 0, &readProps, read.put()));
        winrt::com_ptr<ID2D1Image> previous;
        dc->GetTarget(previous.put());
        dc->SetTarget(drawn.get());
        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        behind.Draw(dc, static_cast<float>(r.left), static_cast<float>(r.top));
        auto ended = dc->EndDraw();
        dc->SetTarget(previous.get());
        winrt::check_hresult(ended);
        winrt::check_hresult(read->CopyFromBitmap(nullptr, drawn.get(), nullptr));
        D2D1_MAPPED_RECT mapped{};
        winrt::check_hresult(read->Map(D2D1_MAP_OPTIONS_READ, &mapped));
        auto pixel = mapped.bits + (size.height / 2) * mapped.pitch + 4 * (size.width / 2);
        auto blue = pixel[0], green = pixel[1], alpha = pixel[3];
        winrt::check_hresult(read->Unmap());
        assert(blue > 140 && blue < 220 && green > 50 && green < 110 && alpha > 240);
        printf("PASS captured and rendered pixel: B=%u G=%u A=%u\n", blue, green, alpha);
    }

    static void Run(Gpu const& gpu, HWND fixture, bool startOnWorker) {
        RECT r{}; GetWindowRect(fixture, &r);
        BehindWindows behind(gpu, false, startOnWorker);
        int updates = 0;
        behind.onChange = [&] { ++updates; };
        // Open only this fixture, bypassing normal exclusion of our own UI.
        behind.m_captures.push_back(behind.Reserve(fixture, r));
        auto* capture = behind.m_captures.front().get();
        behind.m_order.push_back(capture);
        assert(behind.HasUnstarted() && behind.Ready() == 0);
        behind.Start(*capture);
        assert(!capture->failed && !behind.HasUnstarted());
        assert(static_cast<bool>(capture->pool) != startOnWorker);
        Pump(fixture, 1200);
        assert(updates > 0 && behind.Ready() == 1);
        CheckGlassPixels(gpu, behind, r);
        int visible = updates;
        behind.SetSuspended(true);
        Pump(fixture, 500);
        assert(updates == visible && behind.Ready() == 1);
        behind.SetSuspended(false);
        Pump(fixture, 500);
        assert(updates > visible);
        int resumed = updates;
        behind.m_order.clear();
        Pump(fixture, 500);
        assert(updates == resumed);
        behind.m_order.push_back(capture);
        Pump(fixture, 500);
        assert(updates > resumed);
        printf("PASS live WGC: visible=%d, suspended=0, resume=%d, occluded=0, return=%d\n",
               visible, resumed-visible, updates-resumed);

        if (!startOnWorker) return;

        int staleFrames = 0;
        std::shared_ptr<BehindWindows::StartJob> canceled;
        {
            BehindWindows disposed(gpu, false, true);
            disposed.onChange = [&] { ++staleFrames; };
            disposed.m_captures.push_back(disposed.Reserve(fixture, r));
            auto& startup = *disposed.m_captures.front();
            disposed.m_order.push_back(&startup);
            disposed.Start(startup);
            canceled = startup.job;
            assert(canceled && !canceled->adopted && !startup.pool);
            disposed.Clear();
            assert(canceled->canceled);
        }
        int previousFrames = updates;
        Pump(fixture, 700);
        assert(staleFrames == 0 && !canceled->adopted && updates > previousFrames);
        printf("PASS canceled owner never adopts on dispatcher; remaining owner stays live\n");

        std::thread noDispatcher([&] {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            {
                BehindWindows noQueue(gpu, false, true);
                auto capture = noQueue.Reserve(fixture, r);
                noQueue.Start(*capture);
                assert(capture->failed && !capture->pool && !capture->job);
            }
            winrt::uninit_apartment();
        });
        noDispatcher.join();
        printf("PASS requested worker capture does not fall back to blocking without a dispatcher\n");
    }
};
}

int wmain() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options,
        reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    winrt::Windows::UI::Composition::Compositor compositor;
    ydesk::Gpu gpu(compositor);
    WNDCLASSW wc{}; wc.lpfnWndProc = FixtureProc; wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"YDeskCaptureLifecycleFixture"; RegisterClassW(&wc);
    HWND fixture = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName,
        L"YDesk capture test", WS_POPUP, 20, 80, 96, 64, nullptr, nullptr, wc.hInstance, nullptr);
    assert(fixture);
    ShowWindow(fixture, SW_SHOWNOACTIVATE);
    ydesk::BehindWindowsLifecycleTest::Run(gpu, fixture, false);
    ydesk::BehindWindowsLifecycleTest::Run(gpu, fixture, true);
    DestroyWindow(fixture);
}
