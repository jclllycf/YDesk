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
