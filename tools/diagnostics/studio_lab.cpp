// Material-only entry for iterative optical validation. No product startup,
// mutex, hooks, taskbar ownership or capture can run through this executable.
#include <windows.h>
#include <inspectable.h>
#include <DispatcherQueue.h>
#include "../../native/ydesk/src/material_lab.h"
#include <shellapi.h>

int wmain(int argc, wchar_t** argv) {
    auto value = [&](wchar_t const* name) -> std::wstring {
        for (int i = 1; i + 1 < argc; ++i) if (wcscmp(argv[i], name) == 0) return argv[i + 1];
        return {};
    };
    auto caption = value(L"--caption-shot");
    ydesk::lab::GlassShotRequest shot{caption.empty() ? value(L"--glass-shot") : caption,
                                     value(L"--rect"), value(L"--scale"), value(L"--preset"),
                                     !caption.empty(), value(L"--caption-text")};
    if (shot.picture.empty() || value(L"--export").empty()) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try { return ydesk::lab::RunMaterialLab(GetModuleHandleW(nullptr), value(L"--export"), &shot); }
    catch (winrt::hresult_error const& e) {
        fwprintf(stderr, L"Studio lab failed %08X: %ls\n", static_cast<unsigned>(e.code()), e.message().c_str());
        return 1;
    }
}
