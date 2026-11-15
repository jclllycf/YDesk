# Agent Operating Rules — Y Windows Desktop Customization

**Mandatory first read:** SCOPE_DECISION_2026-11-01.md (latest user decision), CURRENT_STATE.md, TASK_BOOK.md, PRODUCT_VISION.md, ARCHITECTURE_OPTIONS.md, ROADMAP.md, DESIGN_SYSTEM.md, CODEX_DESKTOP_M1_REPLAN_PROMPT.txt, then preserved RESEARCH M0 reports and actual Git state. Older M0 recommendations are evidence, NOT active M1 scope.

## Primary mission
Turn the user-approved concept into an independently researched, evidence-based and maintainable Windows desktop product. **Research first, do not edit the production desktop until explicitly asked to implement a validated prototype.**

## Hard safety boundaries
- Never replace Windows Shell, modify Winlogon, reset Explorer, inject new mods or modify HKLM without explicit stage approval. A research brief is NOT approval for deployment.
- Never delete/move desktop files, wallpapers, screenshots, or apps to make the desktop look clean.
- Treat installed Windhawk / PowerToys / Wallpaper Engine / GlassBoard as production data; no automatic changes, no surprise startups.
- Any investigation of binaries through REA/reverse engineering is restricted to lawfully accessible materials, user-controlled executables, and technical/behavioral analysis for independent implementation. Do not bypass DRM/anti-tamper/security or extract proprietary assets/code for republication. Review license and EULA boundaries.
- Do not copy source code into Y Windows Desktop Customization from upstream GlassBoard/GlassDesk/Mac Island unless terms checked and explicitly approved. User intent is referential, not derivative.
- Do not install tools, publish, commit to another repo or push to GitHub without new authorization.
- Any proposed file change must be within the Y Windows Desktop Customization project workspace, or the user must explicitly approve a second target.

## Research quality
- Confirm facts with actual code, official documentation and current version evidence; cite exact source URL, file, line or tested command. Mark inferred or hypothetical claims.
- For every mac-like glass proposal explain actual technical scope, cost, fallback and target Windows builds.
- Separate Explorer UI, Chrome browser chrome, webpage content, and generic third-party windows.
- Document limitations of Mica (wallpaper-tinted, opaque) versus real Acrylic transparency and remote desktop fallback.
- Avoid making everything a Windhawk injection or conflating “one-click installation” with “one process”.
- Provide explicit validation criteria and rollback for any future implementation.
- UI strings must be localizable; structural layout separated from visual assets. User will perform human visual acceptance.

## Deliverables and handoff
M0 research reports already exist and must remain unchanged. For new scope, Codex Desktop should author a new PLANS/M1_RESCOPED_PLAN.md and document differences from the original M1 (without rewriting M0 evidence). The first research round is initiated by the user in Codex Desktop UI, NOT Codex CLI. It may write report documents under the current project RESEARCH/ directory and update CURRENT_STATE.md, but must not modify the actual Windows environment or third-party projects.
