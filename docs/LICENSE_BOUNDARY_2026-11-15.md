# Licence boundary — what is checked and what is not (2026-11-15)

This is an engineering inventory, not legal advice. Facts come from files in this repository and on this machine.

| Component | In the product? | Licence (source) | Consequence |
|---|---|---|---|
| `native/ydesk` (C++ shell: Dock, bar, Apps, Start, panels) | yes | project's own code | free to choose a licence |
| Liquid Glass Studio shaders ported to HLSL (`glass_studio.h`) | yes | MIT (`THIRD_PARTY_NOTICES.md`) | keep the notice |
| GLSL-Color-Functions (via Studio) | yes | MIT | keep the notice |
| `modules/control-center` (Win+A / Win+N mod) | optional shell injection | **GPL-3.0** — derived from m417z's *Windows 11 Notification Center Styler*; the upstream file's header states it (`modules/control-center/upstream/UPSTREAM.md`) | shipping this mod binary means distributing a GPL-3.0 work: its complete source, build script and licence must accompany it. Keeping it a separate optional download/module (not linked into `ydesk.exe`) keeps the GPL scope to the mod; **whether that separation is enough is a question for a lawyer**, not settled here |
| Other Windhawk mods the user runs (taskbar styler, start-menu styler, taskbar-on-top, chrome-wheel-scroll-tabs…) | not shipped by this repo | each mod's own header; the two inspected earlier declare GPL-3.0 (`docs/PRODUCTIVITY_DEPENDENCY_AUDIT_2026-11-13.md`) | YDesk only toggles them. Re-hosting them would be redistribution under their licence |
| Windhawk engine / manager | not shipped | **not verified in this inventory** | decide before any installer bundles it |
| PowerToys | not shipped now (R21 bundling was rolled back) | MIT (`PowerToys-LICENSE` kept in `.local/unification-r21-2026-11-13/`; its NOTICE lists many third-party dependencies, ~90 KB) | MIT allows redistribution with the notice, but each selected module's own dependencies must be inventoried first |
| llvm-mingw toolchain (`.tools/llvm-mingw`, build only) | no (build tool, not shipped) | LLVM licence (Apache-2.0 with LLVM exceptions) per `LICENSE.TXT` in that folder; MinGW-w64 runtime parts have their own permissive licences | the produced `ydesk.exe` statically links libc++/libunwind (`-static`): keep the LLVM/libc++ notices in a release |

## What to decide before an installer exists
1. Ship the GPL-3.0 mod at all, or replace it with an independently written implementation (the native Win+A/Win+N skin would need its own XAML-tree engine; large).
2. If shipped: separate download/module with its source offered, and a notice screen at install.
3. Add LLVM/libc++ notices to `THIRD_PARTY_NOTICES.md` for the static runtime.
4. Inventory PowerToys module dependencies before bundling any of them.
