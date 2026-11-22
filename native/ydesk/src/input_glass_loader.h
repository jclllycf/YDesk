// Keeps YDesk's glass in Windows' own input panels (the candidate bar, the voice typing bar): finds TextInputHost.exe of this session
// and, while it has no glass adapter, starts ShellPanels\InputGlass\pinyin-glass-preview.exe for it. That small program loads the adapter
// (pinyin-glass-tap.dll) into the host through XAML diagnostics and stays running as long as the host does; when the host is restarted by
// Windows (or after a sign-in) the next pass starts it again. On exit YDesk asks it to end calmly (an event), never by killing it.
#pragma once

#include <windows.h>
#include <tlhelp32.h>

#include <atomic>
#include <string>
#include <thread>

#include "log.h"

namespace ydesk {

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
        m_thread = std::thread([this] { Run(); });
    }
    ~InputGlassLoader() {
        m_stop = true;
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
        ULONGLONG nextTry = 0;
        while (!m_stop) {
            DWORD host = HostPid();
            bool running = m_child && WaitForSingleObject(m_child, 0) == WAIT_TIMEOUT;
            if (m_child && !running) { CloseHandle(m_child); m_child = nullptr; }
            if (host && !running && GetTickCount64() >= nextTry) {
                // (a host that has just been started has no input view yet: the program finds those as they are made)
                std::wstring args = L"\"" + m_program + L"\" --live " + std::to_wstring(host);
                STARTUPINFOW startup{sizeof(startup)};
                PROCESS_INFORMATION process{};
                if (CreateProcessW(m_program.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
                    CloseHandle(process.hThread);
                    m_child = process.hProcess;
                    Log(L"Input glass: started for TextInputHost %lu", host);
                } else {
                    Log(L"Input glass: could not start (%lu)", GetLastError());
                }
                nextTry = GetTickCount64() + 5000;  // (not in a loop if it ends at once)
            }
            for (int i = 0; i < 10 && !m_stop; ++i) Sleep(100);
        }
    }

    std::wstring m_program, m_adapter;
    std::thread m_thread;
    std::atomic_bool m_stop{false};
    HANDLE m_child = nullptr;
};

}  // namespace ydesk
