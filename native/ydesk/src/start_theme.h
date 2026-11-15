// Windows Start, light or dark glass by what is behind it (as the dock's own
// glass does). Start follows Windows' own "Windows mode" (SystemUsesLightTheme,
// per user), and picks a change up live, without restyling: so YDesk reads how
// light it is where Start opens every second while Start is closed, and again
// the moment a Windows key goes down (before Start appears), and sets the
// Windows mode to match. Apps keep their own mode (AppsUseLightTheme); the
// menu bar, Quick Settings and notifications are held dark by their styles.
// The user's own Windows mode comes back when YDesk quits.
#pragma once

#include "launchpad_material.h"
#include "log.h"

#include <thread>

namespace ydesk {

class StartThemeFollower {
public:
    StartThemeFollower() { m_original = m_current = Read(); }
    ~StartThemeFollower() {
        if (m_original >= 0 && m_original != m_current) Apply(m_original != 0, false);
    }

    // `startOpen`: whether Windows Start is on screen now (then nothing is read).
    void Tick(bool startOpen) {
        if (startOpen) return;
        float lightness = BackdropLightness(StartArea());
        bool light = m_current == 1;
        if (lightness > 0.62f) light = true;
        if (lightness < 0.48f) light = false;
        if (m_current >= 0 && light == (m_current == 1)) return;
        Log(L"Start glass: %ls (lightness %.2f)", light ? L"light" : L"dark", lightness);
        Apply(light, true);
    }

private:
    static constexpr wchar_t kKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";

    static int Read() {
        DWORD value = 0, size = sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS) return -1;
        return value != 0;
    }

    // Writes the Windows mode and tells the shell (off the dock's thread: a
    // broadcast can wait on a slow window).
    void Apply(bool light, bool async) {
        DWORD value = light ? 1 : 0;
        RegSetKeyValueW(HKEY_CURRENT_USER, kKey, L"SystemUsesLightTheme", REG_DWORD, &value, sizeof(value));
        m_current = light;
        auto tell = [] {
            DWORD_PTR ignored = 0;
            SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ImmersiveColorSet"), SMTO_ABORTIFHUNG, 300, &ignored);
        };
        if (async) std::thread(tell).detach();
        else tell();
    }

    // Where Start opens: centred, above the dock, on the primary screen.
    static RECT StartArea() {
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
        RECT const& w = mi.rcWork;
        LONG width = (w.right - w.left) * 38 / 100, height = (w.bottom - w.top) * 46 / 100;
        LONG cx = (w.left + w.right) / 2, bottom = w.bottom - (w.bottom - w.top) * 10 / 100;
        return {cx - width / 2, bottom - height, cx + width / 2, bottom};
    }

    int m_original = -1, m_current = -1;
};

}  // namespace ydesk
