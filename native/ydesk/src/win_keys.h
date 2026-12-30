// Route Win+X and observe a lone Win for Start. Physical modifier edges always
// pass to Windows unchanged; no simulated modifier releases.
#pragma once
#include <windows.h>
#include <atomic>
#include <span>
#include <thread>
#include "win_key_routing.h"

namespace ydesk {
class WinKeyHook {
public:
    static constexpr LPARAM kMenuAccess = 2;
    // `taken`: Win+key combinations besides Win+X that YDesk answers (posted as `message`, wParam the key).
    WinKeyHook(HWND target, UINT message, UINT winDown = 0, UINT start = 0, std::span<unsigned const> taken = {})
        : m_target(target), m_message(message), m_winDown(winDown), m_start(start) {
        for (unsigned key : taken) m_routing.Take(key);
        if (start) m_routing.TakeLauncherKeys();
        s_self = this;
        m_thread = std::thread([this] {
            m_threadId = GetCurrentThreadId();
            MSG msg{};
            PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
            HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, &WinKeyHook::Proc, GetModuleHandleW(nullptr), 0);
            m_ready = true;
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                if (msg.message == kMaskMessage) SendMask();  // (after the key that asked for it has been processed)
                else DispatchMessageW(&msg);
            }
            if (hook) UnhookWindowsHookEx(hook);
        });
        while (!m_ready) Sleep(1);
    }
    ~WinKeyHook() {
        PostThreadMessageW(m_threadId, WM_QUIT, 0, 0);
        if (m_thread.joinable()) m_thread.join();
        s_self = nullptr;
    }
private:
    static constexpr ULONG_PTR kOurs = 0x59444B59;
    static constexpr WORD kMask = 0xE8;  // unassigned; never a modifier
    static constexpr UINT kMaskMessage = WM_APP + 0x59;
    static void SendMask() {
        INPUT keys[2]{};
        for (auto& key : keys) {
            key.type = INPUT_KEYBOARD;
            key.ki.wVk = kMask;
            key.ki.dwExtraInfo = kOurs;
        }
        keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
        // Best effort: blocked injection may expose native Start, which the
        // existing foreground redirect handles. Key release never depends on it.
        (void)SendInput(2, keys, sizeof(INPUT));
    }
    static bool Down(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }
    static LRESULT CALLBACK Proc(int code, WPARAM wp, LPARAM lp) {
        auto* self = s_self;
        if (code == HC_ACTION && self) {
            auto const& key = *reinterpret_cast<KBDLLHOOKSTRUCT const*>(lp);
            bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
            bool up = wp == WM_KEYUP || wp == WM_SYSKEYUP;
            if ((down || up) && key.dwExtraInfo != kOurs) {
                bool injected = (key.flags & LLKHF_INJECTED) != 0;
                unsigned observed = (Down(VK_LWIN) ? 1u : 0u) | (Down(VK_RWIN) ? 2u : 0u);
                auto action = self->m_routing.Route(key.vkCode, down, injected, observed,
                    Down(VK_CONTROL) || Down(VK_MENU) || (Down(VK_SHIFT) && key.vkCode != VK_SPACE), self->m_start != 0);  // (Win+Shift+Space: the way back along the input list)
                // The mask goes in from the hook's thread once this event has been handed
                // on: sent from inside the callback, Windows still treated the press as a
                // lone Win and opened its own Start on every press (log 2026-11-06 06:13-06:18).
                if (action.mask) PostThreadMessageW(self->m_threadId, kMaskMessage, 0, 0);
                // Also wake the worker for accessibility shortcuts and a long
                // hold before A/N. Do not change routing or wait in the hook.
                bool panelChord = down && observed && (key.vkCode == 'A' || key.vkCode == 'N');
                if ((action.winDown || panelChord) && self->m_winDown) PostMessageW(self->m_target, self->m_winDown, 0, 0);
                if (action.start) PostMessageW(self->m_target, self->m_start, 0, 0);
                if (action.winX) PostMessageW(self->m_target, self->m_message, action.winKey, Down(VK_SHIFT) ? 1 : 0);
                if (action.menuKey) PostMessageW(self->m_target, self->m_message, action.menuKey, kMenuAccess);
                if (action.consume && key.vkCode != VK_LWIN && key.vkCode != VK_RWIN) return 1;
            }
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    static inline WinKeyHook* s_self = nullptr;
    HWND m_target;
    UINT m_message, m_winDown, m_start;
    WinKeyRouting m_routing;
    std::thread m_thread;
    std::atomic<DWORD> m_threadId{0};
    std::atomic<bool> m_ready{false};
};
}  // namespace ydesk
