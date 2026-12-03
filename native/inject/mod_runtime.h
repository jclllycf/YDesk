// Runtime shared by every YDesk shell-adapter mod DLL (native/inject/mods/*.cpp).
// A mod is an ordinary DLL loaded into a target process by ydesk-inject.exe. DllMain only starts a thread
// (nothing heavy under the loader lock); that thread installs the hooks with MinHook (BSD-2, third_party/),
// then waits for the controller's unload event. On the event (the user switched the mod off, YDesk quit, safe
// mode) all hooks are disabled, in-flight calls get a moment to drain, and the DLL frees itself.
// A mod must never throw out of a hook and must call the original on any case it does not fully handle.
#pragma once
#include <windows.h>
#include "third_party/minhook/include/MinHook.h"

namespace yd {
using InitFn = bool (*)();
using ShutdownFn = void (*)();
using WaitFn = void (*)(HANDLE);

struct ModInfo { wchar_t const* id; InitFn init; ShutdownFn shutdown; WaitFn wait; };

inline DWORD WINAPI ModThread(LPVOID param) {
    auto* info = reinterpret_cast<ModInfo const*>(reinterpret_cast<void**>(param)[0]);
    HMODULE self = reinterpret_cast<HMODULE>(reinterpret_cast<void**>(param)[1]);
    LocalFree(param);
    wchar_t name[96]; wsprintfW(name, L"Local\\YDeskMod.%ls.Unload", info->id);
    HANDLE unload = OpenEventW(SYNCHRONIZE, FALSE, name);
    if (!unload) FreeLibraryAndExitThread(self, 0);  // no controller: nothing to be loaded for
    if (MH_Initialize() == MH_OK) {
        if (info->init && info->init()) {
            MH_EnableHook(MH_ALL_HOOKS);
            if (info->wait) info->wait(unload);
            else WaitForSingleObject(unload, INFINITE);
            MH_DisableHook(MH_ALL_HOOKS);
            Sleep(300);  // let calls already inside a hook finish
            if (info->shutdown) info->shutdown();
        }
        MH_Uninitialize();
    }
    CloseHandle(unload);
    Sleep(100);
    FreeLibraryAndExitThread(self, 0);
}

inline void Start(ModInfo const& info, HMODULE module) {
    // LoadLibrary holds the only reference; the thread drops it (FreeLibraryAndExitThread) when the mod is unloaded.
    void** args = static_cast<void**>(LocalAlloc(LPTR, 2 * sizeof(void*)));
    if (!args) return;
    args[0] = const_cast<ModInfo*>(&info); args[1] = module;
    HANDLE t = CreateThread(nullptr, 0, ModThread, args, 0, nullptr);
    if (t) CloseHandle(t); else LocalFree(args);
}
}  // namespace yd

#define YD_DEFINE_MOD_WITH_WAIT(ID, INIT, SHUTDOWN, WAIT)                                             \
    static yd::ModInfo g_modInfo{ID, INIT, SHUTDOWN, WAIT};                                          \
    BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {                                    \
        if (reason == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(module); yd::Start(g_modInfo, module); } \
        return TRUE;                                                                                 \
    }

#define YD_DEFINE_MOD(ID, INIT, SHUTDOWN) YD_DEFINE_MOD_WITH_WAIT(ID, INIT, SHUTDOWN, nullptr)
