// Exercise the actual popup window procedures without showing a window,
// installing a hook, capturing the desktop or sending user input.
#define YDESK_PREVIEW 1
#include <winsock2.h>
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>
#include "../src/settings_app.h"
#include "../src/behind_windows.h"
#include <cassert>
#include <cstdio>

static bool rejectTimers = false;
static unsigned releaseAttempts = 0;
static UINT lastHoldMs = 0;
static UINT_PTR WINAPI TestPopupTimer(HWND window, UINT_PTR id, UINT ms, TIMERPROC callback) {
    if (id == 0x5944) {
        ++releaseAttempts;
        lastHoldMs = ms;
    }
    return rejectTimers ? 0 : SetTimer(window, id, ms, callback);
}
#define SetTimer TestPopupTimer
#include "../src/desktop_stack.h"
#undef SetTimer

namespace ydesk {
struct BehindWindowsLifecycleTest {
    static auto Seed(BehindWindows& behind, HWND fixture) {
        auto capture = behind.Reserve(fixture, RECT{0, 0, 32, 32});
        auto job = std::make_shared<BehindWindows::StartJob>(*capture, behind.m_gpu.Device());
        capture->job = job;
        behind.m_order.push_back(capture.get());
        behind.m_captures.push_back(std::move(capture));
        return job;
    }

    static void PumpUntil(auto done, UINT timeoutMs) {
        auto deadline = GetTickCount64() + timeoutMs;
        while (!done() && GetTickCount64() < deadline) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            if (FrameClock::Active()) FrameClock::Step();
            MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        assert(done());
    }

    static void Run(Gpu const& gpu) {
        static_assert(HiddenCapture::kHoldMs == 1800 && HiddenCapture::kReleaseTimer == 0x5944);
        WallpaperSource wallpaper(gpu);
        auto instance = GetModuleHandleW(nullptr);
        GlassMenu menu(gpu, wallpaper, instance);
        DesktopStack files(gpu, wallpaper, instance);
        auto menuJob = Seed(*menu.m_behind, menu.m_hwnd);
        auto filesJob = Seed(*files.m_behind, files.m_hwnd);
        auto close = [&] {
            menu.m_shown = files.m_shown = true;
            menu.Close();
            files.Close();
            assert(!menu.m_behind->m_suspended && files.m_behind->m_suspended);
            assert(!IsWindowVisible(menu.m_hwnd) && !IsWindowVisible(files.m_hwnd));
            assert(lastHoldMs == 3500);
        };
        auto reopen = [&] {
            menu.CancelHide();
            files.m_hiddenCapture.Resume(files.m_hwnd, *files.m_behind);
            SendMessageW(menu.m_hwnd, WM_TIMER, GlassMenu::kHideTimer, 0);
            for (HWND h : {menu.m_hwnd, files.m_hwnd}) SendMessageW(h, WM_TIMER, HiddenCapture::kReleaseTimer, 0);
            assert(!menu.m_behind->m_suspended && !files.m_behind->m_suspended);
            assert(!menuJob->canceled && !filesJob->canceled);
        };
        for (int i = 0; i < 100; ++i) {
            close();
            reopen();
        }
        close();
        PumpUntil([&] { return menu.m_behind->m_suspended; }, 1000);
        assert(lastHoldMs > 0 && lastHoldMs <= 3500 - GlassMenu::kHideMs);
        reopen();
        puts("PASS 100 rapid reopens, stale timers and full menu exit before suspension");

        auto began = GetTickCount64();
        close();
        auto attempts = releaseAttempts;
        PumpUntil([&] {
            files.m_hiddenCapture.Hide(files.m_hwnd, *files.m_behind, 3500);
            return filesJob->canceled && menuJob->canceled;
        }, 7500);
        assert(GetTickCount64() - began >= 3500);
        assert(releaseAttempts == attempts + 1);
        assert(!menu.m_behind->Count() && !files.m_behind->Count());
        puts("PASS repeated hidden polls did not extend either 3500 ms release deadline");

        menu.CancelHide();
        files.m_hiddenCapture.Resume(files.m_hwnd, *files.m_behind);
        menuJob = Seed(*menu.m_behind, menu.m_hwnd);
        filesJob = Seed(*files.m_behind, files.m_hwnd);
        rejectTimers = true;
        close();
        assert(filesJob->canceled && !menuJob->canceled);
        PumpUntil([&] { return menuJob->canceled.load(); }, 1000);
        assert(!FrameClock::Active());
        puts("PASS timer allocation failures released captures and preserved the exit animation");
    }
};
}  // namespace ydesk

int wmain() {
    using namespace ydesk;
    LabSettingsPath() = (std::filesystem::temp_directory_path() / L"ydesk-popup-capture-test.ini").wstring();
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options,
        reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    wuc::Compositor compositor;
    Gpu gpu(compositor);
    BehindWindowsLifecycleTest::Run(gpu);
}
