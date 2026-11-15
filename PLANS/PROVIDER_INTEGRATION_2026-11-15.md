# PowerToys / Windhawk integration — proposal (2026-11-15)

Status: **proposal, nothing implemented.** Based on what is verified in this repository and on this machine.

## What the evidence says
- R21 bundled a copy of PowerToys (1 GB) and a portable Windhawk and took over their lifecycle. It was rolled back (R22); the leftovers later broke tool routing (R23b) and were deleted on 2026-11-15. Cause of the user-visible failures was never isolated; the Win+N / Win+Space breakage after the rollback was most likely the second Windhawk engine's modules staying loaded in the shell until the next reboot (inferred).
- Today YDesk already works with the *installed* PowerToys (events + `PowerToys.exe`, `productivity_tools.h`) and with the installed Windhawk (registry flag for `chrome-wheel-scroll-tabs`; the Win+A/Win+N mod is a Windhawk mod). This is stable on this machine.
- Three of the five injected Windhawk mods that are enabled (taskbar styler, start-menu styler, taskbar-on-top) exist only to hide/restyle Windows' own taskbar and Start. With YDesk's own Dock, bar and Start they are candidates for removal (needs checking with the user, since Explorer's taskbar is covered, not replaced).

## Recommendation: adopt, don't bundle
1. **Detect** (read-only): PowerToys install path/version, Windhawk service state and mod flags, which of the selected features are enabled, which processes own which hotkeys. One status table in YDesk Settings: *Built in / Provided by PowerToys / Provided by Windhawk / Missing*.
2. **Never take over lifecycle by default.** YDesk starts/stops only what it started, records it in a journal, and never touches processes it did not start.
3. **Per-feature switch with a health check and a way back**: each feature = (owner, enable action, verify action, disable action, expected processes/modules). A failed verify turns the feature off and shows why; nothing retries silently.
4. **Install help, not install magic**: if PowerToys/Windhawk are missing, show the official source and let the user run the installer (winget or download); YDesk does not elevate by itself or hide the UAC request.
5. **Re-implement natively only the small, safe ones** (always-on-top, keep-awake, colour picker) where a Windows API is enough; keep the heavy ones (Advanced Paste, Text Extractor, File Locksmith, Peek, PowerRename, Image Resizer) in PowerToys.
6. **Licence boundary** per `docs/LICENSE_BOUNDARY_2026-11-15.md`: the GPL-3.0 mod ships only as a separate, optional, source-available module.

## Milestones and acceptance
| # | Work | Acceptance |
|---|---|---|
| 1 | Detection + status page (read-only) | on this machine lists PowerToys 0.102.3101 and the 5 enabled Windhawk mods correctly; with PowerToys stopped it says so; no process or setting changed |
| 2 | Feature table + switches for the 22 selected PowerToys modules via PowerToys' own settings/events | each switch verified by the feature's own process/event; disabling restores prior settings.json (hash) |
| 3 | Windhawk adapters: per-mod enable/disable via the installed Windhawk CLI with the single UAC prompt; journal of prior flags | flags read back after; shell hosts load/unload the DLL as expected; Win+N / Win+A / Win+Space open afterwards (scripted check, as in R24) |
| 4 | Optional: retire taskbar/start-menu stylers if redundant | user-approved; before/after screenshots; one-click restore |
| 5 | Installer (one entry) that lays down YDesk, offers the optional modules, writes the journal, and uninstalls cleanly | clean-VM install and uninstall, `--restore-native` leaves no cover |

Milestones 1–2 need no elevation. Milestone 3 changes production shell mods: it needs the user's explicit go-ahead per `CLAUDE.md`.

## Open decisions for the user
1. Adopt-not-bundle as above, or still bundle (the R21 route)?
2. May milestone 4 be investigated (are the three stylers still needed)?
3. Which of the 22 PowerToys modules matter day to day? (Fewer enabled = fewer background processes: 12 PowerToys processes are about 745 MB private memory today.)
