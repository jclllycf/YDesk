// Keeps YDesk's Control Center (Windows' own Quick Settings and Notification Center with YDesk's glass and motion,
// ControlCenter\ydesk-control-center.dll) loaded in the shell hosts, without Windhawk. Every few seconds it looks for
// ShellHost.exe and ShellExperienceHost.exe processes of this session that do not have the DLL and runs the small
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
        for (auto const& [pid, host] : m_hosts) if (host.loader) CloseHandle(host.loader);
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
        return !wcscmp(value, L"jelly_volumetric") ? L"jelly_volumetric" : L"jelly_clear";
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

    void Pass() {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return;
        std::wstring material = Material();
        if (m_madeWith.empty()) {
            wchar_t value[32]{};
            GetPrivateProfileStringW(L"material", L"made", L"jelly_clear", value, 32, StampPath().c_str());
            m_madeWith = value;
        }
        bool newMaterial = material != m_madeWith;
        DWORD session = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &session);
        ULONGLONG now = GetTickCount64();
        std::set<DWORD> present;
        PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL more = Process32FirstW(snapshot, &entry); more && !m_stop; more = Process32NextW(snapshot, &entry)) {
            if (_wcsicmp(entry.szExeFile, L"ShellHost.exe") && _wcsicmp(entry.szExeFile, L"ShellExperienceHost.exe")) continue;
            DWORD targetSession = 0;
            if (!ProcessIdToSessionId(entry.th32ProcessID, &targetSession) || targetSession != session) continue;
            DWORD pid = entry.th32ProcessID;
            present.insert(pid);
            auto& host = m_hosts[pid];
            bool shellHost = _wcsicmp(entry.szExeFile, L"ShellHost.exe") == 0;
            HWND panel = shellHost ? FindWindowW(L"ControlCenterWindow", nullptr) : FindWindowW(L"Windows.UI.Core.CoreWindow", L"Notification Center");
            if (!panel && !shellHost) panel = FindWindowW(L"Windows.UI.Core.CoreWindow", L"通知中心");
            DWORD panelPid = 0;
            if (panel && IsWindowVisible(panel)) GetWindowThreadProcessId(panel, &panelPid);
            bool panelOpened = panelPid == pid && !host.panelVisible;
            host.panelVisible = panelPid == pid;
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
                Log(L"Control Center: host %lu (%ls) -> %ls exit %lu", pid, entry.szExeFile,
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
        CloseHandle(snapshot);
        if (newMaterial) {
            // The input panels' glass (TextInputHost, ShellPanels\InputGlass) is made once too.
            if (HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); all != INVALID_HANDLE_VALUE) {
                PROCESSENTRY32W e{sizeof(e)};
                for (BOOL more = Process32FirstW(all, &e); more; more = Process32NextW(all, &e)) {
                    DWORD s = 0;
                    if (!_wcsicmp(e.szExeFile, L"TextInputHost.exe") && ProcessIdToSessionId(e.th32ProcessID, &s) && s == session)
                        EndProcess(e.th32ProcessID, L"material changed (input)");
                }
                CloseHandle(all);
            }
            m_madeWith = material;
            WritePrivateProfileStringW(L"material", L"made", material.c_str(), StampPath().c_str());
        }
        std::erase_if(m_hosts, [&](auto const& entry) {
            if (present.contains(entry.first)) return false;
            if (entry.second.loader) CloseHandle(entry.second.loader);
            return true;
        });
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
            for (int i = 0; i < 3 && !m_stop; ++i) Sleep(50);  // (a new host is found within ~150 ms, before its first window)
        }
    }

    std::wstring m_loader, m_dll, m_secondLoader, m_madeWith;
    std::thread m_thread;
    std::atomic_bool m_stop{false};
    struct HostLoad {
        ULONGLONG next = 0;
        HANDLE loader = nullptr;
        bool earlyTried = false;
        bool earlyLoading = false;
        bool panelVisible = false;
        bool recycled = false;
    };
    std::map<DWORD, HostLoad> m_hosts;
};

}  // namespace ydesk
