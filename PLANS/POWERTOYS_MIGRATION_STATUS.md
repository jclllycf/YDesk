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
