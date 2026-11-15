# R13: restore state, placement memory and Dock window cycle

Requested behavior: preserve maximize/restore state, remember normal-window geometry, center first-use normal windows within the desktop surfaces, and cycle an app's windows followed by group minimization.

## Changes

- `BringToFront` previously could queue `SW_RESTORE` for both the root owner and target even when they were the same window. It now restores each distinct window once, using `SW_SHOWMAXIMIZED` when `WPF_RESTORETOMAXIMIZED` is set. Repeated asynchronous requests therefore retain the maximized state. The Dock context-menu restore also uses this shared path.
- Dock window membership keeps a stable order while the Shell's z-order changes. Duplicate/dead handles are filtered, and identities include process IDs. Clicking from another app selects the first window; clicking the active member advances to the next; clicking the final member minimizes the group. A subsequent click starts at the first window. Modal dialogs remain activation targets. A single-window app toggles foreground/minimized.
- `window-placement.tsv` stores the latest per-app normal geometry, monitor device and maximized state. AppUserModelIDs retain profile identity where supplied by the app. Geometry is proportional to the monitor's usable region, with bounds checked on restore. Movement/state events update memory; file writes are coalesced, and a temporary file is replaced atomically.
- YDesk startup observes existing windows without rearranging them. Newly discovered ordinary resizable top-level windows use their app record; absent a record, they default to a centered 80% width / 82% height. Existing normal windows are fitted only when Dock activation finds them outside the usable region.
- Ordinary windows clear the full Dock using `YDesk.NormalWindowBottom`, even when the system work area reserves only the compact Dock. Maximized windows retain the current native app-bar reservation. Owned dialogs, tool windows, non-resizable windows and fullscreen game/video geometry are excluded.

## Validation

`native/ydesk/tests/window_behavior_test.cpp` creates only its own windows and writes only a fixture placement file in its build directory. Checks: maximize/minimize/repeated restore, unchanged normal restore, reordered two-window cycle plus minimize phase, duplicate/dead handles, disk-reloaded geometry/maximized state, centered first-use geometry, offscreen limits and negative monitor coordinates.

`window_activation_test.cpp` retains modal-target, stale-handle and minimized-restore regression coverage. The foreground-switch assertion can be skipped if another application owns focus; that is not a successful foreground acceptance result.

Tests do not close or rearrange the user's Chrome windows. Chrome's real multi-window behavior remains a user acceptance check after installation. Apps with mandatory minimum sizes or their own later placement overrides may refuse a requested normal-window rectangle; YDesk does not rewrite application code or continually fight user placement.

## References

- [WINDOWPLACEMENT flags and workspace coordinates](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-windowplacement)
- [SetWindowPlacement](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowplacement)

## Deployment and rollback

Installed SHA256 `EA467A224F8B4A7C37EFA2190DE08A497D64C5AE1E5436A0E97A03FA34173286`, PID 23556. Installed hash/process and placement-file creation verified. Settings, Dock pins and launcher layout hashes preserved. Primary normal-window bottom property is 1453; native maximized work area remains 42..1509. Full build passed with two existing unused-field warnings; state/cycle/persistence/bounds tests passed. Foreground switch in the older activation fixture was skipped due to external focus ownership; modal/stale/restore checks passed.

Journal: `.local/window-behavior-r13-2026-11-13/application-deployment.json`.

Rollback: `scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory .local/window-behavior-r13-2026-11-13`. R12 ignores the new placement file; the rollback retains it and preserves existing settings, pins and launcher layout.
