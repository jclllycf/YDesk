# Native top menu bar — proposed change set (2026-11-02, awaiting approval)

## Why

User feedback 2026-11-02: tray must come back; notifications and Quick Settings belong in a macOS-style **top Menu Bar**; Win+X, Win+Space, Win+A/Win+N appear in the wrong place and theme. YDesk itself cannot host the real tray (icons, right-click menus, IME indicator, Wi‑Fi/volume/battery flyouts) without injecting into Explorer. The Windows taskbar already *is* all of that, so the menu bar should be the native taskbar, moved to the top and slimmed down. This keeps every tray/flyout behaviour native, and is the Windhawk route CLAUDE.md asks for.

## Facts checked (official windhawk-mods sources, 2026-11-02)

- **Taskbar on top for Windows 11** (`taskbar-on-top`, v1.3, m417z): moves the taskbar to the top; hooks explorer.exe, StartMenuExperienceHost.exe, ShellExperienceHost.exe, ShellHost.exe so Start and the shell flyouts open from the top. Setting "Use the native taskbar when possible" (default on). Known limitation only with the *non-native* mode (Win+A stays at the bottom).
- **Start Menu Styler** (installed 1.7, current theme `Down Aero`; 1.8 available) has `LiquidGlass` and "OS26 Tahoe App Launcher" themes, `WindhawkBlur` brush, and layout styles.
- **Notification Center Styler** (installed 1.8, current theme `WindowGlass_variant_alternative`) has `LiquidGlass` and `OS26 Tahoe Glass` themes for Notification Center, Quick Settings, calendar, media controls, jump lists.
- Windows is in light mode (`AppsUseLightTheme=1`, `SystemUsesLightTheme=1`), which is why Win+X and context menus are light.

## Proposed change set (one approval, one UAC)

1. Install `taskbar-on-top` 1.3 (location **Top**, native mode) through Windhawk.
2. Taskbar Styler "menu bar" profile (replaces the current invisible-taskbar profile, journaled): taskbar visible and not auto-hidden; app buttons, Start, Search, Task View and Widgets hidden; system tray (tray icons, IME, Wi‑Fi/volume/battery, clock/date) kept on a clear glass background.
3. Notification Center Styler theme → `LiquidGlass` (or `OS26 Tahoe Glass`).
4. Start Menu Styler theme → `LiquidGlass` (or keep `Down Aero`). With the taskbar on top, **Start opens from the top centre** — the native Start can only open next to the native taskbar.
5. Optional: Windows dark mode (Win+X, context menus, Win+V pick it up).
6. YDesk (no system change): keep its bottom space as an app bar when the taskbar is at the top; drop the Quick Settings / Notifications tiles from the dock (they live in the menu bar); stop sliding away for Start when Start opens at the top.

Not covered: the Win+V emoji/clipboard panel (TextInputHost) has no styler; it follows the text caret.

## Sandbox prototype result (2026-11-02 23:00)

Bar at the top, clear, tray only; Start from the top centre (LiquidGlass2) with the dock shrinking; Win+A at the top right (LiquidGlass); Win+X from the top; **Win+N and the calendar still open at the bottom right** on this Windows build. Screenshots: `.artifacts/ydesk/menu-bar-sandbox/`. User direction: use Windhawk's own styler mods/themes, with one liquid-glass material throughout.

## How it is applied

1. The user installs "Taskbar on top for Windows 11" in Windhawk (Explore > Install), so Windhawk compiles and loads it itself (a directly registered local mod did not load in production before).
2. `scripts/Native/Set-MenuBar.ps1 -Apply` (one UAC) writes the settings above and journals the previous ones to `%LOCALAPPDATA%\YDesk\menu-bar.json`; `-Restore` (or Start menu > YDesk > Restore Windows taskbar and desktop) undoes it.

## Test first

Prototype in Windows Sandbox (portable Windhawk with these mods built from their official sources, the same way `scripts/Sandbox/New-DockSandbox.ps1` stages mods), show screenshots of the bar, Start, Win+A, Win+N, Win+X, Win+Space, then apply to the real machine.

## Rollback

`scripts/Native/Set-CleanDesktop.ps1 -Restore` already returns Taskbar Styler, Background Helper, auto-hide and desktop icons to their pre-YDesk state. The menu-bar script will journal the extra items (taskbar-on-top install, Start/NC styler themes, dark mode) and its restore will disable/remove `taskbar-on-top` and put each theme back. Start menu entry "Restore Windows taskbar and desktop" stays the one-click way back.
