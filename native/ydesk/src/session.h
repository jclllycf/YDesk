// The signed-in person (display name, account picture) and the power actions
// the menu bar's Windows menu offers: lock, sleep, sign out, restart, shut down.
#pragma once

#include <windows.h>
#include <powrprof.h>
#include <sddl.h>
#define SECURITY_WIN32
#include <secext.h>

#include <string>

namespace ydesk {

inline std::wstring UserDisplayName() {
    wchar_t name[256]{};
    ULONG size = 256;
    if (GetUserNameExW(NameDisplay, name, &size) && name[0]) return name;
    DWORD plain = 256;
    if (GetUserNameW(name, &plain)) return name;
    return {};
}

// The account picture Windows shows on Start and the sign-in screen.
inline std::wstring AccountPicturePath() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    std::wstring result;
    BYTE buffer[256];
    DWORD size = 0;
    if (GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size)) {
        wchar_t* sid = nullptr;
        if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &sid)) {
            std::wstring key = std::wstring(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AccountPicture\\Users\\") + sid;
            for (wchar_t const* value : {L"Image192", L"Image96", L"Image448"}) {
                wchar_t path[MAX_PATH]{};
                DWORD bytes = sizeof(path);
                if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), value, RRF_RT_REG_SZ, nullptr, path, &bytes) == ERROR_SUCCESS &&
                    GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
                    result = path;
                    break;
                }
            }
            LocalFree(sid);
        }
    }
    CloseHandle(token);
    return result;
}

enum class PowerAction { Lock, Sleep, SignOut, Restart, ShutDown, Hibernate };

// Windows shows Hibernate in its power menus only when it is turned on there (Control Panel >
// Power Options > "Show in Power menu") and a hibernation file exists.
inline bool HibernateShown() {
    DWORD shown = 0, size = sizeof(shown);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FlyoutMenuSettings", L"ShowHibernateOption",
                     RRF_RT_REG_DWORD, nullptr, &shown, &size) != ERROR_SUCCESS || !shown)
        return false;
    SYSTEM_POWER_CAPABILITIES caps{};
    return GetPwrCapabilities(&caps) && caps.HiberFilePresent;
}

inline bool EnableShutdownPrivilege() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return false;
    TOKEN_PRIVILEGES privileges{1, {{{0, 0}, SE_PRIVILEGE_ENABLED}}};
    LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &privileges.Privileges[0].Luid);
    BOOL ok = AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr, nullptr) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return ok;
}

inline void RunPowerAction(PowerAction action) {
    switch (action) {
        case PowerAction::Lock: LockWorkStation(); break;
        case PowerAction::Sleep: SetSuspendState(FALSE, FALSE, FALSE); break;
        case PowerAction::Hibernate: SetSuspendState(TRUE, FALSE, FALSE); break;
        case PowerAction::SignOut: ExitWindowsEx(EWX_LOGOFF, SHTDN_REASON_FLAG_PLANNED); break;
        case PowerAction::Restart:
            EnableShutdownPrivilege();
            ExitWindowsEx(EWX_REBOOT, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED);
            break;
        case PowerAction::ShutDown:
            EnableShutdownPrivilege();
            ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF | EWX_HYBRID_SHUTDOWN, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED);
            break;
    }
}

}  // namespace ydesk
