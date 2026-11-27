// Runtime Manager: chord parsing, single ownership, both routing paths (RegisterHotKey and the
// single low-level hook), enable/disable/failure isolation, usage accounting. Local-safe: the
// injected chords (Ctrl+Alt+Shift+F11, Win+Ctrl+Shift+F12) have no meaning in Windows.
#include "../src/module_manager.h"
#include <cstdio>
#include <map>

static int g_failed = 0;
static void Check(char const* name, bool ok, std::string detail = {}) {
    std::printf("%s %s %s\n", ok ? "PASS" : "FAIL", name, detail.c_str());
    if (!ok) ++g_failed;
}
static void Tap(std::initializer_list<WORD> keys) {
    for (auto k : keys) { INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = k; SendInput(1, &in, sizeof(in)); }
    for (auto it = std::rbegin(keys); it != std::rend(keys); ++it) { INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = *it; in.ki.dwFlags = KEYEVENTF_KEYUP; SendInput(1, &in, sizeof(in)); }
}

struct Fake : ydesk::Module {
    Fake(std::wstring id, std::wstring chord, bool failEnable = false) : m_id(std::move(id)), m_chord(std::move(chord)), m_fail(failEnable) {}
    std::wstring Id() const override { return m_id; }
    std::wstring Title() const override { return m_id; }
    std::wstring DefaultChord() const override { return m_chord; }
    ydesk::HotkeyRouter::Condition ChordCondition() const override { return condition; }
    bool Enable(std::wstring& error) override { ++enables; if (m_fail) { error = L"boom"; return false; } on = true; return true; }
    void Disable() override { on = false; ++disables; }
    void OnChord() override { ++hits; }
    ydesk::ModuleState State() const override { return on ? ydesk::ModuleState::Running : ydesk::ModuleState::Off; }
    std::wstring m_id, m_chord; bool m_fail; std::atomic<bool> on{false}; std::atomic<int> hits{0}, enables{0}, disables{0};
    ydesk::HotkeyRouter::Condition condition = nullptr;
};

int wmain() {
    using namespace ydesk;
    // Parsing and formatting.
    auto c = ParseChordText(L"Win + Shift + C");
    Check("parse Win+Shift+C", c.modifiers == (MOD_WIN | MOD_SHIFT) && c.key == 'C' && FormatChord(c) == L"Win+Shift+C");
    Check("parse F11", ParseChordText(L"ctrl+alt+shift+F11").key == VK_F11);
    Check("reject bare key", !ParseChordText(L"C").Valid());
    Check("reject two keys", !ParseChordText(L"Ctrl+A+B").Valid());
    Check("reject unknown", !ParseChordText(L"Ctrl+Banana").Valid());

    std::map<std::wstring, std::map<std::wstring, std::wstring>> settings;
    auto reader = [&](std::wstring const& id, std::wstring const& key, std::wstring const& fallback) { auto& m = settings[id]; return m.count(key) ? m[key] : fallback; };
    std::vector<std::wstring> log;
    ModuleManager manager(reader, [&](std::wstring const& t) { log.push_back(t); });
    auto a = std::make_unique<Fake>(L"alpha", L"Ctrl+Alt+Shift+F11");
    auto b = std::make_unique<Fake>(L"beta", L"Win+Ctrl+Shift+F12");
    auto d = std::make_unique<Fake>(L"dup", L"Ctrl+Alt+Shift+F11");
    auto bad = std::make_unique<Fake>(L"bad", L"Ctrl+Alt+Shift+F10", true);
    auto* pa = a.get(); auto* pb = b.get(); auto* pd = d.get(); auto* pbad = bad.get();
    manager.Add(std::move(a)); manager.Add(std::move(b)); manager.Add(std::move(d)); manager.Add(std::move(bad));

    Check("nothing enabled by default, no hook, no chord", [&] { manager.Apply(); return pa->enables == 0 && !manager.Router().HookInstalled(); }());
    settings[L"alpha"][L"enabled"] = L"1"; settings[L"beta"][L"enabled"] = L"1"; settings[L"dup"][L"enabled"] = L"1"; settings[L"bad"][L"enabled"] = L"1";
    manager.Apply();
    Check("alpha running, chord owned via RegisterHotKey", pa->on && manager.Chord(L"alpha").status == ChordStatus::Owned && !manager.Chord(L"alpha").viaHook);
    Check("beta running, Win chord owned via the single hook", pb->on && manager.Chord(L"beta").status == ChordStatus::Owned && manager.Chord(L"beta").viaHook && manager.Router().HookInstalled());
    auto dupInfo = manager.Chord(L"dup");
    Check("duplicate chord rejected, owner reported", pd->on && dupInfo.status == ChordStatus::Conflict && dupInfo.owner == L"alpha");
    Check("failing module isolated, reported failed, others unaffected", !pbad->on && pbad->enables == 1 && pa->on && pb->on && manager.ReportJson().find("\"error\":\"boom\"") != std::string::npos);

    Sleep(300);
    Tap({VK_CONTROL, VK_MENU, VK_SHIFT, VK_F11});
    Tap({VK_LWIN, VK_CONTROL, VK_SHIFT, VK_F12});
    for (int i = 0; i < 30 && !(pa->hits == 1 && pb->hits == 1); ++i) Sleep(100);
    Check("RegisterHotKey chord reaches only its owner", pa->hits == 1 && pd->hits == 0, "alpha=" + std::to_string(pa->hits) + " dup=" + std::to_string(pd->hits));
    Check("hook chord reaches its owner", pb->hits == 1, "beta=" + std::to_string(pb->hits));

    // Hand-off: while a module's own process owns the chord, the router must not also fire it.
    pa->suspendChord(); Sleep(100);
    Check("suspended chord reported", manager.Chord(L"alpha").status == ChordStatus::Suspended);
    Tap({VK_CONTROL, VK_MENU, VK_SHIFT, VK_F11}); Sleep(400);
    Check("suspended chord does not fire", pa->hits == 1);
    pa->resumeChord(); Sleep(100);
    Tap({VK_CONTROL, VK_MENU, VK_SHIFT, VK_F11}); for (int i = 0; i < 20 && pa->hits < 2; ++i) Sleep(100);
    Check("resumed chord fires again", pa->hits == 2);

    // Changing the chord in settings re-claims; the old chord is free again.
    settings[L"alpha"][L"hotkey"] = L"Ctrl+Alt+Shift+F9"; manager.Apply(L"alpha");
    Check("chord changed live", FormatChord(manager.Chord(L"alpha").chord) == L"Ctrl+Alt+Shift+F9" && manager.Chord(L"alpha").status == ChordStatus::Owned);
    Tap({VK_CONTROL, VK_MENU, VK_SHIFT, VK_F11}); Sleep(400);
    Check("old chord no longer fires", pa->hits == 2);

    // Disabling releases chord and hook.
    settings[L"beta"][L"enabled"] = L"0"; manager.Apply(L"beta");
    Check("disable releases the Win chord and the hook", !pb->on && manager.Chord(L"beta").status == ChordStatus::None && !manager.Router().HookInstalled());
    int before = pb->hits; Tap({VK_LWIN, VK_CONTROL, VK_SHIFT, VK_F12}); Sleep(400);
    Check("released chord stays silent", pb->hits == before);

    static std::atomic<bool> allowed{false};
    auto scoped = std::make_unique<Fake>(L"scoped", L"Ctrl+Alt+Shift+F8");
    scoped->condition = [] { return allowed.load(); };
    auto* ps = scoped.get();
    manager.Add(std::move(scoped));
    settings[L"scoped"][L"enabled"] = L"1";
    manager.Apply(L"scoped");
    auto scopedInfo = manager.Chord(L"scoped");
    Check("scoped chord uses the hook", scopedInfo.status == ChordStatus::Owned && scopedInfo.viaHook);
    Tap({VK_CONTROL, VK_MENU, VK_SHIFT, VK_F8});
    Sleep(200);
    Check("scoped chord is ignored outside its context", ps->hits == 0);
    allowed = true;
    Tap({VK_CONTROL, VK_MENU, VK_SHIFT, VK_F8});
    for (int i = 0; i < 20 && ps->hits != 1; ++i) Sleep(50);
    Check("scoped chord fires inside its context", ps->hits == 1);

    // Repeated failures pause the module instead of looping.
    manager.Apply(L"bad"); manager.Apply(L"bad");
    int enablesAfterThree = pbad->enables; manager.Apply(L"bad");
    Check("failure loop stops after 3 attempts", enablesAfterThree == 3 && pbad->enables == 3 && manager.ReportJson().find("\"state\":\"paused\"") != std::string::npos);

    // Usage accounting on a real child process.
    STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{}; wchar_t cmd[] = L"cmd.exe /c ping -n 4 127.0.0.1 >nul";
    if (CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        auto u = UsageOfProcess(pi.hProcess);
        Check("usage of a live child", u.processes == 1 && u.workingSet > 0 && u.privateBytes > 0);
        WaitForSingleObject(pi.hProcess, 8000);
        Check("usage of an exited child is empty", UsageOfProcess(pi.hProcess).processes == 0);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    manager.DisableAll();
    Check("DisableAll stops everything and drops the hook", !pa->on && !manager.Router().HookInstalled());
    std::printf("%s\n", g_failed ? "RESULT FAILED" : "RESULT OK");
    return g_failed ? 1 : 0;
}
