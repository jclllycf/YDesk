# Independent Codex Research Brief — M0

## Request from product owner
Formalize Y Windows Desktop Customization as a new project independent from GlassBoard and Mac Island. Research a cohesive macOS-inspired Windows experience: clean desktop, transparent floating Dock with All Apps, searchable launchpad, optional glass media/clock widgets, consistent appearance throughout Explorer, Chrome and other Windows surfaces, optional PowerToys efficiencies, ultimately one-click setup and full rollback.

These are **visual/behavioral references** only. User prefers independent implementation; may use REA or behavioral reverse engineering to understand mechanisms but should NOT transplant copyrighted code/assets. Windows Shell remains intact.

## Procedure
1. Read entire project documentation; read historical files under the neighboring Desktop-Glass-Lab in READ-ONLY manner.
2. Verify current repo and toolchain. Separate observed Windows machine state from stale notes; **do not mutate any installed software, registry, processes, tasks or desktop appearance**.
3. Use official web docs / source repo evidence when available; where internet is not available, state this plainly and list URLs and verification tasks. Do not invent benchmarks.
4. Identify key interaction graphs from the two described screenshots and product principles.
5. Compare original technical directions per feature rather than merely recommending existing tools.

## Required research questions and outputs
A. **Feasibility matrix**: Windhawk native taskbar mod versus independent on-demand Dock; All Apps catalog/Launchpad; desktop icon hiding vs true storage; Widget Host media GSMTC and audio; Explorer styling via WinUI/XAML; Chrome title/tabs content; Settings/Start/Notifications; PowerToys; installer. For each state feasible scope, constraints, method, fallback, maintenance risk, evidence.
B. **Deep Explorer & Chrome**: is semi-translucent File Explorer viable on Win11 Build 26200? Existing File Explorer Styler/MicaBar/WindowGlass/LiquidGlass themes and XAML diagnostic conflict. Chrome: Win32 DWM border, Chrome-native UI, tab strip and website content boundaries; assess supported, experimental and reject approaches. Mica is generally opaque and wallpaper-tinted, acrylic can show background; correct misconceptions.
C. **Dock behavior**: how to add one-click All Apps to native Windows taskbar without fighting pinned/Win+D/Alt+Tab/notification tray; compare reuse of Start, new launcher UI, and full dock overlay. Draw event/state diagram.
D. **App catalog**: Win32 registry/Start Menu shortcuts, UWP/MSIX app IDs, portable app discovery, icon cache and persistence; avoid conflating desktop files with installed apps. Define undoable hide mode.
E. **Widgets / layering**: desktop-anchored low-overhead widgets that do not cover fullscreen games; handle Wallpaper Engine WorkerW/Progman constraints safely; GSMTC album art/controls; limitations.
F. **System coherence**: theme tokens, light/dark, DPI/HDR, typography and emoji, localization Chinese/English, motion, iconography, accessibility.
G. **Performance and reliability**: CPU/GPU/RAM baseline, boot and UI responsiveness, Explorer crash recovery, Windows updates, pause animation, safe mode and emergency exit, compatibility matrix and telemetry opt-in.
H. **Ownership/legal**: read licenses and dependencies, GPL implications when reusing code, clean-room policy, original assets/trademarks, REA's safe/legal scope; no blanket "referencing avoids all copyright issues".
I. **Packaging**: installer idempotence, third-party prerequisites acquisition and licenses, one-click install/preview/uninstall including Admin elevation UX, backup original user settings and restore.
J. **Risks and MVP plan**: top 10 risks, one recommended architecture with alternatives and a 2–3 iteration Phase 1 POC. Exact acceptance tests and explicit stop/go gates.

## Deliverables
Return a substantial **Chinese** report, with source links and file path citations; include:
- Executive recommendation and what **not** to do.
- Practical feature-by-feature feasibility / technique matrix.
- Critical conflicts, risks, rollback and measurable acceptance criteria.
- Proposed repository module layout and versioned development phases.
- Clear list of decisions reserved for user (visual style, tradeoffs), not assumed.
- Precise next Codex implementation tasks (but DO NOT perform them now).

Run the research from the user-selected Codex Desktop UI project session, not from Codex CLI. Write research results as Markdown under RESEARCH/, and update PROJECT_BRAIN.md; no changes to Windows settings, third-party repositories or installed software.
