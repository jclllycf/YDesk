# Claude Takeover / Architecture & Implementation Contract
**Project:** Y Windows Desktop Customization  
**Date:** 2026-11-02  
**Status:** Claude is the next lead developer. Project is NOT finished. No production Shell changes approved by this document alone.

## 0. The user request, without dilution

User inspected the latest Codex-built WinUI3 prototype and found it visually very far from the reference software. The user now wants Claude to study Windhawk's **native taskbar modification model**, analyze GlassBoard's interaction and material strengths, design a cohesive and polished solution and actually implement it so the user can **use and see a real desktop**, not another regular-looking desktop application.

**Three explicit anti-goals:** a fifth floating fake taskbar, a black/gray opaque pseudo-glass Dock, a report labeled 'complete' while media/app integration and rollback are simulated.

The user's quality target is closer to GlassBoard's feeling of one unified desktop: clean wallpaper, all-apps collection accessible from the Dock, media/clock integrated with the desktop, natural macOS-like hover/launch motion, restrained translucent blue/glass visuals. Mac Island & Dock's smooth icon motion is positive, its top dark Island and alien window logic are negative. Avoid lookalike copies, copyrighted art and cluttered P3R/metallic sharp UI; prefer calm, layered and high-craft surfaces.

## 1. What the current project ACTUALLY contains

Working folder: `D:\Users\JCLXJ\Documents\AI Project\Y Windows Desktop Customization`.

The last reported R1 state (verify again, not live truth):
- C#/WinUI3 Core Dock + Launchpad + Clock + simulated Music, in one executable with four independent windows.
- 118 *desktop entries* gathered from user/public desktop, **not all installed programs**. 17/17 core unit tests passed; that does not imply UI or aesthetics.
- Hover neighbor animation, Shell icon read and synthetic grid have been added.
- Near-black WinUI Dock despite controller 'Active'; minimal WPF comparison showed gray, not confirmed blur/transparency. Historical failures at `.artifacts/glass-review/`.
- App catalog from Start Menu/Registry/UWP is incomplete, music GSMTC missing, proper taskbar integration absent, Win+D/focus and fullscreen unresolved, installer/PowerToys module not built.
- No Git initial commit or remote at last check; developer identity absent. Do not invent identity or rename the entire repository. Capture baseline via a deterministic archive and per-file hashes; stage work on a clearly named branch only after safely establishing real Git state and author consent.
- R1 preview was stopped and no process remained on latest 2026-11-02 check. Do not relaunch merely for aesthetics without reason.

Recommended archaeology (read-only reference):
- `D:\Users\JCLXJ\Documents\AI Project\Open Source Contributions\Desktop-Glass-Lab\GlassBoard-Source`
- `D:\Users\JCLXJ\Documents\AI Project\Open Source Contributions\Desktop-Glass-Lab\GlassDesk-Original-1.4`
- `D:\Users\JCLXJ\Documents\AI Project\Open Source Contributions\Desktop-Glass-Lab\Mac-Island-Dock-Trial`
- Current Codex implementation `src/`, `PLANS/GLASS_DOCK_IMPLEMENTATION_2026-11-01.md`, `docs/R1_USER_REVIEW.md`.
- Original screenshots were supplied in ChatGPT on Nov 1 and may not be mounted; do not pretend to have them locally.
- GlassBoard background capture/blur implementation is reported at `GlassBoard-Source/src/GlassBoard/GlassWindow.cs` around `CaptureRegion` / `AddBackdrop`; inspect actual code only for understanding and licensing, never copy its implementation blindly.

Existing Windhawk installed in `C:\Program Files\Windhawk`; inspect current mods and compatibility before touching them. Historical registry:
- `windows-11-taskbar-styler` 1.10 enabled
- `taskbar-background-helper` 1.2 enabled
- `mac-island-dock` 2.1.0 installed, disabled
- `taskbar-button-click`, `taskbar-empty-space-clicks`, `taskbar-volume-control` enabled
- multiple unrelated mods used daily; keep them functional.
Old registry backups at `D:\AI\Backups\Windhawk-MacIsland-20261031`, `D:\AI\Backups\Windhawk-MacIsland-20261101`—do not assume they reflect latest settings.

## 2. Architecture to test — not an immutable decree

**Leading approach: native-taskbar Dock + separable desktop modules.**

- **NativeDock / small Windhawk mod or verified configuration profile:** use actual Explorer taskbar XAML view for running apps, taskbar switching, right-click, Jump Lists and system tray access. Study `Windows 11 Taskbar Styler` (DockLike, FrostedAcrylic, FluentGlass, etc.) and `Taskbar Dock Animation`/Plus. First prototype as narrowly as possible in a controlled environment: an existing Styler theme + one animation approach, then only write original C++ mod if insufficient. A new mod must include Windows build detection, no double ownership of the taskbar, fast disable and bounded hooks. Never promise taskbar visual geometry is unchanged when maximized windows/edge gestures change.
- **AppLibrary / Launchpad:** original C# catalog/service that indexes supported Start Menu shortcuts + registered applications + packaged Windows apps + explicit portable apps, separately offering desktop files/shortcuts. Its view can be a **transient on-demand Window**, not an always-visible fake desktop layer; invoked from a native Dock entry or compatible control. Exit returns focus. Persistent folders, tags, favorites, Chinese search and icon caching.
- **DesktopWidgets / Host:** optional music/clock with no huge always-on overlay. Compare safe desktop-host layering (Progman/WorkerW, screen-level owned windows, Wallpaper Engine compatibility), without blindly injecting hooks or making widgets unclickable. Windows media GSMTC integration required for real music; use real album art, track metadata, player capability checks and optional media transport controls.
- **Theme & profiles:** one source of truth for original low-saturation dark blue/soft light palette, material, blur or controlled sampling, blur fallback, rounded geometry, icon and motion curves. Actual blurred/translucent output must be demonstrated on a colorful background with objective visual evidence; 'Acrylic Active' is not enough. If background capture is necessary, measure privacy exposure, minimize memory-only sampling, throttle, handle occlusion, prevent recursive capture and feedback artifacts; never bake a static wallpaper crop and claim realtime acrylic.
- **Manager + Installer / Recovery:** one friendly entry point for Core + Widgets + optional Productivity / PowerToys + possible Native Adapter. Detect already-installed PowerToys/Windhawk; never silently replace or redistribute third-party binaries without reviewing license and policy; user grants official installer downloads/elevation. One-click applies a staged plan after preview and consent, not a hidden system rewrite. Restore only settings the product still owns: compare before/applied/current; journal, rollback and uninstall tested. Unknown OS build falls back to safe normal Windows.
- **Optional Productivity:** PowerToys integration should leverage official entry points and user’s existing installation, not imitate its entire internal UI.

A real native taskbar integration might require a tiny mod inside explorer.exe; a separate Launchpad/window host is still fine when it opens **on demand**. The user is rejecting the **visible everyday illusion** of four unrelated app windows, not all Win32 processes by definition.

**Alternative B:** Native Windows taskbar styling via existing Windhawk Mods + separate launcher/WidgetHost only; lower implementation risk if visually excellent and stable. **Alternative C:** custom Shell host or replacement is extremely high risk and by default forbidden, even if visually powerful. Do not replace Windows Shell/Winlogon/DWM.

## 3. Investigate specific original technical sources (verify live versions)

- https://windhawk.net/mods/windows-11-taskbar-styler — XAML target selectors, native acrylic brushes, built-in DockLike / FluentGlass / FrostedAcrylic, resource variables and Windows build limits.
- https://windhawk.net/mods/taskbar-dock-animation — original hover animation, explorer.exe injection target, compatibility.
- https://windhawk.net/mods/taskbar-dock-animation-plus — updated behaviors / multi-monitor.
- https://windhawk.net/mods/mac-island-dock — study responsive animation, not its intrusive top Island UI.
- https://github.com/ramensoftware/windhawk-mods — source/metadata and license review.
- Microsoft Windows App SDK, Windows 11 taskbar XAML behaviors, Windows Shell AppUserModelIDs, IShellLink, SHGetFileInfo/IImageList, UWP installed apps, Windows GSMTC, DWM backdrop, AppBar/notification area and fullscreen handling.

Do not confuse visual inspiration, MIT/GPL licensed source, and proprietary assets. Direct copying of GPL code invokes GPL obligations; clean-room original code preferred, but still keep acknowledgments of prior-art and accurate provenance. Reverse engineering should respect local law and software terms, no bypass of DRM/security protections.

## 4. Concrete execution program — no docs-only loop

### Phase 0 — **short evidence-grounded decision**, then execute
Read existing reports and local state; verify latest Microsoft + Windhawk sources; enumerate native taskbar mod conflicts. Produce a concise comparison of 2–3 paths, choose the one most likely to deliver a real SINGLE Dock. Define one clear safe rollback and capture snapshots. **Do not turn this phase into a 200-page research dead end**.

### Phase 1 — native Dock visible to user (first compulsory checkpoint)
In an isolated/test setup (or with user’s specific consent after snapshot), apply a reversible Windhawk-based native Dock appearance:
- one physical taskbar, floating rounded translucent style, consistent dark-blue glass, no extra top Island;
- favorites and running-app indications, hover magnification/neighbor response with stable hit targets, genuine Window switching/Alt+Tab/right-click/tray;
- avoid duplicate fake Dock and preserve the real Taskbar notification area, start/search and emergency keyboard access;
- actual screenshots or user visual review from live desktop; transparent material tested over multicolor/dynamic wallpaper. **This is an interactive functional result, not a Figma comp.**

### Phase 2 — All Apps + clean desktop integration
One-click Dock All Apps opens a real app library; Start Menu/installed apps, desktop files separately, search/filter/folders, favorite pinning and correct real launch. Safely hide native desktop shortcut icons ONLY after a confirmed alternative entry to all desktop files and one-action revert, and only with user consent. Do NOT move/delete desktop contents.

### Phase 3 — real optional widgets + unified styles
GSMTC real music control + real clock; widgets anchored safely to desktop while remaining moveable and hidden in fullscreen, never swallowing normal input. Theme presets, user-selectable fonts/icons and zh-CN/en-US from initial development, layouts persistent, optional widgets idle off.

### Phase 4 — module manager + bundle + release
Install/enable/disable, dependency detection, version lock, backed-up original state, test install/restart/upgrade/uninstall with rollback and unexpected Windows updates. Offer Lite / Standard / Complete. Validate idle performance against same-machine baseline; no claim of 'zero cost' because it uses Windhawk injection.

**Claude must produce functioning code and build/runtime evidence in the same development engagement**, after a bounded initial study. If blocked by consent or critical compatibility, deliver the working, reversible portion and exactly report the blocker instead of inventing a finished package.

## 5. Review discipline and visual bar

1. Use first-party original design language: **Calm Blue / Quiet Glass**, dark but not opaque black, natural spatial depth, low-noise surfaces, well-judged typography, gentle and interrupted hover motion. Avoid tacky neon, pure gray translucent blocks, massive black pill at browser top.
2. Review reference features as a product: GlassBoard's All Apps/wallpaper hierarchy, Mac Island's motion timing, native taskbar's true window identity. Do not translate the bad Codex look just by recoloring it.
3. Prefer compact, independent feature slices, build + test + real screen inspect after each coherent change; user performs final visual QA, no automated aesthetic pass/fail loops.
4. Measure click hit map, pointer jitter, focus, Chinese IME, actual window activation, fullscreen games, Win+D, explorer.exe restart, multi-monitor/DPI, HDR, sleep-resume, Accessibility/contrast, Wallpaper Engine and CPU/GPU/RAM usage. Make crashes reversible and install one back-out shortcut.
5. Preserve old code as `LegacyR1` *conceptually* in reports; do not destructively move or delete its source without backed-up refactor approval. Document decisions, source provenance, build commands and rollback.
6. Regularly save milestones into new project docs (new section of Brain, reports). Do not claim zero warnings/unit tests as proof of visual finish.

## 6. Permissions and exact allowed scope

- **Already authorized:** read/analyze user-owned project and public repositories, create original code and test artifacts inside this project's directory, compile and run local non-elevated previews that don't modify production UI configuration, inspect read-only OS state, create project-local rollback snapshots.
- **Requires specific prior approval:** installing/upgrading system tools, enabling/disabling/reconfiguring existing Windhawk Mods in production, injecting explorer.exe, changing taskbar visibility or desktop icon state, modifying registry, restarting Explorer, registering autostart, overwriting third-party files, changing PowerToys settings, publishing to GitHub or sharing binaries publicly.
- If user wants production native integration, present one concise consolidated plan (exact mods/settings, rollback, risks, effects and duration of change), get approval, then execute the approved change. Keep current Windows keyboard shortcuts and taskbar/tray reachable.
- A reversible configuration on a test VM is preferred when its Windows build and screen composition are representative. If unavailable, isolate work until specific test-machine authorization.
