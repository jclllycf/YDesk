// YDesk Settings is an app of its own: ydesk-settings.exe, beside ydesk.exe (native/ydesk/src/settings_main.cpp).
// It controls everything YDesk does, runs whether or not YDesk is running, has its own window, icon and entry in
// the Dock, Apps and the desktop. This is how YDesk (and the shortcuts) open it: one instance, to a page.
#pragma once
#include <windows.h>
#include <string>

namespace ydesk {

inline constexpr wchar_t kSettingsWindowClass[] = L"YDeskSettings";
inline constexpr wchar_t kDockWindowClass[] = L"YDeskDock";
inline constexpr UINT kDockEditAppsMessage = WM_APP + 94, kDockArrangeTrayMessage = WM_APP + 95, kDockSyncAppsMessage = WM_APP + 96;  // Dock::kEditAppsMessage, kArrangeTrayMessage
inline constexpr ULONG_PTR kSettingsPageCopyData = 0x59504147;   // 'YPAG': the page to show (text)
inline constexpr ULONG_PTR kSettingsKeyCopyData = 0x59534554;    // 'YSET': a setting key that was saved (to the Dock)

inline std::wstring SettingsAppPath() {
    wchar_t self[MAX_PATH]{}; GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring dir = self; dir.resize(dir.find_last_of(L'\\'));
    return dir + L"\\ydesk-settings.exe";
}

// Brings the running Settings app forward (to `page`, when given); false when it is not running.
inline bool FocusSettingsApp(std::wstring const& page) {
    HWND window = FindWindowW(kSettingsWindowClass, nullptr);
    if (!window) return false;
    if (!page.empty()) {
        COPYDATASTRUCT data{kSettingsPageCopyData, static_cast<DWORD>((page.size() + 1) * sizeof(wchar_t)), const_cast<wchar_t*>(page.c_str())};
        SendMessageTimeoutW(window, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG, 2000, nullptr);
    }
    DWORD pid = 0; GetWindowThreadProcessId(window, &pid); AllowSetForegroundWindow(pid);
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
    return true;
}

// Opens YDesk Settings (to `page`): the running one, else a new one. False when the app is not installed.
inline bool LaunchSettingsApp(std::wstring const& page = L"") {
    if (FocusSettingsApp(page)) return true;
    std::wstring exe = SettingsAppPath();
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    std::wstring command = L"\"" + exe + L"\"" + (page.empty() ? L"" : L" \"" + page + L"\"");
    STARTUPINFOW startup{sizeof(startup)}; PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) return false;
    AllowSetForegroundWindow(process.dwProcessId);
    CloseHandle(process.hThread); CloseHandle(process.hProcess);
    return true;
}

}  // namespace ydesk
