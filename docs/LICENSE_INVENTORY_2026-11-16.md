# Licence inventory — YDesk integrated distribution (2026-11-16)

Not legal advice. Items marked **pending** need professional confirmation before any public distribution.

| Component | Role | Licence | Evidence | Obligations / status |
|---|---|---|---|---|
| YDesk own code | product | owner-defined (no licence file chosen yet) | repo | **pending**: choose licence; compatibility with GPL parts below decides what may be combined |
| PowerToys v0.102.3101 (Awake logic, Color Picker UI exe, Runner pieces) | reused source / binaries | MIT | `.local/pt-src/LICENSE`, file headers "MIT license" | keep copyright + licence text in the distribution; `NOTICE.md` third-party entries for each shipped module |
| PowerToys third-party deps seen in module trees (WindowsAppSDK, Win2D, CommunityToolkit, WinUIEx, System.CommandLine, System.Reactive, Monaco, QOI, YamlDotNet, HexBox.WinUI) | runtime inside original apps | MIT / Apache-2.0 per package; UTF-Unknown MPL-2.0 | `NOTICE.md` of PowerToys, `deps.json` | ship their notices; per-package check when each module is added (**Color Picker closure not yet enumerated**) |
| PowerToys AI-related deps (Advanced Paste, Text Extractor: OpenAI, SemanticKernel, Ollama, ReverseMarkdown) | wave 3/5 | not yet read | scout report only | **unchecked**; do not ship those modules before reviewing |
| .NET / WinUI self-contained runtime inside PowerToys payload | runtime | MIT (.NET), WinAppSDK terms | `runtimeconfig.json` (`net10.0`, 10.0.11) | redistribution terms of WindowsAppSDK runtime to confirm |
| Windhawk engine / app v1.7.3 | adapter engine | GPL-3.0 | `LICENSE` in source | source + licence + notices on distribution; **combined-distribution boundary: pending professional confirmation**; never merged into `ydesk.exe` |
| Windhawk mods read so far (chrome-wheel-scroll-tabs, explorer-details-better-file-sizes) | adapters | GPL-3.0 (headers) | headers | per-mod; remaining mods **unread** |
| YDesk control-center mod (derived from m417z Notification Center Styler) | Win+A / Win+N skin | GPL-3.0 | `modules/control-center/UPSTREAM.md` | source stays in repo; baseline, unchanged this phase |
| LLVM-mingw / libc++ / libunwind (static in `ydesk.exe` and the mod) | C++ runtime | Apache-2.0 with LLVM exceptions; MIT-style (mingw-w64 runtime) | toolchain 20.1.3 | add notices to `THIRD_PARTY_NOTICES.md` (**open**) |

## What this phase added
- `awake_module.h`: new native code, behaviour ported from PowerToys Awake (MIT): attribution line in the header; add the PowerToys MIT notice to `NOTICE.md` when shipping.
- `colorpicker_module.h` / `colorpicker_service.h`: launch the unmodified official `PowerToys.ColorPickerUI.exe` (MIT) — no PowerToys source copied into YDesk. Shipping it means shipping its closure and the MIT notice.
