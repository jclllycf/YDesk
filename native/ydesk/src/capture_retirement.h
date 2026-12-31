#pragma once

#include "log.h"
#include <roapi.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <memory>
#include <new>
#include <utility>

namespace ydesk {

// Closing a WGC session can block for seconds. Dispatcher callbacks must
// be detached on their owner. Only closed-over WinRT objects go to the worker.
struct RetiredCapture {
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session;
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool pool;
    winrt::event_token token;
    bool freeThreaded;

    void Finish() noexcept {
        auto began = GetTickCount64();
        try { if (pool && freeThreaded) pool.FrameArrived(token); } catch (...) {}
        try { if (session) session.Close(); } catch (...) {}
        try { if (pool) pool.Close(); } catch (...) {}
        if (auto took = GetTickCount64() - began; took >= 200)
            Log(L"closing a graphics capture took %llu ms", took);
    }

    static void CALLBACK Run(PTP_CALLBACK_INSTANCE, void* context) noexcept {
        std::unique_ptr<RetiredCapture> task(static_cast<RetiredCapture*>(context));
        HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
        task->Finish();
        task.reset();
        if (SUCCEEDED(hr)) RoUninitialize();
    }
};

inline void RetireCapture(winrt::Windows::Graphics::Capture::GraphicsCaptureSession& session,
                          winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool& pool,
                          winrt::event_token token, bool freeThreaded) noexcept {
    if (!session && !pool) return;
    RetiredCapture task{std::move(session), std::move(pool), token, freeThreaded};
    try { if (task.pool && !freeThreaded) task.pool.FrameArrived(token); } catch (...) {}
    auto* queued = new (std::nothrow) RetiredCapture(std::move(task));
    if (!queued) task.Finish();
    else if (!TrySubmitThreadpoolCallback(&RetiredCapture::Run, queued, nullptr)) {
        queued->Finish();
        delete queued;
    }
}

}  // namespace ydesk
