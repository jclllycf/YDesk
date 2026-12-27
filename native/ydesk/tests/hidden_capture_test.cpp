// Real popup HWNDs, kept hidden. No desktop capture, hooks or user input.
#define YDESK_PREVIEW 1
#include <winsock2.h>
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>
#include "../src/settings_app.h"
#include "../src/glass_tip.h"
#include "../src/status_panels.h"
#include <cassert>
#include <cstdio>

namespace ydesk {
struct BehindWindowsLifecycleTest {
    struct Panel final : StatusPanel {
        Panel(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance)
            : StatusPanel(gpu, wallpaper, instance, L"YDeskHiddenCaptureTest", 200) {}
        float Build(int, wuc::ContainerVisual const&) override { return 100; }
    };

    // Supply one retained capture with a pending start to check cancellation.
    static auto Seed(BehindWindows& behind, HWND fixture) {
        auto capture = behind.Reserve(fixture, RECT{0, 0, 32, 32});
        auto job = std::make_shared<BehindWindows::StartJob>(*capture, behind.m_gpu.Device());
        capture->job = job;
        behind.m_order.push_back(capture.get());
        behind.m_captures.push_back(std::move(capture));
        return job;
    }

    static void Run(Gpu const& gpu) {
        WallpaperSource wallpaper(gpu);
        auto instance = GetModuleHandleW(nullptr);
        Panel panel(gpu, wallpaper, instance);
        GlassTip tip(gpu, wallpaper, instance);
        auto panelJob = Seed(*panel.m_behind, panel.m_hwnd);
        auto tipJob = Seed(*tip.m_behind, tip.m_hwnd);
        auto hide = [&] {
            panel.m_shown = tip.m_shown = true;
            panel.Dismiss();
            tip.Hide();
            assert(panel.m_behind->m_suspended && tip.m_behind->m_suspended);
            assert(!IsWindowVisible(panel.m_hwnd) && !IsWindowVisible(tip.m_hwnd));
        };
        for (int i = 0; i < 100; ++i) {
            hide();
            panel.m_hiddenCapture.Resume(panel.m_hwnd, *panel.m_behind);
            tip.m_hiddenCapture.Resume(tip.m_hwnd, *tip.m_behind);
            for (auto h : {panel.m_hwnd, tip.m_hwnd})
                SendMessageW(h, WM_TIMER, HiddenCapture::kReleaseTimer, 0);
            assert(!panel.m_behind->m_suspended && !tip.m_behind->m_suspended);
            assert(panel.m_behind->Count() == 1 && tip.m_behind->Count() == 1);
            assert(!panelJob->canceled && !tipJob->canceled);
        }
        puts("PASS 100 quick returns and stale timers kept the same two captures");

        hide();
        auto deadline = GetTickCount64() + 2 * HiddenCapture::kHoldMs + 500;
        while ((!panelJob->canceled || !tipJob->canceled) && GetTickCount64() < deadline) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        assert(panelJob->canceled && tipJob->canceled);
        for (auto* behind : {panel.m_behind.get(), tip.m_behind.get()})
            assert(behind->m_captures.empty() && !behind->Count());
        puts("PASS hidden status panel and tray tip canceled pending starts and released both capture lists");
    }
};
}

int wmain() {
    using namespace ydesk;
    LabSettingsPath() = (std::filesystem::path(LogPath()).parent_path() / L"hidden-capture.ini").wstring();
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options,
        reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    wuc::Compositor compositor;
    Gpu gpu(compositor);
    BehindWindowsLifecycleTest::Run(gpu);
}
