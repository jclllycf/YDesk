// Non-installing launcher-only preview. No Dock, shell hooks, appbars,
// registry writes, startup entries or production log writes.
#define YDESK_PREVIEW
#include <windows.h>
#include <DispatcherQueue.h>
#include "../../native/ydesk/src/launchpad.h"
#include <winrt/Windows.System.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    try {
        winrt::check_hresult(CreateDispatcherQueueController(options, reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
        winrt::Windows::UI::Composition::Compositor compositor;
        ydesk::Gpu gpu(compositor);
        ydesk::WallpaperSource wallpaper(gpu);
        wallpaper.Start();
        {
            ydesk::Launchpad apps(gpu, wallpaper, instance);
            apps.Show();
            // Never leave an abandoned full-screen preview running.
            UINT_PTR deadline = SetTimer(nullptr, 0, 90000, nullptr);
            MSG msg{};
            bool running = true;
            while (running && (apps.Visible() || apps.Animating())) {
                if (apps.Animating()) {
                    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                        if (msg.message == WM_QUIT || (msg.message == WM_TIMER && !msg.hwnd && msg.wParam == deadline)) running = false;
                        TranslateMessage(&msg);
                        DispatchMessageW(&msg);
                    }
                    if (!running) break;
                    apps.Tick();
                    DwmFlush();
                } else {
                    if (GetMessageW(&msg, nullptr, 0, 0) <= 0) break;
                    if (msg.message == WM_TIMER && !msg.hwnd && msg.wParam == deadline) break;
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
            }
            KillTimer(nullptr, deadline);
            wallpaper.Stop();
        }
        ydesk::Log(L"Launcher preview exited normally");
        return 0;
    } catch (winrt::hresult_error const& e) {
        ydesk::Log(L"Launcher preview failed: %08X %ls", static_cast<unsigned>(e.code()), e.message().c_str());
        return 1;
    }
}
