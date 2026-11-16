# Windhawk / Shell Adapter matrix (2026-11-15)

Policy for this phase (user): Win+A / Win+N skinning is the **stable baseline**; nothing here may change it. No Windhawk injection code goes into the YDesk main process. Everything below is a design and an inventory; nothing is installed.

## What the engine is (✔ from `.local/modules-bulk-r19-2026-11-13/source/Windhawk`, v1.7.3, GPL-3.0 `LICENSE`)
`src/windhawk/engine` (C++): `all_processes_injector`, `new_process_injector`, `dll_inject` + `inject_shellcode` (loader), `mods_manager`, `mods_api` (the `Wh_*` API mods call), `customization_session`, `storage_manager` (registry or portable `windhawk.ini`), `symbol_enum` (symbol resolution for hooks), `process_lists` (exclusions). `src/windhawk/app`: `windhawk.exe` (service, tray, UI host) — the manager UI/editor (`vscode-windhawk*`) is not needed. Runtime payload actually required by compiled mods: engine DLL(s), `windhawk-mod-shim.dll`, `libc++.whl`, `libunwind.whl`, and the mod DLLs (the staged set in R19 was 20 files / 22 MB, x64).

## Minimum necessary components for a YDesk Shell Adapter
1. **Loader/injector** (engine + shellcode): decides *which processes* (Include/Exclude lists per mod) and loads/unloads mod DLLs there.
2. **Mod runtime** (shim, libc++/libunwind) and the mods.
3. **Storage**: must be YDesk-owned (portable), never the user's HKLM `Windhawk` key.
4. **Controller**: a separate YDesk helper process (not `ydesk.exe`) that starts/stops the engine, enables mods one by one, verifies the load, and rolls back.
5. **Recovery**: unload by disabling the mod (engine unloads from each host), never by killing hosts; the baseline mod keeps the proven hot-swap path.

## Design: YDesk Shell Adapter
- Own process `ydesk-shell-adapter.exe` (the Windhawk controller in portable mode, unmodified, GPL-3.0 source shipped), launched by the Runtime Manager only when an adapter is enabled; exits when none is.
- Per-adapter record: mod id, target processes (explicit, e.g. `ShellHost.exe`, never `*`), versions it was verified against (Windows build, host DLL), default off, enable/disable verb, verify check (module present in target), failure → disable + log + user notice.
- **Coexistence with an already-installed Windhawk** (the user's machine today): not supported in parallel; the adapter refuses to start when another engine is running (R21/R20 lesson). Final tests need a clean machine (Sandbox) or the originals removed.
- Isolation: the adapter never links into `ydesk.exe`; a crashing mod takes down the host it is in (the known ShellHost risk), so each mod keeps its narrow `@include` list and a kill-switch.

## Adapter inventory

| Adapter (mod id) | Target process(es) | Source/licence (✔ header or known) | State today (real PC) | Product default | Notes |
|---|---|---|---|---|---|
| `local@ydesk-control-center` (Win+A / Win+N skin) | `ShellHost.exe`, `ShellExperienceHost.exe` | derived from m417z *Windows 11 Notification Center Styler*, **GPL-3.0** ✔ `UPSTREAM.md` | enabled, build `…_072628.dll` (user-approved baseline) | on when the user picks the Jelly shell look | **do not touch**; mod source is in-repo; frozen engine headers in `modules/control-center/engine-frozen-2026-11-15` |
| `chrome-wheel-scroll-tabs` | `chrome.exe`, `msedge.exe`, `brave.exe`, … | Windhawk mod, GPL-3.0 ✔ (header read earlier) | enabled | optional, off | browser tab-wheel; needs process-list review and the browser-update compatibility check |
| `windows-11-taskbar-styler` | `explorer.exe` | Windhawk mod (licence: ✘ to verify) | enabled | optional, off | only to hide/restyle the native taskbar; may be unnecessary with the Dock |
| `windows-11-start-menu-styler` | `StartMenuExperienceHost.exe`, `SearchHost.exe`, `SearchApp.exe` | Windhawk mod (✘) | enabled | optional, off | same: YDesk has its own Start |
| `taskbar-on-top` | `explorer.exe`, `StartMenuExperienceHost.exe`, `ShellExperienceHost.exe`, `ShellHost.exe` | Windhawk mod (✘) | enabled | **needed by the Win+A/Win+N baseline** (positions the panels under YDesk's bar) | treat as part of the baseline |
| `explorer-details-better-file-sizes` | `explorer.exe` (stock include `*`: must be narrowed) | GPL-3.0 ✔ | disabled (also needs Everything in "everything" mode) | off | needs its own validation |
| Other selected mods currently off: `taskbar-background-helper`, `taskbar-button-click`, `taskbar-clock-customization`, `taskbar-empty-space-clicks`, `taskbar-icon-size`, `taskbar-volume-control`, `windows-11-file-explorer-styler`, `windows-11-notification-center-styler`, `modernize-folder-picker-dialog`, `mac-island-dock`, local `y-*` mods | various | each header must be read; not yet read | disabled | off | evaluate one by one; `y-*` are YDesk's own earlier mods (retire or keep as source) |

## Licence obligations to record (not legal advice)
- Windhawk engine/app: GPL-3.0 (✔ `LICENSE`): distribution of the engine binaries requires corresponding source, the licence text, and notices for any modification; **combining it with YDesk in one installer is a legal question to be confirmed by a professional** — placing it in a separate directory or process is *not* assumed to avoid the obligations.
- Each mod: its own header licence; the two read are GPL-3.0; the rest are **unread** (listed above).
- YDesk's own mod derived from the GPL styler is GPL-3.0 (`UPSTREAM.md`).
- LLVM/libc++ runtime in the mod and in `ydesk.exe` (static libc++/libunwind): LLVM licence notices to be added to `THIRD_PARTY_NOTICES.md` (open item).

## Not in scope of this phase
Installing or enabling any additional mod; changing the Win+A/Win+N mod; running a second Windhawk engine on the real PC.
