# R17 — unified YDesk settings and minimize to tray

Status at handoff: full release build and application-only replacement completed
on 2026-11-13. The installed settings window was opened and inspected. This document does not claim final human
visual acceptance or standalone replacements for PowerToys/Windhawk.

## Unified settings

`settings_panel.h` is one lazy native window using YDesk's existing
wallpaper-backed jelly material, TextFrost and text halo. It has five pages,
English/Chinese strings, keyboard navigation, Apply/Discard, and an explicit
restart action for changes that are cached by the running process. It adds no
web runtime or resident provider-status polling.

The Y menu and Dock empty-area context menu open it; `ydesk.exe --settings`
routes to a running instance or starts YDesk first. Menu callbacks restore the
previous application's foreground before posting the settings-open message.
Window creation is transactional, allowing a later retry if graphics setup
fails. Programmatically hiding the panel preserves drafts; explicit closing
offers Apply, Discard or Cancel.

| Page | Existing settings / actions now collected here |
| --- | --- |
| General | `ui.language`, `start.own`, `desktop.cover` (hide Windows taskbar while YDesk runs) |
| Appearance | `glass.mode`, `glass.strength`, `glass.adaptive`, `glass.rainbow`, `skin.quicksettings` |
| Dock & Apps | `dock.maximized`; Arrange Apps opens the existing editor for ordering, collections, size and shape |
| Status bar | `statusbar.enabled`, `statusbar.reserve`, `statusbar.tray`; Arrange tray icons opens the existing tray grid for pin/unpin management |
| Tools | `productivity.enabled`; provider status, existing browser-wheel toggle, folder-size/provider settings and grouped PowerToys entry points |

There are **13 YDesk preferences**. `glass.mode` and `dock.maximized` apply
without restarting; the other 11 are marked Restart. `productivity.enabled`
controls PowerToys startup and Win+V routing after restart, not the availability
of every individual tool entry. Turning off the full status bar retains the
existing small left menu. Maximized-window compact mode is separate from the
existing automatic fullscreen hiding/Win-key reveal behavior.

`settings_model.h` validates values, writes only changed keys into a temporary
copy, rechecks conflicts and replaces the INI atomically. Other preferences
are preserved. Existing Apps, Dock-pin and tray-pin editors remain the owners
of their respective layouts; the settings hub opens them instead of duplicating
their persistence logic. Font selectors, icon-pack/choose-reset editors and
new fullscreen-policy controls are not implemented by this release. Engine/lab
overrides and an unused legacy panel-selector reader are not promoted into
product controls.

## Native minimize to tray

`tray_windows.h`, integrated by `dock.h` and the early `--tray-host <parentPid>`
branch in `main.cpp`, adds **Minimize to tray / 缩小到托盘** to running-app
context menus. It hides the selected app's current windows and visible owned
dialogs without closing windows or killing processes. A normal Shell tray icon
is registered before hiding; the existing YDesk tray bridge mirrors it.

Selecting the tray icon restores the windows. Its menu offers Restore window
and Restore all windows; a pinned Dock entry restores its hidden windows
instead of launching or bouncing again. Normal geometry, maximized state and
minimized-from-maximized state are preserved, with owned-dialog foreground
restoration. The feature refuses to hide when no native/YDesk tray path can
expose the restore icon, or when the target cannot safely be inspected/tagged.

The on-demand helper and YDesk watch each other's process handles and restore
windows if the other participant exits. Clean shutdown restores explicitly.
HWND/PID/thread/process-creation identity and a window property protect against
handle reuse. Explorer tray recreation failure restores affected windows.
Simultaneously forcibly terminating both participants can defeat recovery.
The parent blocks while idle; the helper checks liveness only while holding
hidden windows and exits 30 seconds after the last restore.

The existing R16 independent Shell minimize receiver, launch-only two-hop
bounce, window-size preservation and centering behavior are retained. No new
animation engine, native taskbar relocation or Win+N appearance change is part
of R17. See [R16 handoff](DOCK_MOTION_R16_2026-11-13.md).

## External dependencies remain external

This is a unified settings/launch **hub**, not a rehost of all third-party
configuration screens or an independence migration:

- Browser tab-wheel switching still uses Windhawk's installed module.
- Explorer folder sizes still use its Windhawk module; audit found it disabled,
  with the saved calculation mode depending on Everything.
- Advanced Paste, Text Extractor and the selected PowerToys features still use
  installed PowerToys binaries/events/settings pages. Invoking an entry can
  restart PowerToys if its runtime is stopped.

Provider labels distinguish installed/process state from per-module enablement.
The browser-wheel action uses the existing explicit toggle path; opening the
hub does not silently enable modules. No provider preferences were modified
during this implementation or its preview validation. Provider GUI closure is
not evidence of provider-free operation. Exact scope, live audit state and
independent-implementation requirements are in the
[dependency audit](PRODUCTIVITY_DEPENDENCY_AUDIT_2026-11-13.md).

## Verification and deployment record

- Tray fixture: **34 checks passed**, `RESULT failures=0`. It uses only
  fixture-owned windows/processes and covers owned dialogs, real foreground
  restoration, normal/maximized/minimized geometry, pinned/tray restore,
  parent/helper crash recovery, clean shutdown and stale process identity.
  Evidence: `.local/unified-settings-r17-2026-11-13/tray-test-output.txt` and
  `TRAY_WINDOW_HANDOFF.md`; fixture SHA256
  `30EB321C22A4FEC4BD297CB21D0A5C23DBD256F85F9A7D14B510FBB7E12F611D`.
- Isolated settings preview was observed through native desktop UI tooling on
  General, Appearance and Tools. Applying strength 105 wrote only
  `.local/unified-settings-r17-2026-11-13/tests/preview-settings.ini`.
  Production `settings.ini` retained SHA256
  `20040025649448D2923B922898207295A9606FEECB850EF175598F327721D83D`.
  This verifies an isolated interaction, not final visual acceptance.
- Settings-model validation passed: ranges, unknown-key preservation, same-key
  conflicts, failed writes, discard and restart classifications. An initial
  parent invocation omitted its required temporary-directory argument and
  asserted; rerunning with the isolated directory passed. No product settings
  were involved in either invocation.
- R16 launch-bounce and independent minimize-router regressions passed.
- Final full release build: **PASS**, only the two existing unused-field warnings.
- Installed R17 SHA256: `FFC3A0150101DCC533AB0201A984FF928B97E65FE7D79BEF0B74EB83773CE8A3`.
- Installed main PID: **21128**, strip **40924**, guardian **24392**. Message
  loop ready at 3438 ms in this warm replacement, not a reboot benchmark.
  Work area remains top **42**, bottom **1509** at 2560x1600 / 150% DPI;
  status bar and Dock HWND/strip geometry match the prior version.
- Post-replacement settings, Dock-pin and Apps-layout hash comparison:
  **all unchanged**; see `protected-before.json` and `protected-after.json`.
- Installed `--settings` entry opened the running instance; General and Status
  bar pages were inspected. Arrange tray icons hid Settings as designed; the
  resulting tool-window grid is not independently accessible to the current
  UI automation surface, so its visible content is not claimed verified.
- Live Dock menu/tray restore and final human visual acceptance: **PENDING**.

Changes include workspace source/documentation, isolated test artifacts and the
authorized application-only update of the existing YDesk installation. No
provider configuration migration, external dependency installation, commit or
push was performed. Active user applications were not terminated.

Application-only rollback after an R17 deployment backup exists:

```powershell
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory .local/unified-settings-r17-2026-11-13
```

The batch directory holds source backups, candidate/test artifacts and the
deployment journal/previous executable. Rollback
returns to the saved pre-R17 application; it does not rewrite PowerToys,
Windhawk or the user's settings/layout files.
