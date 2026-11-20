// The small part of Windhawk's mod API that the YDesk Control Center mod uses, implemented on its own (MinHook for
// hooks, fixed YDesk settings, no network), so the mod runs without Windhawk. Force-included into the generated mod
// source by Build-ControlCenterStandalone.ps1. Written from how the mod calls these functions, not from Windhawk's
// code. Nothing here talks to Windhawk or to the network.
#pragma once

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

#include "MinHook.h"

#ifndef WH_MOD_ID
#define WH_MOD_ID L"ydesk-control-center"
#endif
#ifndef WH_MOD_VERSION
#define WH_MOD_VERSION L"0.3.0"
#endif

struct WH_URL_CONTENT {
    const char* data;
    size_t length;
    int statusCode;
};
struct WH_GET_URL_CONTENT_OPTIONS {
    size_t optionsSize;
    const WCHAR* targetFilePath;
};

inline void Wh_Log(PCWSTR format, ...) {
    // Only YDesk's own lines and the loader's: the Windhawk-derived XAML engine logs every element it sees (thousands of
    // lines per panel opening, each opening and closing a file), which made Quick Settings open slowly.
    if (wcsncmp(format, L"YDesk", 5) && wcsncmp(format, L"standalone", 10)) return;
    // A short trace in the host's own temp folder (the host is sandboxed, only its own folders are writable).
    WCHAR path[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, path);
    if (!n || n > MAX_PATH - 40) return;
    wcscat_s(path, L"ydesk-cc-wh.log");
    static LONG lines = 0;
    if (InterlockedIncrement(&lines) > 4000) return;  // enough to diagnose, never a growing file
    FILE* f = _wfopen(path, L"a, ccs=UTF-8");
    if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fwprintf(f, L"%02d:%02d:%02d.%03d [%lu] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, GetCurrentProcessId());
    va_list args; va_start(args, format);
    vfwprintf(f, format, args);
    va_end(args);
    fputwc(L'\n', f);
    fclose(f);
}

// Settings: the mod's own defaults (YDesk look, glass and motion on, no user style rules).
inline PCWSTR Wh_GetStringSetting(PCWSTR name, ...) {
    PCWSTR value = L"";
    if (!wcscmp(name, L"theme")) value = L"YDesk";
    else if (!wcscmp(name, L"look")) value = L"ydesk";
    return _wcsdup(value);
}
inline void Wh_FreeStringSetting(PCWSTR value) { free(const_cast<wchar_t*>(value)); }
inline int Wh_GetIntSetting(PCWSTR name, ...) {
    if (!wcscmp(name, L"glass") || !wcscmp(name, L"motion")) return 1;
    return 0;
}

inline BOOL Wh_GetModStoragePath(PWSTR, size_t) { return FALSE; }  // (remote images are then only loaded from their source)
inline size_t Wh_GetBinaryValue(PCWSTR, void*, size_t) { return 0; }
inline BOOL Wh_SetBinaryValue(PCWSTR, const void*, size_t) { return FALSE; }
inline const WH_URL_CONTENT* Wh_GetUrlContent(PCWSTR, const WH_GET_URL_CONTENT_OPTIONS*) { return nullptr; }  // never online
inline void Wh_FreeUrlContent(const WH_URL_CONTENT*) {}

inline BOOL Wh_SetFunctionHook(void* target, void* hook, void** original) {
    return MH_CreateHook(target, hook, original) == MH_OK;
}
inline BOOL Wh_ApplyHookOperations() { return MH_EnableHook(MH_ALL_HOOKS) == MH_OK; }
