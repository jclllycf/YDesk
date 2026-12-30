#pragma once
// Win+N (Windows' notification centre) runs in ShellExperienceHost, an AppContainer sandbox: it may
// not read the screen nor capture the wallpaper (2026-11-07 06:14 log: every reading 0, "no capture
// bitmap"), so YDesk's control-centre mod there cannot tell light from dark nor take the wallpaper's
// colour. YDesk can: the snapshot worker measures the brightness in the right-hand column where
// Win+N opens (not while Win+N itself covers it) and writes that, with the wallpaper colour the
// Win+A mod keeps (HKCU\Software\YDesk ControlCenterTheme), into a small file in the sandbox's own
// temp folder, which the sandbox may read.
//   file: %LOCALAPPDATA%\Packages\Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy\AC\Temp\ydesk-backdrop.txt
//   line: "<mean> <bright> <busy> <theme ARGB hex> <unix seconds> <work area top> <work area bottom>" (px)
#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>

#include <cstdio>
#include <filesystem>
#include <string>

#include "adaptive_material.h"

namespace ydesk {

class BackdropBeacon {
public:
    BackdropBeacon() {
        wchar_t* base = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
            std::filesystem::path dir = std::filesystem::path(base) / L"Packages" / L"Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy" / L"AC" / L"Temp";
            std::error_code ec;
            if (std::filesystem::is_directory(dir, ec)) m_path = (dir / L"ydesk-backdrop.txt").wstring();
        }
        CoTaskMemFree(base);
    }
    BackdropBeacon(BackdropBeacon const&) = delete;
    BackdropBeacon& operator=(BackdropBeacon const&) = delete;

private:
    static HWND NotificationCenter() {
        for (auto title : {L"Notification Center", L"通知中心"})
            if (HWND h = FindWindowW(L"Windows.UI.Core.CoreWindow", title)) return h;
        return nullptr;
    }
    static bool OnScreen(HWND h) {
        if (!h || !IsWindowVisible(h)) return false;
        DWORD cloaked = 0;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        return !cloaked;
    }

public:
    void Publish(HDC source, RECT strip) {
        if (m_path.empty()) return;
        HWND n = NotificationCenter();
        if (OnScreen(n)) return;  // (it would read itself: the last reading stands)
        RECT column{};
        if (n) GetWindowRect(n, &column);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
        if (column.right - column.left < 100) column = {mi.rcWork.right - 540, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom};
        column.top = std::max(column.top, mi.rcWork.top);
        column.bottom = std::min(column.bottom, mi.rcWork.bottom);
        // Usually this is a crop of the still we just acquired. Preserve
        // the exact column when a different monitor or a wider panel is used.
        RECT overlap{};
        bool covered = source && IntersectRect(&overlap, &column, &strip) && EqualRect(&overlap, &column);
        if (covered) OffsetRect(&column, -strip.left, -strip.top);
        Backdrop b = covered ? ReadBackdropFromDc(source, column) : ReadBackdrop(column);
        if (!b.valid) return;
        DWORD theme = 0, size = sizeof(theme);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\YDesk", L"ControlCenterTheme", RRF_RT_REG_DWORD, nullptr, &theme, &size);
        wchar_t line[160];
        LONG anchorRight = mi.rcWork.right;
        if (HWND bar = FindWindowW(L"YDeskStatusBar", nullptr))
            if (auto right = GetPropW(bar, L"YDesk.NotificationsAnchorRight")) anchorRight = static_cast<LONG>(reinterpret_cast<INT_PTR>(right));
        // The work area with YDesk's bar and dock in it (while a game is full screen YDesk gives
        // its strips up and the work area is the whole screen: the last one with them is kept).
        if (mi.rcWork.top != mi.rcMonitor.top || mi.rcWork.bottom != mi.rcMonitor.bottom) m_workTop = mi.rcWork.top, m_workBottom = mi.rcWork.bottom;
        // What decides a rewrite: readings rounded to 0.02 (the mod's light/dark
        // threshold and shades do not move for less), theme and geometry.
        wchar_t key[96];
        swprintf(key, 96, L"%d %d %d %08lX %ld %ld %ld", static_cast<int>(b.mean * 50 + 0.5f), static_cast<int>(b.bright * 50 + 0.5f),
                 static_cast<int>(b.busy * 50 + 0.5f), theme, m_workTop, m_workBottom, anchorRight);
        if (key == m_last) return;
        swprintf(line, 160, L"%.3f %.3f %.3f %08lX %lld %ld %ld %ld\n", b.mean, b.bright, b.busy, theme, static_cast<long long>(time(nullptr)),
                 m_workTop, m_workBottom, anchorRight);
        std::wstring temp = m_path + L".tmp";
        if (FILE* f = _wfopen(temp.c_str(), L"w")) {
            bool ok = fputws(line, f) >= 0;
            if (fclose(f) == 0 && ok && MoveFileExW(temp.c_str(), m_path.c_str(), MOVEFILE_REPLACE_EXISTING))
                m_last = key;
            else DeleteFileW(temp.c_str());
        }
    }

private:
    std::wstring m_path, m_last;
    long m_workTop = 0, m_workBottom = 0;  // (0 0: none seen yet; the mod then keeps its own)
};

}  // namespace ydesk
