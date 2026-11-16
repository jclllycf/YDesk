// Hotkey ownership + lifetime for the hosted Color Picker (colorpicker_module.h).
// One thread with its own message-only window: it never touches the UI thread, the Dock or
// the IME path. While the picker process is not running YDesk owns the chord (a narrow WH_KEYBOARD_LL
// hook on this thread; RegisterHotKey cannot claim Win+Shift+C because Windows already holds it, which
// was measured in Windows Sandbox: error 1409)
// and starts the original on demand; while it runs, the original's own activation handler owns
// the chord, so YDesk unregisters it (one owner per hotkey, no double activation). After
// `idleMs` without use the process is stopped and its memory returned.
#pragma once
#include "colorpicker_module.h"
#include <atomic>
#include <string>
#include <thread>

namespace ydesk {
struct Chord { UINT modifiers{MOD_WIN | MOD_SHIFT}; UINT key{'C'}; };

// Reads the original's "ActivationShortcut" object ({"win":..,"ctrl":..,"alt":..,"shift":..,"code":N}).
// Missing or unreadable settings give the original default (Win + Shift + C).
inline Chord ParseColorPickerChord(std::string const& json) {
    Chord chord;
    auto at = json.find("\"ActivationShortcut\"");
    if (at == std::string::npos) return chord;
    auto end = json.find('}', at);
    if (end == std::string::npos) return chord;
    auto object = json.substr(at, end - at);
    auto flag = [&](char const* name) {
        auto p = object.find(std::string("\"") + name + "\"");
        if (p == std::string::npos) return false;
        p = object.find(':', p);
        return p != std::string::npos && object.compare(object.find_first_not_of(" \t\r\n", p + 1), 4, "true") == 0;
    };
    auto code = [&] {
        auto p = object.find("\"code\"");
        if (p == std::string::npos) return 0;
        p = object.find(':', p);
        return p == std::string::npos ? 0 : atoi(object.c_str() + p + 1);
    }();
    if (code < 1 || code > 254) return chord;
    chord.modifiers = (flag("win") ? MOD_WIN : 0) | (flag("ctrl") ? MOD_CONTROL : 0) | (flag("alt") ? MOD_ALT : 0) | (flag("shift") ? MOD_SHIFT : 0);
    chord.key = static_cast<UINT>(code);
    return chord;
}
// Pure so it is testable: release only after a full idle window with no recorded use.
inline bool ShouldReleaseColorPicker(ULONGLONG nowMs, ULONGLONG lastUseMs, ULONGLONG idleMs) { return nowMs - lastUseMs >= idleMs; }

class ColorPickerService {
public:
    ColorPickerService(std::wstring exe, ULONGLONG idleMs) : m_module(std::move(exe)), m_idleMs(idleMs) {}
    ColorPickerService(ColorPickerService const&) = delete;
    ColorPickerService& operator=(ColorPickerService const&) = delete;
    ~ColorPickerService() { Stop(); }

    bool Start() {
        if (m_thread.joinable()) return true;
        m_ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        m_thread = std::thread([this] { Run(); });
        WaitForSingleObject(m_ready, 5000);
        CloseHandle(m_ready); m_ready = nullptr;
        return m_window != nullptr;
    }
    void Stop() {
        if (!m_thread.joinable()) return;
        if (m_window) PostMessageW(m_window, WM_CLOSE, 0, 0);
        m_thread.join();
        m_module.Stop();
    }
    bool HotkeyOwned() const { return m_hotkey; }
    DWORD HotkeyError() const { return m_lastError; }
    ColorPickerModule& Module() { return m_module; }

private:
    static constexpr UINT_PTR kTimer = 1;
    static constexpr UINT kChordMessage = WM_APP + 1;
    static inline ColorPickerService* s_owner = nullptr;
    HHOOK m_hook{};
    static bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
    static LRESULT CALLBACK Hook(int code, WPARAM wp, LPARAM lp) {
        auto* self = s_owner;
        if (code == HC_ACTION && self && (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN)) {
            auto const* key = reinterpret_cast<KBDLLHOOKSTRUCT const*>(lp);
            if (key->vkCode == self->m_chord.key) {
                UINT mods = ((Down(VK_LWIN) || Down(VK_RWIN)) ? MOD_WIN : 0) | (Down(VK_CONTROL) ? MOD_CONTROL : 0) | (Down(VK_MENU) ? MOD_ALT : 0) | (Down(VK_SHIFT) ? MOD_SHIFT : 0);
                if (mods == self->m_chord.modifiers) { PostMessageW(self->m_window, kChordMessage, 0, 0); return 1; }
            }
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    void Unhook() { if (m_hook) { UnhookWindowsHookEx(m_hook); m_hook = nullptr; } s_owner = nullptr; m_hotkey = false; }
    static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<ColorPickerService*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) { SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams)); return TRUE; }
        if (!self) return DefWindowProcW(hwnd, message, wp, lp);
        switch (message) {
        case kChordMessage:
            { self->m_lastUse = GetTickCount64(); self->m_module.Show(); self->Rebalance(hwnd); }
            return 0;
        case WM_TIMER: self->Tick(hwnd); return 0;
        case WM_CLOSE: DestroyWindow(hwnd); return 0;
        case WM_DESTROY: self->Unhook(); KillTimer(hwnd, kTimer); PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(hwnd, message, wp, lp);
    }
    void Rebalance(HWND hwnd) {
        bool running = m_module.Running();
        if (running && m_hotkey) Unhook();
        else if (!running && !m_hotkey) {
            m_chord = ReadChord();
            s_owner = this;
            m_hook = SetWindowsHookExW(WH_KEYBOARD_LL, Hook, GetModuleHandleW(nullptr), 0);
            m_hotkey = m_hook != nullptr;
            m_lastError = m_hotkey ? 0 : GetLastError();
            if (!m_hotkey) s_owner = nullptr;
        }
    }
    void Tick(HWND hwnd) {
        if (m_module.Running()) {
            auto usage = m_module.Usage();
            if (usage.cpuMs > m_lastCpu + 250) m_lastUse = GetTickCount64();  // used through the original's own hotkey
            m_lastCpu = usage.cpuMs;
            if (ShouldReleaseColorPicker(GetTickCount64(), m_lastUse, m_idleMs)) m_module.Stop();
        }
        Rebalance(hwnd);
    }
    Chord ReadChord() const {
        std::string text;
        HANDLE file = CreateFileW(ColorPickerModule::SettingsPath().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            char buffer[8192]; DWORD got = 0;
            while (ReadFile(file, buffer, sizeof(buffer), &got, nullptr) && got && text.size() < (1u << 20)) text.append(buffer, got);
            CloseHandle(file);
        }
        return ParseColorPickerChord(text);
    }
    void Run() {
        WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"YDeskColorPickerHost";
        RegisterClassW(&wc);
        m_window = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, this);
        if (m_window) { Rebalance(m_window); SetTimer(m_window, kTimer, 5000, nullptr); }
        SetEvent(m_ready);
        MSG message;
        while (m_window && GetMessageW(&message, nullptr, 0, 0) > 0) { TranslateMessage(&message); DispatchMessageW(&message); }
        m_window = nullptr;
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    }
    ColorPickerModule m_module;
    ULONGLONG m_idleMs, m_lastUse{GetTickCount64()}, m_lastCpu{};
    std::thread m_thread;
    HANDLE m_ready{};
    std::atomic<HWND> m_window{};
    std::atomic<bool> m_hotkey{false};
    DWORD m_lastError{};
    Chord m_chord;
};
} // namespace ydesk
