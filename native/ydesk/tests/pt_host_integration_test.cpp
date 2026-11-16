// YDesk Runtime Manager + the ORIGINAL Always On Top module DLL, run by ydesk-pt-host.exe.
// argv: <ydesk-pt-host.exe> <PowerToys dir>. No PowerToys install is needed or touched.
#include "../src/pt_host_module.h"
#include <cstdio>
#include <map>

static int g_failed = 0;
static void Check(char const* name, bool ok, std::string detail = {}) { std::printf("%s %s %s\n", ok ? "PASS" : "FAIL", name, detail.c_str()); if (!ok) ++g_failed; }
static void Tap(std::initializer_list<WORD> keys) {
    for (auto k : keys) { INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = k; SendInput(1, &in, sizeof(in)); }
    for (auto it = std::rbegin(keys); it != std::rend(keys); ++it) { INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = *it; in.ki.dwFlags = KEYEVENTF_KEYUP; SendInput(1, &in, sizeof(in)); }
}
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

int wmain(int argc, wchar_t** argv) {
    using namespace ydesk;
    if (argc != 3) return 2;
    std::map<std::wstring, std::map<std::wstring, std::wstring>> s;
    auto read = [&](std::wstring const& id, std::wstring const& key, std::wstring const& fb) { auto& m = s[id]; return m.count(key) ? m[key] : fb; };
    ModuleManager manager(read, [](std::wstring const& t) { std::printf("  log: %ls\n", t.c_str()); });
    auto aot = std::make_unique<PtHostModule>(PtHostSpec{L"alwaysontop", L"Always On Top", L"PowerToys.AlwaysOnTopModuleInterface.dll"}, argv[1], argv[2]);
    auto* pa = aot.get();
    manager.Add(std::move(aot));
    manager.Apply();
    Check("disabled by default: no host process", !pa->Alive());
    s[L"alwaysontop"][L"enabled"] = L"1";
    auto t0 = GetTickCount64(); manager.Apply();
    Check("enabled: original module running in the host", pa->State() == ModuleState::Running, "startup " + std::to_string(GetTickCount64() - t0) + " ms");
    auto u = pa->Usage();
    Check("resources attributed to host + module's own process", u.processes >= 2 && u.workingSet > 0, "processes=" + std::to_string(u.processes) + " ws=" + std::to_string(u.workingSet >> 20) + " MB private=" + std::to_string(u.privateBytes >> 20) + " MB");
    Check("module's default chords discovered (3 slots) and owned via the single hook", manager.Chord(L"alwaysontop", L"0").status == ChordStatus::Owned && manager.Chord(L"alwaysontop", L"1").status == ChordStatus::Owned &&
          manager.Chord(L"alwaysontop", L"2").status == ChordStatus::Owned && manager.Router().HookInstalled(), std::to_string(manager.Chord(L"alwaysontop", L"0").chord.key) + " / " + std::to_string(manager.Chord(L"alwaysontop", L"1").chord.key));

    WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"YDeskAotTarget"; RegisterClassW(&wc);
    HWND target = CreateWindowExW(0, wc.lpszClassName, L"YDesk AOT target", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200, 400, 300, nullptr, nullptr, wc.hInstance, nullptr);
    SwitchToThisWindow(target, TRUE); Sleep(600);
    auto topmost = [&] { return (GetWindowLongW(target, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; };
    Check("target window starts not topmost", !topmost());
    Tap({VK_LWIN, VK_CONTROL, 'T'});
    for (int i = 0; i < 40 && !topmost(); ++i) { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(100); }
    Check("chord pins the foreground window (original module did the work)", topmost());
    Tap({VK_LWIN, VK_CONTROL, 'T'});
    for (int i = 0; i < 40 && topmost(); ++i) { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(100); }
    Check("chord again unpins it", !topmost());
    DestroyWindow(target);

    s[L"alwaysontop"][L"enabled"] = L"0"; manager.Apply(L"alwaysontop");
    Sleep(500);
    Check("disabled: no host, no module process, chords and hook released", !pa->Alive() && pa->Usage().processes == 0 && !manager.Router().HookInstalled() && manager.Chord(L"alwaysontop", L"0").status == ChordStatus::None);
    std::printf("%s\n", g_failed ? "RESULT FAILED" : "RESULT OK");
    return g_failed ? 1 : 0;
}
