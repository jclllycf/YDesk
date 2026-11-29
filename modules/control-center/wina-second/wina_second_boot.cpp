// ShellPanels\WinASecond\ydesk-control-center.dll: what YDesk's loader (xamldump.exe beside it, --inject-control-center)
// puts into ShellHost.exe when [skin] winalook=second. It loads the saved Win+A "second theme" binary unchanged from this
// folder (windhawk.dll there is YDesk's stand-in for Windhawk) and starts it as Windhawk would: InternalWhModPtr set,
// Wh_ModInit, the hooks applied, Wh_ModAfterInit. It carries the usual module name, so YDesk's own Control Center DLL is
// not loaded into the same host as well.
#include <windows.h>

#include <cstdio>
#include <string>

static HMODULE g_self = nullptr;

static void Log(wchar_t const* text) {
    wchar_t path[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, path);
    if (!n || n > MAX_PATH - 40) return;
    wcscat_s(path, L"ydesk-wina-second.log");
    if (FILE* f = _wfopen(path, L"a, ccs=UTF-8")) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        fwprintf(f, L"%02d:%02d:%02d.%03d [%lu] %ls\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, GetCurrentProcessId(), text);
        fclose(f);
    }
}

static DWORD WINAPI Start(void*) {
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(g_self, self, MAX_PATH);
    std::wstring dir(self);
    dir.resize(dir.find_last_of(L'\\') + 1);
    std::wstring mod = dir + L"local@ydesk-control-center_0.1.0_134059.dll";
    HMODULE m = LoadLibraryExW(mod.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) { Log((L"second theme: load failed " + std::to_wstring(GetLastError())).c_str()); return 1; }
    HMODULE shim = GetModuleHandleW(L"windhawk.dll");
    auto apply = shim ? reinterpret_cast<void (*)()>(GetProcAddress(shim, "YDeskShim_ApplyHooks")) : nullptr;
    if (auto modPtr = reinterpret_cast<void**>(GetProcAddress(m, "InternalWhModPtr"))) *modPtr = m;
    auto init = reinterpret_cast<BOOL (*)()>(GetProcAddress(m, "_Z10Wh_ModInitv"));
    auto after = reinterpret_cast<void (*)()>(GetProcAddress(m, "_Z15Wh_ModAfterInitv"));
    if (!init || !apply) { Log(L"second theme: entry points missing"); return 1; }
    if (!init()) { Log(L"second theme: Wh_ModInit returned FALSE"); return 1; }
    apply();
    if (after) after();
    Log(L"second theme: started (Wh_ModInit, hooks applied, Wh_ModAfterInit)");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = instance;
        HMODULE pinned;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&Start), &pinned);
        if (HANDLE t = CreateThread(nullptr, 0, Start, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
