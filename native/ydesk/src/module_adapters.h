// Concrete modules for the Runtime Manager. Each reads its own options through the manager's
// settings reader (YDesk settings.ini) and never registers a hotkey or hook by itself.
#pragma once
#include "awake_module.h"
#include "colorpicker_module.h"
#include "colorpicker_options.h"
#include "module_manager.h"
#include "pt_host_module.h"
#include "package_module.h"
#include "classic_menu_module.h"
#include "shell_adapter_module.h"
#include "window_arrange.h"

namespace ydesk {
// ---- Awake: native in-process, no process, no thread while passive -------------------------------
class AwakeAdapter : public Module {
public:
    explicit AwakeAdapter(ModuleManager::Reader read) : m_read(std::move(read)) {}
    std::wstring Id() const override { return L"awake"; }
    std::wstring Title() const override { return L"Awake"; }
    bool Enable(std::wstring& error) override {
        if (!Configure()) { error = L"could not start the Awake worker"; return false; }
        return true;
    }
    void Disable() override { m_awake.Stop(); }
    void Reconfigure() override { Configure(); }
    ModuleState State() const override { return m_awake.Mode() == AwakeMode::Passive ? ModuleState::Off : ModuleState::Running; }
    std::wstring Detail() const override {
        if (m_awake.Expired()) return L"expired";
        return m_awake.ScreenLocked() ? L"screen locked: display not held" : L"";
    }
    AwakeModule& Core() { return m_awake; }

private:
    bool Configure() {
        auto mode = m_read(L"awake", L"mode", L"passive");
        if (!ValidAwakeMode(mode)) mode = L"passive";
        auto minutes = m_read(L"awake", L"minutes", L"60");
        if (!ValidAwakeMinutes(minutes)) minutes = L"60";
        unsigned long long duration = 0;
        if (mode == L"timed") duration = static_cast<unsigned long long>(_wtoi(minutes.c_str())) * 60000ull;
        if (mode == L"expirable") { auto left = MillisUntilLocal(m_read(L"awake", L"until", L"")); duration = left > 0 ? static_cast<unsigned long long>(left) : 0; }
        return m_awake.Apply(ParseAwakeMode(mode), m_read(L"awake", L"display", L"0") == L"1", duration);
    }
    ModuleManager::Reader m_read;
    AwakeModule m_awake;
};

// ---- Color Picker: the original app, hosted, on demand -----------------------------------------
class ColorPickerAdapter : public Module {
public:
    ColorPickerAdapter(std::wstring exe, ModuleManager::Reader read, ULONGLONG idleMs = 10ull * 60 * 1000)
        : m_picker(exe), m_exe(std::move(exe)), m_read(std::move(read)), m_idleMs(idleMs) {}
    std::wstring Id() const override { return L"colorpicker"; }
    std::wstring Title() const override { return L"Color Picker"; }
    std::wstring DefaultChord() const override { return L"Win+Shift+C"; }
    bool Enable(std::wstring& error) override {
        if (GetFileAttributesW(m_exe.c_str()) == INVALID_FILE_ATTRIBUTES) { error = L"Color Picker files are not installed"; return false; }
        m_lastUse = GetTickCount64();
        if (!m_picker.Running()) ColorPickerModule::EnsureOwnedDataFolder();  // only while the app is not using its files
        SyncOptions();
        return true;  // nothing runs until the chord is used
    }
    void Reconfigure() override { SyncOptions(); }
    void Disable() override { m_picker.Stop(); }
    void OnChord() override {
        m_lastUse = GetTickCount64();
        if (!m_picker.Show()) { m_detail = L"start failed, error " + std::to_wstring(m_picker.LastError()); return; }
        m_detail.clear();
        if (suspendChord) suspendChord();  // the original's own activation handler owns the chord while it runs
    }
    void Tick(ULONGLONG now) override {
        if (m_picker.Running()) {
            auto usage = m_picker.Usage();
            if (usage.cpuMs > m_lastCpu + 250) m_lastUse = now;  // used through the original's own shortcut
            m_lastCpu = usage.cpuMs;
            if (now - m_lastUse >= m_idleMs) { m_picker.Stop(); if (resumeChord) resumeChord(); }
        } else if (resumeChord) resumeChord();  // it exited on its own (user closed it): take the chord back
    }
    ModuleState State() const override { return ModuleState::Running; }
    ModuleUsage Usage() const override { return m_picker.Usage(); }
    std::wstring Detail() const override { return !m_detail.empty() ? m_detail : m_picker.Running() ? L"picker process running" : L"idle, no process"; }
    ColorPickerModule& Core() { return m_picker; }

private:
    // YDesk owns the options (settings.ini); the original app reads them from its settings.json.
    void SyncOptions() {
        auto path = ColorPickerModule::SettingsPath();
        if (path.empty()) return;
        std::string json;
        HANDLE in = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (in != INVALID_HANDLE_VALUE) { char buf[8192]; DWORD got = 0; while (ReadFile(in, buf, sizeof(buf), &got, nullptr) && got) json.append(buf, got); CloseHandle(in); }
        if (json.empty() || json.find('{') == std::string::npos) json = "{\"properties\":{},\"name\":\"ColorPicker\",\"version\":\"1.2\"}";
        auto before = json;
        if (!ApplyColorPickerOptions(json, [this](std::wstring const& k, std::wstring const& fb) { return m_read(L"colorpicker", k, fb); })) { m_detail = L"could not update the Color Picker settings file"; return; }
        if (json == before && in != INVALID_HANDLE_VALUE) return;
        for (size_t i = path.find(L'\\', 3); i != std::wstring::npos; i = path.find(L'\\', i + 1)) CreateDirectoryW(path.substr(0, i).c_str(), nullptr);
        HANDLE out = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (out != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(out, json.data(), static_cast<DWORD>(json.size()), &w, nullptr); CloseHandle(out); }
    }
    ColorPickerModule m_picker;
    std::wstring m_exe, m_detail;
    ModuleManager::Reader m_read;
    ULONGLONG m_idleMs, m_lastUse{}, m_lastCpu{};
};

// Bare Space for Peek, as in the original module: only while File Explorer / the desktop (or Peek itself)
// is the foreground window and the keyboard focus is not in a text box. Everywhere else Space is untouched.
// One tiny WH_KEYBOARD_LL hook on its own thread, installed only while this option is on.
class PeekSpaceHook {
public:
    static PeekSpaceHook& Instance() { static PeekSpaceHook h; return h; }
    void Start(std::function<void()> onSpace) {
        if (m_thread.joinable()) return;
        m_onSpace = std::move(onSpace);
        m_thread = std::thread([this] {
            m_tid = GetCurrentThreadId();
            MSG msg; PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
            m_hook = SetWindowsHookExW(WH_KEYBOARD_LL, &PeekSpaceHook::Proc, GetModuleHandleW(nullptr), 0);
            while (m_hook && GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            if (m_hook) { UnhookWindowsHookEx(m_hook); m_hook = nullptr; }
        });
    }
    void Stop() {
        if (!m_thread.joinable()) return;
        PostThreadMessageW(m_tid, WM_QUIT, 0, 0);
        m_thread.join();
    }
    static bool Eligible() {
        HWND fg = GetForegroundWindow(); if (!fg) return false;
        wchar_t cls[64]{}; GetClassNameW(fg, cls, 64);
        std::wstring c = cls;
        bool shell = c == L"CabinetWClass" || c == L"Progman" || c == L"WorkerW";
        if (!shell) {  // Peek's own window: Space closes it again
            DWORD pid = 0; GetWindowThreadProcessId(fg, &pid);
            HANDLE p = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
            if (!p) return false;
            wchar_t path[MAX_PATH]{}; DWORD n = MAX_PATH; bool ok = QueryFullProcessImageNameW(p, 0, path, &n) != 0; CloseHandle(p);
            std::wstring s = ok ? path : L""; for (auto& ch : s) ch = static_cast<wchar_t>(towlower(ch));
            return s.size() >= 21 && s.compare(s.size() - 21, 21, L"powertoys.peek.ui.exe") == 0;
        }
        GUITHREADINFO info{sizeof(info)};
        if (GetGUIThreadInfo(GetWindowThreadProcessId(fg, nullptr), &info) && info.hwndFocus) {
            wchar_t f[64]{}; GetClassNameW(info.hwndFocus, f, 64); std::wstring fc = f;
            for (auto& ch : fc) ch = static_cast<wchar_t>(towlower(ch));
            if (fc.find(L"edit") != std::wstring::npos || fc.find(L"combobox") != std::wstring::npos || fc.find(L"search") != std::wstring::npos || fc.find(L"textbox") != std::wstring::npos) return false;
        }
        return true;
    }
private:
    static LRESULT CALLBACK Proc(int code, WPARAM wp, LPARAM lp) {
        auto& self = Instance();
        if (code == HC_ACTION) {
            auto* k = reinterpret_cast<KBDLLHOOKSTRUCT*>(lp);
            if (k->vkCode == VK_SPACE && !(k->flags & LLKHF_INJECTED)) {
                bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
                if (down) {
                    bool mods = (GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_SHIFT) | GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000;
                    if (!mods && Eligible()) {
                        self.m_swallowed = true;
                        if (!(k->flags & 0x80) && self.m_lastRepeat == 0) { self.m_lastRepeat = 1; std::thread(self.m_onSpace).detach(); }
                        return 1;
                    }
                } else if (self.m_swallowed) { self.m_swallowed = false; self.m_lastRepeat = 0; return 1; }
            }
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    std::thread m_thread; DWORD m_tid{}; HHOOK m_hook{}; std::function<void()> m_onSpace; bool m_swallowed{}; int m_lastRepeat{};
};

// ---- Peek: the original PowerToys.Peek.UI.exe (no module interface DLL exists), hosted on demand ----
// Started without arguments (no runner PID, which the app would validate against PowerToys.exe),
// shown through its original named event, ended with its terminate event.
class PeekAdapter : public Module {
public:
    PeekAdapter(std::wstring exe, ModuleManager::Reader read, ULONGLONG idleMs = 10ull * 60 * 1000) : m_exe(std::move(exe)), m_read(std::move(read)), m_idleMs(idleMs) {}
    ~PeekAdapter() override { PeekSpaceHook::Instance().Stop(); Stop(); }
    std::wstring Id() const override { return L"peek"; }
    std::wstring Title() const override { return L"Peek"; }
    std::wstring DefaultChord() const override { return L"Ctrl+Space"; }
    HotkeyRouter::Condition ChordCondition() const override { return &PeekSpaceHook::Eligible; }
    bool Enable(std::wstring& error) override {
        if (GetFileAttributesW(m_exe.c_str()) == INVALID_FILE_ATTRIBUTES) { error = L"Peek files are not installed"; return false; }
        ApplySpace(); NoFileTooltip();
        return true;  // nothing runs until the chord is used
    }
    void Disable() override { PeekSpaceHook::Instance().Stop(); Stop(); }
    void Reconfigure() override { ApplySpace(); }
    void OnChord() override {
        m_lastUse = GetTickCount64();
        if (!Running()) {
            CloseProcess();
            std::wstring folder = m_exe.substr(0, m_exe.find_last_of(L'\\'));
            std::wstring command = L"\"" + m_exe + L"\"";
            STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
            if (!CreateProcessW(m_exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, folder.c_str(), &si, &pi)) {
                m_detail = L"start failed, error " + std::to_wstring(GetLastError()); return;
            }
            CloseHandle(pi.hThread); m_process = pi.hProcess; m_pid = pi.dwProcessId;
        }
        for (int i = 0; i < 300; ++i) {  // cold start of the self-contained app can take several seconds
            HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\ShowPeekEvent");
            if (event) { SetEvent(event); CloseHandle(event); m_detail.clear(); return; }
            if (!Running()) break;
            Sleep(100);
        }
        m_detail = L"Peek did not start";
    }
    void Tick(ULONGLONG now) override { if (Running() && now - m_lastUse >= m_idleMs) Stop(); }
    ModuleState State() const override { return ModuleState::Running; }
    ModuleUsage Usage() const override { return UsageOfProcess(m_process); }
    std::wstring Detail() const override { return !m_detail.empty() ? m_detail : Running() ? L"Peek process running" : L"idle, no process"; }

private:
    // The user does not want Peek's large file-info tooltip: switch it off through the original's own option.
    static void NoFileTooltip() {
        PWSTR known = nullptr; std::wstring path;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &known))) path = std::wstring(known) + L"\\Microsoft\\PowerToys\\Peek\\settings.json";
        CoTaskMemFree(known); if (path.empty()) return;
        std::string json; HANDLE in = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (in != INVALID_HANDLE_VALUE) { char buf[8192]; DWORD got = 0; while (ReadFile(in, buf, sizeof(buf), &got, nullptr) && got) json.append(buf, got); CloseHandle(in); }
        auto before = json;
        if (json.find('{') == std::string::npos) {  // no settings yet: the original's defaults with the tooltip off
            json = "{\"properties\":{\"ActivationShortcut\":{\"win\":false,\"ctrl\":true,\"alt\":false,\"shift\":false,\"code\":32,\"key\":\"\"},\"AlwaysRunNotElevated\":{\"value\":true},\"AlwaysOnTop\":{\"value\":true},\"ShowTaskbarIcon\":{\"value\":true},\"CloseAfterLosingFocus\":{\"value\":true},\"ConfirmFileDelete\":{\"value\":true},\"EnableSpaceToActivate\":{\"value\":true},\"ShowFilePreviewTooltip\":{\"value\":false}},\"name\":\"Peek\",\"version\":\"1.0\"}";
            for (size_t i = path.find(L'\\', 3); i != std::wstring::npos; i = path.find(L'\\', i + 1)) CreateDirectoryW(path.substr(0, i).c_str(), nullptr);
        } else if (!JsonPatchProperty(json, "ShowFilePreviewTooltip", "{\"value\":false}") || json == before) return;
        HANDLE out = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (out != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(out, json.data(), static_cast<DWORD>(json.size()), &w, nullptr); CloseHandle(out); }
    }
    void ApplySpace() {
        if (m_read(L"peek", L"space", L"1") == L"1") PeekSpaceHook::Instance().Start([this] { RaiseNewPowerToysWindow(); OnChord(); });
        else PeekSpaceHook::Instance().Stop();
    }
    bool Running() const { return m_process && WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT; }
    void CloseProcess() { if (m_process) { CloseHandle(m_process); m_process = nullptr; } }
    void Stop() {
        if (!m_process) return;
        if (Running()) {
            HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\TerminatePeekEvent-267149fe-7ed2-427d-a3ad-9e18203c037c");
            if (event) { SetEvent(event); CloseHandle(event); }
            if (WaitForSingleObject(m_process, 5000) == WAIT_TIMEOUT) { TerminateProcess(m_process, 1); WaitForSingleObject(m_process, 2000); }
        }
        CloseProcess();
    }
    std::wstring m_exe, m_detail;
    ModuleManager::Reader m_read;
    HANDLE m_process{}; DWORD m_pid{};
    ULONGLONG m_idleMs, m_lastUse{};
};

// ---- Window arrangement: glide and snap after a window drag (window_arrange.h), no code inside other programs ----
class WindowArrangeModule : public Module {
public:
    explicit WindowArrangeModule(ModuleManager::Reader read) : m_read(std::move(read)) {}
    std::wstring Id() const override { return L"windowarrange"; }
    std::wstring Title() const override { return L"Window arrangement"; }
    std::wstring DefaultChord() const override { return L""; }
    bool Enable(std::wstring&) override {
        WindowArrangement::Instance().Start([r = m_read] {
            WindowArrangement::Options o;
            o.snap = r(L"windowarrange", L"snap", L"1") == L"1";
            o.slide = r(L"windowarrange", L"slide", L"1") == L"1";
            int resist = _wtoi(r(L"windowarrange", L"resist", L"60").c_str()); o.resist = resist >= 0 && resist <= 200 ? resist : 60;
            o.grab = r(L"windowarrange", L"grab", L"1") == L"1" && r(L"grabandmove", L"enabled", L"0") == L"1";
            o.center = r(L"windowarrange", L"center", L"1") == L"1";
            int slow = _wtoi(r(L"windowarrange", L"slowdown", L"20").c_str()); o.slowdown = slow >= 5 && slow <= 60 ? slow : 20;
            int d = _wtoi(r(L"windowarrange", L"distance", L"25").c_str()); o.distance = d >= 4 && d <= 80 ? d : 25;
            return o;
        });
        return true;
    }
    void Disable() override { WindowArrangement::Instance().Stop(); }
    ModuleState State() const override { return ModuleState::Running; }
    std::wstring Detail() const override { return L"hook active only for window drags"; }
private:
    ModuleManager::Reader m_read;
};
} // namespace ydesk
