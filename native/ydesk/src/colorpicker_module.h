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
#include "module_manager.h"
#include <shlobj.h>
#include <string>
#include <vector>

namespace ydesk {
inline constexpr wchar_t kColorPickerShowEvent[] = L"Local\\ShowColorPickerEvent-8c46be2a-3e05-4186-b56b-4ae986ef2525";
inline constexpr wchar_t kColorPickerTerminateEvent[] = L"Local\\TerminateColorPickerEvent-3d676258-c4d5-424e-a87a-4be22020e813";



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
    ModuleUsage Usage() const { return UsageOfProcess(m_process); }
    // Where the original keeps this module's settings (see note above).
    static std::wstring SettingsPath() {
        PWSTR known = nullptr; std::wstring path;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &known))) { path = known; path += L"\\Microsoft\\PowerToys\\ColorPicker\\settings.json"; }
        CoTaskMemFree(known); return path;
    }
    // The original app hard-codes %LOCALAPPDATA%\Microsoft\PowerToys\ColorPicker. YDesk owns the data at
    // %LOCALAPPDATA%\YDesk\ColorPicker and points that path at it with a directory junction (no admin, no
    // rebuild of the app). Existing files are moved over first; nothing is deleted. Returns false if left as is.
    static bool EnsureOwnedDataFolder() {
        auto settings = SettingsPath(); if (settings.empty()) return false;
        std::wstring link = settings.substr(0, settings.find_last_of(L'\\'));            // ...\Microsoft\PowerToys\ColorPicker
        PWSTR known = nullptr; std::wstring local;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &known))) local = known;
        CoTaskMemFree(known); if (local.empty()) return false;
        std::wstring target = local + L"\\YDesk\\ColorPicker";
        DWORD attrs = GetFileAttributesW(link.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return true;  // already redirected
        CreateDirectoryW((local + L"\\YDesk").c_str(), nullptr); CreateDirectoryW(target.c_str(), nullptr);
        if (attrs != INVALID_FILE_ATTRIBUTES) {  // a real folder: move its entries (same volume), then it must be empty to be replaced
            WIN32_FIND_DATAW fd; HANDLE find = FindFirstFileW((link + L"\\*").c_str(), &fd);
            if (find != INVALID_HANDLE_VALUE) {
                do {
                    std::wstring name = fd.cFileName; if (name == L"." || name == L"..") continue;
                    if (!MoveFileExW((link + L"\\" + name).c_str(), (target + L"\\" + name).c_str(), 0)) { FindClose(find); return false; }
                } while (FindNextFileW(find, &fd));
                FindClose(find);
            }
            if (!RemoveDirectoryW(link.c_str())) return false;  // not empty: leave everything as it was
        } else {
            for (size_t i = link.find(L'\\', 3); i != std::wstring::npos; i = link.find(L'\\', i + 1)) CreateDirectoryW(link.substr(0, i).c_str(), nullptr);
            RemoveDirectoryW(link.c_str());
        }
        std::wstring command = L"cmd.exe /c mklink /J \"" + link + L"\" \"" + target + L"\"";
        STARTUPINFOW si{sizeof(si)}; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE; PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
        WaitForSingleObject(pi.hProcess, 10000); DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        if (code != 0) { // restore: put the files back
            CreateDirectoryW(link.c_str(), nullptr);
            WIN32_FIND_DATAW fd; HANDLE find = FindFirstFileW((target + L"\\*").c_str(), &fd);
            if (find != INVALID_HANDLE_VALUE) { do { std::wstring name = fd.cFileName; if (name != L"." && name != L"..") MoveFileExW((target + L"\\" + name).c_str(), (link + L"\\" + name).c_str(), 0); } while (FindNextFileW(find, &fd)); FindClose(find); }
            return false;
        }
        return true;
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
