# Tray behavior and Start-style settings — R18

## Installed change

The 2026-11-13 update keeps the tray grid open while an application's right-click menu opens and closes. Foreground changes are distinguished from actual outside clicks; dismissing the child menu resumes the grid's outside-click watcher. Each open grid retains its own icon identities and copied pictures, so a concurrent tray refresh cannot redirect a click to a different app.

Native HMENU commands retain their labels, shortcuts, enabled/checked state and nested destinations in YDesk's glass menu. Unreadable, owner-drawn and non-HMENU custom menus remain the application's own menu. The update does not claim universal styling of arbitrary Electron/Qt application surfaces.

Minimize to tray now reuses an existing tray icon when its callback window belongs to the same verified process lifetime as the hidden application. Clicking that identity restores the hidden windows. If the icon disappears, a YDesk restore icon is created; if the native icon returns, the surrogate is removed. The native icon and its right-click commands are never deleted or replaced. A tray broker in a different process is deliberately not merged based only on an executable name, so general cross-process broker deduplication remains open.

Settings now uses Start's `BehindWindows`, `PanelStyle(30)` and adaptive material/text pipeline instead of the Apps wallpaper-only treatment. Its 13 preferences are retained. Settings remains available from the upper-left Y menu, the general status-bar context menu, and `ydesk.exe --settings`. The Dock empty-area settings shortcut was removed; YDesk windows already have an explicit exclusion from application grouping. Hidden Settings immediately suspends capture and releases sessions on the UI thread.

## Validation and limits

- Full application build passed with the two existing unused-field warnings.
- Native tray reuse: 40 assertions, zero failures; actual helper notification-icon calls were counted. UID/GUID reuse, native disappearance/reappearance, mismatched process/thread/lifetime and cleanup were exercised.
- Native menu contract: 25 assertions, zero failures, using actual HMENU trees and fixture windows on an isolated desktop that was never switched to.
- R17 window-state/owned-dialog/helper-crash/parent-exit restoration checks passed after recompilation.
- Settings model and capture lifecycle checks passed: 41 visible capture callbacks, zero after hiding, all sessions released; reopen and second hide also passed.
- R16 launch-only slow double bounce and independent minimize-router regressions passed. This batch does not modify motion, Win+N, normal-size centering or the glass engine.
- The isolated preview and installed Settings were inspected with native Computer Use. The installed Settings required explicit foreground activation after the scripted CLI invocation; normal menu-driven activation was not separately exercised. The Status bar page and its Arrange tray entry were invoked without saving any preference changes. Tool-window enumeration did not expose the tray grid for direct automated interaction; user-app right-click visual acceptance remains distinct from the isolated tests.

## Deployment and preservation

Batch: `.local/tray-settings-r18-2026-11-13/`.

- Installed executable: `%LOCALAPPDATA%\Programs\YDesk\ydesk.exe`.
- SHA-256: `483B7911C85760562A6BFAFA5FB98394DBA5CA3A03C7E46B62AFD854C8F318F0`.
- Initial replacement PID: `52108`; startup message loop ready in 3922 ms (warm replacement, not a reboot benchmark).
- Prior R17 SHA-256: `FFC3A0150101DCC533AB0201A984FF928B97E65FE7D79BEF0B74EB83773CE8A3`.
- Settings, Dock pins and Apps layout hashes unchanged. Work area remains top 42 / bottom 1509 on 2560×1600 at 150% scale.
- Backups and deployment journal are under the batch. Source hashes and focused test reports are preserved there.

App-only rollback, provided no later executable has been installed:

```powershell
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory .local/tray-settings-r18-2026-11-13
```

## Independent tools are separate work

The user authorized installing the proposed Visual Studio Build Tools components and continuing actual module migration after this UI repair was installed. See `docs/OWNED_MODULE_RUNTIME_R18_2026-11-13.md` and `docs/FIND_MY_MOUSE_REBUILD_PREREQUISITES_2026-11-13.md`. The inspection stage and lifecycle fixture do not yet make the selected PowerToys or Windhawk features independent. Current tool entries must keep their provider dependencies until an isolated real component has passed feature and lifecycle tests.
