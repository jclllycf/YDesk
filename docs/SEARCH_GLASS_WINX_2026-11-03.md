# Search, shell glass and modern Win+X deployment — 2026-11-03

The user explicitly requested direct local changes. This batch follows the earlier deployment and preserves its journals. Human visual acceptance remains pending.

## Applied and verified

- Search: original `local@y-search-at-start` 0.1.0 is loaded in SearchHost and both existing Explorer processes. The native Search window moved from `(0,183)-(1287,1518)` to `(636,130)-(1923,1465)` in physical screen pixels at the time measured. Width/height are unchanged; the horizontal center is 1279.5 on the 2560-pixel display. The vertical position follows the current Dock top, including compact mode. It does not replace Windows Search or intercept typed text.
- Start/Search/Quick Settings/notifications: 80 field-level style changes applied and reread without mismatches. Removed the opaque fallback that was being selected because `EnergySaverState=1`; global energy/transparency settings were not changed. Replaced the dark inset search field and dark-only search-category fills with theme-aware translucent styling. This intentionally retains blur during energy saving and can use more GPU power than an opaque fallback.
- Taskbar flyouts (including modern Win+X), input switcher and text input: another 47 field changes applied. The existing notification styler was additionally scoped to `TextInputHost.exe`, retaining pre-existing inclusion settings and all IME/clipboard data. Its DLL is loaded in the existing input host. The input-switcher selector comes from the official taskbar styling guide; the text-input root selector is documented by its style author. Actual rendering of Win+Space and Win+V is not visually verified.
- Modern desktop/File Explorer context menus: unmodified official Windows 11 File Explorer Styler 1.7.2 built and installed with only `MenuFlyoutPresenter` material rules. No Explorer layout/theme preset was selected. Its DLL is loaded in Explorer. Source/license notice retained under `.local/third-party/file-explorer-styler/`; GPL-3.0, no third-party source copied into native YDesk.
- Installed `y-menu-bar.json` and `Set-MenuBar.ps1` synchronized with hash-verified backups. The settings script now preserves configured taskbar theme resources and serializes search web styles, preventing a later profile application from dropping these changes.
- Win+X 0.2.0 replaces the ineffective 0.1.0 adapter. Windows 26200.9711 uses the Taskbar.View XAML coroutine `ShowStartButtonContextMenuAsync`, so the former TrackPopupMenu hook never addressed this path. The new adapter scopes the existing MenuFlyout.ShowAt call and supplies the Dock Start icon's position with top placement. It preserves the native menu, commands, keyboard behavior and hit testing. Both required symbols resolved (`YDesk.WinX.HookReady=2`), and the DLL is loaded in both Explorer processes. **No post-update invocation had been observed at the last check (`YDesk.WinX.Applied=0`); actual popup alignment is still awaiting the user's Win+X check.**

Explorer, StartMenuExperienceHost, SearchHost, TextInputHost and YDesk remain responding with their previous process start times. No Explorer or host restart was performed. The game was not closed or sent input.

## Validation and limits

- Nine native geometry assertions passed, including primary display, negative monitor origin, 200% scaling, clamp behavior and rejected invalid dimensions.
- Nine PowerShell scripts parsed; JSON and 29 custom brush XML values validated.
- Both style transactions, the Win+X update, and installed-profile sync passed restore previews. An actual rollback was not run.
- Computer Use cannot send Windows-key shortcuts under its current rules, and YDesk's tool window is not exposed as an actionable target. A short user check of Win+X was requested; a loaded DLL or matched symbol alone is not visual acceptance.
- Native shell brushes are blur/tint/highlight materials, **not optical refraction**. YDesk Launchpad/folders retain the previous lens implementation. The classic YDesk application context menu still uses HMENU and has not acquired the same glass rendering. Do not describe every Windows surface or every requested menu as complete.
- Both original positioning adapters are guarded to Windows build 26200.9711. A Windows update needs revalidation; on other builds they decline initialization.

## Evidence and rollback

Batch directories, relative to the project root:

1. `.local/search-glass-2026-11-03/`: search build, geometry output, 80-field transaction, deployment status.
2. `.local/shell-menu-glass-2026-11-03/`: 47-field transaction, context-menu installation, input-host inclusion journal, installed-profile backup, process health.
3. `.local/winx-modern-2026-11-03/`: original Win+X source backup, 0.2.0 build, deployment/update journal, numeric diagnostics helper.

Important DLL digests:

| Component | SHA-256 |
|---|---|
| Search 0.1.0 | `25848BF52E450E3AC2214E79526885A533E7EE9610A24FF26041AA73B4295789` |
| Modern Win+X 0.2.0 | `41E5692D07ECE17CF2EF5CDA789A42F222550B9DED2090533BB4D6C12621935D` |
| File Explorer Styler 1.7.2 | `74274B7D7C5DF70958C198FA8E35BC7E5439890317C0B2E1A529AC09097FD473` |

To undo this turn, run these from the project in reverse deployment order. Omit `-Apply` for a preview. Each restore refuses newer conflicting changes and retains DLL/source artifacts for recovery.

```powershell
& scripts/Native/Sync-GlassProfile.ps1 -Restore -Apply
& scripts/Native/Update-WinXModern.ps1 -Restore -Apply
& scripts/Native/Deploy-ShellMenuGlass.ps1 -Restore -Apply
& scripts/Native/Deploy-SearchGlass.ps1 -Restore -Apply
```

The earlier `Restore-RepairDeployment.ps1` is a separate older rollback. Restore this newer turn first. The project source profile remains the candidate source after runtime rollback.

## Sources used

- [Official Start LiquidGlass2 guide](https://github.com/ramensoftware/windows-11-start-menu-styling-guide/blob/main/Themes/LiquidGlass2/README.md): the supplied preset targets dark mode; this batch overrides relevant materials for the user's light theme.
- [Official taskbar LiquidGlass2 guide](https://github.com/ramensoftware/windows-11-taskbar-styling-guide/blob/main/Themes/LiquidGlass2/README.md): Win+X MenuFlyoutPresenter and InputSwitcher element names; only selectors were used, not the taskbar-layout preset.
- [Text-input root selector and host configuration](https://github.com/AromaKitsune/Windows-XAML-Styles/blob/main/styles/NotificationCenter-Light.yaml): `SuggestionUIGrid`; we did not import the author's unrelated layout changes.
- [Official File Explorer Styler source](https://github.com/ramensoftware/windhawk-mods/blob/main/mods/windows-11-file-explorer-styler.wh.cpp): unmodified source, captured version/hash above.
- [Microsoft FlyoutShowOptions.Position](https://learn.microsoft.com/en-us/uwp/api/windows.ui.xaml.controls.primitives.flyoutshowoptions.position), [ShouldConstrainToRootBounds](https://learn.microsoft.com/en-us/uwp/api/windows.ui.xaml.controls.primitives.flyoutbase.shouldconstraintorootbounds): public placement APIs.
- Microsoft's matching Taskbar.View PDB, identity `24534974E00E46A58F69F60D0CEB9BD91`, supplied the actual modern Win+X symbol names. No private object layouts or coroutine frame contents were read.
