// Keeps YDesk's glass in Windows' own input panels (the candidate bar, the voice typing bar): finds TextInputHost.exe of this session
// and, while it has no glass adapter, starts ShellPanels\InputGlass\pinyin-glass-preview.exe for it. That small program loads the adapter
// (pinyin-glass-tap.dll) into the host through XAML diagnostics and stays running as long as the host does; when the host is restarted by
// Windows (or after a sign-in) the next pass starts it again. On exit YDesk asks it to end calmly (an event), never by killing it.
#pragma once

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <string>
#include <thread>

#include "log.h"

namespace ydesk {

// A helper can exit immediately when a host is going away or a previous
// helper still has the lease. Back off only for that host, never its successor.
struct InputGlassRetry {
    DWORD DelayAfterExit(ULONGLONG runtime) {
        if (runtime >= 60000) return delay = 5000;
        return delay = (std::min)(delay * 3, DWORD{300000});
    }
    DWORD delay = 5000;
};

class InputGlassLoader {
public:
    InputGlassLoader() {
        wchar_t executable[MAX_PATH]{};
        DWORD length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
        auto* file = length && length < ARRAYSIZE(executable) ? wcsrchr(executable, L'\\') : nullptr;
        if (!file) return;
        std::wstring dir(executable, file + 1);
        m_program = dir + L"ShellPanels\\InputGlass\\pinyin-glass-preview.exe";
        m_adapter = dir + L"ShellPanels\\InputGlass\\pinyin-glass-tap.dll";
        if (GetFileAttributesW(m_program.c_str()) == INVALID_FILE_ATTRIBUTES || GetFileAttributesW(m_adapter.c_str()) == INVALID_FILE_ATTRIBUTES) {
            Log(L"Input glass: adapter files missing (%ls)", m_program.c_str());
            return;
        }
        m_stop.attach(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!m_stop) {
            Log(L"Input glass: could not create worker stop event (%lu)", GetLastError());
            return;
        }
        m_thread = std::thread([this] { Run(); });
    }
    ~InputGlassLoader() {
        if (m_stop) SetEvent(m_stop.get());
        if (m_thread.joinable()) m_thread.join();
        if (m_child) {
            if (HANDLE stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\YDeskPinyinGlassStop")) {
                SetEvent(stop);
                CloseHandle(stop);
            }
            WaitForSingleObject(m_child, 4000);  // (its end is its own; if it takes longer it is left to end with the host)
            CloseHandle(m_child);
        }
    }
    InputGlassLoader(InputGlassLoader const&) = delete;
    InputGlassLoader& operator=(InputGlassLoader const&) = delete;

private:
    static DWORD HostPid() {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return 0;
        DWORD session = 0, found = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &session);
        PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL more = Process32FirstW(snapshot, &entry); more && !found; more = Process32NextW(snapshot, &entry)) {
            if (_wcsicmp(entry.szExeFile, L"TextInputHost.exe")) continue;
            DWORD other = 0;
            if (ProcessIdToSessionId(entry.th32ProcessID, &other) && other == session) found = entry.th32ProcessID;
        }
        CloseHandle(snapshot);
        return found;
    }

    void Run() {
        while (WaitForSingleObject(m_stop.get(), 0) == WAIT_TIMEOUT) {
            DWORD host = HostPid();
            winrt::handle process{host ? OpenProcess(SYNCHRONIZE, FALSE, host) : nullptr};
            if (!process || WaitForSingleObject(process.get(), 0) != WAIT_TIMEOUT) {
                if (WaitForSingleObject(m_stop.get(), 1000) != WAIT_TIMEOUT) return;
                continue;
            }

            InputGlassRetry retry;
            HANDLE hostWake[]{m_stop.get(), process.get()};
            while (WaitForMultipleObjects(ARRAYSIZE(hostWake), hostWake, FALSE, 0) == WAIT_TIMEOUT) {
                std::wstring args = L"\"" + m_program + L"\" --live " + std::to_wstring(host);
                STARTUPINFOW startup{sizeof(startup)};
                PROCESS_INFORMATION child{};
                ULONGLONG launched = GetTickCount64();
                DWORD code = 0;
                if (CreateProcessW(m_program.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child)) {
                    CloseHandle(child.hThread);
                    m_child = child.hProcess;
                    Log(L"Input glass: started for TextInputHost %lu", host);
                    // The helper already tracks host exit. On shutdown leave
                    // the live handle for the destructor to request a clean stop.
                    HANDLE wake[]{m_stop.get(), m_child};
                    if (WaitForMultipleObjects(ARRAYSIZE(wake), wake, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) return;
                    GetExitCodeProcess(m_child, &code);
                    CloseHandle(m_child);
                    m_child = nullptr;
                } else {
                    code = GetLastError();
                }
                if (WaitForSingleObject(process.get(), 0) != WAIT_TIMEOUT) break;
                DWORD delay = retry.DelayAfterExit(GetTickCount64() - launched);
                Log(L"Input glass: helper unavailable (pid=%lu code=%lu), retry in %lu s", host, code, delay / 1000);
                DWORD result = WaitForMultipleObjects(ARRAYSIZE(hostWake), hostWake, FALSE, delay);
                if (result == WAIT_OBJECT_0 + 1) break;
                if (result != WAIT_TIMEOUT) return;
            }
        }
    }

    std::wstring m_program, m_adapter;
    winrt::handle m_stop;
    std::thread m_thread;
    HANDLE m_child = nullptr;
};

}  // namespace ydesk
