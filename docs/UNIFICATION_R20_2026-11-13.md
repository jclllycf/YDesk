# R20 — Original runtime relocation and uninstall readiness

User acceptance: after uninstalling separately installed PowerToys and Windhawk, only YDesk starts at login and the selected features continue to work. Installer construction is deferred; unify runtime ownership and settings first. Preserve original feature implementations.

## Current result

**Not ready to uninstall the original applications.** Installed YDesk remains R18 SHA256 `483B7911C85760562A6BFAFA5FB98394DBA5CA3A03C7E46B62AFD854C8F318F0`. R20 is a workspace candidate, not deployed. Both original providers were restored after reversible runtime tests. Their startup configuration was not changed and neither application was uninstalled.

The staged product contains 3,077 runtime files / 1,082,992,943 bytes, including the unchanged original PowerToys runner/runtime and only the selected Windhawk module binaries plus the necessary original portable controller, architecture engines, symbol and compiler runtime dependencies. It excludes Windhawk's manager UI/editor/compiler tools. The reference cache remains separate from delivery.

## Implementation

- `integrated_runtime.h`: exact-directory process ownership, resource snapshots, serialized start/stop helpers, original graceful runner exit, portable adapter controls, fixed selected-module whitelist and duplicate-owner rejection. Original stock events are used only for unambiguous owned background instances; no forced termination by YDesk.
- `productivity_tools.h`: prefer included original runtime over installer registration, prevent event activation of an external runner when the included owner is not running, and route included adapter commands through short-lived helpers.
- `main.cpp`: explicit runtime actions; opt-in lifecycle alongside YDesk; no permanent extra polling thread for runtime status.
- Settings: a Runtime page using existing Start material, exact-path state and private-memory totals (hosted browser/Explorer memory explicitly excluded); original selected adapters have enable/disable actions. Detailed PowerToys settings still open the original UI: the requested 1:1 YDesk presentation is **not implemented yet**.
- Staging metadata explicitly records `uninstallReady=false`, `runtimeValidated=false`, and unknown external-installation dependence rather than inferring independence from file copying.

## Evidence

Workspace batch: `.local/unification-r20-2026-11-13/`.

- Native fixture tests passed: original-style tray-window shutdown, start idempotency, exact-path ownership, unrelated same-name process retained, adapter whitelist, unknown preferences preserved and external duplicate rejection. Settings persistence/conflict/failure tests passed.
- Original PowerToys runner started from the staged YDesk directory; original enabled helper executables also appeared there. `settings.json` hash before/after remained `D473B39ED20B1D18A11351CFED9CA7FB3ACC182F38FB4DB8C41BB9F910D4A472`. Data backup is in the batch; the transient CLI lock file was excluded.
- Cold-start shutdown exposed delayed WinUI background initialization and late child exits. One probe returned `ERROR_NOT_READY` (21). Additional settling and graceful recovery checks were implemented; do not count this as a fully passing real lifecycle test until retested. All candidate-owned provider processes were later confirmed gone; original runner restored.
- `portable-adapter-runtime-test.json`: original Windhawk service paused through its official elevated CLI, the included portable controller started/stopped, then original Automatic service restored.
- `portable-selected-features-test.json`: five previously enabled adapters were exercised with the original service stopped, then the included runtime stopped and all candidate flags restored off. Actual module paths under the candidate were observed in Explorer (top taskbar/taskbar styling), ShellHost (control center) and StartMenuExperienceHost (Start styling). Chrome was not running during inspection, so browser tab-wheel behavior was not verified. Folder sizes remained disabled as in the original saved state. Module presence is not human visual acceptance.

## Remaining gates before uninstall

1. Finish and verify clean ownership of selected helper lifetimes, including cold initialization and shutdown.
2. Deploy the reviewed YDesk executable **and** its runtime payload together with rollback; currently only the workspace candidate contains the runtime files.
3. Migrate/repair original per-user COM and signed sparse package external locations to the final YDesk directory. Runtime self-registration repairs some paths; same-version package checks do not by themselves prove relocation. Current live File Locksmith InprocServer32 points to `D:\AI\Apps\PowerToys\WinUI3Apps\PowerToys.FileLocksmithExt.dll` after original-provider restoration.
4. Verify selected actions and Explorer extensions while external providers are stopped, then verify their absence is not covered up by installer registration or original directories.
5. Transfer startup ownership and test the next-login path, without two active runners/engines. No original startup entry has been disabled yet.
6. Complete the requested settings parity and unified control behavior. Do not label the current Runtime page as the 1:1 PowerToys settings implementation.

Keep the original installations for rollback until these gates pass. A reversible provider pause gives a useful isolated runtime test without deleting recovery data.
