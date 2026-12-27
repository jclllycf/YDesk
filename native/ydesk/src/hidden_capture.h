#pragma once

#include "behind_windows.h"

namespace ydesk {

// A short return to the same popup reuses its last picture. Once the popup
// stays hidden, no further Update() is needed to retire its window sessions.
class HiddenCapture {
public:
    static constexpr UINT_PTR kReleaseTimer = 0x5944;  // ShellGlass already uses 1 and 2.
    static constexpr UINT kHoldMs = 1800;

    void Hide(HWND hwnd, BehindWindows& behind) {
        behind.SetSuspended(true);
        m_due = GetTickCount64() + kHoldMs;
        if (!SetTimer(hwnd, kReleaseTimer, kHoldMs, nullptr)) Release(hwnd, behind);
    }

    void Resume(HWND hwnd, BehindWindows& behind) {
        if (m_due) KillTimer(hwnd, kReleaseTimer);
        m_due = 0;
        behind.SetSuspended(false);
    }

    void OnTimer(HWND hwnd, BehindWindows& behind) {
        // KillTimer does not retract a WM_TIMER already in the UI queue.
        if (m_due && GetTickCount64() >= m_due) Release(hwnd, behind);
    }

private:
    void Release(HWND hwnd, BehindWindows& behind) {
        m_due = 0;
        KillTimer(hwnd, kReleaseTimer);
        behind.Clear();
    }

    ULONGLONG m_due = 0;
};

}  // namespace ydesk
