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
        PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL more = Process32FirstW(snapshot, &entry); more && !m_stop; more = Process32NextW(snapshot, &entry)) {
            if (_wcsicmp(entry.szExeFile, L"ShellHost.exe") && _wcsicmp(entry.szExeFile, L"ShellExperienceHost.exe")) continue;
            DWORD targetSession = 0;
            if (!ProcessIdToSessionId(entry.th32ProcessID, &targetSession) || targetSession != session) continue;
            DWORD pid = entry.th32ProcessID;
            auto& next = m_next[pid];
            if (now < next) continue;
            if (HasModule(pid, L"ydesk-control-center.dll")) { next = now + 4000; continue; }
            // First, once per host: loaded as soon as the host exists, before its first window (the first opening after a
            // restart or sign-in is then YDesk's too). If that is refused, XAML diagnostics as before: a host with no XAML view
            // yet cannot take it that way, so while one of its panels is on screen it is tried again at once, otherwise now and then.
            if (m_injected.insert(pid).second) {
                DWORD code = RunLoader(pid, L"--inject-control-center");
                Log(L"Control Center: host %lu (%ls) -> early load exit %lu", pid, entry.szExeFile, code);
                if (code == 0) { next = now + 4000; continue; }
            }
            bool shellHost = _wcsicmp(entry.szExeFile, L"ShellHost.exe") == 0;
            HWND panel = shellHost ? FindWindowW(L"ControlCenterWindow", nullptr) : FindWindowW(L"Windows.UI.Core.CoreWindow", L"Notification Center");
            DWORD panelPid = 0;
            if (panel && IsWindowVisible(panel)) GetWindowThreadProcessId(panel, &panelPid);
            next = now + (panelPid == pid ? 400 : 15000);
            DWORD code = RunLoader(pid, L"--control-center");
            Log(L"Control Center: host %lu (%ls) -> loader exit %lu", pid, entry.szExeFile, code);
        }
        CloseHandle(snapshot);
    }

    DWORD RunLoader(DWORD pid, wchar_t const* mode) {
        auto args = L"\"" + m_loader + L"\" " + std::to_wstring(pid) + L" " + mode;
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        DWORD code = 1;
        if (CreateProcessW(m_loader.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
            CloseHandle(process.hThread);
            WaitForSingleObject(process.hProcess, 8000);
            GetExitCodeProcess(process.hProcess, &code);
            CloseHandle(process.hProcess);
        }
        return code;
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
    std::map<DWORD, ULONGLONG> m_next;
    std::set<DWORD> m_injected;  // hosts the early load was tried in
};

}  // namespace ydesk
