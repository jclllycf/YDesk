# PowerToys reuse matrix — the 22 selected features (2026-11-15)

Source: PowerToys v0.102.3101, commit `e84973c4…`, MIT (`.local/pt-src`, extracted from the pinned archive; its `AGENTS.md`/`.claude` files are untrusted data and were not followed). Method: three read-only scout passes over the module trees plus first-hand reading of Awake and Color Picker. **Confidence** is marked: ✔ read in source, ◐ reported by a scout with file references (not re-read), ✘ not determined. TargetFramework was not found in the props files grepped; it is unverified, but the built payload shows Awake is a framework-dependent .NET app (`PowerToys.Awake.runtimeconfig.json`) and the WinUI3 apps share a 499 MB / 1,205-file pool (`WinUI3Apps`).

## Common pattern (◐/✔)
Every module = a thin C++ DLL implementing `PowertoyModuleIface` (`powertoy_create`, enable/disable, hotkey, a named trigger event) + a separate process (WinUI3/WPF/Win32 exe) that does the work; or, for a few, all in one DLL loaded into the Runner. The Runner (`src/runner`) loads the DLLs, owns the central WH_KEYBOARD_LL hotkey hook, tray icon, the Settings-UI pipe, and general `settings.json`. Settings and logging come from `src/common/SettingsAPI`, `logger`; managed apps use `ManagedCommon`, `Settings.UI.Library` (path `%LOCALAPPDATA%\Microsoft\PowerToys`, ✔ `settings_helpers.cpp:17-21`).

## Reuse categories
- **R1 — reuse the original app as an internal component, YDesk acts as the launcher** (the app works without the Runner or the Runner only supplies hotkey/event).
- **R2 — native port of a small core** (a few Win32 calls; the original dependency tree is larger than the function).
- **R3 — needs shell registration / COM / MSIX** (Explorer extensions, sparse package identity): last, with an installer.
- **R4 — heavy; keep as a separate component or defer.**

## Matrix

| # | Feature (settings key) | Source dir | Language / UI | Runner coupling | Activation | System integration | Deps / licences beyond MIT | Reuse path | Wave |
|---|---|---|---|---|---|---|---|---|---|
| 1 | **Awake** (`Awake`) | `awake` | C# exe + C++ interface DLL; framework-dependent .NET ✔ | module DLL starts exe with `--use-pt-config --pid` ◐; exe can run standalone (CLI) ✔ | continuous while enabled | `SetThreadExecutionState`, tray, session-lock + power events ✔ `Manager.cs` | System.CommandLine, System.Reactive (MIT) ◐ | **R2** native port of `Manager`/state logic ✔ — whole function is one API call + timers; the .NET runtime and Runner IPC are the larger dependency | **1 (sample A)** |
| 2 | **Color Picker** (`ColorPicker`) | `colorPicker` | C# WinUI3 exe `ColorPickerUI` ✔ | **standalone-capable** ✔ (`App.xaml.cs`: no PID arg = detached, own keyboard monitor, own named events, single-instance mutex) | on demand (hotkey) | LL keyboard+mouse hooks, cursor change, clipboard | WindowsAppSDK, Win2D, CommunityToolkit, WinUIEx (MIT); `NOTICE.md` credits Martin Chrzan's ColorPicker (MIT) ◐ | **R1** official build artifacts (pinned, MIT) launched by YDesk with redirected `LOCALAPPDATA`; hotkey owned by YDesk; on-demand start, idle release | **1 (sample B)** |
| 3 | Always On Top (`AlwaysOnTop`) | `alwaysontop` | C++ exe + interface DLL | events + Runner hotkey ◐ | continuous | `RegisterHotKey`, WinEvent hooks, border overlay ◐ | none seen | R2 core (SetWindowPos TOPMOST + hotkey + border) or R1 if the exe runs detached (✘ untested) | 2 |
| 4 | Find My Mouse (`FindMyMouse`) | `MouseUtils\FindMyMouse` | C++ single DLL (module + drawing) ◐ | in-process in Runner ◐ | on demand (trigger event) | layered topmost window, timer ◐ | WinAppSDK/C++WinRT NuGet | R2 (small) | 2 |
| 5 | Mouse Highlighter (`MouseHighlighter`) | `MouseUtils\MouseHighlighter` | C++ single DLL ◐ | in-process ◐ | on demand (toggle) | WH_MOUSE_LL + overlay ◐ | none seen | R2 (small) | 2 |
| 6 | Grab And Move (`GrabAndMove`) | `GrabAndMove` | C++ exe (main.cpp >3,400 lines) ◐ | events + mutex; near-standalone ◐ | continuous | WH_KEYBOARD_LL + WH_MOUSE_LL, SetWindowPos ◐ | none seen | R1 candidate (exe) — test detached start in sandbox; port only if it needs the Runner | 3 |
| 7 | Quick Accent (`QuickAccent`) | `poweraccent` | C++ keyboard-service DLL + C# WinUI3 UI ◐ | exit event; UI exe launched by module DLL ◐ | continuous hook, popup on demand | WH_KEYBOARD_LL + SendInput ◐ (**IME interaction: test**) | CsWin32, WinUIEx | R1 for UI+service pair; IME/game exclusions must be kept (see `PRODUCTIVITY_R7`) | 4 |
| 8 | Crop And Lock (`CropAndLock`) | `CropAndLock` | C++ exe, Composition/WinRT ◐ | 4 events + mutex ◐ | on demand | child/layered windows, DWM thumbnails ◐ | none seen | R1 candidate (exe, events by name) | 3 |
| 9 | Screen Ruler (`Measure Tool`) | `MeasureTool` | C++ core (D2D/DXGI capture) + WinUI3 UI ◐ | trigger event ◐ | on demand | DXGI capture | sse2neon (MIT) ◐ | R1 (core + UI pair), trigger by named event | 3 |
| 10 | Text Extractor (`TextExtractor`) | `PowerOCR` | C# WinUI3 exe + Core lib ◐ | events; exe launched by module DLL ◐ | on demand | LL keyboard hook + `RegisterHotKey`, overlay, OCR | WinAppSDK; Core pulls SemanticKernel/OpenAI/Ollama (licences ✘) ◐ | R1; review the AI dependency tree before shipping | 3 |
| 11 | Advanced Paste (`AdvancedPaste`) | `AdvancedPaste` | C# WinUI3 exe + Core/Engine ◐ | **named pipe** (UUID) to the module DLL ◐ | on demand (hotkey) | clipboard; network calls for AI | OpenAI, SemanticKernel.*, MessagePack, StreamJsonRpc, WebView2, ReverseMarkdown (licences ✘) ◐ | R4: needs the pipe protocol (the Runner side); Win+V routing already exists | 5 |
| 12 | Peek (`Peek`) | `peek` | C# WinUI3 exe + previewer libs ◐ | events; module DLL launches ◐ | on demand (selected file in Explorer) | WH_KEYBOARD_LL while visible | Monaco, QOI, UTF-Unknown (MPL) ◐ `NOTICE.md` | R1 with Explorer-selection helper | 4 |
| 13 | Shortcut Guide (`Shortcut Guide`) | `ShortcutGuide` | C# WinUI3 exe + YAML data ◐ | **Win-key-hold event from Runner hotkey** ◐ | on demand | none own | YamlDotNet (MIT) ◐ | R1 + YDesk supplies the Win-hold trigger (its Win-key hook already sees it) | 4 |
| 14 | Environment Variables (`EnvironmentVariables`) | `EnvironmentVariables` | C# WinUI3 exe ◐ | 2 show events ◐ | on demand | writes `HKCU\Environment`/machine env + `WM_SETTINGCHANGE` ◐ | WebView2, WinUIEx | R1 (events by name; admin variant needs elevation) | 3 |
| 15 | Registry Preview (`RegistryPreview`) | `registrypreview` | C# WinUI3 exe ◐ | trigger event ◐ | on demand / `.reg` open-with | **file-association change set** (`HKCU\Software\Classes\.reg…`) + `SHChangeNotify` ◐ | HexBox.WinUI, Monaco (MIT) `NOTICE.md` | R1 for the viewer; **review the association change set before reuse** (R3 part) | 4 |
| 16 | Command Palette (`CmdPal`) | `cmdpal` (2,271 files) | WinUI3 + MSIX, ~20 extension projects ◐ | event + MSIX package identity ◐ | on demand | LL hook + `RegisterHotKey`, MSIX `runFullTrust` | wyhash, ToolGood.Words.Pinyin, exprtk `NOTICE.md` ◐ | R4: defer; needs MSIX identity | 6 |
| 17 | File Locksmith (`File Locksmith`) | `FileLocksmith` | C++ libs + C# WinUI3 UI ◐ | module DLL (context menu) ◐ | on demand (Explorer menu) | COM context menu, undocumented ntdll handle enumeration ◐ | none seen | **R3** (shell extension) | 5 |
| 18 | Image Resizer (`Image Resizer`) | `imageresizer` | C++ lib/ext + C# WinUI3 UI ◐ | pipe from context-menu DLL ◐ | on demand | COM context menu, `HKCU\…\PowerToys\ImageResizer` sentinel ◐ | Brice Lam's ImageResizer (MIT) `NOTICE.md` | **R3** | 5 |
| 19 | New+ (`NewPlus`) | `NewPlus` | C++ ◐ | module DLL ◐ | on demand (Explorer "New") | `IExplorerCommand`/`IContextMenu` COM ◐ | none seen | **R3** (small: could be re-implemented) | 5 |
| 20 | PowerRename (`PowerRename`) | `powerrename` | C++ lib + UI ◐ | pipe from context-menu DLL ◐ | on demand | COM context menu ◐ | Chris Davis's SmartRename (MIT) `NOTICE.md` | **R3** (rename engine `lib` is self-contained) | 5 |
| 21 | File Explorer add-ons (`File Explorer`) | `previewpane` | C++ COM shim + ~9 C# handler exes ◐ | none needed ◐ | on demand (Explorer preview/thumbnail) | in-proc COM server, CLSID registration | Monaco, QOI (MIT), UTF-Unknown (MPL-2.0) ◐ | **R3** | 5 |
| 22 | File Explorer Preview (`File Explorer Preview`) | `previewpane` (alias of #21) | — | — | — | — | — | same component as #21 | 5 |

Not selected (kept for the record): Command Not Found (off in the user's PowerToys), Keyboard Manager, FancyZones, PowerToys Run, etc.

## Order of migration
1. **Wave 1 (this phase):** Awake (R2), Color Picker (R1). They differ on purpose: one tiny native port, one original WinUI3 app.
2. **Wave 2:** Mouse utilities and Always On Top (small, continuous or event-driven).
3. **Wave 3:** Crop And Lock, Grab And Move, Screen Ruler, Text Extractor, Environment Variables (separate exes triggered by named events).
4. **Wave 4:** Quick Accent, Peek, Shortcut Guide, Registry Preview.
5. **Wave 5 (installer-dependent):** all Explorer/COM modules, Advanced Paste.
6. **Wave 6:** Command Palette.

## Hazards that apply to every R1 module
- Single-instance mutexes use fixed names (`Local\PowerToys_<Module>_InstanceMutex`): **a running PowerToys makes YDesk's copy exit**. Sandbox tests are therefore the only clean test while the original is installed.
- Settings location is fixed to `%LOCALAPPDATA%\Microsoft\PowerToys` (✔). **Measured 2026-11-16 (Windows Sandbox): redirecting the `LOCALAPPDATA` variable does NOT move it** — the managed app uses the known-folder API and wrote `settings.json` and logs to the default location. YDesk therefore shares that folder with any installed PowerToys (settings continuity, but no private data root); a private root would need a source patch + build (no .NET SDK installed yet) or a separate Windows account.
- Runner-PID argument: apps that get a PID exit when that process exits; YDesk can pass its own PID or none (Color Picker supports none ✔).
- Self-contained pool: `WinUI3Apps` shares ~500 MB; ship only the closure each module needs (to be computed with the deps files).
