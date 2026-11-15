// Workspace diagnostic for the real, unchanged original runners. No settings
// writes and no forced termination; invoke from a staged YDesk product root.
#include <windows.h>
#include <string>
#include <cstdio>
namespace ydesk { inline std::wstring SettingsPath() { return L"unused-probe-settings.ini"; } }
#include "../src/integrated_runtime.h"
int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return ERROR_INVALID_PARAMETER;
    auto action = std::wstring(argv[1]);
    DWORD result = action == L"status" ? 0 : ydesk::RunIntegratedRuntime(action, argc > 2 ? argv[2] : L"");
    printf("actionResult=%lu\n", result);
    printf("ownedBackgroundExitFallbacks=%u\n", ydesk::g_backgroundForcedStops);
    for (auto const& folder : {ydesk::BundledPowerToysDirectory(), ydesk::BundledAdapterDirectory()})
        for (auto const& p : ydesk::RuntimeProcesses(folder))
            wprintf(L"owned pid=%lu private=%llu image=%ls\n", p.pid, p.privateBytes, p.image.c_str());
    return static_cast<int>(result);
}
