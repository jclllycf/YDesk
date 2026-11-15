# R16 — native minimize deadline and launch-only double bounce

The user reported that repeated Dock clicks still minimized upward after R15,
and clarified that the macOS reference video shows two slow bounces only when
starting an application. The supplied video is a reference, not a recording of
YDesk's minimize failure. R15's correct coordinate logs did not establish the
visible animation direction.

## Observed failure and correction

Controlled native-window tests reproduced the upward fallback. A 100 ms stall
on the registered Shell receiver's thread still produced downward minimization;
a 300 ms stall produced upward minimization and no GETMINRECT callbacks. The
same result occurred for normal and maximized windows. Pixel centroids, rather
than log coordinates alone, established the direction.

| Receiver / deliberate UI stall | Normal minimize centroid y | Maximized minimize centroid y |
| --- | --- | --- |
| UI thread / 100 ms | 448.7 to 989.4, down | 792.3 to 1168.8, down |
| UI thread / 300 ms | 448.7 to 146.9, up | 792.3 to 388.5, up |
| New independent receiver / 300 ms | 448.7 to 1404.0, down | 792.3 to 1194.3, down |

`window_motion_router.h` now owns a hidden top-level Shell receiver on an
independent message thread. The main Dock no longer registers as a Shell
receiver when that thread starts successfully, so it cannot block the same
delivery chain. Other Shell events are posted to the main thread for refresh.
GETMINRECT reads an immutable snapshot of window identities and resting icon
rectangles, checks PID identity, and replies without rendering, logging or disk
I/O. Unsupported packets are left untouched. The worker sleeps awaiting events;
there is no added polling timer. Snapshot publication happens when catalog,
display geometry or compact target changes, not on every animation frame.

Placement persistence after minimize is deferred to the existing 500 ms timer.
No taskbar relocation, injected mod, DWM transition override, Explorer restart,
global animation setting or custom overlay was introduced. R14's native-size
centering and restored/maximized state behavior remain intact.

This verifies a concrete cause of the reported symptom and its fix under
controlled load. It does not identify which exact production render/save call
stalled on the user's previous click, or promise compatibility with every
application's own animation implementation.

## Launch motion

The old bounce on every Dock click is removed. A successful fresh launch gets
two complete, slow hops over 1.50 seconds (0.78 and 0.72 seconds), with a slightly
lower second hop and smooth take-off/landing. Existing-window activation,
cycling, minimizing and restoring do not bounce. Reduced motion is respected.

Before launch, a read-only same-session process snapshot checks the exact
executable or packaged application identity, including background processes
without windows. Repeated clicks while the first window is pending are coalesced
for up to eight seconds and do not reset the bounce. Launch request failure does
not animate. ShellExecuteEx acceptance is not proof that the target later
finishes starting.

Some packaged shortcuts expose only an AUMID and no resolvable executable path.
Their running state remains unknown, and they conservatively omit the launch
bounce. No process is terminated or inspected with write permissions for this
feature.

## Verification and deployment

- Full release build passed, with the two existing unused-field warnings in
  `glass_menu.h` and `start_panel.h`.
- Launch motion/gating and background-process identity tests passed.
- Router tests passed: both packet formats and bounds, stale PID/closed windows,
  malformed pointers, immutable concurrent publications, event forwarding,
  shutdown/restart, and replies while the caller is blocked for 700 ms.
- Independent production-header pixel tests fixed the 300 ms upward-fallback
  reproduction for normal and maximized windows; restore came from below and
  retained the original 640 by 420 normal placement.
- After installation, an external fixture with no Shell receiver of its own
  exercised the installed YDesk receiver. Its recorded three minimize/restore
  cycles moved toward/from the bottom, retained 640 by 420, and exited normally.
  This is a fixture validation, not automated clicking of the user's Chrome or
  other work windows.
- Installed SHA256:
  `45294CD5796AA57807BADEE71F8446EFD2CBA81CF31292D19936F5F2E564DCC0`.
  Main PID at verification: 43496. Startup log confirms independent receiver;
  message loop ready at 2703 ms. Work area remains top 42 / bottom 1509.
- Settings, Dock pins and launcher layout match their pre-update hashes.

Evidence and executable backups are in
`.local/dock-motion-r16-2026-11-13/`. Detailed reproduction, JSONL pixel samples
and probe sources are under its `research/` directory, including
`SHELL_DELIVERY_FINDINGS.md`, `shell-delivery-router300-normal.jsonl`,
`shell-delivery-router300-max.jsonl`, and `installed-r16-trajectory.mp4`.

Application-only rollback to R15:

```powershell
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory .local/dock-motion-r16-2026-11-13
```

The rollback restores R15's old per-click bounce and UI-thread receiver as well.
No commit or push was made.
