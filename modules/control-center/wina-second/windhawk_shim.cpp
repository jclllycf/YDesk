// windhawk.dll for YDesk (no Windhawk installed or running): the small part of Windhawk's mod API that the saved Win+A
// "second theme" binary (local@ydesk-control-center_0.1.0_134059.dll, user 2026-11-06 "第二风格…先单独保留") imports.
// That binary is loaded unchanged; this file stands in for Windhawk's engine. Hooks are MinHook's. Settings are the
// mod's own defaults of that time (theme YDesk = the macOS look, glass on, motion on, no extra styles).
#include <windows.h>
#include <shlobj.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

#include "MinHook.h"

typedef struct tagWH_GET_URL_CONTENT_OPTIONS WH_GET_URL_CONTENT_OPTIONS;
typedef struct tagWH_URL_CONTENT WH_URL_CONTENT;

static bool g_init = false;      // MinHook started
static bool g_applied = false;   // the mod's init is over: later hooks are enabled at once

static void Ensure() {
    if (!g_init) {
        MH_STATUS s = MH_Initialize();
        g_init = s == MH_OK || s == MH_ERROR_ALREADY_INITIALIZED;
    }
}

static void Format(wchar_t* out, size_t n, PCWSTR name, va_list args) {
    _vsnwprintf_s(out, n, _TRUNCATE, name, args);
}

extern "C" {

__declspec(dllexport) BOOL InternalWh_IsLogEnabled(void*) { return FALSE; }
__declspec(dllexport) void InternalWh_Log(void*, PCWSTR, va_list) {}

__declspec(dllexport) int InternalWh_GetIntSetting(void*, PCWSTR valueName, va_list args) {
    wchar_t name[256];
    Format(name, 256, valueName, args);
    if (!wcscmp(name, L"glass") || !wcscmp(name, L"motion")) return 1;
    return 0;
}

__declspec(dllexport) PCWSTR InternalWh_GetStringSetting(void*, PCWSTR valueName, va_list args) {
    wchar_t name[256];
    Format(name, 256, valueName, args);
    return _wcsdup(!wcscmp(name, L"theme") ? L"YDesk" : L"");
}

__declspec(dllexport) void InternalWh_FreeStringSetting(void*, PCWSTR string) { free(const_cast<wchar_t*>(string)); }

__declspec(dllexport) size_t InternalWh_GetBinaryValue(void*, PCWSTR, void*, size_t) { return 0; }
__declspec(dllexport) BOOL InternalWh_SetBinaryValue(void*, PCWSTR, const void*, size_t) { return TRUE; }

__declspec(dllexport) size_t InternalWh_GetModStoragePath(void*, PWSTR pathBuffer, size_t bufferChars) {
    wchar_t path[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH);
    if (!n || n > MAX_PATH - 40) return 0;
    wcscat_s(path, L"\\YDesk\\WinASecond");
    CreateDirectoryW(path, nullptr);
    if (!pathBuffer || bufferChars <= wcslen(path)) return 0;
    wcscpy_s(pathBuffer, bufferChars, path);
    return wcslen(path);
}

__declspec(dllexport) const WH_URL_CONTENT* InternalWh_GetUrlContent(void*, PCWSTR, const WH_GET_URL_CONTENT_OPTIONS*) { return nullptr; }
__declspec(dllexport) void InternalWh_FreeUrlContent(void*, const WH_URL_CONTENT*) {}

__declspec(dllexport) BOOL InternalWh_SetFunctionHook(void*, void* targetFunction, void* hookFunction, void** originalFunction) {
    Ensure();
    if (MH_CreateHook(targetFunction, hookFunction, originalFunction) != MH_OK) return FALSE;
    if (g_applied) MH_EnableHook(targetFunction);
    return TRUE;
}

// Called by the boot DLL once the mod's Wh_ModInit has returned, as Windhawk applies the hooks set during init.
__declspec(dllexport) void YDeskShim_ApplyHooks() {
    Ensure();
    MH_EnableHook(MH_ALL_HOOKS);
    g_applied = true;
}

}  // extern "C"
