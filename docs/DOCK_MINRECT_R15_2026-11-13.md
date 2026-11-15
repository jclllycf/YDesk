# R15: native Dock minimize/restore target encoding

## Problem and fix

The user still saw windows travel toward the top when minimizing/restoring from the bottom Dock. R14 supplied bottom coordinates but used the SDK `SHELLHOOKINFO.rc` / `RECT` layout for the registered Shell message. On the current Windows build, the actual transport is HWND followed by four signed 16-bit coordinates.

R14 incoming values `[-4586174,132484,0,0]` are the 32-bit interpretation of bytes representing `[1346,-70,1412,2]`, the real hidden top taskbar. Conversely, writing `[1312,1530,1364,1582]` as four LONGs makes a SHORT consumer see `[1312,0,1530,0]`: a zero-height rectangle at the top. This explains why the previous correct-looking log and placement hint did not establish a correct animation destination.

`shell_minrect.h` independently implements bounded format detection and matching writeback. It detects compact coordinates using virtual-desktop bounds, including negative monitor origins and offscreen hidden taskbars. Compact packets are read/written as eight bytes; representable native RECT packets retain 32-bit handling. Empty, ambiguous, malformed and unrepresentable coordinates are left untouched. A native-format read that crosses a memory boundary is declined. The Dock now logs decoded coordinates and their transport format.

This changes the existing native Shell response, not DWM settings or transition rendering. There is no extra animation overlay, frame capture, polling thread, global hook, native taskbar/proxy relocation or injection. Existing window sizing/state behavior, click bounce, material and native panels remain as in R14.

## Validation

Batch: `.local/dock-motion-r15-2026-11-13/`.

- `tests/shell-minrect-test.exe`: real recorded bytes round-trip to a bottom target; exact eight-byte compact packet at a protected page boundary; empty/incomplete boundary packets; native 32-bit rectangles; negative coordinates; SHORT overflow; invalid/ambiguous input and no mutation on rejection. All pass. SHA256 `4DB13C64918DA88B623E6F32EA0AB974F4B0032E714C1BAB8140ADA4AACFAFDD`.
- `research/shell-minrect-probe-x64.jsonl`: independent own-window x64 probe received actual compact Shell messages and used the production helper to respond. All received packets were decoded and changed correctly; ordinary and maximized restore states and original 640x420 normal bounds were preserved. The thread-local observation hook received no GETMINRECT callbacks, so it is not evidence of downstream consumption.
- `research/installed-minrect-fixture.jsonl`: separate fixture with **no hooks and no production helper** waited for the installed Dock, then minimized/restored a normal and maximized window. All six states passed; normal bounds stayed 640x420. Installed YDesk centered the window without stretching it.
- `research/installed-minrect-log.txt`: installed YDesk responded to all four fixture minimize/restore messages as POINTS16, changing `[1346,-70,1347,2]` to `[1782,1530,1834,1582]`, the bottom Dock tile.
- Full native build passed with the same two pre-existing unused-field warnings. Protected settings, Dock pins and launcher layout hashes are unchanged. Primary work area remains `[0,42,2560,1509]`.

These checks establish the live transport error and its correction, plus window state preservation. They do not constitute frame-by-frame visual acceptance of native DWM trajectories across every application; that remains a screen-review boundary. A future unrecognized message format falls back without rewriting its coordinates.

## Sources and independent implementation

The [official RegisterShellHookWindow documentation](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registershellhookwindow) describes SHELLHOOKINFO and warns that this Shell-oriented interface may change. Current local payload measurements, not the SDK layout alone, determine this compatibility fix. The [TAI author's source comments](https://github.com/DarkionAvey/windhawk-taskbar-centered-condensed/blob/main/taskbar-dock-like.wh.cpp) independently describe packed 16-bit points on recent Windows 11. Its GPL implementation was not copied; the small codec and tests here were written from the observed local bytes and integer-format requirements.

## Deployment and rollback

Installed SHA256: `7CA5311AA23E088518C73E1A64BBC7F9ADA5E72CCC62C53365AA386D70AB2A2D`; verified main PID 45268. Deployment journal and `verification.json` are in the batch. Graphics initialized at 187 ms, Dock shown at 437 ms, message loop ready at 2718 ms in this run; these are startup observations, not a performance benchmark.

The prior R14 executable and protected files are backed up under `application-backup-20261113-070903`. Rollback is application-only:

```powershell
& scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory .local/dock-motion-r15-2026-11-13
```

R14 keeps the native-size centering and bounce fixes but reintroduces the incorrect Shell coordinate encoding.
