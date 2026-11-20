// A PowerToys module run by YDesk: the ORIGINAL module interface DLL, loaded by ydesk-pt-host.exe
// (native/pt-host, built with MSVC) instead of the PowerToys Runner. The DLL decides what to launch,
// its default hotkeys and its behaviour; YDesk decides when it runs, owns the chords (HotkeyRouter)
// and attributes the resources of the host and every process the module starts.
#pragma once
#include "module_manager.h"
#include <tlhelp32.h>
#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace ydesk {
struct PtHostSpec {
    std::wstring id;        // YDesk module id (settings section)
    std::wstring title;
    std::wstring dll;       // module interface DLL, relative to the PowerToys directory
};

// Resources of a process and all its descendants.
inline ModuleUsage UsageOfTree(DWORD rootPid) {
    ModuleUsage total;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return total;
    std::map<DWORD, DWORD> parent;
    PROCESSENTRY32W e{sizeof(e)};
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) parent[e.th32ProcessID] = e.th32ParentProcessID;
    CloseHandle(snap);
    std::set<DWORD> tree{rootPid};
    for (bool grew = true; grew;) { grew = false; for (auto const& [pid, ppid] : parent) if (tree.count(ppid) && !tree.count(pid)) { tree.insert(pid); grew = true; } }
    for (DWORD pid : tree) {
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ | SYNCHRONIZE, FALSE, pid);
        if (!h) continue;
        auto u = UsageOfProcess(h); CloseHandle(h);
        total.processes += u.processes; total.workingSet += u.workingSet; total.privateBytes += u.privateBytes; total.cpuMs += u.cpuMs;
    }
    return total;
}

class PtHostModule : public Module {
public:
    PtHostModule(PtHostSpec spec, std::wstring hostExe, std::wstring ptDir) : m_spec(std::move(spec)), m_host(std::move(hostExe)), m_dir(std::move(ptDir)) {}
    ~PtHostModule() override { Disable(); }
    std::wstring Id() const override { return m_spec.id; }
    std::wstring Title() const override { return m_spec.title; }

    // Lazy modules start their host only when a chord is used and stop it after idleMs without use.
    // Their chords come from `defaults` (slot -> chord text) because nothing is running to ask.
    // Persistent modules (shell registrations): `configJson` is sent after enable, the host is told to keep
    // the result when it exits, and YDesk exiting never undoes it - only the user switching the tool off does.
    void SetPersistent(std::string configJson) { m_persistentConfig = std::move(configJson); m_persistent = true; }
    void Shutdown() override { if (m_persistent) { std::lock_guard<std::mutex> lock(m_start); if (m_process) { Send("quit"); if (WaitForSingleObject(m_process, 8000) == WAIT_TIMEOUT) { TerminateProcess(m_process, 1); } } CloseHandleSafe(); } else Disable(); }
    void SetLazy(std::map<std::wstring, std::wstring> defaults, ULONGLONG idleMs) { m_lazy = true; m_defaults = std::move(defaults); m_idleMs = idleMs; }
    bool Enable(std::wstring& error) override {
        if (m_lazy) return true;
        return StartHost(error);
    }
    void Tick(ULONGLONG now) override {
        if (m_lazy && Alive() && now - m_lastUse >= m_idleMs) StopHost();
    }
    bool StartHost(std::wstring& error) {
        std::lock_guard<std::mutex> lock(m_start);
        if (Alive()) return true;
        if (GetFileAttributesW(m_host.c_str()) == INVALID_FILE_ATTRIBUTES) { error = L"module host not installed"; return false; }
        if (GetFileAttributesW((m_dir + L"\\" + m_spec.dll).c_str()) == INVALID_FILE_ATTRIBUTES) { error = L"module files not installed: " + m_spec.dll; return false; }
        if (!Launch(error)) return false;
        if (!WaitFor([this] { return m_ready || m_failed; }, 20000) || m_failed) { error = m_error.empty() ? L"module did not start" : m_error; Terminate(); return false; }
        Send("enable");
        if (m_persistent && !m_persistentConfig.empty()) { WaitFor([this] { return m_enabled.load(); }, 20000); Send("config " + m_persistentConfig); std::unique_lock<std::mutex> lk(m_state); m_cv.wait_for(lk, std::chrono::milliseconds(15000), [this] { return m_configDone; }); }
        if (!WaitFor([this] { return m_enabled || m_failed || !Alive(); }, 20000) || !m_enabled) { error = L"module did not enable"; Terminate(); return false; }
        return true;
    }
    void Disable() override { StopHost(); }
    // Processes of this module that crash in their own exit code when told to stop (PowerToys' Quick Accent:
    // Application.Exit throws in PowerAccent.UI, and Windows shows an "Exception Processing Message" box).
    // They hold nothing to save, so they are ended before the module is told to stop.
    void EndCrashingChildren() {
        if (!m_pid) return;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return;
        std::map<DWORD, DWORD> parent; std::map<DWORD, std::wstring> name;
        PROCESSENTRY32W e{sizeof(e)};
        for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) { parent[e.th32ProcessID] = e.th32ParentProcessID; name[e.th32ProcessID] = e.szExeFile; }
        CloseHandle(snap);
        std::set<DWORD> tree{m_pid};
        for (bool grew = true; grew;) { grew = false; for (auto const& [pid, ppid] : parent) if (tree.count(ppid) && !tree.count(pid)) { tree.insert(pid); grew = true; } }
        for (DWORD pid : tree) {
            if (pid == m_pid || _wcsicmp(name[pid].c_str(), L"PowerToys.PowerAccent.exe") != 0) continue;
            if (HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid)) { TerminateProcess(h, 0); WaitForSingleObject(h, 2000); CloseHandle(h); }
        }
    }
    void StopHost() {
        std::lock_guard<std::mutex> lock(m_start);
        if (!m_process) return;
        EndCrashingChildren();
        if (Alive()) {
            Send("disable"); WaitFor([this] { return !m_enabled; }, 8000);
            Send("quit");
            if (WaitForSingleObject(m_process, 8000) == WAIT_TIMEOUT) { TerminateProcess(m_process, 1); m_forced = true; WaitForSingleObject(m_process, 2000); }
        }
        Terminate();
    }
    std::vector<std::wstring> Slots() const override {
        std::vector<std::wstring> slots;
        if (m_lazy) { for (auto const& d : m_defaults) slots.push_back(d.first); return slots; }
        std::lock_guard<std::mutex> lock(m_state);
        for (size_t i = 0; i < m_keys.size(); ++i) if (m_keys[i].key) slots.push_back(std::to_wstring(i));
        if (m_ex.Valid()) slots.push_back(L"ex");
        return slots;  // no chords: the module is triggered by something else (e.g. a double Ctrl)
    }
    std::wstring SlotDefaultChord(std::wstring const& slot) const override {
        if (m_lazy) { auto at = m_defaults.find(slot); return at == m_defaults.end() ? L"" : at->second; }
        std::lock_guard<std::mutex> lock(m_state);
        if (slot == L"ex") return FormatChord(m_ex);
        size_t i = static_cast<size_t>(_wtoi(slot.c_str()));
        return i < m_keys.size() ? FormatChord(m_keys[i]) : L"";
    }
    void OnSlotChord(std::wstring const& slot) override {
        m_lastUse = GetTickCount64();
        if (m_lazy && !Alive()) { std::wstring error; if (!StartHost(error)) { m_error = error; return; } }
        AllowSetForegroundWindow(ASFW_ANY);  // the tool's window may take the front (YDesk received the key press)
        Send(slot == L"ex" ? "hotkeyex" : "hotkey " + std::to_string(_wtoi(slot.c_str())));
    }
    ModuleState State() const override { return m_lazy || (Alive() && m_enabled) ? ModuleState::Running : ModuleState::Off; }
    ModuleUsage Usage() const override { return m_pid ? UsageOfTree(m_pid) : ModuleUsage{}; }
    std::wstring Detail() const override { return m_failed ? m_error : m_forced ? L"stopped forcibly once" : L""; }
    bool Alive() const { return m_process && WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT; }

private:
    bool Launch(std::wstring& error) {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        HANDLE inR{}, inW{}, outR{}, outW{};
        if (!CreatePipe(&inR, &inW, &sa, 0) || !CreatePipe(&outR, &outW, &sa, 0)) { error = L"pipe failed"; return false; }
        SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW si{sizeof(si)}; si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = inR; si.hStdOutput = outW; si.hStdError = outW;
        PROCESS_INFORMATION pi{};
        std::wstring command = L"\"" + m_host + L"\" \"" + m_dir + L"\" \"" + m_spec.dll + L"\"" + (m_persistent ? L" keep" : L"");
        BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, m_dir.c_str(), &si, &pi);
        CloseHandle(inR); CloseHandle(outW);
        if (!ok) { error = L"host start failed, error " + std::to_wstring(GetLastError()); CloseHandle(inW); CloseHandle(outR); return false; }
        CloseHandle(pi.hThread);
        m_process = pi.hProcess; m_pid = pi.dwProcessId; m_in = inW; m_out = outR;
        m_ready = m_enabled = m_failed = false; m_keys.clear(); m_ex = {}; m_error.clear();
        m_reader = std::thread([this] { ReadLoop(); });
        return true;
    }
    void ReadLoop() {
        std::string line; char c; DWORD got;
        while (ReadFile(m_out, &c, 1, &got, nullptr) && got) {
            if (c == '\n') { Parse(line); line.clear(); } else if (c != '\r') line += c;
        }
        { std::lock_guard<std::mutex> lock(m_state); m_enabled = false; }
        m_cv.notify_all();
    }
    void Parse(std::string const& l) {
        std::lock_guard<std::mutex> lock(m_state);
        int a, b, c2, d, e, f;
        if (l.rfind("ready ", 0) == 0) m_ready = true;
        else if (l.rfind("hotkeys ", 0) == 0) m_keys.clear();
        else if (sscanf(l.c_str(), "hk %d %d %d %d %d %d", &a, &b, &c2, &d, &e, &f) == 6) {
            ChordSpec k; k.modifiers = (b ? MOD_WIN : 0) | (c2 ? MOD_CONTROL : 0) | (d ? MOD_SHIFT : 0) | (e ? MOD_ALT : 0); k.key = static_cast<UINT>(f);
            if (static_cast<size_t>(a) >= m_keys.size()) m_keys.resize(a + 1);
            m_keys[a] = k;
        } else if (sscanf(l.c_str(), "ex %d %d", &a, &b) == 2) {
            m_ex.modifiers = (a & 8 ? MOD_WIN : 0) | (a & 2 ? MOD_CONTROL : 0) | (a & 4 ? MOD_SHIFT : 0) | (a & 1 ? MOD_ALT : 0); m_ex.key = static_cast<UINT>(b);  // HotkeyEx mask: Alt=1 Ctrl=2 Shift=4 Win=8
        } else if (l == "enabled 1") m_enabled = true;
        else if (l == "enabled 0") m_enabled = false;
        else if (l.rfind("error", 0) == 0) { m_failed = true; m_error = L"module host: " + std::wstring(l.begin(), l.end()); }
        m_cv.notify_all();
    }
    template <class P> bool WaitFor(P pred, DWORD ms) {
        std::unique_lock<std::mutex> lock(m_state);
        return m_cv.wait_for(lock, std::chrono::milliseconds(ms), pred);
    }
    void Send(std::string const& command) {
        if (!m_in) return;
        std::string text = command + "\n"; DWORD w;
        WriteFile(m_in, text.data(), static_cast<DWORD>(text.size()), &w, nullptr);
    }
    void Terminate() {
        if (m_in) { CloseHandle(m_in); m_in = nullptr; }
        if (m_process) { WaitForSingleObject(m_process, 3000); }
        if (m_reader.joinable()) { if (m_out) CancelIoEx(m_out, nullptr); m_reader.join(); }
        if (m_out) { CloseHandle(m_out); m_out = nullptr; }
        if (m_process) { CloseHandle(m_process); m_process = nullptr; }
        m_pid = 0; m_enabled = false;
    }
    PtHostSpec m_spec;
    std::wstring m_host, m_dir;
    HANDLE m_process{}, m_in{}, m_out{};
    DWORD m_pid{};
    std::thread m_reader;
    mutable std::mutex m_state;
    std::mutex m_start;
    std::condition_variable m_cv;
    std::vector<ChordSpec> m_keys;
    ChordSpec m_ex;
    std::atomic<bool> m_enabled{false};
    bool m_ready{}, m_failed{}, m_forced{}, m_lazy{}, m_persistent{}, m_configDone{};
    std::string m_persistentConfig;
    void CloseHandleSafe() { if (m_in) { CloseHandle(m_in); m_in = nullptr; } if (m_reader.joinable()) { if (m_out) CancelIoEx(m_out, nullptr); m_reader.join(); } if (m_out) { CloseHandle(m_out); m_out = nullptr; } if (m_process) { CloseHandle(m_process); m_process = nullptr; } m_pid = 0; m_enabled = false; }
    std::map<std::wstring, std::wstring> m_defaults;
    ULONGLONG m_idleMs{10ull * 60 * 1000};
    std::atomic<ULONGLONG> m_lastUse{0};
    std::wstring m_error;
};
} // namespace ydesk
