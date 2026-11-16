# Wave 5 plan: Explorer / shell extensions under YDesk (nothing here has been executed)

Status: **plan only.** Read-only facts were gathered from the PowerToys v0.102.3101 source and the cached official build (all four `.msix` packages and every extension DLL carry a valid Microsoft Authenticode signature). Executing any step below changes Explorer's behaviour on the daily PC and needs your explicit go-ahead per stage.

## 1. How the original modules register (from source)
| Module | Module DLL (loaded by the Runner today) | Registration on `enable()` | Undo on `disable()` |
|---|---|---|---|
| File Locksmith | `WinUI3Apps\PowerToys.FileLocksmithExt.dll` (`src/modules/FileLocksmith/FileLocksmithExt/PowerToysModule.cpp`) | Windows 11: `package::RegisterSparsePackage(<install dir>, FileLocksmithContextMenuPackage.msix)` = `PackageManager.AddPackageByUriAsync` with `ExternalLocationUri` (per-user, no admin) | `UnRegisterPackage` |
| Image Resizer | `WinUI3Apps\PowerToys.ImageResizerExt.dll` (`imageresizer/dll/dllmain.cpp`) | same, `ImageResizerContextMenuPackage.msix` | same |
| PowerRename | `WinUI3Apps\PowerToys.PowerRenameExt.dll` (`powerrename/dll/dllmain.cpp`) | same, `PowerRenameContextMenuPackage.msix` | same |
| New+ | `WinUI3Apps\PowerToys.NewPlus.ShellExtension.dll` (+ `.win10.dll`) (`NewPlus/NewShellExtensionContextMenu`) | same family, `NewPlusPackage.msix` | same |
| File Explorer add-ons / Preview (one engine) | `PowerToys.powerpreview.dll` (`previewpane/powerpreview`) | `registryChanges.apply()` writes the preview-handler / thumbnail-provider keys for 13 handlers (SVG, Markdown, Monaco, PDF, G-code, Bgcode, STL, QOI, thumbnails); `installPerUser` selects HKCU | `registryChanges.unApply()` |

Consequences: the registration code is already written, signed, and reversible. YDesk does not need to reimplement it: the module host can run the same DLLs, and `disable()` (or an explicit uninstall) removes what `enable()` added.

## 2. What each registration touches
- **Sparse packages (4):** a per-user package identity whose files stay in YDesk's `Modules\PowerToys\WinUI3Apps` directory (external location). Explorer loads the extension DLL from that directory into `explorer.exe` when the context menu opens. Moving or deleting that directory without removing the package leaves a broken menu entry: the YDesk updater/uninstaller must remove the packages first and re-register after an update (same version string means a changed location is *not* detected, as noted in R20).
- **Preview handlers:** per-user registry keys (CLSIDs under HKCU Classes, preview-handler list entries, thumbnail-provider keys per file extension) pointing at DLLs in the same directory; Explorer's `prevhost.exe` / thumbnail cache load them.
- Nothing needs a service, a driver, an Explorer restart, or admin rights when registered per user. Windows 10-style legacy `IContextMenu` registration is not needed on this Windows 11 build (26200).

## 3. Risks (honest list)
1. A faulty extension DLL runs inside `explorer.exe`; a crash there restarts the shell (your desktop, Dock and tray surfaces flicker). These DLLs are the official signed ones used by millions, but YDesk hosts them from a different path and without the Runner.
2. Right-click menus and previews change for every Explorer window. Thumbnail providers can alter how file thumbnails look/cost CPU.
3. The sparse package registration can fail or leave a half state if the external-location path or signature chain is wrong; the check below catches it.
4. Interaction with the YDesk shell skinning (Win+A/Win+N Windhawk mod targets ShellHost/ShellExperienceHost only; not Explorer) is expected to be none, but is unverified.

## 4. Safe, reversible execution order (one stage per approval)
Each stage: snapshot, apply, verify, then **either keep (if you accept) or roll back immediately.**
- **Snapshot (before any stage):** `Get-AppxPackage` list, `reg export` of `HKCU\Software\Classes` (and the PowerPreview keys), hash of the install directory, Explorer process start time. Stored in `.local/explorer-snapshot-<stage>/`.
- **Stage A (smallest):** File Locksmith only. Run its module DLL in `ydesk-pt-host.exe` with `enable`; verify with `Get-AppxPackage *FileLocksmith*`, a right-click on a test file, and that no new Explorer crash event appears; then `disable` and verify the package and menu entry are gone and the HKCU/appx snapshot matches again.
- **Stage B:** Image Resizer, PowerRename, New+ (one at a time, same checks).
- **Stage C:** File Explorer add-ons (preview + thumbnails): enable, open a `.md/.svg/.pdf` in the Explorer preview pane, verify, then disable and diff the registry snapshot.
- Stop conditions: any Explorer restart, error event, or snapshot diff after `disable` → unapply from the snapshot and report; no further stage.

## 5. Rollback
- Per module: `disable` through YDesk (runs the original unregister) or, if that fails, `Get-AppxPackage <name> | Remove-AppxPackage` for the exact package listed in the snapshot.
- Registry: restore only the keys written by the stage from the exported snapshot (diff-based, never a blanket import).
- Last resort: sign out/in or restart Explorer **only with your approval** (YDesk's `--restore-native` and the Start-menu recovery entries remain available).

## 6. YDesk integration (after the stages pass)
- Catalog entries for the five modules in `module_catalog.h` using the existing host (`enable`/`disable` already supported).
- Updater/uninstaller contract: unregister packages and preview keys before replacing or removing `Modules\PowerToys`, re-register afterwards; record the registered package full names in the YDesk module journal.
- Settings pages: the PowerToys options for these modules (rename defaults, Image Resizer presets, File Locksmith shell integration toggles, preview-handler per-type switches) read/write the original `settings.json` like the other modules; not built yet.

## 7. Also outstanding (not shell extensions)
- **Peek:** the build contains the UI app but no module interface DLL; host it like Color Picker (app + its named events + a YDesk-owned chord).
- **Command Palette:** needs MSIX package identity for its app; the module interface DLL exists but registers nothing by itself; plan after wave 5 using the same sparse/full package mechanism.

## 8. Decision requested
Approve **Stage A only** (File Locksmith: snapshot → enable → verify → disable → verify restore), or tell me which stage to start with.

## Stage A result (2026-11-16, approved by the user, executed)
- Snapshot: 130 per-user packages, `HKCU\Software\Classes` export, Explorer pid 10512 (`.local/explorer-snapshot-stageA`).
- Running the original File Locksmith module DLL in `ydesk-pt-host.exe` (`enable`) loaded and enabled it but **did not register the package** (cause not determined; the module logs nowhere in the host). So YDesk must perform the registration itself rather than depend on `enable()`.
- Registering the same signed package with the same API (`Add-AppxPackage -ExternalLocation <WinUI3Apps dir> -ForceUpdateFromAnyVersion`) **worked without admin**: package `Microsoft.PowerToys.FileLocksmithContextMenu_0.102.3101.0` with extensions `windows.fileExplorerContextMenus` + `windows.comServer`; Explorer kept the same process (10512), no Explorer crash events.
- Rollback `Remove-AppxPackage`: package list identical to the snapshot (diff 0); `HKCU\Software\Classes` differs by 7 lines, all Windows' own AppModel bookkeeping (`ShellRefresh` counter, `PCT` timestamp), no PowerToys/FileLocksmith keys; Explorer unchanged.
- **Not verified:** the actual right-click menu entry and running the File Locksmith UI from it (the registered copy pointed at the cached payload in `.local`, and it was removed right after the checks).
- Next: Stage B needs a YDesk-side registrar (PackageManager API) with the install-directory external location, a journal of the registered package full names, and the same snapshot/verify/rollback per module (Image Resizer, PowerRename, New+), then Stage C (preview handlers).

## Stage B result (executed 2026-11-16)
`ydesk-pkg.exe` (native/pt-host/ydesk_pkg.cpp; PackageManager API, journal `%LOCALAPPDATA%\YDesk\package-journal.jsonl`) registered and removed Image Resizer, PowerRename and New+ one at a time with the YDesk install directory as the external location: each registered (windows.fileExplorerContextMenus + windows.comServer), Explorer unchanged, no crash events, package list and registry identical to the snapshot after removal (Windows' own ShellRefresh/PCT bookkeeping excluded). All four package tools are now YDesk modules (off by default).

## Stage C result (executed 2026-11-16)
The original `PowerToys.powerpreview.dll` was run in the host. `enable()` alone changes nothing; the handlers are applied by `set_config` with the per-handler toggles and removed by `disable()`.
- One handler (SVG preview): 5 keys added (`.svg`, `.svg\shellex`, its shellex entry, the CLSID and InprocServer32 pointing at `PowerToys.FileExplorerDLLExporter.dll` in the YDesk install directory); after `disable()` the original leaves the two empty parent keys it created, which YDesk removes only when empty. Diff vs snapshot: 0.
- All 13 handlers: 156 registry lines added (preview + thumbnail handlers for svg, md, monaco-listed code files, pdf, gcode, bgcode, stl, qoi); after `disable()` plus the empty-parent cleanup, no PowerToys CLSID keys remained; the only differences were Windows' own timestamps and a shell-verb MUI cache string; Explorer unchanged; the user's own PowerToys `File Explorer\settings.json` was swapped for the test and restored byte-identical.
- Persistence: the host started with `keep` leaves the registration in place after it exits; an explicit `disable` removes it (verified). YDesk's "File Explorer add-ons" module uses this: switching on applies all 13 toggles, YDesk restarts leave them, switching off removes them.
- **Not verified:** a real Explorer preview pane or thumbnail rendering an SVG/Markdown/PDF (handlers were registered only during the tests). The module and its YDesk page exist but are off.
