#pragma once

#include <windows.h>
#include <objbase.h>
#include <memory>
#include <new>
#include <utility>

namespace ydesk {

// Each probe has its own single-flight flag. Reuse Windows workers even for
// the once-per-second fullscreen check. No thread holds a Dock reference.
template<class State, class Query>
void SubmitShellProbe(std::shared_ptr<State> const& state, Query query) {
    struct Work {
        std::shared_ptr<State> result;
        Query query;
        static void CALLBACK Run(PTP_CALLBACK_INSTANCE, void* context) noexcept {
            std::unique_ptr<Work> work(static_cast<Work*>(context));
            HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (SUCCEEDED(hr)) {
                work->query(*work->result);
                CoUninitialize();
            }
            work->result->busy = false;
        }
    };
    auto* work = new (std::nothrow) Work{state, std::move(query)};
    if (!work || !TrySubmitThreadpoolCallback(&Work::Run, work, nullptr)) {
        delete work;
        state->busy = false;
    }
}

}  // namespace ydesk
