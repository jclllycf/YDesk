// Modifier edges ALWAYS belong to Windows, even if input injection is blocked.
#pragma once

namespace ydesk {
// The Win+key combinations YDesk answers itself while its status bar covers the Windows taskbar
// (besides Win+X, always). Every other Win+key, and these with Ctrl/Alt/Shift, is Windows' own:
// "我们是改变ui界面和它们出现的位置以及动效，所有原本的功能一个都不能少" (user, 2026-11-06).
inline constexpr unsigned kStatusBarWinKeys[] = {'B'};  // Win+B: the tray icons are in YDesk's bar
inline constexpr unsigned kLauncherWinKeys[] = {'S', 'C'}; // user's YDesk-only Start/search entry points
inline constexpr char kWinXRootAccessKeys[] = "PBOVYMWKGIATNESRD";

inline constexpr bool IsWinXAccessKey(unsigned key) {
    if (key == 'U' || key == 'H' || key == 0x1b) return true;
    for (unsigned char letter : kWinXRootAccessKeys) if (letter && letter == key) return true;
    return false;
}

struct WinKeyDecision {
    bool consume = false, mask = false, winDown = false, start = false, winX = false;
    unsigned winKey = 0;  // with winX: which Win+key YDesk took (X, or one given to Take)
    unsigned menuKey = 0;
};

class WinKeyRouting {
public:
    static constexpr unsigned Left = 0x5B, Right = 0x5C;
    // Win+key combinations YDesk answers itself (Win+X always). Only the key's own edges are
    // taken; the Windows key's edges never are.
    WinKeyRouting() { Take('X'); }
    void TakeLauncherKeys() { for (unsigned key : kLauncherWinKeys) Take(key); }
    void Take(unsigned key) {
        if (key < 256) m_taken[key] = true;
    }
    WinKeyDecision Route(unsigned key, bool down, bool injected,
                         unsigned observedWinBeforeEvent, bool otherModifier, bool ownStart) {
        WinKeyDecision result;
        if (injected) {
            // Dock shortcuts and accessibility tools pass through intact.
            if (down && m_win) m_combo = true;
            return result;
        }
        unsigned bit = key == Left ? 1u : key == Right ? 2u : 0u;
        // Async state is PRE-event state in a low-level hook. Discard stale
        // history with it, but use the current event to decide its own edge.
        m_win &= observedWinBeforeEvent;
        if (!m_win) m_winXGesture = false;
        if (bit) {
            if (down) {
                if (!m_win) {
                    m_combo = otherModifier;
                    result.winDown = true;
                    result.mask = ownStart;
                }
                m_win |= bit;
            } else {
                bool tracked = (m_win & bit) != 0;
                m_win &= ~bit;
                if (!m_win) m_winXGesture = false;
                result.start = ownStart && tracked && !m_win && !m_combo;
            }
            return result;  // never consume a Windows-key edge
        }
        if (down && m_win) m_combo = true;
        if (IsWinXAccessKey(key)) {
            if (!down && m_accessHeld[key]) {
                m_accessHeld[key] = false;
                result.consume = true;
                return result;
            }
            if (down && m_winXGesture && !otherModifier) {
                if (!m_accessHeld[key]) result.menuKey = key;
                m_accessHeld[key] = true;
                result.consume = true;
                return result;
            }
            if (down) m_accessHeld[key] = false;
        }
        if (key < 256 && m_taken[key]) {
            if (down && m_win && !otherModifier) {
                if (m_held != key) {
                    result.mask = true;
                    result.winX = true;
                    result.winKey = key;
                    if (key == 'X') m_winXGesture = true;
                }
                m_held = key;
                result.consume = true;
            } else if (!down && m_held == key) {
                m_held = 0;
                result.consume = true;
            } else if (down && !m_win && m_held == key) {
                // Recover even if the key-up occurred on a different desktop.
                m_held = 0;
            }
        }
        return result;
    }
private:
    unsigned m_win = 0, m_held = 0;
    bool m_combo = false;
    bool m_taken[256]{};
    bool m_winXGesture = false;
    bool m_accessHeld[128]{};
};
}  // namespace ydesk
