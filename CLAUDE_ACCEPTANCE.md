# CLAUDE_ACCEPTANCE — Real Desktop Release Gates

**2026-11-02. User-facing product acceptance; not a declaration of completion.** Mark each gate PASS/FAIL/NOT TESTED with an executable, method, OS build and evidence location. NEVER conflate compile/test pass with visual or system integration pass.

## Hard gates: no 'finished product' label without all

### G0 — Backup, provenance, and recoverability
- [ ] All original desktop files, pinned apps and user configs enumerated non-destructively; original Windhawk settings, wallpaper state and user shortcuts versioned/hashed appropriately.
- [ ] Unknown Windows version or incompatible running mod triggers no-op with clear warning, not blind injection.
- [ ] Single action disables new mod; safe mode recovery if Explorer fails. Remove product restores original taskbar/tray and user settings except newer edits user made themselves.
- [ ] No existing third-party app silently uninstalled, modified, relocated or recopied; user accepts UAC/installer operations explicitly.

### G1 — A REAL native-integrated single Dock
- [ ] When user enters desktop there is **one** main taskbar Dock, not an extra WinUI3 simulated toolbar.
- [ ] Actual pinned AND running programs come from Windows taskbar identity; click opens/activates correctly, full native right-click/preview/Jump Lists/tray/start/search preserved or clearly functional alternative approved by user.
- [ ] Smooth magnification with neighbor response, 60fps target where available, no persistent hit-target drift, no hover jank on fast passes or high DPI.
- [ ] Floating/rounded glass is visibly transparent and textured on **colorful moving Wallpaper Engine background** while inactive; window not rendered as solid black or gray; fallback is accessible in high contrast/battery saver/unsupported systems.
- [ ] At least one native screenshots/video + user visual approval. No top intrusive Mac Island.

### G2 — Real App Library and clean desktop
- [ ] One-click Dock All Apps; installed Win32/Start Menu/UWP/MSIX entries indexed with real launch identities; portable apps explicitly added. Separately list *files physically on Desktop* (not just app icons).
- [ ] Search, sort, groups/folders, favorites and persistent layout; start, existing window activation, close/escape, Chinese IME and focus work.
- [ ] No icons/files moved or deleted. Optional hide icons only after user approval and after all access paths and one-click recovery verified.
- [ ] Win+D, maximized browser and fullscreen games do not strand a large fake window or block the desktop.

### G3 — Real widgets, not demo
- [ ] Real system clock, optional moveable glass cards, predictable desktop z-order, interactive region only, multiple monitor handling and proper fullscreen suppression.
- [ ] Music uses Windows GSMTC (or justified supported alternative) to retrieve actual playing session, title, artist, live album art, play/pause/next/previous and progress if supported. Honest no-session/unsupported states; no simulated playback labeled real.
- [ ] Widget module fully disabled stops its background work; no media data leakage, no remote music service dependency.

### G4 — Installer / Uninstaller / Profiles
- [ ] User can apply *Lite / Standard / Complete* with explicit module choices, detects existing Windhawk and PowerToys, and clearly shows third-party prerequisites/permissions before action.
- [ ] Up-to-date manifest, source/hash/signature/license for included packages, no prohibited binary redistribution; user can revert from failed download/install/mid-update.
- [ ] All system changes tracked with before/applied/current ownership checks; clean test-machine install + reboot + uninstall and original restoration demonstrated. New user choices since install are preserved.

### G5 — Reliability, compatibility, resource & release
- [ ] Windows 11 26200 series and another target supported build tested or documented restriction; Windows update compatibility gate protects unsupported builds.
- [ ] Tests: Explorer restart/crash recovery; app focus/preview; fullscreen game; Wallpaper Engine; Win+D; multiple monitor and 100/150/200% DPI; RDP; high contrast/reduced motion; sleep/resume; normal quit.
- [ ] Idle/animation CPU/GPU/memory measured in same environment alongside native baseline and current reference GlassBoard/Windhawk where possible. Publish numbers with method, not unsourced budgets.
- [ ] User's explicit visual PASS for desktop total view, Dock hover, Launchpad, music/clock, fullscreen/return.
- [ ] No fatal crash or unrecoverable shell failure; source version and binary checksum, rollback guide, release change log.
- [ ] First-party copyright/license declaration and notices are audited before GitHub public release; no unrelated malware/security-sensitive system hooks.

## Delivery evidence bundle

Create `DELIVERABLES/CLAUDE_DESKTOP_RELEASE_REPORT.md` when honest: binary/installer path, SHA-256, tested OS/build/hardware/versions, full screenshots/clip paths, actual tests run and logs, rollback/uninstall commands, module manifest, known issues, future work, user manual visual signoff.

If any of G1–G4 are not met, name build *Alpha*, *Prototype*, or *Release Candidate*, never 'Final'. A study/plan alone is NOT completion.

## Compulsory first checkpoint

Before expanding further than needed, demonstrate G1 partial: one native taskbar Dock with no duplicate UI, correct hover/click and user-visible glass, fully reversible on test environment. Compare this to existing Codex R1 visual failure. If native taskbar behavior cannot be made reliable or aesthetically acceptable, present accurate reasons and evidence and choose alternate architecture **with user consent**, rather than silently recreating the disliked overlay.
