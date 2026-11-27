#include <windows.h>
#include <string>
#include <cassert>
#include <cstdio>
#include "../src/integrated_runtime.h"

static LRESULT CALLBACK FixtureProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_CLOSE) { DestroyWindow(hwnd); return 0; }
    if (message == WM_TIMER) { DestroyWindow(hwnd); return 0; }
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
        auto window = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"YDesk test fixture", WS_POPUP,
                                      -32000, -32000, 16, 16, nullptr, nullptr, wc.hInstance, nullptr);
        assert(window && SetTimer(window, 1, 30000, nullptr));
        MSG message{}; while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
        return 0;
    }
    auto root = RuntimeProductDirectory();
    assert(argc == 1);
    LabSettingsPath() = root + L"test-settings.ini";
    assert(WritePrivateProfileStringW(L"runtime", L"bundled", L"1", SettingsPath().c_str()));
    assert(!BundledPowerToysDirectory().empty());
    auto other = root + L"unrelated\\";
    assert(RuntimeLaunch(other + L"PowerToys.exe", L"") == 0);
    Sleep(500);
    assert(RuntimeProcesses(other + L"PowerToys.exe", true).size() == 1);
    assert(RunIntegratedRuntime(L"start-all") == 0);
    assert(RunIntegratedRuntime(L"start-power") == 0);
    assert(RuntimeProcesses(BundledPowerToysDirectory() + L"PowerToys.exe", true).size() == 1);
    auto stopped = RunIntegratedRuntime(L"stop-all");
    if (stopped) fprintf(stderr, "Bundled runner stop returned %lu\n", stopped);
    assert(stopped == 0);
    assert(RuntimeProcesses(BundledPowerToysDirectory() + L"PowerToys.exe", true).empty());
    assert(RuntimeProcesses(other + L"PowerToys.exe", true).size() == 1);
    assert(StopPowerToysAt(other) == 0);
    assert(!RuntimePathInside(root + L"unrelated-sibling\\PowerToys.exe", other));
    puts("PASS original-style window shutdown; exact ownership; start idempotency; unrelated instance preserved");
    assert(RunIntegratedRuntime(L"enable:chrome-wheel-scroll-tabs") == ERROR_NOT_SUPPORTED);
    assert(RunIntegratedRuntime(L"start-adapters") == ERROR_NOT_SUPPORTED);
    assert(RunIntegratedRuntime(L"stop-adapters") == ERROR_NOT_SUPPORTED);
    assert(RunIntegratedRuntime(L"unknown") == ERROR_INVALID_PARAMETER);
    puts("PASS legacy adapter commands do not manage any runtime");
}
