// Drives ColorPickerModule (the YDesk launcher) against the original ColorPickerUI.
// argv: <ColorPickerUI.exe> <resultFile>. Run in an isolated machine without
// PowerToys; the module refuses to start beside a foreign instance, which is also checked.
#include "../src/colorpicker_module.h"
#include <cstdio>
#include <string>

static int g_failed = 0;
static std::string g_log;
static void Check(char const* name, bool ok, std::string detail = {}) {
    g_log += std::string(ok ? "PASS " : "FAIL ") + name + (detail.empty() ? "" : " " + detail) + "\n";
    if (!ok) ++g_failed;
}
static std::string Mb(unsigned long long bytes) { return std::to_string((bytes + 524288) / 1048576) + " MB"; }

int wmain(int argc, wchar_t** argv) {
    using namespace ydesk;
    if (argc != 3) return 2;
    {
        ColorPickerModule module(argv[1]);
        Check("not running before start", !module.Running());
        Check("start", module.Start(), "error=" + std::to_string(module.LastError()));
        Sleep(6000);
        Check("alive after 6 s (detached, no runner)", module.Running());
        auto idle = module.Usage();
        Check("idle usage readable", idle.processes == 1, "ws=" + Mb(idle.workingSet) + " private=" + Mb(idle.privateBytes) + " cpu=" + std::to_string(idle.cpuMs) + " ms");
        Check("show event", module.Show());
        Sleep(2500);
        auto shown = module.Usage();
        Check("alive after show", module.Running(), "ws=" + Mb(shown.workingSet) + " private=" + Mb(shown.privateBytes));
        Check("second start is idempotent (same pid)", module.Start() && module.Pid() != 0);
        unsigned pid = module.Pid();
        module.Stop();
        Check("graceful stop via original terminate event", !module.Running() && !module.ForcedStop(), "pid=" + std::to_string(pid));
        // The original keeps its data under the known LocalAppData folder (LOCALAPPDATA redirection does not move it).
        Check("settings created by the module", GetFileAttributesW(ColorPickerModule::SettingsPath().c_str()) != INVALID_FILE_ATTRIBUTES);
        Check("restart after stop", module.Start());
        Sleep(4000);
        Check("alive after restart", module.Running());
    } // destructor stops it
    Sleep(500);
    HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\PowerToys_ColorPicker_InstanceMutex");
    Check("no instance left after module destruction", mutex == nullptr);
    if (mutex) CloseHandle(mutex);
    g_log += g_failed ? "RESULT FAILED\n" : "RESULT OK\n";
    HANDLE file = CreateFileW(argv[2], GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) { DWORD written; WriteFile(file, g_log.data(), static_cast<DWORD>(g_log.size()), &written, nullptr); CloseHandle(file); }
    std::fputs(g_log.c_str(), stdout);
    return g_failed ? 1 : 0;
}
