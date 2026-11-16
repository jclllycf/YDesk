# YDesk Runtime Manager — design (2026-11-15)

Contract: `PLANS/YDESK_INTEGRATED_DISTRIBUTION_2026-11-13.md`. This document covers the first, deliberately small manager used by the two sample modules. It does not touch the Win+A/Win+N baseline (separate Windhawk mod, separate process hosts).

## Principles
1. **YDesk owns every module it runs**: its own process handle, its own data root (`%LOCALAPPDATA%\YDesk\modules\<id>`), its own hotkey registration. It never adopts, probes for, or opens an externally installed PowerToys/Windhawk as the feature.
2. **Nothing runs until used.** Passive/off modules hold no thread, process, event or hook. On-demand tools start on first use and are released after an idle period.
3. **One owner per resource**: one process per module (exact handle), one registration per hotkey, refusal (not takeover) when a foreign instance holds the module's single-instance mutex.
4. **Everything is attributable**: working set, private bytes and CPU time per owned process, read on request (no polling thread).
5. **Everything is reversible**: stop = original graceful mechanism first; forced termination only on our own handle after a timeout and logged; settings/state restored on stop (Awake releases `SetThreadExecutionState`).

## Module record (v0)
`id`, `kind` (native | hosted-original), `state` (off | starting | running | paused | failed), `owner` (YDesk pid or child pid), `hotkey`, `dataRoot`, `usage`, `lastError`.
States are derived from the module object (`Running()`, `LastError()`), not cached, so they cannot drift.

## Module kinds
| Kind | Example | Launch | Stop | Settings |
|---|---|---|---|---|
| native in-process | Awake | worker thread inside `ydesk.exe` (no process) | clear execution state, join thread | YDesk `settings.ini` `[awake]`, YDesk settings rows |
| hosted original (R1) | Color Picker | `CreateProcess` of the original exe, private `LOCALAPPDATA`, no runner PID | original terminate event, then own-handle kill after 5 s | original `settings.json` under the module data root (written by YDesk; unknown keys preserved) |
| shell adapter | Win+A skin (baseline), later mods | separate adapter process (see `WINDHAWK_ADAPTER_MATRIX`) | adapter-specific, never kills hosts | adapter record |

## Hotkeys
YDesk keeps one low-level keyboard hook (existing `win_keys.h`). Module hotkeys are registered in one table keyed by chord with the owning module id; a second registration of the same chord is rejected and reported, not shadowed. Color Picker's original activation (`Ctrl + Break` default in detached mode) is therefore handled by YDesk: it signals the original show event.

## Resource policy
- Start on demand; release after `idleMinutes` with no use (Color Picker: stop the process, keep settings).
- Report per module `workingSet`, `privateBytes`, `cpuMs` from `GetProcessMemoryInfo`/`GetProcessTimes` on owned handles. GPU attribution is **not implemented** (no per-process GPU counter is used yet).
- Crash handling: a module that exits unexpectedly becomes `failed`, is not restarted in a loop (one retry on next user request), and never blocks the Dock.

## Upgrade / uninstall / existing settings
- Module files live under `<install>\modules\<id>\<version>`; the data root is separate. Uninstall removes files and, if the user agrees, data.
- Existing PowerToys settings are **copied** (never moved or edited) on first run if the user chooses; the originals stay.
- Rollback: disabling a module in settings stops it; removing it never touches the Dock/Start/Win+A components.

## Test plan (per module)
Isolated machine without PowerToys (Windows Sandbox, `scripts/Modules`), launch from YDesk's module object, configure/close from YDesk settings, no extra tray icon or conflicting hotkey, system state restored after stop, Dock/Win+A/Win+N/IME unaffected, resource readings recorded.
