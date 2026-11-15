# M1-R1 Development Gate — 2026-11-01

Status: **APPROVED TO BEGIN PROJECT-LOCAL PROTOTYPE DEVELOPMENT**. Approved by product owner's request after review of Codex's `PLANS/M1_RESCOPED_PLAN.md`. This authorization is intentionally bounded. It does **NOT** approve installing or upgrading system software without consent, deployment to the production Windows desktop, modifying Windhawk or PowerToys configuration, creating startup tasks, injecting DLLs, replacing the shell or changing desktop file/icon state.

## Evidence of review

- Reviewed Codex's M1 replan, concrete design tokens and the latest Brain/Roadmap.
- WinUI 3 / AppWindow interfaces are relevant for small floating tool windows; they DO NOT make a first-party Dock part of the native Explorer shell.
- Desktop Acrylic is supported, but Microsoft generally recommends it on transient surfaces. For a continuously visible Dock its active/inactive/fallback appearance, click hit regions and performance must be tested on the user's actual monitor before declaring the glass design successful.
- Win+D and fullscreen/layering have unresolved usability implications. Accept as explicitly temporary R1 limitations, **not as product-level acceptance**.
- Initial R1 keeps native Windows taskbar and desktop icons unchanged, no top Mac Island. A two-bar appearance is an experimental limitation, not the promised final user experience.
- .NET runtime is present but as of this review `C:\Program Files\dotnet\dotnet.exe --list-sdks` lists **no installed SDK**. Verify VS/SDK toolchain before coding/building. An SDK installer or environment change requires user consent in Codex Desktop UI, not silent downloads or elevated shell actions.
- The existing Git `main` repository is unborn (no commit, no remote). Git author name/email are not configured. Do not invent identity, borrow identities from reference repositories, or push. Ask the user to set their own Git identity before the initial local baseline commit; do not let this prevent repository-only code drafting.

## Approved R1 work
1. In this project's root ONLY: create original solution structure and source code for DockHost, Launchpad, theme/localization, minimal controlled catalog data, clock, and a **clearly labeled synthetic music preview**.
2. Build with already available safe tools. Package restore from verified official NuGet with explicit dependency pins may occur in the project workspace; do not silently install Visual Studio, the .NET SDK, global runtimes or register OS packages. If missing, document prerequisite and request UI approval before installation.
3. Run a manually invoked, **non-elevated, non-installed** debug preview from the current desktop session, with a clear exit control; no autostart or persistent Explorer/taskbar/hide-icons changes. Write only project local logs/settings and temporary build output.
4. Use dark/light and zh-CN/en-US resources from the beginning; icon assets original or approved. Use design v0.2 tokens as test defaults only; product owner performs visual acceptance.
5. Add project-local unit tests for app catalog separation and layout persistence and UI smoke checks. Never open random real programs merely to enumerate them; real launch tests come in R2 after permission.
6. Implement first-window and click/hit-testing **before** elaborate animations. At first usable checkpoint provide a brief text report, screenshots or recording for user visual review, and shutdown/rollback instructions.
7. An initial local Git baseline commit is welcome once valid user Git identity is configured. Without identity, do not alter author settings speculatively; retain stage differences and request author setup through Codex Desktop UI.

## R1 acceptance gates
- Dock visibly floating with compact rounded translucent or unambiguously labeled opaque fallback, with actual clickable All Apps.
- Launchpad can open, search controlled entries, close by Esc/close button, and return focus without invisible full-screen input intercept.
- Real local clock; music demo explicitly marked preview and never masquerades as a live media session.
- Show dark/light and Chinese/English states with stable layout and no clipping.
- User can **exit the prototype** and normal Windows/Wallpaper Engine/old taskbar remain as before.
- Desktop Acrylic material report distinguishes active, inactive and fallback; effects can't require fake focus stealing.
- No Windhawk mods, registry, startup entry, third-party apps, user's desktop files or taskbar settings modified.
- Compiler/test status explicitly recorded as passed/failed/not run; screenshots are not proof of full functionality.
- If WinUI 3 violates critical transparency, hit-testing or IME gates, do at most a bounded small WPF comparison; don't rebuild the whole product twice.
- R1 isn't complete until the user personally checks the visual and interaction direction; performance and complete native app integration remain R2/R3.

## R1 not approved
No real production Dock replacement; no taskbar hiding; no changing icon visibility; no WorkerW attachment as an unreviewed shortcut; no Mac Island injection or new Windhawk mod; no PowerToys enable/disable; no installers, autorun, system-tray takeover, global keyboard hooks or elevated operations; no copying REA-derived GlassBoard/Mac Island implementation.

## Required deliverables
- A project-local original buildable implementation, or explicit documentation of a missing SDK blocker.
- `PLANS/R1_IMPLEMENTATION_REPORT.md`: tested behaviors, screenshots/recording location (if any), known limitations, commands, restore/exit.
- A checked manifest of first-party dependencies with versions/rights and themes/assets.
- Updated `PROJECT_BRAIN.md` with actual build state, Git status/commit and next recovery step.

**Preserve all seven original M0 research documents and Codex M1 replan unchanged unless a clearly necessary factual correction is separately explained.**
