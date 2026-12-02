// Keeps YDesk's Control Center (Windows' own Quick Settings and Notification Center with YDesk's glass and motion,
// ControlCenter\ydesk-control-center.dll) loaded in the shell hosts, without Windhawk. Tracks
// ShellHost.exe and ShellExperienceHost.exe processes in this session and runs the small
// loader (ShellPanels\xamldump.exe --control-center) for them. The DLL stays in the host until the host ends (Windows
// restarts these hosts on its own; the next pass loads it again). With YDesk not running nothing is loaded at all.
#pragma once

#include <windows.h>
#include <tlhelp32.h>

#include <atomic>
#include <map>
#include <set>
#include <string>
#include <thread>

#include "log.h"
#include "strings.h"

namespace ydesk {

class ControlCenterLoader {
public:
    ControlCenterLoader() {
        wchar_t executable[MAX_PATH]{};
        DWORD length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
        auto* file = length && length < ARRAYSIZE(executable) ? wcsrchr(executable, L'\\') : nullptr;
        if (!file) return;
        std::wstring dir(executable, file + 1);
        m_loader = dir + L"ShellPanels\\xamldump.exe";
        m_dll = dir + L"ShellPanels\\ydesk-control-center.dll";
        // Win+A's saved second theme ([skin] winalook=second): the unchanged Windhawk-built binary of 2026-11-06, started
        // without Windhawk from ShellPanels\WinASecond (its own loader, boot DLL and windhawk.dll stand-in). ShellHost only.
        m_secondLoader = dir + L"ShellPanels\\WinASecond\\xamldump.exe";
        if (GetFileAttributesW(m_loader.c_str()) == INVALID_FILE_ATTRIBUTES || GetFileAttributesW(m_dll.c_str()) == INVALID_FILE_ATTRIBUTES) {
            Log(L"Control Center: loader or DLL missing (%ls)", m_dll.c_str());
            return;
        }
        m_thread = std::thread([this] { Run(); });
    }
    ~ControlCenterLoader() {
        m_stop = true;
        if (m_thread.joinable()) m_thread.join();
        for (auto const& [pid, host] : m_hosts) host.Close();
    }
    ControlCenterLoader(ControlCenterLoader const&) = delete;
    ControlCenterLoader& operator=(ControlCenterLoader const&) = delete;

private:
    static bool HasModule(DWORD pid, wchar_t const* name, std::wstring* path = nullptr) {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snapshot == INVALID_HANDLE_VALUE) return false;
        bool found = false;
        MODULEENTRY32W module{sizeof(module)};
        for (BOOL more = Module32FirstW(snapshot, &module); more && !found; more = Module32NextW(snapshot, &module))
            if ((found = _wcsicmp(module.szModule, name) == 0) && path) *path = module.szExePath;
        CloseHandle(snapshot);
        return found;
    }

    // YDesk's material ([glass] material) and the one the panel hosts last made their glass with (a stamp beside the
    // settings). The modules there make their glass once and keep it, so after a change the hosts are restarted once.
    static std::wstring Material() {
        wchar_t value[32]{};
        GetPrivateProfileStringW(L"glass", L"material", L"jelly_clear", value, 32, SettingsPath().c_str());
        std::wstring m = value;
        if (!(m == L"jelly_volumetric" || m == L"frosted" || m == L"optical_liquid" || m == L"optical_bright" || m == L"optical_soft")) m = L"jelly_clear";
        GetPrivateProfileStringW(L"text", L"color", L"white", value, 32, SettingsPath().c_str());
        return wcscmp(value, L"black") ? m : m + L"+black";
    }
    static std::wstring StampPath() {
        std::wstring path = SettingsPath();
        return path.substr(0, path.find_last_of(L'\\') + 1) + L"panel-hosts.ini";
    }
    static void EndProcess(DWORD pid, wchar_t const* why) {
        if (HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid)) {
            Log(L"Control Center: %ls, restarting host %lu", why, pid);
            TerminateProcess(h, 1);
            CloseHandle(h);
        }
    }

    // The input panels' host (TextInputHost, an app container) cannot read settings.ini: a copy in its own temp folder,
    // kept current, which the input glass reads (pinyin_glass_tap.cpp), as Win+N's copy (backdrop_snapshot.h).
    void SyncInputSettings() {
        WIN32_FILE_ATTRIBUTE_DATA info{};
        std::wstring from = SettingsPath();
        if (!GetFileAttributesExW(from.c_str(), GetFileExInfoStandard, &info)) return;
        ULONGLONG stamp = (static_cast<ULONGLONG>(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime;
        if (stamp == m_settingsStamp) return;
        wchar_t local[MAX_PATH]{};
        if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) return;
        std::wstring dir = std::wstring(local) + L"\\Packages\\MicrosoftWindows.Client.CBS_cw5n1h2txyewy\\AC\\Temp\\";
        if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        if (CopyFileW(from.c_str(), (dir + L"ydesk-settings.ini").c_str(), FALSE)) m_settingsStamp = stamp;
    }

    static DWORD PanelPid(bool quickSettings) {
        HWND panel = quickSettings ? FindWindowW(L"ControlCenterWindow", nullptr)
                                   : FindWindowW(L"Windows.UI.Core.CoreWindow", L"Notification Center");
        if (!panel && !quickSettings) panel = FindWindowW(L"Windows.UI.Core.CoreWindow", L"通知中心");
        DWORD pid = 0;
        if (panel && IsWindowVisible(panel)) GetWindowThreadProcessId(panel, &pid);
        return pid;
    }

    bool NeedDiscovery(ULONGLONG now, DWORD quickPid, DWORD notificationPid) const {
        if (now >= m_nextDiscovery || (quickPid && !m_hosts.contains(quickPid)) ||
            (notificationPid && !m_hosts.contains(notificationPid))) return true;
        bool quick = false, notifications = false;
        for (auto const& [pid, host] : m_hosts) {
            if (!host.process || WaitForSingleObject(host.process, 0) != WAIT_TIMEOUT) return true;
            (host.quickSettings ? quick : notifications) = true;
        }
        return !quick || !notifications;
    }

    bool Discover(ULONGLONG now) {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return false;
        DWORD session = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &session);
        std::set<DWORD> present;
        PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL more = Process32FirstW(snapshot, &entry); more && !m_stop; more = Process32NextW(snapshot, &entry)) {
            bool quick = _wcsicmp(entry.szExeFile, L"ShellHost.exe") == 0;
            if (!quick && _wcsicmp(entry.szExeFile, L"ShellExperienceHost.exe")) continue;
            DWORD targetSession = 0;
            DWORD pid = entry.th32ProcessID;
            if (!ProcessIdToSessionId(pid, &targetSession) || targetSession != session) continue;
            present.insert(pid);
            auto& host = m_hosts[pid];
            if (host.process && WaitForSingleObject(host.process, 0) == WAIT_OBJECT_0) {
                host.Close();
                host = {};
            }
            host.quickSettings = quick;
            if (!host.process) host.process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        }
        CloseHandle(snapshot);
        std::erase_if(m_hosts, [&](auto const& entry) {
            if (present.contains(entry.first)) return false;
            entry.second.Close();
            return true;
        });
        // Still discover a second same-name host before it becomes visible.
        m_nextDiscovery = now + 750;
        return true;
    }

    void Pass() {
        SyncInputSettings();
        ULONGLONG now = GetTickCount64();
        DWORD quickPid = PanelPid(true), notificationPid = PanelPid(false);
        if (NeedDiscovery(now, quickPid, notificationPid) && !Discover(now)) return;
        std::wstring material = Material();
        if (m_madeWith.empty()) {
            wchar_t value[32]{};
            GetPrivateProfileStringW(L"material", L"made", L"jelly_clear", value, 32, StampPath().c_str());
            m_madeWith = value;
        }
        bool newMaterial = material != m_madeWith;
        if (material != m_wanted) {  // (changed again before the last change reached every host: each may be restarted once more)
            m_wanted = material;
            if (newMaterial) for (auto& [pid, host] : m_hosts) host.recycled = false;
        }
        bool waiting = false;  // a host still loading the module with the old material: restarted on a later pass
        for (auto& [pid, host] : m_hosts) {
            if (m_stop) break;
            bool shellHost = host.quickSettings;
            DWORD panelPid = shellHost ? quickPid : notificationPid;
            bool panelOpened = panelPid == pid && !host.panelVisible;
            host.panelVisible = panelPid == pid;
            if (newMaterial && !host.recycled && host.loader && WaitForSingleObject(host.loader, 0) == WAIT_TIMEOUT) { waiting = true; continue; }
            if (newMaterial && !host.recycled && host.loader) { CloseHandle(host.loader); host.loader = nullptr; host.earlyLoading = false; }
            if (newMaterial && !host.recycled && !host.loader) {
                host.recycled = true;
                EndProcess(pid, L"material changed");
                continue;
            }
            if (host.loader) {
                if (WaitForSingleObject(host.loader, 0) == WAIT_TIMEOUT) continue;
                DWORD code = ERROR_GEN_FAILURE;
                GetExitCodeProcess(host.loader, &code);
                CloseHandle(host.loader);
                host.loader = nullptr;
                Log(L"Control Center: host %lu (%ls) -> %ls exit %lu", pid, shellHost ? L"ShellHost.exe" : L"ShellExperienceHost.exe",
                    host.earlyLoading ? L"early load" : L"loader", code);
                if (host.earlyLoading && code == 0) host.next = now + 4000;
                host.earlyLoading = false;
            }
            if (now < host.next && !panelOpened) continue;
            std::wstring loaded;
            if (HasModule(pid, L"ydesk-control-center.dll", &loaded)) {
                host.next = now + 4000;
                // Win+A's look changed in Settings: the module in ShellHost is the other one. A module cannot be unloaded, so
                // ShellHost (Quick Settings only) is ended while its panel is closed; Windows starts it again and the next pass
                // loads the chosen one. Once per host.
                bool second = loaded.find(L"\\WinASecond\\") != std::wstring::npos;
                if (shellHost && second != SecondTheme() && !host.panelVisible && !host.recycled) {
                    host.recycled = true;
                    EndProcess(pid, L"Win+A look changed");
                }
                continue;
            }
            // First, once per host: loaded as soon as the host exists, before its first window (the first opening after a
            // restart or sign-in is then YDesk's too). If that is refused, XAML diagnostics as before: a host with no XAML view
            // yet cannot take it that way, so while one of its panels is on screen it is tried again at once, otherwise now and then.
            if (!host.earlyTried) {
                host.earlyTried = true;
                if ((host.loader = StartLoader(pid, L"--inject-control-center", shellHost))) {
                    host.earlyLoading = true;
                    continue;
                }
            }
            host.next = now + (host.panelVisible ? 400 : 15000);
            host.loader = StartLoader(pid, L"--control-center", shellHost);
        }
        if (newMaterial && !waiting) {
            // (The input panels' host is not restarted: its glass follows the material by itself, and a host just started may open
            // its first panel before the glass is there.)
            m_madeWith = material;
            WritePrivateProfileStringW(L"material", L"made", material.c_str(), StampPath().c_str());
        }
    }

    bool SecondTheme() const {
        wchar_t value[16]{};
        GetPrivateProfileStringW(L"skin", L"winalook", L"ydesk", value, 16, SettingsPath().c_str());
        return !wcscmp(value, L"second") && GetFileAttributesW(m_secondLoader.c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    HANDLE StartLoader(DWORD pid, wchar_t const* mode, bool shellHost = false) {
        std::wstring const& loader = shellHost && SecondTheme() ? m_secondLoader : m_loader;
        auto args = L"\"" + loader + L"\" " + std::to_wstring(pid) + L" " + mode;
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        if (CreateProcessW(loader.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
            CloseHandle(process.hThread);
            return process.hProcess;
        }
        Log(L"Control Center: could not start loader for host %lu (%lu)", pid, GetLastError());
        return nullptr;
    }

    void Run() {
        while (!m_stop) {
            try { Pass(); } catch (...) {}
            for (int i = 0; i < 3 && !m_stop; ++i) Sleep(50);  // Existing hosts, normal replacements and visible panels renew quickly.
        }
    }

    std::wstring m_loader, m_dll, m_secondLoader, m_madeWith;
    std::wstring m_wanted;
    ULONGLONG m_settingsStamp = 0;
    ULONGLONG m_nextDiscovery = 0;
    std::thread m_thread;
    std::atomic_bool m_stop{false};
    struct HostLoad {
        ULONGLONG next = 0;
        HANDLE loader = nullptr;
        HANDLE process = nullptr;
        bool quickSettings = false;
        bool earlyTried = false;
        bool earlyLoading = false;
        bool panelVisible = false;
        bool recycled = false;
        void Close() const {
            if (loader) CloseHandle(loader);
            if (process) CloseHandle(process);
        }
    };
    std::map<DWORD, HostLoad> m_hosts;
};

}  // namespace ydesk
