# Owned module runtime groundwork — R18, 2026-11-13

The requested end state is one YDesk installer, settings surface and lifecycle, with internal helper processes where needed and no separate Windhawk or PowerToys installation. This checkpoint delivers an executable inspection host, an owned lifecycle fixture, a selected-component catalog and a reproducible staging/validation pipeline. It does **not** deliver independent feature parity or an executable migrated PowerToys component. Production provider processes, configuration, registrations and binaries were not changed.

## Delivered and verified

All new implementation is under `scripts/Native/Modules/`; generated evidence stays in `.local/modules-r18-2026-11-13/`.

| Artifact | Purpose / observed result |
|---|---|
| `runtime-catalog.json` | 22 enabled PowerToys selection keys mapped to installed entry modules/resources; factory, enable and release gates closed. “File Explorer Preview” is a selection alias of the same preview module, not an additional DLL. |
| `Get-OwnedRuntimeInventory.ps1` | Read-only file/version/hash, static PE imports/exports, managed runtime and MSIX manifest inventory; 22 selected keys and five enabled Windhawk mods observed. Does not copy settings or execute providers. |
| `PeMetadata.ps1` | Bounds-checked static PE32/PE32+ metadata and import/delay-import/export parsing, plus workspace-only output resolution. |
| `New-ModuleStage.ps1` | Checks audited provider version and selected file hashes, resolves and hashes direct/delay-import dependencies, copies payload plus installed license/notices into a new workspace stage, and verifies copied hashes. Rejects unresolved static dependencies and non-x64 payloads. |
| `Test-ModuleStage.ps1` | Revalidates payload/notices, confinement and execution gates; rejects release use while runtime closure is incomplete. |
| `module_host.cpp` | Actual provider DLL can be mapped and its factory export inspected without running DllMain, resolving imports or invoking the factory. Executable lifecycle mode accepts only the marked YDesk fixture. |
| `module_metadata_abi.h`, `module_fixture.cpp` | YDesk-authored narrow metadata/lifecycle contract and fixture. Factory/create → metadata/config read → disabled-state check → destroy → unload passed; zero enable calls and zero settings writes. This is not proof of full stock C++ ABI compatibility. |
| `Build-ModuleHost.ps1`, `Test-ModulePackaging.ps1` | Builds using the existing LLVM-mingw toolchain; nine packaging/lifecycle/negative tests passed. |

The actual staged component is `FindMyMouse`, from installed PowerToys FileVersion `0.102.3101.0`: DLL, PRI resource, `License.rtf` and `Notice.md` (4 files, 882,482 bytes, excluding generated manifest). Its `powertoy_create` export was verified from the staged path without executing provider code. Static imports resolve to Windows/API-set prerequisites. WinRT/WinUI activation and other dynamic dependencies remain an explicit incomplete-runtime gate.

| Built/staged artifact | SHA-256 |
|---|---|
| `host/ydesk-module-host.exe` | `BB3D4140E05C17DCD11E10D09D113FFA428AA15169FE534A6ACB4A58C7396C83` |
| `host/ydesk-module-fixture.dll` | `C9610DCE10D443B4D927F5FCAFDD3872C7E087951A3887740BEE7C3A4AD6C9B9` |
| `stage/find-mouse/PowerToys.FindMyMouse.dll` | `89EA8475EC6A9BEAA1CF1C6C0C4DCDAD4ECA2226654E5A316362A38E57477019` |

Reproduction commands from the project root (stage/test output directories must be new):

```powershell
& scripts/Native/Modules/Get-OwnedRuntimeInventory.ps1 -PowerToysRoot 'D:\AI\Apps\PowerToys'
& scripts/Native/Modules/Build-ModuleHost.ps1
& scripts/Native/Modules/New-ModuleStage.ps1 `
  -Inventory '.local/modules-r18-2026-11-13/inventory/runtime-inventory.json' `
  -ModuleId find-mouse -OutputDirectory '.local/modules-r18-2026-11-13/stage/find-mouse'
& scripts/Native/Modules/Test-ModuleStage.ps1 `
  -Directory '.local/modules-r18-2026-11-13/stage/find-mouse' `
  -HostExecutable '.local/modules-r18-2026-11-13/host/ydesk-module-host.exe'
& scripts/Native/Modules/Test-ModulePackaging.ps1 `
  -TestDirectory '.local/modules-r18-2026-11-13/tests/packaging-final'
```

Test evidence: `tests/packaging-final/test-results.json` records valid stage mapping, release refusal, stock factory refusal, owned lifecycle, malformed PE rejection, outside-workspace output rejection, overwrite refusal, payload tampering rejection and manifest traversal rejection: **9 passed, 0 failed**. These are packaging/host checks, not migrated tool behavior or human visual acceptance.

## Why executable provider loading is still gated

The installed modules expose [`powertoy_create` and a C++ virtual interface](https://github.com/microsoft/PowerToys/blob/main/src/modules/interface/powertoy_module_interface.h). A disabled module is not necessarily side-effect free: FindMyMouse and MouseHighlighter constructors initialize logs and read settings. The [settings helper](https://github.com/microsoft/PowerToys/blob/main/src/common/SettingsAPI/settings_helpers.cpp) resolves Windows Known Folders and appends `Microsoft\PowerToys`; changing `LOCALAPPDATA` alone does not isolate it. The [logger helper](https://github.com/microsoft/PowerToys/blob/main/src/common/utils/logger_helper.h) also prunes old-version log folders. Calling a stock factory could therefore touch production even without `enable()`.

Other collision examples are fixed [native/managed named events and shared paths](https://github.com/microsoft/PowerToys/blob/main/src/common/interop/shared_constants.h), OCR's provider helper path and parent PID, and Command Palette teardown that can locate processes by the stock helper name. No stock factory was called. The inspection path uses the documented nonexecuting [`LoadLibraryExW` image-resource/data-file flags](https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-loadlibraryexw), not `DONT_RESOLVE_DLL_REFERENCES`.

The owned fixture implements only the first metadata/lifecycle virtual slots required by this test. A production host must use the exact pinned upstream interface, compatible compiler ABI and full module event contract; the fixture does not establish compatibility between LLVM-mingw and Microsoft's installed C++ binaries.

## Scope and runtime implications

The selected PowerToys keys are: AdvancedPaste, AlwaysOnTop, Awake, CmdPal, ColorPicker, CropAndLock, EnvironmentVariables, File Explorer, File Explorer Preview, File Locksmith, FindMyMouse, GrabAndMove, Image Resizer, Measure Tool, MouseHighlighter, NewPlus, Peek, PowerRename, QuickAccent, RegistryPreview, Shortcut Guide and TextExtractor. `C:\Users\JCLXJ\Downloads\toys` contains selection screenshots, not an extractable implementation.

Installed managed payloads include `net10.0` runtime configurations, with self-contained .NET `10.0.11` components in several helpers. Their full managed/native/WinUI resources must be staged and tested; static DLL imports alone cannot prove this closure. Explorer context-menu packages identify themselves as `Microsoft.PowerToys.FileLocksmithContextMenu`, `Microsoft.PowerToys.ImageResizerContextMenu`, `Microsoft.PowerToys.NewPlusContextMenu` and `Microsoft.PowerToys.PowerRenameContextMenu`, version `0.102.3101.0`. YDesk will need its own registrations/identities and an uninstall path, not just copies of their MSIX files. No package was installed or registered here.

The enabled Windhawk scope is broader than the two requested utility effects: `chrome-wheel-scroll-tabs` 1.3.1, `local@ydesk-control-center` 0.3.0, `taskbar-on-top` 1.3, `windows-11-start-menu-styler` 1.7 and `windows-11-taskbar-styler` 1.10. Requested `explorer-details-better-file-sizes` 1.6 is installed but disabled; its saved calculation mode is `everything`, introducing an additional runtime/index dependency. Each of these six module DLLs imports `windhawk.dll` and `libc++.whl`. The installed engine is 1.7.3 with global provider storage/registry paths. None was staged or injected by this checkpoint.

The folder-size requirement is the **native Explorer details column**. A separate YDesk file-size viewer does not meet that requirement. The tab-wheel requirement is switching tabs while the pointer is over the browser tab strip, not scrolling webpage content.

PowerToys is [MIT-licensed](https://github.com/microsoft/PowerToys/blob/main/LICENSE); its installed notices include component dependencies with their own terms. Both installed notices are preserved in the inspection stage. [Windhawk](https://github.com/ramensoftware/windhawk/blob/main/LICENSE) and the audited selected module source headers declare GPLv3. Shipping an internal helper does not by itself settle GPL scope or corresponding-source duties. Review the exact redistributed component closure and source version before release. The subsequent authorized migration fetched pinned PowerToys source into a workspace-only build checkout with its MIT license preserved; it has not been merged into the production YDesk executable.

## Concrete source-rebuild path

1. The official release now maps the installed version to tag `v0.102.3101`, commit `e84973c4f3724eeedd34d836559dac32734c3e22`; this is recorded in `scripts/Native/Modules/find-mouse-source-lock.json`. Check out that exact commit and archive the applicable licenses/build graph. The older abbreviated `v0.102.1` tag attempt was not a valid match.
2. Start with FindMyMouse as one native module: rebuild its constructor/settings/logger paths under a YDesk-owned module data root; inspect its WinUI/WinRT composition dependencies and host dispatcher requirements. Keep the production provider running unchanged during isolated tests.
3. Replace provider settings roots in both native helpers and managed settings libraries. Namespace named events, pipes, mutexes, window classes and package identities under YDesk; preserve per-module user settings through an explicit import step rather than reusing provider storage.
4. Give internal helper executables distinct names and retain owned process handles/job ownership. Teardown must never discover or terminate production PowerToys helpers by image name. YDesk should load only the selected module set and dispatch its required hotkeys/events through the pinned interface.
5. Stage the exact .NET/Windows App SDK/WinUI/resource/plugin closure and its notices per component. Use YDesk-specific COM/MSIX identities for shell integrations, with verified unregister/rollback behavior. The current stager is intentionally an inspection foundation, not a complete installer.
6. For browser tab-wheel and Explorer column integration, choose an owned, narrowly scoped adapter/runtime with explicit process filters and lifecycle. Reusing Windhawk's GPL engine requires an owned storage/IPC namespace and compliant distribution; reproducing only the browser wheel or a separate file browser does not migrate all currently active shell styling.

The original toolchain was LLVM-mingw 20.1.3 supplied by the installed Windhawk compiler. It built the owned host and fixture; those binaries do not have a Windhawk runtime dependency. The user then authorized the narrower first-module toolchain installation: VS2022 Build Tools `17.14.37906.3`, MSBuild `17.14.60.43110`, MSVC `19.44.35230.0`, SDK 26100, ATL, NuGet and vcpkg are now installed and verified, with exit code 0 and no reboot required. Pinned upstream source is available at `.local/modules-r18-2026-11-13/source/PowerToys`. Module isolation and build acceptance remain separate from installing the toolchain; see `docs/FIND_MY_MOUSE_REBUILD_PREREQUISITES_2026-11-13.md` and the installer evidence folder for exact scope.

## Acceptance before enabling the owned runtime

Validate the rebuilt module first in isolation, then on a clean Windows environment with no PowerToys/Windhawk installation: real feature behavior, shortcuts and game exclusions, multiple monitors/DPI, correct start/stop with YDesk, no writes or IPC into original provider namespaces, bounded idle usage and complete uninstall/rollback. Preserve the current R16/R17 production baseline until the isolated runtime passes. Current production tool entries must keep their external-provider dependency labels; this checkpoint does not justify changing those labels to “native” or “independent.”
