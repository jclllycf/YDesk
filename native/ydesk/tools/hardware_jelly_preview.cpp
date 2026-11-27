#include <windows.h>
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>

#include "../src/live_backdrop_feed.h"
#include "../src/shell_glass_protocol.h"
#include "../../inject/tools/hardware_osd_style.h"

int wmain(int argc, wchar_t** argv) try {
    namespace osd = ydesk::hardware_osd;
    bool lifecycle = argc == 2 && !wcscmp(argv[1], L"--lifecycle");
    if (argc != 1 && !lifecycle) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options, reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(winrt::put_abi(queue))));
    auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpszClassName = lifecycle ? ydesk::shell_glass::kHardwareReceiverClass : osd::kTrialWindow;
    cls.lpfnWndProc = DefWindowProcW;
    if (FindWindowW(cls.lpszClassName, nullptr) || !RegisterClassW(&cls)) return 1;
    auto window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, nullptr,
                                  WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    struct Window { HWND handle; ~Window() { DestroyWindow(handle); } } controller{window};

    auto compositor = winrt::Windows::UI::Composition::Compositor();
    ydesk::Gpu gpu(compositor);
    ydesk::WallpaperSource wallpaper(gpu);
    wallpaper.Start();
    constexpr int maxWidth = 1920, maxHeight = 1080;
    ydesk::LiveFile file(ydesk::LiveFile::InputHostPath(L"ydesk-hardware-live.raw"), maxWidth, maxHeight);
    if (!file.Head()) return 1;
    ydesk::LiveBackdropFeed feed(gpu, wallpaper, file.Head(), maxWidth, maxHeight,
                                 &ydesk::LiveBackdropFeed::HardwarePanelSource, true, L"hardware OSD");
    if (!SetPropW(window, osd::kTrialMode, reinterpret_cast<HANDLE>(3))) return 1;
    wprintf(L"Native jelly controller ready\n");
    fflush(stdout);
    auto deadline = GetTickCount64() + (lifecycle ? 12000 : 170000);
    bool drawn = false;
    while (GetTickCount64() < deadline) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        if (!drawn && GetPropW(window, osd::kTrialSeen)) {
            drawn = true;
            wprintf(lifecycle ? L"Explorer acknowledged the production controller\n" : L"Explorer drew the native jelly background\n");
            fflush(stdout);
        }
        MsgWaitForMultipleObjectsEx(0, nullptr, 20, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    RemovePropW(window, osd::kTrialMode);
    return drawn ? 0 : 4;
} catch (winrt::hresult_error const& error) {
    fwprintf(stderr, L"Native jelly controller failed 0x%08X %ls\n", static_cast<unsigned>(error.code()), error.message().c_str());
    return 1;
}
