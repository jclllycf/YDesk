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
    static void Run(Gpu const& gpu, HWND fixture) {
        RECT r{}; GetWindowRect(fixture, &r);
        BehindWindows behind(gpu);
        int updates = 0;
        behind.onChange = [&] { ++updates; };
        // Open only this fixture, bypassing normal exclusion of our own UI.
        behind.m_captures.push_back(behind.Reserve(fixture, r));
        auto* capture = behind.m_captures.front().get();
        behind.m_order.push_back(capture);
        assert(behind.HasUnstarted() && behind.Ready() == 0);
        behind.Start(*capture);
        assert(!capture->failed && !behind.HasUnstarted());
        Pump(fixture, 1200);
        assert(updates > 0 && behind.Ready() == 1);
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
    ydesk::BehindWindowsLifecycleTest::Run(gpu, fixture);
    DestroyWindow(fixture);
}
