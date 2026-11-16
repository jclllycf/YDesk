// Real adapters on the real Runtime Manager (no YDesk UI): Awake + hosted Color Picker.
// argv: <ColorPickerUI.exe>. Injects the Win+Shift+C chord with SendInput.
#include "../src/module_adapters.h"
#include <cstdio>
#include <map>

static int g_failed = 0;
static void Check(char const* name, bool ok, std::string detail = {}) { std::printf("%s %s %s\n", ok ? "PASS" : "FAIL", name, detail.c_str()); if (!ok) ++g_failed; }
static void Tap(std::initializer_list<WORD> keys) {
    for (auto k : keys) { INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = k; SendInput(1, &in, sizeof(in)); }
    for (auto it = std::rbegin(keys); it != std::rend(keys); ++it) { INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = *it; in.ki.dwFlags = KEYEVENTF_KEYUP; SendInput(1, &in, sizeof(in)); }
}
int wmain(int argc, wchar_t** argv) {
    using namespace ydesk;
    if (argc != 2) return 2;
    ULONG baseline = AggregatedExecutionState();
    std::map<std::wstring, std::map<std::wstring, std::wstring>> s;
    auto read = [&](std::wstring const& id, std::wstring const& key, std::wstring const& fb) {
        if (id == L"awake" && key == L"enabled") return std::wstring(s[L"awake"][L"mode"].empty() || s[L"awake"][L"mode"] == L"passive" ? L"0" : L"1");
        auto& m = s[id]; return m.count(key) ? m[key] : fb; };
    {
        ModuleManager manager(read, [](std::wstring const& t) { std::printf("  log: %ls\n", t.c_str()); });
        auto awake = std::make_unique<AwakeAdapter>(read); auto* pa = awake.get();
        auto picker = std::make_unique<ColorPickerAdapter>(argv[1], read, 12000); auto* pp = picker.get();
        manager.Add(std::move(awake)); manager.Add(std::move(picker));
        manager.Apply();
        Check("defaults: both off, no process, no hook", pa->State() == ModuleState::Off && !pp->Core().Running() && !manager.Router().HookInstalled());

        s[L"awake"][L"mode"] = L"indefinite"; s[L"awake"][L"display"] = L"1"; s[L"colorpicker"][L"enabled"] = L"1";
        manager.Apply();
        Sleep(300);
        auto held = AggregatedExecutionState();
        Check("Awake holds system+display", (held & ES_SYSTEM_REQUIRED) && (held & ES_DISPLAY_REQUIRED));
        Check("Color Picker enabled: chord owned through the single hook, no process yet", manager.Chord(L"colorpicker").status == ChordStatus::Owned && manager.Chord(L"colorpicker").viaHook && !pp->Core().Running());

        Tap({VK_LWIN, VK_SHIFT, 'C'});
        bool started = false; for (int i = 0; i < 400 && !(started = pp->Core().Running()); ++i) Sleep(100);
        Check("chord starts the original on demand", started);
        for (int i = 0; i < 200 && manager.Chord(L"colorpicker").status != ChordStatus::Suspended; ++i) Sleep(100);
        Check("chord handed to the picker while it runs (hook dropped)", manager.Chord(L"colorpicker").status == ChordStatus::Suspended && !manager.Router().HookInstalled());
        auto u = pp->Usage();
        Check("resources attributed", u.processes == 1 && u.workingSet > 0, "ws=" + std::to_string(u.workingSet >> 20) + " MB private=" + std::to_string(u.privateBytes >> 20) + " MB");
        Check("report json shows both", manager.ReportJson().find("\"id\":\"colorpicker\"") != std::string::npos && manager.ReportJson().find("\"id\":\"awake\"") != std::string::npos);

        Sleep(500); Tap({VK_ESCAPE});  // dismiss the picking overlay like a user would
        bool released = false; for (int i = 0; i < 450 && !(released = !pp->Core().Running()); ++i) Sleep(100);
        Check("idle release stops the picker process", released);
        bool back = false; for (int i = 0; i < 100 && !(back = manager.Chord(L"colorpicker").status == ChordStatus::Owned); ++i) Sleep(100);
        Check("chord re-owned by YDesk after release", back && manager.Router().HookInstalled());

        s[L"colorpicker"][L"hotkey"] = L"Ctrl+Alt+Shift+F8"; manager.Apply(L"colorpicker");
        Check("user changes the chord: Win chord and hook released, new one owned via RegisterHotKey", manager.Chord(L"colorpicker").status == ChordStatus::Owned && !manager.Chord(L"colorpicker").viaHook && !manager.Router().HookInstalled());
        s[L"awake"][L"mode"] = L"passive"; manager.Apply(L"awake");
        Sleep(200);
        if (!(baseline & ES_SYSTEM_REQUIRED)) Check("Awake off: system request released", !(AggregatedExecutionState() & ES_SYSTEM_REQUIRED));
        s[L"colorpicker"][L"enabled"] = L"0"; manager.Apply(L"colorpicker");
        Check("disabled: no chord, no hook, no process", manager.Chord(L"colorpicker").status == ChordStatus::None && !manager.Router().HookInstalled() && !pp->Core().Running());
    }
    Check("manager destruction leaves no picker", OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\PowerToys_ColorPicker_InstanceMutex") == nullptr);
    std::printf("%s\n", g_failed ? "RESULT FAILED" : "RESULT OK");
    return g_failed ? 1 : 0;
}
