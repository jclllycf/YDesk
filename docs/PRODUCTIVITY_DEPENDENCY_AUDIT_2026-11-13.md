# Productivity dependency audit — 2026-11-13

Read-only audit of the currently installed integration and source at the start of this work. This is an implementation inventory, not a claim that the user's requested standalone migration has shipped. No providers were stopped, installed, reconfigured or injected during this audit; no clipboard content or credentials were read.

## Answer

YDesk currently unifies tool entry points and selected shortcuts. It does **not** independently implement the browser tab wheel module, Explorer folder-size column, or the selected PowerToys suite. Closing a provider's settings window is different from stopping its runtime. Existing extensions or injected modules can remain loaded after a GUI closes; that does not make them YDesk implementations.

| Feature | Actual implementation | Live state | Independent of provider? |
|---|---|---|---|
| Browser wheel over tab strip | Existing Windhawk `chrome-wheel-scroll-tabs` 1.3.1; YDesk changes its enabled flag | `Disabled=0`; corresponding DLL found in Chrome processes | No. YDesk has no tab-strip wheel engine in the audited source. |
| Folder sizes in Explorer details | Existing Windhawk `explorer-details-better-file-sizes` 1.6 | `Disabled=1`; no corresponding DLL found in the two Explorer processes inspected | No, and this module is currently disabled. Its saved calculation mode is `everything`, which also uses an Everything runtime/index. |
| Win+V / Advanced Paste | YDesk launches a short-lived helper, which signals PowerToys' named event or starts installed `PowerToys.exe` | PowerToys and AdvancedPaste processes running | No. If PowerToys exits, YDesk can relaunch it when invoked; this is still a dependency. |
| Text Extractor / other action tools | Same event-based PowerToys adapter | Text Extractor process running; tool configured enabled | No. YDesk fixed taskbar-bridge compatibility, but does not contain an OCR selection/recognition implementation. |
| File tools / provider configuration | Settings-page links; Explorer extensions continue to provide file actions | Several file modules enabled in PowerToys | No. Some registered shell extensions may work without the main PowerToys window/process, but still load provider binaries. |
| Dock, Apps, YDesk status bar and own menus | YDesk native code | Separate from the above adapters | These own surfaces are native. Do not extend this statement to all Windows-owned panels: enabled Windhawk UI adapters remain installed. |

## Evidence and current selection

`native/ydesk/src/productivity_tools.h` contains the complete adapter contract:

- `kProductivityTools` lists fixed tool IDs, provider settings pages and activation events.
- `RunProductivityTool` first opens the event, then discovers the registered PowerToys installation and starts `PowerToys.exe` if needed. Settings requests use `--open-settings=<page>`.
- `kWheelModKey`, `BrowserWheelState` and `SetBrowserWheelEnabled` directly reference `HKLM\Software\Windhawk\Engine\Mods\chrome-wheel-scroll-tabs`.
- `native/ydesk/src/main.cpp` routes Win+V to `advanced-paste` when productivity is enabled, and invokes `startup` to ensure PowerToys is running.
- A targeted source search found no native YDesk folder-size engine or Explorer size-column adapter. Earlier historical native-skin scripts mention the external mod; that is not an implementation.

The user-provided `C:\Users\JCLXJ\Downloads\toys` directory currently contains **31 PNG screenshots**, not an implementation package. The earlier extracted text is preserved in `.local/productivity-r7-2026-11-12/research/toys-ocr.txt`; the existing scope and compatibility fix are recorded in `docs/PRODUCTIVITY_R7_2026-11-12.md`.

Installed provider version verified from `D:\AI\Apps\PowerToys\PowerToys.exe`: **0.102.3101.0**. Current general settings were read from `%LOCALAPPDATA%\Microsoft\PowerToys\settings.json`, extracting only enabled flags and runtime settings. Enabled entries:

| Group | Currently enabled PowerToys entries |
|---|---|
| Text / color | AdvancedPaste, ColorPicker, QuickAccent, TextExtractor |
| Window / mouse | AlwaysOnTop, CropAndLock, FindMyMouse, GrabAndMove, Measure Tool, MouseHighlighter |
| File | File Explorer, File Explorer Preview, File Locksmith, Image Resizer, NewPlus, Peek, PowerRename |
| System | Awake, CmdPal, EnvironmentVariables, RegistryPreview, Shortcut Guide |

`CmdNotFound` has a YDesk menu entry but is currently **disabled** in PowerToys. Other disabled entries were left unchanged. A screenshot's navigation sidebar is not evidence that every module displayed there was selected.

**Freshness correction:** QuickAccent is now enabled and its process is running. The older R7 note saying its general switch was off is no longer current. Its existing game-mode exclusion and Terraria/tModLoader exclusions are still present. GrabAndMove still has `shouldAbsorbAlt=false`, game-mode exclusion, and the existing game process exclusions. This audit did not change either file.

The folder-size mod's saved `calculateFolderSizes=everything` and `disableKbOnlySizes=1` were read separately from its disabled flag. An Everything process was present; its size-index configuration was not inspected, so readiness of that optional backend is **unverified**.

## What genuine standalone support requires

The following are implementation options, not completed behavior:

1. **Browser tab wheel:** a YDesk-owned input adapter could recognize an allowed foreground browser and its actual tab strip using accessibility, then select the adjacent tab. This needs robust hit testing for DPI, vertical tabs, fullscreen and browser versions; fail open for webpage scrolls and unidentified controls. Merely measuring a fixed number of pixels from a window's top is insufficient. Reusing the existing injected module would still require its loader or an explicit replacement loader and compatibility maintenance.
2. **Folder size:** a cancellable background scanner and cache can show sizes in YDesk-owned file views without Windhawk or Everything. This is distinct from filling the native Explorer details column. That latter requirement needs a separately validated Explorer adapter and Windows-version coverage; it must not be represented as satisfied by a standalone YDesk scan panel. Avoid full-disk rescans at startup; skip reparse-point loops, surface access-denied/partial results, and limit I/O.
3. **PowerToys-like tools:** migrate in bounded groups. Native YDesk modules for window pinning, awake, screen color selection, mouse overlays, screenshot/OCR selection and clipboard formatting can each be built against Windows facilities. Full parity also requires their settings, shortcuts, exclusions, errors, accessibility and cleanup. File tools need Explorer integration and transactional file handling; Command Palette/Peek/preview formats have a larger runtime and extension surface. None of these are replaced simply by skinning the settings launcher.
4. **Unified settings UI:** build a YDesk jelly-styled settings host with native settings and clear per-tool status (`Built in`, `Requires PowerToys`, `Requires Windhawk`, `Unavailable`). Native values can apply immediately. Provider-backed tools must retain truthful dependency labels and settings links until their equivalent implementations are tested. Do not silently re-enable QuickAccent, start extra providers, or rewrite the user's provider preferences merely to populate the new UI.
5. **Acceptance for independence:** verify in a clean test environment with provider runtimes and extensions absent, then test user-visible behavior and resource use. Killing a UI window or seeing an IPC success code is not a sufficient independence test. Preserve the current provider-backed fallback until standalone candidates pass these tests.

## Licensing and packaging facts

- PowerToys' repository license is MIT and includes retention of its copyright and permission notice. A selected-component redistribution must inventory that component's own third-party/runtime dependencies; the top-level license alone does not inventory every dependency or asset. [Official PowerToys license](https://github.com/microsoft/PowerToys/blob/main/LICENSE).
- Both installed Windhawk source headers declare GPL-3.0. Moving their code into a differently named YDesk component does not remove the declared license. This audit copies no implementation. A release should explicitly choose a compatible redistribution plan or an independently authored implementation before source reuse. [Browser module author source](https://github.com/ramensoftware/windhawk-mods/blob/main/mods/chrome-wheel-scroll-tabs.wh.cpp), [folder-size module author source](https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp).
- The folder-size module's own README documents both Everything-based size lookup and slower manual calculation. Its saved Everything mode is an additional dependency, not an intrinsic Windows size index. [Folder-size module README/source](https://github.com/ramensoftware/windhawk-mods/blob/main/mods/explorer-details-better-file-sizes.wh.cpp).

This audit intentionally made no claim that closing Windhawk or PowerToys had been tested live; disrupting their runtimes would also affect other currently active integrations.
