# NativeDock module

The single dock is the real Windows 11 taskbar, restyled and animated in place:

- `profile/y-quiet-glass.json` — Quiet Glass look, applied through the user's
  installed *Windows 11 Taskbar Styler* (our own style list; no theme copied).
- `mod/y-quiet-dock.wh.cpp` — original Windhawk mod for dock magnification. It
  hooks `TaskbarFrame::OnPointerMoved/OnPointerExited` (public symbols of
  `Taskbar.View.dll`), transforms only each button's `#Icon` visual and marks it
  non-hit-testable, so native button slots keep receiving clicks, drags,
  right-clicks and previews.
- `sandbox/` — disposable Windows Sandbox test machine (bootstrap, command agent,
  helpers) and tests (`g1-functional.ps1`, `rehearsal.ps1`).

Build: `scripts/NativeDock/Build-NativeDockMod.ps1` (`-LocalMod` for production).
Sandbox: `scripts/Sandbox/New-DockSandbox.ps1`, then `wsb start --config <xml>`
and `wsb connect --id <id>`; drive it with `Invoke-DockSandbox.ps1` and push
profile edits live with `Sync-DockSandboxConfig.ps1`.
Production (approval required): `Install-NativeDock.ps1` (dry run unless
`-Apply`), undo with `Restore-NativeDock.ps1`.

Evidence and decisions: `docs/NATIVE_DOCK_CHECKPOINT1.md`,
`PLANS/NATIVE_DOCK_PRODUCTION_CHANGE_2026-11-02.md`.
