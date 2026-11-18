# PowerToys migration status (maintained list) — updated 2026-11-16 (R32)

Legend — **Indep.**: runs with no PowerToys installed. **Settings**: YDesk-native detailed settings done. Only rows with real test evidence say "tested".
Source baseline v0.102.3101 (MIT). Reuse matrix: `PLANS/POWERTOYS_REUSE_MATRIX_2026-11-15.md`. Evidence folders: `.local/modules-r31`, `.local/modules-r32`.

| # | Module | Source | Method | Deps | State | Tested (this PC, PowerToys uninstalled) | Resource | Indep. | Settings | Remaining |
|---|---|---|---|---|---|---|---|---|---|---|
| 1 | Awake | `src/modules/awake` | native port | none | implemented: passive/indefinite/timed/expirable, keep-screen-on, lock-aware, resume re-apply | `awake_module_test` pass; integration test: system+display held, released on off (baseline state 0x0 so release asserted for real) | no process, one idle thread while active | yes | rows: mode, display, minutes, until | tray/custom-time menu not ported (replaced by YDesk settings); resume re-apply not exercised by a real sleep; lock path not exercised by a real lock |
| 2 | Color Picker | `src/modules/colorPicker` | hosted original exe, YDesk launcher (R1) | trimmed closure 187 MB (was 499 MB pool), test-driven | start on chord, hand-off, idle release, graceful stop | launcher 12/12, manager integration 15/15 (chord via hook, on-demand start, Suspended hand-off, idle release after Esc, chord change, disable) | idle process ≈47 MB ws; shown ≈130–155 MB ws / 90–100 MB private; ≈270 ms CPU per 5 s while the picking overlay is open | yes (files must be shipped) | rows: enable, shortcut capture | **data path still `%LOCALAPPDATA%\Microsoft\PowerToys` (env redirect measured not to work)**: needs source patch + build (no .NET SDK present); actual pick/copy/history not verified; other options (formats, click actions, history size) not yet in YDesk UI; Win+Shift+C is not claimable with RegisterHotKey (all Win chords return 1409), handled by the manager's single hook |
| 3 | Always On Top | `alwaysontop` | — | — | not started (wave 2) | — | — | — | — | — |
| 4 | Find My Mouse | `MouseUtils/FindMyMouse` | — | — | not started (wave 2) | — | — | — | — | — |
| 5 | Mouse Highlighter | `MouseUtils/MouseHighlighter` | — | — | not started (wave 2) | — | — | — | — | — |
| 6–22 | Grab And Move, Crop And Lock, Screen Ruler, Text Extractor, Environment Variables, Quick Accent, Peek, Shortcut Guide, Registry Preview, Advanced Paste, File Locksmith, Image Resizer, New+, PowerRename, File Explorer add-ons / Preview (same engine), Command Palette | see matrix | see matrix | see matrix | not started | — | — | — | — | waves 3–6 |

## Runtime Manager v1 (`module_manager.h`, `module_adapters.h`)
Done and tested (`module_manager_test` 23/23): registry and states, single owner per chord with conflict report, RegisterHotKey for non-Win chords and ONE low-level hook (router thread, only while a Win chord is active) for Win chords, hand-off Suspend/Resume, live chord change, release on disable, failure isolation with a 3-strike pause, child-process usage (working set, private bytes, CPU), JSON report (`modules-state.json` written by YDesk). Wired into `main.cpp` (built, **not deployed**).
Not yet: unified settings store/migration (modules read `settings.ini`; PowerToys settings are not imported yet), install/update/uninstall records, GPU accounting, Runtime page showing module state, per-module chord rows for modules other than Color Picker.

## Hotkey findings (PowerToys uninstalled, `tools/diagnostics/hotkey_probe.cpp`)
Every chord containing Win (Win+Shift+C/A/T/M/R/V/P, Win+C) fails RegisterHotKey with 1409; Ctrl+Alt+Shift+C and Ctrl+Alt+Shift+X register. So Win chords are not "occupied by PowerToys": Windows/shell reserve them, and PowerToys itself used its hook. IME/game/fullscreen conflicts for the hook path: not yet tested.

## Machine residue (read-only audit, nothing deleted)
No PowerToys process, no install dir, no standard Uninstall entry found in HKLM/WOW6432/HKCU, no scheduled task, no appx package, no HKCU COM entries pointing at PowerToys. Remaining: `HKCU\Software\Microsoft\PowerToys`, `HKCU\Software\Classes\PowerToys.RegistryPreview`, `HKLM\SOFTWARE\Classes\PackagedCom` (shared, not inspected for PowerToys entries), and `%LOCALAPPDATA%\Microsoft\PowerToys` (87 files backed up read-only to `.local/pt-user-config-backup-2026-11-16`). The uninstall record the user mentioned was not found by name; a cleanup plan needs a deeper registry search first.

## R32 update (2026-11-16): the module host path (waves 2–4 + Advanced Paste), deployed
**Method:** `native/pt-host/ydesk_pt_host.cpp` (MSVC) replaces the PowerToys Runner for one module at a time: it loads the ORIGINAL module interface DLL (`powertoy_create`), relays enable/disable/hotkey commands, and reports the module's own hotkeys. YDesk's Runtime Manager owns every chord (RegisterHotKey, or the single hook for Win chords), starts the host only when needed (lazy modules) and attributes resources of host + the module's processes. Settings: YDesk ini `[<module>] enabled / hotkey.<slot>`; the original DLLs still read their own options from `%LOCALAPPDATA%\Microsoft\PowerToys\<Module>\settings.json` (your existing values are used as they are; detailed per-option UI for these modules is NOT built yet — only enable, shortcuts, Open, restore defaults).

| Module | Wave | Method | Evidence on this PC (PowerToys uninstalled) | Remaining |
|---|---|---|---|---|
| Always On Top | 2 | host + original DLL/exe | integration test: chord pins and unpins a real window; disable ends all processes; resources 3 processes ≈37 MB ws | opacity chords/options UI |
| Find My Mouse | 2 | host + DLL | loads, enables, disables, exits clean; no chord (double Ctrl is its own hook) | **visual effect not observed**; options UI |
| Mouse Highlighter | 2 | host + DLL | loads/enables; extended chord Win+Shift+H owned by YDesk | **visual effect not observed**; options UI |
| Crop And Lock | 3 | host + DLL/exe | enable starts the original exe, disable stops it; 3 chords owned | actual crop not exercised |
| Grab And Move | 3 | host + DLL/exe | enable/disable clean; process present | actual drag not exercised |
| Screen Ruler | 3 | host + DLL (lazy) | live chord started `PowerToys.ScreenRuler` (window seen) | measuring not exercised |
| Text Extractor | 3 | host + DLL (lazy) | live chord started the original, window "Text Extractor" | OCR result not exercised |
| Environment Variables | 3 | host + DLL | loads/enables; opened by Settings "Open" (original event) | not clicked in the app |
| Quick Accent | 4 | host + DLL/exe | enable/disable clean; process present | **no accent typed; IME interaction not tested** |
| Shortcut Guide | 4 | host + DLL (lazy) | live chord started it, window "Shortcut Guide" | — |
| Registry Preview | 4 | host + DLL | loads/enables | opened via Settings "Open" not clicked |
| Advanced Paste | 5 | host + DLL (lazy) | live chord Win+Shift+V started the original process | no paste exercised; AI options/credentials untouched |
| Peek | 4 | **not done**: no interface DLL in the build (UI exe only) | — | hosted-exe path like Color Picker |
| Command Palette | 6 | **not done**: needs MSIX package identity | — | — |
| File Locksmith, Image Resizer, New+, PowerRename, File Explorer add-ons/Preview | 5 | **not done**: shell extensions (COM registration in Explorer). Loading these into a test host was blocked by the permission system; they need your explicit approval and a registration/rollback plan | — | registration plan |

Deployment numbers (all 12 modules enabled, lazy ones idle): 8 `ydesk-pt-host` processes + resident module processes (Always On Top, Crop And Lock, Grab And Move, Quick Accent), **≈153 MB private**; before making four modules lazy it was 19 processes / ≈404 MB. Idle CPU ≈0.05 s per 10 s. Runtime payload ≈855 MB staged (`scripts/Modules/Stage-PtRuntime.ps1`; not yet trimmed per module).

## R33 update (2026-11-17): Explorer tools, Peek, Command Palette, foreground, data folder — deployed
All verified on this PC (PowerToys uninstalled). "User-verified" = reported by the user from real use.
| Module | Method | Evidence | Remaining |
|---|---|---|---|
| File Locksmith, Image Resizer, PowerRename, New+ | signed sparse packages registered per user by `ydesk-pkg.exe` (external location = YDesk install dir); off by default, on for this PC | user-verified: right-click entries work (Image Resizer, PowerRename), File Locksmith lists PotPlayerMini holding a file in the folder; Explorer process unchanged; journal `package-journal.jsonl` | options pages not built; New+ entry not separately reported by the user |
| File Explorer add-ons / Preview | original `PowerToys.powerpreview.dll` in the host with `keep` (13 handlers) | user-verified: Explorer thumbnails (SVG/PDF) render; registration persists across YDesk restarts, removed on switch-off | Explorer preview-pane (Markdown/PDF) not looked at by me |
| Peek | hosted original `PowerToys.Peek.UI.exe` (no interface DLL exists); chord Ctrl+Space owned by YDesk; show/terminate events; idle release 10 min | user-verified: Ctrl+Space previews a selected file | bare Space is not offered (it would take Space from every app; a safe version needs an Explorer-focus guard) |
| Command Palette | original signed full package `Microsoft.CommandPalette 0.13.13096.0` installed per user by `ydesk-pkg install`; YDesk chord Win+Alt+Space opens `x-cmdpal://` | installed Status Ok; protocol launch starts `Microsoft.CmdPal.UI`; no error events | the app has its own internal hotkey setting; opening the palette with the real chord and using it was not verified by me |
| Foreground | `foreground_assist.h`: after a chord/Open for hosted apps, a bounded (15 s) watcher raises the first NEW visible `PowerToys.*` window | built and deployed; chords register | **not yet confirmed by the user**; shell-launched tools (File Locksmith/PowerRename from Explorer) are not covered |
| Color Picker data | NTFS junction `%LOCALAPPDATA%\Microsoft\PowerToys\ColorPicker` -> `%LOCALAPPDATA%\YDesk\ColorPicker` (instead of a source patch; the .NET SDK/NuGet download was not needed) | settings/history moved; app writes its logs to the YDesk folder through the junction; backup `.local/modules-r32/colorpicker-data-before-junction` | other PowerToys modules still use their original data folders; a source patch remains an option |
| Runtime size | moved unselected parts (KeyboardManager, LightSwitch, RunPlugins, DSCModules, Color Picker old trim) to `.local/modules-r32/trimmed-r33` | install 1313 MB -> 1065 MB | the shared .NET/WinUI runtime (~700 MB) is not split per module |
| Dock icon | PowerRename exe has no icon resource; Dock uses its shipped `PowerRenameUI.ico` | user-verified | Measure Tool exe also iconless, no shipped icon |
Known: Quick Accent logs an unhandled exception in `Application.Exit` while it is being stopped (seen once at a YDesk quit); the process ends anyway; not reproduced or fixed.
Not built: per-option settings pages (PowerToys style) for most modules; Mouse/Find My Mouse visuals, Quick Accent typing/IME, crop/drag/measure/OCR/paste actions unexercised.

## R34 update (2026-11-18): YDesk Toolkit and the Windhawk-feature wave (native where possible)
| Feature | How (no injection unless stated) | Evidence on this PC | Remaining |
|---|---|---|---|
| YDesk Toolkit | `ydesk.exe --toolkit`: separate plain Win32 process (Open settings / Loaded modules / Exit YDesk / Safe mode / Close). Hotkey Ctrl+Alt+Shift+Y is registered by the recovery guardian (own process), also in the Y menu. Safe mode = `--safe-mode`: no PowerToys module, no add-on hook; settings.ini untouched; the guardian's 3rd restart after repeated crashes uses it | window screenshot, hotkey opens it, Safe mode restart verified (0 module hosts, guardian followed the new instance), back to normal verified (21 modules) | ZH label check, list of persisted system registrations + one-click undo not built |
| Middle click closes app / Ctrl+middle ends task (Dock) | Dock `WM_MBUTTONUP`; reuses `AppTaskTargets` (never Explorer, Windows dir, YDesk, critical processes); toggles `dock.middleclose`, `dock.middlekill` | test app: middle click closed it, Ctrl+middle ended it (log lines) | no confirmation by design (user asked) |
| Volume wheel on the Dock | Dock `WM_MOUSEWHEEL` -> status bar `StepVolume` (2 % a notch); `dock.volumewheel` | 2 notches up +4 %, 2 down back to the start value (Core Audio read) | no on-screen indicator; "scroll anywhere with modifiers" not built (needs another global hook) |
| Classic context menu | per-user override `HKCU\Software\Classes\CLSID\{86ca1aa0-...}\InprocServer32` (default empty); the class is Windows' "File Explorer Context Menu" (read from HKCR); module `classicmenu`; off = remove exactly that key | key was ALREADY present on this PC before YDesk managed it (adopted, journal only logs changes) | open Explorer windows need an Explorer restart after a change (YDesk never restarts Explorer); PowerToys right-click entries re-check |
| Window arrangement | `window_arrange.h`: WinEvent hook on move/size loops; on release glide + snap to work-area/other windows' edges (25 px, Alt skips), eased `SetWindowPos`, one step per compositor frame | snap-on-release verified with a keyboard move loop (flush to screen edge; snapped to another window's edge) | glide from real mouse velocity NOT verified (scripted mouse drags did not start a move loop here); no live snapping during the drag (needs in-process code); elevated windows untouched |
| Modernize Folder Picker, Resource Redirect, Better file sizes in Explorer details | **in-process only**: they hook APIs inside Explorer/other programs, so they need an injection engine (Windhawk). Installed on this PC but disabled: `modernize-folder-picker-dialog` 1.0.0, `explorer-details-better-file-sizes` 1.6 (saved setting: calculateFolderSizes=everything, which needs Everything). Resource Redirect (`icon-resource-redirect`) is NOT installed | not enabled | needs the user's decision (HKLM mod state + injection into Explorer/all programs) |
