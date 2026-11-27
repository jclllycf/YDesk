// Appended to the generated Control Center mod by Build-ControlCenterStandalone.ps1: starts the mod without Windhawk.
// YDesk's loader (xamldump.exe --control-center) makes the shell host load this DLL through XAML diagnostics; the DLL
// pins itself, and a thread runs the mod's own Wh_ModInit / Wh_ModAfterInit. Only ShellHost.exe and
// ShellExperienceHost.exe are served; in any other process the DLL does nothing and lets go.
#include <tlhelp32.h>
#include <shellapi.h>

namespace {
bool StandaloneTarget() {
    WCHAR path[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) return false;
    PCWSTR name = wcsrchr(path, L'\\');
    name = name ? name + 1 : path;
    return !_wcsicmp(name, L"ShellHost.exe") || !_wcsicmp(name, L"ShellExperienceHost.exe");
}

// Windows' flyouts take their side and their slide direction from the taskbar location the shell reads from the
// registry (HKCU\...\Explorer\Advanced, TaskbarLocation: an ABE_* edge). The Windows taskbar is hidden and YDesk's bar is
// at the top, so in these two hosts the value is read as "top": the panels then open under the bar and slide down from
// it. Only what the host reads is changed; the stored value is not touched.
using RegGetValueW_t = decltype(&RegGetValueW);
RegGetValueW_t g_regGetValue = nullptr;
// Only Quick Settings (ShellHost) is told the taskbar is at the top. Win+N (ShellExperienceHost) comes from the right edge as Windows
// slides it: told "top" it came from above, its window stopped above the screen (y -279) and would not open again.
static bool TaskbarTopHost() {
    static int host = -1;
    if (host < 0) {
        WCHAR path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        PCWSTR name = wcsrchr(path, L'\\');
        host = name && !_wcsicmp(name + 1, L"ShellHost.exe") ? 1 : 0;
    }
    return host == 1;
}

LONG WINAPI RegGetValueHook(HKEY key, LPCWSTR subKey, LPCWSTR value, DWORD flags, LPDWORD type, PVOID data, LPDWORD size) {
    DWORD capacity = size ? *size : 0;
    LONG result = g_regGetValue(key, subKey, value, flags, type, data, size);
    if (TaskbarTopHost() && subKey && value && data && capacity >= sizeof(DWORD) && (flags & RRF_RT_REG_DWORD) && key == HKEY_CURRENT_USER &&
        !_wcsicmp(subKey, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced") && !_wcsicmp(value, L"TaskbarLocation")) {
        static LONG logged = 0;
        if (InterlockedIncrement(&logged) <= 3) Wh_Log(L"standalone: TaskbarLocation read (%ld) -> top", result);
        *static_cast<DWORD*>(data) = ABE_TOP;
        if (size) *size = sizeof(DWORD);
        if (type) *type = REG_DWORD;
        return ERROR_SUCCESS;
    }
    return result;
}

DWORD WINAPI StandaloneThread(LPVOID) {
    Wh_Log(L"standalone: start");
    // Win+N's sandbox cannot read %LOCALAPPDATA%\YDesk\settings.ini; YDesk keeps a copy in this host's temp folder
    // (backdrop_snapshot.h MirrorSettings), read as the settings here: the glass button's light / dark / automatic and the rest.
    if (!TaskbarTopHost()) {
        WCHAR temp[MAX_PATH]{};
        if (GetTempPathW(MAX_PATH, temp)) {
            std::wstring copy = std::wstring(temp) + L"ydesk-settings.ini";
            if (GetFileAttributesW(copy.c_str()) != INVALID_FILE_ATTRIBUTES) ydesk::LabSettingsPath() = copy;
        }
    }
    MH_STATUS initialized = MH_Initialize();
    if (initialized != MH_OK && initialized != MH_ERROR_ALREADY_INITIALIZED) return 1;
    if (HMODULE kernelBase = GetModuleHandleW(L"kernelbase.dll"))
        if (void* target = reinterpret_cast<void*>(GetProcAddress(kernelBase, "RegGetValueW")))
            Wh_SetFunctionHook(target, reinterpret_cast<void*>(RegGetValueHook), reinterpret_cast<void**>(&g_regGetValue));
    if (!Wh_ModInit()) { Wh_Log(L"standalone: Wh_ModInit failed"); return 1; }
    MH_EnableHook(MH_ALL_HOOKS);
    Wh_ModAfterInit();
    Wh_Log(L"standalone: running");
    try {
        (void)ydesk::GlassFieldShader();
        (void)ydesk::GlassStudioShader();
    } catch (...) {}
    return 0;
}
}  // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        if (!StandaloneTarget()) return TRUE;
        HMODULE pinned = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                           reinterpret_cast<PCWSTR>(&DllMain), &pinned);
        static LONG started = 0;
        if (InterlockedExchange(&started, 1) == 0) {
            if (HANDLE thread = CreateThread(nullptr, 0, StandaloneThread, nullptr, 0, nullptr)) CloseHandle(thread);
        }
    }
    return TRUE;
}
