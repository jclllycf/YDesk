# Glass field: the liquid-glass upgrade (2026-11-06)

Claude round, 2026-11-06 ~02:10–03:00 local. Built from the four Codex research deliverables:
[LIQUID_GLASS_RESEARCH_2026-11-05](../RESEARCH/LIQUID_GLASS_RESEARCH_2026-11-05.md),
[CLAUDE_GLASS_IMPROVEMENT_PLAN_2026-11-05](../RESEARCH/CLAUDE_GLASS_IMPROVEMENT_PLAN_2026-11-05.md),
[LIQUID_GLASS_RESET_RESEARCH_2026-11-06](../RESEARCH/LIQUID_GLASS_RESET_RESEARCH_2026-11-06.md),
[CLAUDE_GLASS_RESET_HANDOFF_2026-11-06](../RESEARCH/CLAUDE_GLASS_RESET_HANDOFF_2026-11-06.md).

**Status:** built and measured in the isolated material lab; **installed 2026-11-06 03:28** (user approved) as
`2EDE150B…5619E53`, previous exe backed up to `.local\round-2026-11-06\ydesk.before-glassfield.exe` (`78F26E59…CBCB9ADD`).
On the real desktop only the dock has been looked at (renders as in the lab, no errors logged); the Start / Win+X /
Desktop box openings have not been checked on screen yet, and the user has not judged the look.

## What changed

The research's route A ("continuous geometry + one optics + elastic shape"), with the route-B fixes kept as a comparator.

| Area | Before | Now |
|---|---|---|
| Renderer | Displacement map (8-bit LUT tiles, rebuilt on the CPU per height), 3 RGB passes, scatter mask, light/shade tiles, gradient rim, 2 corner glints, inner white line, clipped colour rim (`1.45·C+0.10`) | One original HLSL pixel shader as a custom Direct2D effect (`glass_field.h`), compiled at start with Windows' own `d3dcompiler_47.dll`; per-pixel rounded-rect distance field, float sampling |
| Lens | Snell/cbrt profile, slope near 0 / negative in blue (near-fold) | Bounded inward shift `depth·(1−t)^1.5`, `depth ≤ 0.48·band`, band ≤ 0.92·radius; mapping slope ≥ 0.2 in every channel by construction |
| Edge light | Several independent white layers (Codex F3) + host `FolderRim` on Start / Desktop box / folder menus | One surface normal → Fresnel rim, ~1 px hairline, faint band glow, lit top-left and 55 % from the far side; highlights *mixed* in (energy-bounded, max 0.7), tinted toward the hue beneath (no clipping to white). Host rims removed when the field draws |
| Depth cue on light backgrounds | Wide dark shade band (dimmed look only) | Narrow darker separation 1.6 dips inside the rim, away from the light (9 % light / 7 % dark) |
| Colour fringe | ×2.2 on the clear look (~3 dips R–B) | 0.4 physical px per channel (R–B ≤ 0.8 px), same in both looks; `[glass] rainbow` still scales it |
| Edge scatter | ×3 and brightened ×1.3 on the clear look, over the whole bezel | One narrow scatter (weight 0.20–0.24, 2.2-dip falloff), never brightened |
| Light / Dark | `depth` switched scatter, fringe, white levels, shade… | Dark = transmission dimmed 30 % (panels) / 22 % (dock) and slightly stronger light; geometry and lens identical in both |
| Reading panels | Crystal centre + frost patches 9 dips beyond words (4–10 dips blur) | Role `Readable`: 16–26 % of a 6-dip soft copy mixed in (frequency separation); frost patches 5 dips beyond words, 3–5.5 dips blur |
| Dock | Always clear, ignored the glass button | Follows the button: Dark dims it; Light/Auto clear |
| Opening motion | Pre-rendered glass scaled as a picture (background slid with it), critically damped | Glass laid out at its true shape every frame (background stays registered on screen); area-preserving squash/stretch `w·e^−a, h·e^a`; Start ≤ 4 %, menus/Desktop box ≤ 3 %, the lab's media card ≤ 7.5 %; content scales uniformly (words never stretch) |

New files: `glass_field.h` (effect + shader), `elastic_motion.h`, `frame_clock.h`, `glass_opening.h`, `material_lab.h`.
Changed: `liquid_glass.h` (engines, `RenderTo`, field path), `launchpad_material.h` (roles), `adaptive_material.h`
(frost amounts, glass-mode epoch → dock), `text_frost.h`, `glass_menu.h`, `desktop_stack.h`, `start_panel.h`,
`dock.h`, `main.cpp` (`--material-lab`, frame clock), `gpu.h`, `wallpaper_source.h` (still picture for the lab),
`strings.h` / `log.h` (lab-only settings/log paths).

Where I departed from the research, and why:
- **Profile `(1−t)^1.5` instead of the suggested `1−3t²+2t³` / `(1−t)^2`.** With k = 2 the lens was too timid next to the
  installed glass (blocks barely bent at the rim). k = 1.5 allows ~35 % more shift at the same ≥ 0.2 slope bound; the fold
  test below still shows zero reversals.
- **No three-way runtime switch in the product.** Classic vs field is a settings switch (`[glass] engine`); the three-way
  same-input comparison lives in the lab, as the handoff asked.
- **The lab's legibility cells have no text frost** (it is a Composition backdrop effect, not drawable offscreen), so
  product legibility over text pages is better than the lab cells show.

## Evidence (all in [glass-field-2026-11-06/](glass-field-2026-11-06/))

Produced by `.local\ydesk\ydesk.exe --material-lab --export <folder>` (build `2EDE150B…5619E53`, Windows 26200).
Synthetic, original backgrounds only; nothing on the real screen was captured.

- Same-input comparisons, columns A installed classic / B repaired classic / C glass field, rows Light / Dark:
  [white](glass-field-2026-11-06/matrix-0-white.png), [light grey](glass-field-2026-11-06/matrix-1-light-grey.png),
  [mid grey](glass-field-2026-11-06/matrix-2-mid-grey.png), [near black](glass-field-2026-11-06/matrix-3-near-black.png),
  [colour blocks](glass-field-2026-11-06/matrix-4-colour-blocks.png), [fine text](glass-field-2026-11-06/matrix-5-fine-text.png),
  [gradient](glass-field-2026-11-06/matrix-6-gradient.png), [wallpaper](glass-field-2026-11-06/matrix-7-wallpaper.png),
  [wallpaper at 150 %](glass-field-2026-11-06/matrix-7-wallpaper@150.png).
- Layers of the field (glass / transmission / light / lens map): [light](glass-field-2026-11-06/views-field-light.png), [dark](glass-field-2026-11-06/views-field-dark.png).
- Motion: [Start-size opening, A scaled picture vs B live shape](glass-field-2026-11-06/open.mp4) ([strip](glass-field-2026-11-06/open-strip.png), [CSV](glass-field-2026-11-06/open.csv));
  [controls → media → connections, then a reversal mid-way](glass-field-2026-11-06/pages.mp4) ([strip](glass-field-2026-11-06/pages-strip.png), [CSV](glass-field-2026-11-06/pages.csv)).
- Numbers: [report.json](glass-field-2026-11-06/report.json).

| Check (lab, measured) | Result |
|---|---|
| Registration: field in identity mode at sub-pixel places (123.37, 77.81…) and squashed sizes, vs the background drawn directly (5 cases, 81–153 k px each, 3 px inside the rim) | max channel error **0/255** in all 5 |
| Fold: lens-only, a 1-level-per-px ramp across the left rim band, 3 surfaces × Light/Dark | field **0** reversals; repaired 0; installed classic 2 (red channel, 2 levels, panel/menu Light) |
| Wall time per Start-size frame incl. waiting for the GPU (70 runs, first 10 dropped; not a GPU profiler) | field 0.27 ms mean / 0.74 p95 static, 0.32 / 0.75 resizing every frame; classic 0.54 / 1.05 static, **12.3 / 13.1 resizing** (CPU map rebuild) |
| Page change lead card (media) | width ≥ 0.928, height ≤ 1.078 of rest, area 1.000 (video A: 0.922 / 1.080 / 0.996); max step 17 px per 1/120 s |
| Start opening | a ≤ 0.040 (0.967 × 1.034 at 200 ms), ~3 % geometric overshoot, settled by ~500 ms; area 1.000 |

What I saw in the sheets: A shows the white/coloured rims the user objected to and, over text, a rainbow smear across
the rim; B is clean but flat (little lens); C keeps a visible lens (blocks and text compress into the rim band) with no
white frame, a soft lit top-left edge, and over near-black no neon outline. Over a white page the Light look still
shows the shape (soft shadow + separation); white words on white need the Dark look (Auto picks it there) plus the
product's frost.

## Not verified yet

- In-product runtime of everything above: Start / Win+X / Desktop box opening (frame-clock driven), dock and its name
  label, Apps-launcher folders, real wallpaper/window capture, text frost with the new amounts, IME/focus/Esc/Win+D
  during the opening, hit-testing during the ≤ 4 % stretch.
- 125/200 % DPI, 120/144 Hz, multi-monitor, HDR, device loss, RDP/battery-saver/transparency-off fallbacks with the field.
- GPU time with a profiler (only wall time incl. GPU completion above).
- The user's aesthetic verdict (the deciding gate).

## How to look, and how to go back

- Lab window: `.local\ydesk\ydesk.exe --material-lab` (Tab scenes, 1–3 engines, L/D, B background, V layers, Space pages,
  O open, S slow, P pause, → step, E export). Its own folder `%LOCALAPPDATA%\YDesk\material-lab`; no mutex, hooks, dock,
  capture, or product settings/log.
- After installing, back to the old glass without reinstalling: `%LOCALAPPDATA%\YDesk\settings.ini` →
  `[glass]` `engine=classic`, then restart YDesk (classic restores the old rims, frost amounts, dock behaviour and
  composition openings). `engine=repaired` gives route B.
- The field also falls back to classic by itself if the shader cannot compile/register or a draw fails (logged
  `Glass field unavailable…` / `…the glass field failed…`).
- Binary rollback: reinstall the previous exe (sha256 `78F26E59…CBCB9ADD`, to be backed up before any install).
- The pre-change source was not snapshotted separately this round (no Git HEAD); the classic engine is still in
  `liquid_glass.h` unchanged in behaviour, and the old frost/opening values are kept behind `engine=classic`.
