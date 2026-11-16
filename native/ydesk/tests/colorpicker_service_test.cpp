// Pure parsing/policy checks always; the live chain (hotkey -> on-demand start -> idle release)
// only when argv[1] is the original ColorPickerUI.exe and argv[2] a result file.
#include "../src/colorpicker_service.h"
#include <cassert>
#include <cstdio>

static std::string g_log;
static int g_failed = 0;
static void Check(char const* name, bool ok, std::string detail = {}) {
    g_log += std::string(ok ? "PASS " : "FAIL ") + name + (detail.empty() ? "" : " " + detail) + "\n";
    if (!ok) ++g_failed;
}
static void Key(WORD vk, bool up) { INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = vk; in.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0; SendInput(1, &in, sizeof(in)); }

int wmain(int argc, wchar_t** argv) {
    using namespace ydesk;
    auto d = ParseColorPickerChord("");
    Check("default chord", d.modifiers == (MOD_WIN | MOD_SHIFT) && d.key == 'C');
    auto c = ParseColorPickerChord(R"({"properties":{"DefaultActivationShortcut":{"win":true,"code":67},"ActivationShortcut":{"win":false,"ctrl":true,"alt":false,"shift":true,"code":69,"key":""},"changecursor":{"value":false}}})");
    Check("parsed chord (Ctrl+Shift+E)", c.modifiers == (MOD_CONTROL | MOD_SHIFT) && c.key == 69);
    Check("bad code falls back", ParseColorPickerChord(R"({"ActivationShortcut":{"win":true,"code":0}})").key == 'C');
    Check("idle policy", !ShouldReleaseColorPicker(1000, 900, 500) && ShouldReleaseColorPicker(1500, 900, 500));
    if (argc == 3) {
        ColorPickerService service(argv[1], 25000);
        Check("service starts", service.Start());
        Check("YDesk owns the chord while picker is stopped", service.HotkeyOwned() && !service.Module().Running(), "error=" + std::to_string(service.HotkeyError()));
        Sleep(500);
        Key(VK_LWIN, false); Key(VK_SHIFT, false); Key('C', false); Key('C', true); Key(VK_SHIFT, true); Key(VK_LWIN, true);
        bool started = false;
        for (int i = 0; i < 400 && !(started = service.Module().Running()); ++i) Sleep(100);
        Check("hotkey starts the original on demand", started);
        Sleep(6000);
        auto usage = service.Module().Usage();
        Check("chord handed to the original while running", !service.HotkeyOwned() && service.Module().Running(), "ws=" + std::to_string(usage.workingSet >> 20) + " MB private=" + std::to_string(usage.privateBytes >> 20) + " MB");
        bool released = false;
        for (int i = 0; i < 700 && !(released = !service.Module().Running()); ++i) Sleep(100);
        Check("idle release stops the process", released);
        Sleep(6000);
        Check("YDesk owns the chord again after release", service.HotkeyOwned());
        service.Stop();
        Sleep(300);
        HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\PowerToys_ColorPicker_InstanceMutex");
        Check("nothing left behind", mutex == nullptr);
        if (mutex) CloseHandle(mutex);
        HANDLE file = CreateFileW(argv[2], GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) { DWORD w; std::string out = g_log + (g_failed ? "RESULT FAILED\n" : "RESULT OK\n"); WriteFile(file, out.data(), static_cast<DWORD>(out.size()), &w, nullptr); CloseHandle(file); }
    }
    g_log += g_failed ? "RESULT FAILED\n" : "RESULT OK\n";
    std::fputs(g_log.c_str(), stdout);
    return g_failed ? 1 : 0;
}
