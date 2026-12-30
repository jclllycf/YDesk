#pragma once

#include "behind_windows.h"

namespace ydesk {

// A short return to the same popup reuses its last picture. Once the popup
// stays hidden, no further Update() is needed to retire its window sessions.
class HiddenCapture {
public:
    static constexpr UINT_PTR kReleaseTimer = 0x5944;  // ShellGlass already uses 1 and 2.
    static constexpr UINT kHoldMs = 1800;

    void Hide(HWND hwnd, BehindWindows& behind, UINT holdMs = kHoldMs) {
        // Repeated polls of the same hidden popup must neither extend its
        // deadline nor start another timer once the captures are gone.
        if (holdMs && hwnd && hwnd == m_hiddenWindow) return;
        if (m_due) KillTimer(m_hiddenWindow, kReleaseTimer);
        m_hiddenWindow = hwnd;
        behind.SetSuspended(true);
        m_due = GetTickCount64() + holdMs;
        if (!hwnd || !holdMs || !SetTimer(hwnd, kReleaseTimer, holdMs, nullptr)) Release(hwnd, behind);
    }

    void Resume(HWND, BehindWindows& behind) {
        if (m_due) KillTimer(m_hiddenWindow, kReleaseTimer);
        m_hiddenWindow = nullptr;
        m_due = 0;
        behind.SetSuspended(false);
    }

    void OnTimer(HWND hwnd, BehindWindows& behind) {
        // KillTimer does not retract a WM_TIMER already in the UI queue.
        if (m_due && hwnd == m_hiddenWindow && GetTickCount64() >= m_due) Release(hwnd, behind);
    }

private:
    void Release(HWND hwnd, BehindWindows& behind) {
        m_due = 0;
        if (hwnd) KillTimer(hwnd, kReleaseTimer);
        behind.Clear();
    }

    HWND m_hiddenWindow = nullptr;
    ULONGLONG m_due = 0;
};

}  // namespace ydesk
