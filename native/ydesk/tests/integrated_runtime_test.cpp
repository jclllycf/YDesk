#include <windows.h>
#include <string>
#include <cassert>
#include <cstdio>
namespace ydesk { inline std::wstring SettingsPath() { return L"unused-test-settings.ini"; } }
#include "../src/integrated_runtime.h"

static LRESULT CALLBACK FixtureProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_CLOSE) { DestroyWindow(hwnd); return 0; }
    if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(hwnd, message, wp, lp);
}
int wmain(int argc, wchar_t** argv) {
    using namespace ydesk;
    wchar_t self[32768]{}; GetModuleFileNameW(nullptr, self, 32768);
    if (std::wstring(self).ends_with(L"PowerToys.exe")) {
        WNDCLASSW wc{}; wc.lpszClassName = L"PToyTrayIconWindow";
        wc.lpfnWndProc = FixtureProc; wc.hInstance = GetModuleHandleW(nullptr);
        assert(RegisterClassW(&wc));
        assert(CreateWindowW(wc.lpszClassName, L"YDesk test fixture", 0, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr));
        MSG message{}; while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
        return 0;
    }
    auto root = RuntimeProductDirectory();
    assert(argc == 1 && !BundledPowerToysDirectory().empty());
    auto other = root + L"unrelated\\";
    assert(RuntimeLaunch(other + L"PowerToys.exe", L"") == 0);
    Sleep(500);
    assert(RuntimeProcesses(other + L"PowerToys.exe", true).size() == 1);
    assert(RunIntegratedRuntime(L"start-power") == 0);
    assert(RunIntegratedRuntime(L"start-power") == 0);
    assert(RuntimeProcesses(BundledPowerToysDirectory() + L"PowerToys.exe", true).size() == 1);
    assert(RunIntegratedRuntime(L"stop-power") == 0);
    assert(RuntimeProcesses(BundledPowerToysDirectory() + L"PowerToys.exe", true).empty());
    assert(RuntimeProcesses(other + L"PowerToys.exe", true).size() == 1);
    assert(StopPowerToysAt(other) == 0);
    assert(!RuntimePathInside(root + L"unrelated-sibling\\PowerToys.exe", other));
    puts("PASS original-style window shutdown; exact ownership; start idempotency; unrelated instance preserved");
    assert(IntegratedAdapterState(L"not-selected") == -1);
    assert(SetIntegratedAdapter(L"not-selected", false) == ERROR_FILE_NOT_FOUND);
    auto ini = BundledAdapterDirectory() + L"Data\\Engine\\Mods\\chrome-wheel-scroll-tabs.ini";
    assert(WritePrivateProfileStringW(L"Settings", L"custom", L"keep", ini.c_str()));
    assert(SetIntegratedAdapter(L"chrome-wheel-scroll-tabs", false) == 0);
    wchar_t value[32]{};
    GetPrivateProfileStringW(L"Settings", L"custom", L"", value, 32, ini.c_str());
    assert(std::wstring(value) == L"keep");
    if (ExternalAdapterControllerRunning()) {
        assert(RunIntegratedRuntime(L"enable:chrome-wheel-scroll-tabs") == ERROR_ALREADY_EXISTS);
        assert(IntegratedAdapterState(L"chrome-wheel-scroll-tabs") == 0);
        assert(RunIntegratedRuntime(L"start-adapters") == ERROR_ALREADY_EXISTS);
    }
    assert(RunIntegratedRuntime(L"stop-adapters") == 0); // no own daemon: never address the external one
    assert(RunIntegratedRuntime(L"unknown") == ERROR_INVALID_PARAMETER);
    puts("PASS selected adapter whitelist; unknown preferences preserved; external duplication guarded");
}
