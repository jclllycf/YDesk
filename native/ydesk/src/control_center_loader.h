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
    static bool HasModule(DWORD pid, wchar_t const* name) {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snapshot == INVALID_HANDLE_VALUE) return false;
        bool found = false;
        MODULEENTRY32W module{sizeof(module)};
        for (BOOL more = Module32FirstW(snapshot, &module); more && !found; more = Module32NextW(snapshot, &module))
            found = _wcsicmp(module.szModule, name) == 0;
        CloseHandle(snapshot);
        return found;
    }

    void Pass() {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return;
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
            if (HasModule(pid, L"ydesk-control-center.dll")) { host.next = now + 4000; continue; }
            // First, once per host: loaded as soon as the host exists, before its first window (the first opening after a
            // restart or sign-in is then YDesk's too). If that is refused, XAML diagnostics as before: a host with no XAML view
            // yet cannot take it that way, so while one of its panels is on screen it is tried again at once, otherwise now and then.
            if (!host.earlyTried) {
                host.earlyTried = true;
                if ((host.loader = StartLoader(pid, L"--inject-control-center"))) {
                    host.earlyLoading = true;
                    continue;
                }
            }
            host.next = now + (host.panelVisible ? 400 : 15000);
            host.loader = StartLoader(pid, L"--control-center");
        }
        CloseHandle(snapshot);
        std::erase_if(m_hosts, [&](auto const& entry) {
            if (present.contains(entry.first)) return false;
            if (entry.second.loader) CloseHandle(entry.second.loader);
            return true;
        });
    }

    HANDLE StartLoader(DWORD pid, wchar_t const* mode) {
        auto args = L"\"" + m_loader + L"\" " + std::to_wstring(pid) + L" " + mode;
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        if (CreateProcessW(m_loader.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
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

    std::wstring m_loader, m_dll;
    std::thread m_thread;
    std::atomic_bool m_stop{false};
    struct HostLoad {
        ULONGLONG next = 0;
        HANDLE loader = nullptr;
        bool earlyTried = false;
        bool earlyLoading = false;
        bool panelVisible = false;
    };
    std::map<DWORD, HostLoad> m_hosts;
};

}  // namespace ydesk
