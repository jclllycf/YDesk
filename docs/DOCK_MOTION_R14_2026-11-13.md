# R14 Dock click feedback, shadow and native-size window placement

User scope: Dock-launched minimization/restoration should head to the bottom, all app clicks should provide a small bounce, hover should have no dark shadow below the shelf, and centering must preserve each window's own dimensions. The user clarified that “closing upwards” means Dock minimize/restore, not the application's caption close button.

## Implemented

- `dock_motion.h`: a 520 ms click response, one 16 DIP hop and one 4.5 DIP settle, smooth take-off/landing. All Dock click actions use it, including running apps and restored documents. It uses the existing on-demand frame loop and respects reduced motion.
- `dock_material.h`: the existing Field/Classic jelly shelf with external shadow opacity/offset both zero. Caption contrast treatment and original optical parameters remain. Studio is a separate, unmodified material path.
- `dock.h`: native minimize rectangles now use resting icon geometry, independent of hover magnification, click bounce and reorder springs. Owner windows and minimized document tiles are matched. Logs record incoming and returned rectangles. The placement hint is supplied before asynchronous fitting, preserving R13 maximize/restore behavior.
- `window_motion_anchor.h`: documented WINDOWPLACEMENT minimized-position hint with screen/workspace conversion. Current show state, normal bounds and restore-to-maximized flag are preserved. Already minimized, fullscreen and unsupported windows are left alone.
- `window_behavior.h`: new normal windows retain native dimensions and are centered in available space. Existing windows that cross an edge are shifted back into view. Only oversized windows are reduced, uniformly; fitting windows are never enlarged. Already maximized/minimized windows are untouched.
- Old `window-placement.tsv` is retained as observational data but its application-wide dimensions, monitor and maximize state are no longer replayed onto new HWNDs. They cannot distinguish Steam main/Friends windows or a user choice from R13's synthetic 80% x 82% dimensions. Same-HWND state remains owned by Windows. An already stretched window's original dimensions cannot be reconstructed safely from that file.

## Animation boundary and research

The previous build already answered `HSHELL_GETMINRECT`; the user still observed upward motion. Returning a bottom rectangle is **not evidence of DWM using it**. On this machine, minimized windows also ignore `ptMinPosition` and normalize it to offscreen coordinates.

A separate-process, disposable fixture tested DWM thumbnail and transition capabilities. Thumbnail registration/size/property calls succeeded while the source was minimized. However, `DwmGetWindowAttribute(DWMWA_TRANSITIONS_FORCEDISABLED)` returned `0x80070057` before and after successful writes. The original per-application setting therefore cannot be read back with this API here. The probe changed only its own fixture with an explicitly initialized baseline; geometry/state were restored and the child exited. No cloak operation was attempted.

No speculative per-application transition override, native taskbar relocation, relay relocation, new injection, global animation setting or Win+N change is deployed. A deterministic thumbnail replacement remains unshipped; this release's anchor correction must not be reported as proof that the upward native trajectory is resolved.

References: [WINDOWPLACEMENT](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-windowplacement), [DWM attributes](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute), [DWM thumbnail ownership](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/nf-dwmapi-dwmregisterthumbnail).

## Evidence

Batch: `.local/dock-motion-r14-2026-11-13/`.

- `dock_motion_test.cpp`: bounded smooth bounce, smaller settle, endpoint/velocity checks, stable anchors, negative screen origin and compact transform.
- `dock_shadow_test.cpp`: actual GPU renders across Field/Classic, white/wallpaper backgrounds and 100%/150% DPI. Exterior alpha is zero in all eight cases; opaque interior is retained. The previous shadow parameters produce thousands of exterior pixels, so the test detects the regression.
- `window_motion_anchor_test.cpp`: own-window normal/maximized/minimized state, bounds and focus preservation, workspace conversion, unsupported/fullscreen exclusions. This tests hints, not animation pixels.
- `window_behavior_test.cpp`: native-size centering plus prior state/cycle regressions. Latest executable is under `centering-tests/`; cases include 340x760, 900x300, repeated centering, old synthetic records, native maximize/restore, negative coordinates and proportional downscaling.
- `research/dwm-motion-probe-result.json`: thumbnail/attribute capability results; no visual thumbnail acceptance claimed.

The deployment journal and `verification.json` are the authority for the installed hash and protected settings. Technical tests do not replace live visual acceptance.

Installed candidate SHA256: `3EBCEB053524D607955662D909DAB70F1B314A6BE94ACBED3FADCDD42D79A026`; process 49856 verified running. Settings, Dock pins and launcher layout are byte-identical to the deployment backup. Primary work area remains top 42 / bottom 1509. Build retained the two pre-existing unused-field warnings. Native animation trajectory and whole-desktop visual acceptance remain unverified.

Rollback after deployment:

```powershell
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory .local/dock-motion-r14-2026-11-13
```
