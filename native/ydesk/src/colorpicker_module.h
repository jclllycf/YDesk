// YDesk-managed Color Picker (R1 reuse: the original PowerToys.ColorPickerUI.exe, MIT).
// The original app already supports detached operation (no runner PID): it owns its
// own activation hook, a single-instance mutex and named show/terminate events.
// YDesk starts it on demand with a private data root (LOCALAPPDATA redirected for the
// default), shows it by signalling the original show event, and ends it with the
// original terminate event. No PowerToys runner, tray icon or settings app is involved.
// Data location (measured in Windows Sandbox, 2026-11-15): the app resolves its data root with the
// known-folder API, so redirecting the LOCALAPPDATA variable does NOT move it. Settings stay in
// %LOCALAPPDATA%\Microsoft\PowerToys\ColorPicker\settings.json (shared with any installed PowerToys).
// Event names: src/common/interop/shared_constants.h (v0.102.3101).
#pragma once
#include <windows.h>
#include <psapi.h>
#include <shlobj.h>
#include <string>
#include <vector>

namespace ydesk {
inline constexpr wchar_t kColorPickerShowEvent[] = L"Local\\ShowColorPickerEvent-8c46be2a-3e05-4186-b56b-4ae986ef2525";
inline constexpr wchar_t kColorPickerTerminateEvent[] = L"Local\\TerminateColorPickerEvent-3d676258-c4d5-424e-a87a-4be22020e813";

struct ModuleUsage { unsigned long long workingSet{}, privateBytes{}, cpuMs{}; bool alive{}; };

class ColorPickerModule {
public:
    // exe: ...\WinUI3Apps\PowerToys.ColorPickerUI.exe
    explicit ColorPickerModule(std::wstring exe) : m_exe(std::move(exe)) {}
    ColorPickerModule(ColorPickerModule const&) = delete;
    ColorPickerModule& operator=(ColorPickerModule const&) = delete;
    ~ColorPickerModule() { Stop(); }

    bool Running() const { return m_process && WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT; }

    // Starts the app if it is not ours-and-alive. Refuses to start next to a foreign instance
    // (the original's single-instance mutex would make it exit; the caller reports it).
    bool Start() {
        if (Running()) return true;
        CloseProcess();
        if (ForeignInstance()) { m_lastError = ERROR_ALREADY_EXISTS; return false; }
        std::wstring folder = m_exe.substr(0, m_exe.find_last_of(L'\\'));
        std::wstring command = L"\"" + m_exe + L"\"";
        STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
        if (!CreateProcessW(m_exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                            nullptr, folder.c_str(), &si, &pi)) { m_lastError = GetLastError(); return false; }
        CloseHandle(pi.hThread); m_process = pi.hProcess; m_pid = pi.dwProcessId;
        return true;
    }
    // Shows the picker (the original's own activation behaviour). Starts it first when needed.
    bool Show() {
        if (!Start()) return false;
        for (int i = 0; i < 300; ++i) {  // cold start of the self-contained app can take well over 10 s
            HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, kColorPickerShowEvent);
            if (event) { SetEvent(event); CloseHandle(event); return true; }
            if (!Running()) break;
            Sleep(100);
        }
        m_lastError = ERROR_TIMEOUT; return false;
    }
    // Graceful: the original terminate event. Falls back to TerminateProcess on our own handle only,
    // never by name, and says so through ForcedStop().
    void Stop(DWORD graceMs = 5000) {
        if (!m_process) return;
        if (Running()) {
            HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, kColorPickerTerminateEvent);
            if (event) { SetEvent(event); CloseHandle(event); }
            if (WaitForSingleObject(m_process, graceMs) == WAIT_TIMEOUT) { TerminateProcess(m_process, 1); m_forced = true; WaitForSingleObject(m_process, 2000); }
        }
        CloseProcess();
    }
    ModuleUsage Usage() const {
        ModuleUsage usage;
        if (!Running()) return usage;
        usage.alive = true;
        PROCESS_MEMORY_COUNTERS_EX memory{}; memory.cb = sizeof(memory);
        if (GetProcessMemoryInfo(m_process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory))) { usage.workingSet = memory.WorkingSetSize; usage.privateBytes = memory.PrivateUsage; }
        FILETIME created, exited, kernel, user;
        if (GetProcessTimes(m_process, &created, &exited, &kernel, &user)) {
            auto ms = [](FILETIME t) { return ((static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 10000ull; };
            usage.cpuMs = ms(kernel) + ms(user);
        }
        return usage;
    }
    // Where the original keeps this module's settings (see note above).
    static std::wstring SettingsPath() {
        PWSTR known = nullptr; std::wstring path;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &known))) { path = known; path += L"\\Microsoft\\PowerToys\\ColorPicker\\settings.json"; }
        CoTaskMemFree(known); return path;
    }
    DWORD LastError() const { return m_lastError; }
    bool ForcedStop() const { return m_forced; }
    unsigned Pid() const { return m_pid; }

private:
    // Another ColorPickerUI that we did not start (installed PowerToys, a previous run).
    bool ForeignInstance() const {
        HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\PowerToys_ColorPicker_InstanceMutex");
        if (mutex) { CloseHandle(mutex); return true; }
        return false;
    }
    void CloseProcess() { if (m_process) { CloseHandle(m_process); m_process = nullptr; } m_pid = 0; }
    std::wstring m_exe;
    HANDLE m_process{};
    unsigned m_pid{};
    DWORD m_lastError{};
    bool m_forced{};
};
} // namespace ydesk
