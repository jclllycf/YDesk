# CLAUDE.md — Y Windows Desktop Customization

> **Current authoritative handoff: 2026-11-02. The user has reassigned the project from Codex to Claude, explicitly rejecting the R1 floating WinUI3-window aesthetic as the product baseline.** This file is the **entry point** for Claude Code / Claude Desktop with local file access. Use original project location; do not create a confusing second production project.
>
> Read this file, then `CLAUDE_TAKEOVER_2026-11-02.md`, `CLAUDE_ACCEPTANCE.md`, `CURRENT_STATE.md`, `PLANS/GLASS_DOCK_IMPLEMENTATION_2026-11-01.md`, `docs/R1_USER_REVIEW.md`, the independent M0 evidence index, and actual Git status. New user intent overrides **previous** Codex WinUI-first ADRs. Preserve historical files as evidence, not as obligatory implementation direction.

## Retired integration boundary

Project Brain and its `PROJECT_BRAIN.md` workflow are retired. Never read, run, write, install or reactivate Project Brain for this project. Do not use locally self-developed MCP servers, agents, skills or plugins (including YUKI MCP Hub, YGPT Local, Personal Agent, or Cloud Mail connectors) with Claude. Use Claude's native capabilities or independent third-party tools. `CURRENT_STATE.md` is the active handoff file. Preserve retired files as historical evidence only.

## Nonnegotiable product intent

Build a **cohesive Windows 11 desktop customization experience**, not a set of unrelated WinUI3 overlay windows. Primary goals: (1) a SINGLE native-integrated floating taskbar Dock with Windows running-app, task switch, preview, tray and notification semantics preserved, (2) one-click all-apps and safe desktop-items library, (3) optional real media + clock desktop widgets and configurable visual identity, (4) one unified installer/theme manager that assembles independently functioning modules and can reliably undo its own changes.

**First technical direction to research and prototype: Windhawk-style XAML/native Windows taskbar modification.** Use Windows 11 Taskbar Styler / Taskbar Dock Animation / Mac Island & Dock as technical and experiential references; **do not assume Mac Island is acceptable as the finished design**. Evaluate whether styling plus an original minimal mod is needed to achieve the desired hover effects and All Apps integration. Keep Shell-risk code tiny. Launchpad, widgets, themes and installer remain independent processes/modules where warranted. WinUI3/WPF may be used for an on-demand Launchpad or widget, but **not as a competing always-on fake system taskbar**.

## Protected user environment

Windows 11 build must be freshly verified. Historical baseline: Win11 Pro 26200; Windhawk 1.7.3, Windows 11 Taskbar Styler 1.10 and Taskbar Background Helper 1.2 enabled, Mac Island & Dock 2.1.0 disabled, other Windhawk Mods enabled. Wallpaper Engine used. Current Codex preview was stopped on 2026-11-02, no remaining YDesktop.Preview process at last check. Production mods, wallpaper, taskbar and desktop content must not be changed **until** a safe snapshot, explicit change preview, rollback and user's informed consent. No silent Explorer restart, Winlogon/Shell override, uninstall of existing tools or desktop icon hide/move/delete. Keep safe Windows escape route and native taskbar accessibility, especially tray.

## Legacy Codex R1 = evidence, not the product

Original R1 compiled and 17/17 core tests passed; it indexed 118 desktop entries, supported search and icon hover. But four separate WinUI3 windows still looked like apps; actual real-glass visuals failed (near-black Dock / WPF gray comparator); music remained synthetic; Windows taskbar duplicated; Win+D/fullscreen/focus problems remained. These are objective failed product gates despite passing unit tests. Keep all sources/reports/screenshots intact. Do not reuse its visual presentation uncritically. Salvage only truly valuable original, independently licensed app catalog/domain logic after review.

## Execution expectations

- Claude's first session must **investigate AND implement** (not just write another feasibility report): baseline inventory -> compare viable native shell style paths -> choose a minimal original native Dock experiment in isolated test environment -> build/run -> gather real visual, interaction and rollback evidence.
- Build demo visible to the user as soon as safe and possible. Avoid endless planning, docs-only handoffs, agent beauty-scoring loops or duplicative implementations.
- User personally decides aesthetic acceptance. Build measurable tests for behavior, geometry, material, click/IME, Win+D, fullscreen, updates, performance and rollback. No success claim without screenshots/real Windows runtime tests.
- First functional checkpoint is not a “final version.” Release requires `CLAUDE_ACCEPTANCE.md` gates, multi-module installer and clean uninstall on test environment.
- Reserve human approval for material changes to production shell/taskbar/mods/installed apps, and for installation/privileged actions. Batch related changes in one explicit plan; don't request endless micro-approvals.
- **Do not use Codex CLI**, do not push remote or invent Git author identity. If Claude uses its own native desktop capabilities, use them directly. No unexpected modifications via YGPT Local in ChatGPT.

## Current authoritative deliverables

- `CLAUDE_TAKEOVER_2026-11-02.md`: requirements, architecture hypothesis, real research agenda, implementation route, protected machine and evidence.
- `CLAUDE_ACCEPTANCE.md`: hard release acceptance / visual and operational gates.
- `CLAUDE_START_PROMPT.txt`: exact instruction to paste into Claude.
- `RESEARCH/`, `PLANS/`: preserved Codex research and failed R1 evidence.

Update `CURRENT_STATE.md` with *verified* facts and handoff after each meaningful milestone. Every claim of “completed” must list executable, build/test output, actual observation, remaining failures and clear restore/quit instructions. All dates local to project log and reproducible.
