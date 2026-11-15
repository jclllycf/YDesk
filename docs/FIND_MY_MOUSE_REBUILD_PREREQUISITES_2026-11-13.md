# FindMyMouse isolated source rebuild: prerequisite proposal

The user subsequently authorized the proposed tool installation and independent-module migration. The six-component configuration below was installed on 2026-11-13: Visual Studio Build Tools 2022 `17.14.37906.3` (17.14.45), MSBuild `17.14.60.43110`, MSVC `19.44.35230.0`, SDK 26100 and vcpkg. Bootstrapper exit code was **0**; `vswhere` reports complete, launchable and no reboot required. No reboot was performed. The installation proposal below is retained for reproducibility; module compilation/behavior acceptance remains separate.

Evidence is under `.local/modules-r18-2026-11-13/installers/`: Microsoft Authenticode verification, exact install arguments, result and `toolchain-verification.json`. The signed bootstrapper SHA-256 is `8AAF70D164808D313EE6226AF5D1E3B2DB43C60BE551BFEB2B70CE139D792C37`. The source checkout is `.local/modules-r18-2026-11-13/source/PowerToys`, with HEAD verified against the commit below. Existing provider configuration and runtime were not modified.

## Exact source and smallest initial target

The official [PowerToys release v0.102.3101.0](https://github.com/microsoft/PowerToys/releases/tag/v0.102.3101) identifies tag `v0.102.3101`, commit [`e84973c4f3724eeedd34d836559dac32734c3e22`](https://github.com/microsoft/PowerToys/commit/e84973c4f3724eeedd34d836559dac32734c3e22), matching the installed FileVersion. The source lock and dependency versions are recorded in `scripts/Native/Modules/find-mouse-source-lock.json`.

Build only `src/modules/MouseUtils/FindMyMouse/FindMyMouse.vcxproj` first, plus its logger, SettingsAPI and version static-library references. The [pinned project](https://github.com/microsoft/PowerToys/blob/v0.102.3101/src/modules/MouseUtils/FindMyMouse/FindMyMouse.vcxproj) is C++, with generated C++/WinRT headers and Windows App SDK packages. [Pinned build properties](https://github.com/microsoft/PowerToys/blob/v0.102.3101/Cpp.Build.props) target SDK `10.0.26100.0`, v143 for VS2022 or v145 for VS2026. The three direct package versions are C++/WinRT `2.0.250303.1`, Windows App SDK `2.2.0` and Foundation `2.1.0`. This is a substantially smaller initial target than all 22 selections.

## Executed installation scope

Candidate minimum: **Visual Studio 2022 Build Tools**, x64/x86 C++ build tools, SDK 26100, ATL, NuGet build tasks and vcpkg. The exact installed component list is `scripts/Native/Modules/find-mouse-buildtools.vsconfig`. Component IDs come from Microsoft's [Build Tools component directory](https://learn.microsoft.com/en-us/visualstudio/install/workload-component-id-vs-build-tools?view=vs-2022). The VS2022 bootstrapper linked on Microsoft's [installer command-line page](https://learn.microsoft.com/en-us/visualstudio/install/use-command-line-parameters-to-install-visual-studio?view=vs-2022) was downloaded and its valid Microsoft signature verified. Equivalent arguments from the project root were:

```powershell
# Reference command: already executed through Start-Process -WindowStyle Hidden.
& .local/modules-r18-2026-11-13/installers/vs_buildtools.exe `
  --passive --wait --norestart `
  --installPath 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools' `
  --config (Join-Path $PWD 'scripts\Native\Modules\find-mouse-buildtools.vsconfig')
```

This candidate minimum is inferred from the isolated native project closure; it has **not** been proven sufficient by a build. Its first restore/build will establish whether any additional MSBuild/WinUI tooling is needed. The full upstream `.vsconfig` additionally selects managed desktop/UWP/WinUI support and ARM64 components; importing it blindly would install beyond this first x64 module. No machine-wide long-path, Developer Mode or provider settings changes are included in the proposal. Installer download size/disk usage must be read from the actual selected workload manifest, not guessed.

The pinned source is now in a workspace-only checkout. Restore both PackageReference and legacy `packages.config` dependencies, and build with the installed MSBuild. `scripts/Native/Modules/Build-OwnedFindMyMouse.ps1` provides workspace-local NuGet/vcpkg caches and a native-only spdlog manifest. The source must have the reviewed isolation patch before a full build. Basic equivalent invocation from that checkout is:

```powershell
$moduleProject = 'src\modules\MouseUtils\FindMyMouse\FindMyMouse.vcxproj'
& 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe' `
  $moduleProject /restore /m /p:Configuration=Release /p:Platform=x64 `
  /p:RestorePackagesConfig=true /p:BuildTests=false /p:SkipCppCodeAnalysis=true `
  /p:SolutionDir="$PWD\"
```

The pinned SettingsAPI/logger projects still import legacy C++/WinRT/WIL packages from the checkout's `packages` directory; restore must actually populate those paths. In particular, SettingsAPI requires WIL `1.0.260126.7` targets in its project but its pinned `packages.config` lists only C++/WinRT: make that dependency explicit in the owned build before restore rather than assuming the sample command alone is sufficient. Check restored dependency versions and vcpkg baseline against the lock before treating the build as reproducible. Do not run the upstream setup script as a shortcut: its documented behavior includes machine settings changes beyond this proposal. A successful build still does not authorize loading the unpatched DLL.

## Required patches before executable loading

| Source area | Narrow change for the owned module |
|---|---|
| `src/common/SettingsAPI/settings_helpers.cpp` | Replace both Known Folder suffixes with a YDesk module root; replace the PowerToys diagnostics registry key. Make a validated test root injectable through an owned host contract. Do not redirect by environment variables alone. |
| `src/common/utils/logger_helper.h` and logger settings | Confine reads/writes to the owned root; disable old-version log pruning during initial validation and reject any cleanup path outside that root. |
| `src/common/interop/shared_constants.h`, module `dllmain.cpp` | Replace `FIND_MY_MOUSE_TRIGGER_EVENT` with a YDesk-specific, per-user/session name; preserve hotkey/game exclusions and prevent dual ownership of activation. |
| Module `FindMyMouse.cpp`, trace/version/resource/project files | Own window class/title, trace identity and output DLL/PRI names. Initialize the compatible Windows App SDK/WinRT runtime inside a YDesk helper with the intended dispatcher and DPI policy. |
| Module `enable`/`disable`/`destroy` | The pinned implementation detaches the UI thread. Add explicit completion/join ownership before DLL unload; stopping an event waiter alone does not prove code is no longer executing. |
| YDesk host | Use the exact full pinned interface and MSVC-compatible ABI, own process handles, and report start/stop failures. Ship the Windows App SDK runtime/resources needed by this module and validate without the provider installation. |

These patches are a source-level isolation task. Editing binary strings, loading a disabled stock factory, or running an internal wrapper around the original settings/events would not satisfy independent operation. A helper waiting for an event remains a provider dependency if its runtime or data still lives in the original installation.

## Why existing LLVM is not the same build route

The originally available LLVM-mingw compiler successfully builds the YDesk host and lifecycle fixture. It does not itself supply the Microsoft Windows SDK metadata, MSBuild C++ targets, generated WinUI/C++/WinRT projections, ATL or this project's Windows App SDK build chain. The authorized MSVC installation now supplies the basic native build tools. Extracting only `FindMyMouse.cpp` would still require supplying its runtime contracts and replacing shared settings/logging/version/telemetry support. Porting it to a different graphics/runtime stack is a new implementation with additional behavior and lifecycle testing, not a smaller guaranteed compile step. Installation alone is not a completed source migration.

For later managed modules, pin the actual .NET SDK/runtime declared by the release build rather than the older general documentation line about .NET 8. The release's central package file records runtime `10.0.11` / SDK `10.0.303`. That later managed toolchain is outside the first native-module installation proposal.
