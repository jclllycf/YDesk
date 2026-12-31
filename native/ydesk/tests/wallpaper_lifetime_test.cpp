// Use the same Progman source as the desktop. No pixel readback or input.
#define YDESK_PREVIEW 1
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>
#include "../src/wallpaper_source.h"
#include <cassert>
#include <cstdio>

namespace ydesk {
struct WallpaperLifetimeTest {
    static void WaitForFrame(WallpaperSource& source, UINT64 previous) {
        auto deadline = GetTickCount64() + 3500;
        while (source.m_frames == previous && GetTickCount64() < deadline) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        assert(source.m_frames > previous && source.m_bitmap && !source.m_pendingBitmap);
    }

    static void Run(Gpu& gpu) {
        WallpaperSource source(gpu);
        assert(source.Start());
        WaitForFrame(source, 0);
        auto original = source.Surface();
        assert(original);
        source.SetCovered(true);
        auto began = source.m_lastUse;
        assert(!source.Idle(began + 2999) && source.Idle(began + 3000));
        source.NeedSurface(&gpu, true);
        assert(!source.Idle(began + 900000));
        source.NeedSurface(&gpu, false);
        source.SetCovered(false);
        source.MaintainCapture();
        assert(!source.m_parked && source.m_session);
        puts("PASS quick switches and visible consumers retain the desktop session");

        for (int i = 0; i < 8; ++i) {
            auto previous = source.m_bitmap;
            auto frames = source.m_frames;
            source.SetCovered(true);
            source.m_lastUse = GetTickCount64() - 3100;
            source.MaintainCapture();
            assert(source.m_parked && !source.m_session && !source.m_pool && !source.m_item);
            assert(!source.m_texture && source.m_bitmap == previous && source.Surface() == original);
            for (int j = 0; j < 1000; ++j) {
                assert(source.Bitmap() == previous.get() && source.BitmapPtr() == previous && source.Frames() == frames);
                source.MaintainCapture();
            }
            assert(!source.m_session && source.m_frames == frames);
            if (i % 2) {
                // An overlay needs the current wallpaper before the game exits.
                source.RequestLive();
                source.m_nextCaptureCheck = 0;
            } else source.SetCovered(false);
            source.MaintainCapture();
            assert(source.m_session && !source.m_parked && source.Surface() == original);
            WaitForFrame(source, frames);
            assert(source.m_bitmap != previous && source.Surface() == original);
            source.SetCovered(false);
        }
        source.Stop();
        source.MaintainCapture();
        assert(!source.m_session && !source.m_pool);
        puts("PASS 8 retire/resume cycles, 8000 idle checks, stale frame retention and live brush identity");
    }
};
}

int wmain() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options,
        reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    ydesk::wuc::Compositor compositor;
    ydesk::Gpu gpu(compositor);
    ydesk::WallpaperLifetimeTest::Run(gpu);
    return 0;
}
