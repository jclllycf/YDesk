#pragma once

#include <windows.h>
#include <mutex>
#include <string>
#include <thread>

#include "../../ydesk/src/shell_glass_protocol.h"

namespace ydesk::hardware_volume {

inline void StartFromTray() noexcept {
    try {
        DWORD shell = 0;
        GetWindowThreadProcessId(GetShellWindow(), &shell);
        if (shell != GetCurrentProcessId()) return;
        static std::once_flag started;
        std::call_once(started, [shell] {
            HMODULE tray = nullptr;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                                    reinterpret_cast<LPCWSTR>(&StartFromTray), &tray)) return;
            wchar_t path[MAX_PATH]{};
            auto size = GetModuleFileNameW(tray, path, ARRAYSIZE(path));
            auto* slash = size && size < ARRAYSIZE(path) ? wcsrchr(path, L'\\') : nullptr;
            if (!slash || _wcsicmp(slash + 1, L"ydesk-shell-glass-tap.dll")) return;
            std::wstring directory(path, slash);
            auto parent = directory.find_last_of(L'\\');
            if (parent == std::wstring::npos || _wcsicmp(directory.c_str() + parent + 1, L"ShellGlass")) return;
            auto adapter = directory.substr(0, parent) + L"\\ShellPanels\\HardwareOsd\\ydesk-hardware-osd-glass.dll";

            // This tray diagnostics session already lives in the desktop shell.
            // Start the hardware adapter without touching either diagnostics view.
            std::thread([adapter = std::move(adapter), shell] {
                BOOL (WINAPI* start)() = nullptr;
                ULONGLONG retryAt = 0;
                while (true) {
                    DWORD owner = 0;
                    GetWindowThreadProcessId(GetShellWindow(), &owner);
                    if (owner != shell) break;
                    auto controller = FindWindowW(shell_glass::kHardwareReceiverClass, nullptr);
                    if (shell_glass::Value(controller, shell_glass::kHardwareMode) == 3 &&
                        shell_glass::Value(controller, shell_glass::kNativeVolumeReady) != shell) {
                        auto now = GetTickCount64();
                        if (!start && now >= retryAt) {
                            retryAt = now + 2000;
                            if (auto module = LoadLibraryExW(adapter.c_str(), nullptr,
                                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32)) {
                                start = reinterpret_cast<decltype(start)>(GetProcAddress(module, "YDeskStartNativeVolume"));
                                if (!start) FreeLibrary(module);
                            }
                        }
                        if (start) start();
                    }
                    Sleep(250);
                }
            }).detach();
        });
    } catch (...) {
        // The tray and the normal hardware diagnostics attachment still run.
    }
}

}  // namespace ydesk::hardware_volume
