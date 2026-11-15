# R8: Dock reservation, Apps editing, native panel first opening

User scope: prevent maximized windows covering Dock, retain Dock size when opening Start, improve Apps menu contrast and collection alignment, support user ordering/moving, and repair first-open Win+A delay / transparent Win+N without redesigning the accepted jelly material.

## Implementation

- `strip_reserver.h`: the existing external helper owns top and bottom appbars on one message thread. This avoids cross-thread waits during synchronous Explorer appbar negotiation. It rechecks work-area reservation on notifications and a five-second timer, with bounded retries and periodic recovery after repeated refusal. TaskbarCreated is also broadcast by YDesk's tray refresh: remove only our old registration before registering again, otherwise Explorer rejects the duplicate and the top strip can stay unset. No global SPI_SETWORKAREA override, Explorer restart, or third-party window movement. Initial R8 candidates failed to establish the top strip on some starts; the repair build supersedes them.
- `dock.h`: passes bottom reservation height to the helper (the main process's tray bridge can interfere with its own appbar requests). Opening Start retains the current visible Dock stage; hidden game Dock opens at normal size. Closing Start restores normal stage selection. Existing compact mode for maximized windows and Apps remains intentional.
- `launchpad.h`, `strings.h`: localized Edit/Done controls and Ctrl+E; drag ordering and movement into/out of collections; context-menu movement alternatives; saved virtual layout. Collection previews now use the same 64-DIP footprint and label layout as applications, with a 3-by-3 miniature grid. Collections remain ahead of loose apps and closing a collection retains its parent page. Files on disk are not moved.
- `glass_menu.h`: Apps wallpaper-only context menus get a dark translucent underlay and high-contrast labels. Other menus and existing jelly optics remain unchanged.
- `app_termination.h`, `dock.h`: explicit End task item with unsaved-work confirmation. Close Window retains WM_CLOSE semantics. End task captures same-session, exact executable-path process handles to avoid basename collisions/PID reuse. Shared runtimes, critical/system processes and YDesk itself are excluded. Different executable helper processes and processes created after the captured snapshot are not guaranteed to exit.
- `notification_glass.h`, `modules/control-center/mod/{glass,theme}.cpp`: keep readable native notification backgrounds until the YDesk glass publishes recent readiness after a later composition tick. Hidden/stale glass cannot make native cards transparent. First XAML card placeholders use a readable fallback. Accepted normal material, animation and anchors are preserved. Readiness is a timed composition check, not a GPU-present fence.
- Quick Settings initialization no longer starts captures against the entire unlaid-out shell rectangle only to discard them immediately when the panel is positioned. Resource initialization duration is logged. This removes observed redundant work; reboot-first latency still requires a real cold-opening measurement.

## Verification and limits

- Full executable and existing Control Center module compile; two pre-existing unused-field warnings remain.
- App termination fixture: exact-path instances exit; same-basename other-path process survives; protected targets and stale handles checked. No user's application was killed.
- Strip fixture: two runs of eight losses in the production single-thread ownership mode, including TaskbarCreated while Explorer retains registrations; original work area restored after queued appbar notifications settle. An exploratory legacy multi-thread fixture had timing failures during refresh and is not the production mode. Three real YDesk starts separately confirmed work.top=42 and work.bottom=1509 at the current 150% scale.
- Launcher integration: default desktop apps, Files first, no forced app grouping, first click/fast reopen, page preservation, ordering persistence and move into collection pass. Test layout is isolated beside its executable.
- Isolated real Apps preview: Edit/Done and the darker right-click menu inspected through Computer Use. Final installed-screen acceptance remains the user's.
- Existing shortcut routing executable: 2024 combinations and 100000 mixed events pass. It is a pre-existing R7 routing fixture, not a new proof of physical Win-key visuals.
- Win+N host was suspended and still held `063149.dll` at initial verification; ShellHost loaded the new `012618.dll`. Do not label notification first-open repair visually verified until the host wakes and loads the new DLL. No synthetic Windows-key input or shell restart was used.
- Settings and Dock pins are protected by the updater. `launcher-layout.tsv` was absent in production before and after the update; do not describe absence as a matched file hash.

## Deployment and rollback

Application deployment journals (chronological):

1. `.local/interaction-r8-2026-11-13/application-deployment.json`
2. `.local/interaction-r8-2026-11-13/final/application-deployment.json`
3. `.local/interaction-r8-2026-11-13/verified/application-deployment.json`
4. `.local/interaction-r8-2026-11-13/release/application-deployment.json`
5. `.local/interaction-r8-2026-11-13/repair/application-deployment.json`

To restore the pre-R8 executable, run `scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory <batch>` in reverse journal order, only for successfully applied journals. Each rollback validates current and backup SHA256 before replacement and preserves user settings/layout. Intermediate R8 binaries have known reservation startup failures, so do not stop the rollback at one of them. Final installed SHA256 is `BE6C26C2A5753BCBC1234EEC426A8375780167849CDF12753A5D55B099CD84C0` (repair journal); verified main PID 43732 after restart checks. Startup evidence: `.local/interaction-r8-2026-11-13/startup-verification.json`.

Native surface update has a separate journal `.local/interaction-r8-2026-11-13/surfaces-deployment.json`. Restore with `scripts/Native/Update-InteractionSurfaces.ps1 -Mode Rollback -BatchDirectory .local/interaction-r8-2026-11-13 -SkipInputStyle`. It restores the recorded module fields; already-loaded or suspended hosts must process the reload. New module is `local@ydesk-control-center_0.3.0_012618.dll`, SHA256 `A57D03AFBEA27A5CE50479BAC722F0C56F43F51A219E62C9891710959BD63B1A`.

No new injection targets, PowerToys changes, desktop-file changes, commits or pushes in R8. Backups are under the above project-local batch directories.
