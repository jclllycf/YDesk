# YDesk status bar + recovery guardian (P1/P2 first candidate, 2026-11-06)

Claude round ~05:40–06:10 local, from Codex's [unified product plan §14](../PLANS/YDESK_UNIFIED_PRODUCT_PLAN_2026-11-06.md).
**Status: installed 2026-11-06 06:12** (user approved) as `5867387E…94B7C7FF`, PID 79592 with its guardian;
previous Win-key build backed up in `.local\round-2026-11-06b\`. On screen: the bar renders over the real wallpaper
(see CURRENT_STATE); interactions by hand still to be tried.

## Review of the task book

The plan's order (recovery/control → own status bar → panels → utilities → own engine host → installer) and
its constraints hold against the code. Two points I adjusted:

- The first status bar reads Windows' own APIs only (Core Audio, WinRT connectivity and media sessions, power
  status, the IME of the front window). No tray scraping, no UI Automation polling, as §3.2 asks. The
  third-party tray stays reachable through "Show the Windows Taskbar (Tray)" in the YDesk menu.
- The "volume on wheel" feature the user listed is native in the new bar, with no injection.

## What is in this build

| Piece | Files | Behaviour |
|---|---|---|
| Status bar | `status_bar.h` (window `YDeskStatusBar`) | App bar on the dock's screen, top edge, 34 dips; Windows keeps maximized windows below it (`[statusbar] reserve=0`: floats instead). Two clear compact-glass capsules (glass field). Left: **Y** (YDesk menu) and the name of the app in front. Right: what is playing (click: play/pause), input language/IME mode (click: next language for the front window), network (click: Windows Quick Settings), volume (click: mute; **wheel over the right capsule: ±2 % a notch**), battery (hidden without one; click: battery settings), date and time (click: notification centre). Hides with the dock for full-screen apps and on `ABN_FULLSCREENAPP`. Follows the glass button (Dark dims it). |
| YDesk menu | `status_bar.h` | Apps · Desktop · Task Manager · Glass (Automatic/Light/Dark) · Show the Windows Taskbar (Tray) · Quit YDesk. Right-click anywhere on the bar opens it too. |
| Services | `status_services.h` | Event-driven: clock (1 s tick, redraw only on change), Core Audio volume + default-device callbacks, power broadcast + 60 s battery check, `NetworkStatusChanged` (prefers a connected Wi-Fi profile over a VPN route), media session manager events, IME open/conversion mode of the front window (60 ms timeouts), foreground app via `EVENT_SYSTEM_FOREGROUND` + file description. Network/media run on one MTA worker thread. |
| Old overlay isolated | `main.cpp` | With the status bar on (`[statusbar] enabled=1`, default), `MenuBarLeft` (the overlay that sat on the Windows taskbar moved to the top) is not created at all. `enabled=0` brings it back. They are never both active. |
| Recovery guardian | `recovery.h`, `main.cpp` | `ydesk.exe --guardian <pid>`, started 3 s after YDesk starts; one at a time (`Local\YDesk.Guardian`); no window, GPU or hooks. If YDesk closes on purpose and no new one appears within 12 s, it asks whether to show the Windows taskbar. A crash or kill restarts YDesk (at most 3 times in 2 min), then it asks: start again / show the taskbar / leave. It follows a hang-watchdog restart (exit code 3) or an install. `ydesk.exe --quit` stands it down first, so installers get no prompt and the exe is not held open. "Show taskbar" runs this machine's Start-menu shortcut "Show Windows taskbar - emergency" (Codex's `Set-BlankDesktop.ps1 -Mode ShowTaskbar`, UAC). Without that shortcut it turns taskbar auto-hide off and opens taskbar settings. |
| Toolchain | `scripts/Native/Build-NativeExe.ps1` | `-CompilerRoot`, else `$env:YDESK_LLVM_MINGW`, else Windhawk's bundled llvm-mingw (clang 20.1.3). The build prints which one it used. Build-time only. |
| Probe | `main.cpp` | `ydesk.exe --status-probe <file>` reads every service for 3 s with no visible window and writes the values. |

## Checked (build `5867387EB7F8C569F4E74C0140D562CFA711F4F87D36E6435A6624C194B7C7FF`, `.local\ydesk\ydesk.exe`, 3314 KB)

- **Build**: clean; only the 2 pre-existing unused-field warnings.
- **Win-key regression test** (Codex's): rebuilt and passing, including the 100,000 mixed events.
- **Service probe on this machine**: real values for the clock, volume (50 %), battery (100 %, charging), network (Wi-Fi, 4 bars, internet; first run showed "ethernet" from the VPN route, fixed), input "中", a media session (paused), front app "Google Chrome", 7 change events in 3 s.
- **Guardian against a dummy process**: a second guardian exits at once; the stand-down event makes the first log and leave within ~1 s.

## Not verified yet (needs the install)

- The bar on screen: its look over your wallpaper, hover, menus, clicks, wheel volume, IME switching.
- Work-area reservation with maximized windows, full-screen hiding, DPI change, multiple monitors.
- The guardian against the real YDesk: crash restart, the close prompt, following an install.
- Whether Windows removes the app-bar reservation if YDesk dies without `ABM_REMOVE` (expected, not observed).
- The quick settings and notification centre still appear where Windows puts them (bottom right, by the hidden
  taskbar) until YDesk's own control centre exists.

## Install and rollback

- **Install**: `scripts\Native\Install-YDesk.ps1 -Apply`, after backing up `46155F0D…` (it carries the Win-key fix,
  and so does this build).
- **Roll back the bar alone**: `[statusbar] enabled=0` in `%LOCALAPPDATA%\YDesk\settings.ini`, then restart YDesk.
- **Roll back the binary**: quit with `ydesk.exe --quit`, then copy the backup exe back.
- **Get to the taskbar**: the YDesk menu → Show the Windows Taskbar (Tray), or Start menu → YDesk → Show Windows
  taskbar - emergency.
