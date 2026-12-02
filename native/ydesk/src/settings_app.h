// YDesk Settings is an app of its own: ydesk-settings.exe, beside ydesk.exe (native/ydesk/src/settings_main.cpp).
// It controls everything YDesk does, runs whether or not YDesk is running, has its own window, icon and entry in
// the Dock, Apps and the desktop. This is how YDesk (and the shortcuts) open it: one instance, to a page.
#pragma once
#include <windows.h>
#include <string>
#include <string_view>

namespace ydesk {

inline constexpr wchar_t kSettingsWindowClass[] = L"YDeskSettings";
inline constexpr wchar_t kSettingsAppId[] = L"YDesk.Settings";
inline constexpr wchar_t kSettingsDisplayName[] = L"Ydesk Settings";
inline constexpr wchar_t kDockWindowClass[] = L"YDeskDock";
inline constexpr wchar_t kShortcutEditorProperty[] = L"YDesk.Settings.EditingShortcut";
inline constexpr UINT kSettingsShortcutMessage = WM_APP + 64;
inline constexpr UINT kDockEditAppsMessage = WM_APP + 94, kDockArrangeTrayMessage = WM_APP + 95, kDockSyncAppsMessage = WM_APP + 96;  // Dock::kEditAppsMessage, kArrangeTrayMessage
inline constexpr ULONG_PTR kSettingsPageCopyData = 0x59504147;   // 'YPAG': the page to show (text)
inline constexpr ULONG_PTR kSettingsKeyCopyData = 0x59534554;    // 'YSET': a setting key that was saved (to the Dock)

// A test instance (`ydesk-settings.exe --lab <folder>`): its own settings file, window class and instance, and
// nothing it does reaches YDesk, Explorer, PowerToys or the registry (each such action is written to
// <folder>\lab-actions.log instead).
inline bool& SettingsLab() { static bool lab = false; return lab; }
inline wchar_t const* SettingsWindowClass() { return SettingsLab() ? L"YDeskSettingsLab" : kSettingsWindowClass; }

inline bool IsSettingsWindow(HWND window) {
    wchar_t name[32]{};
    return GetClassNameW(window, name, ARRAYSIZE(name)) && !lstrcmpW(name, kSettingsWindowClass);
}

inline bool IsSettingsAppPath(std::wstring_view path) {
    auto separator = path.find_last_of(L"\\/");
    auto name = separator == std::wstring_view::npos ? path : path.substr(separator + 1);
    constexpr std::wstring_view file = L"ydesk-settings.exe";
    return name.size() == file.size() &&
        CompareStringOrdinal(name.data(), static_cast<int>(name.size()), file.data(), static_cast<int>(file.size()), TRUE) == CSTR_EQUAL;
}

inline bool RestoreSettingsWindow(HWND window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid) AllowSetForegroundWindow(pid);
    // Use the owner's native restore so DWM can animate from the Dock.
    return PostMessageW(window, WM_SYSCOMMAND, SC_RESTORE, 0) != FALSE;
}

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
    if (IsIconic(window)) return RestoreSettingsWindow(window);
    DWORD pid = 0; GetWindowThreadProcessId(window, &pid); AllowSetForegroundWindow(pid);
    if (!IsWindowVisible(window)) ShowWindowAsync(window, SW_SHOW);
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
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_SHOWNORMAL;
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) return false;
    AllowSetForegroundWindow(process.dwProcessId);
    CloseHandle(process.hThread); CloseHandle(process.hProcess);
    return true;
}

}  // namespace ydesk
