# Builds YDesk (native, per-user, no injection) into .local/ydesk with its
# application manifest next to the exe.
param([string]$OutputDirectory = '.local/ydesk')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$dir = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$dir.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) { throw 'YDesk build output must be within .local' }
$out = Join-Path $dir 'ydesk.exe'
$running = Get-Process ydesk -ErrorAction SilentlyContinue | Where-Object Path -eq $out
if ($running) { throw "YDesk is running (PID $($running.Id -join ',')). Quit it first: .local\ydesk\ydesk.exe --quit" }
& (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') -Source (Join-Path $root 'native\ydesk\src\main.cpp') -Output $out `
    -Libraries @('ole32', 'oleaut32', 'runtimeobject', 'dwmapi', 'user32', 'gdi32', 'shell32', 'shlwapi', 'propsys', 'imm32', 'powrprof', 'secur32', 'advapi32', 'coremessaging', 'd3d11', 'd2d1', 'dxgi', 'dwrite', 'windowscodecs', 'version', 'uuid', 'wbemuuid', 'wlanapi', 'shcore', 'comctl32', 'wtsapi32', 'psapi', 'winmm', 'iphlpapi')
Copy-Item -LiteralPath (Join-Path $root 'native\ydesk\ydesk.exe.manifest') -Destination "$out.manifest" -Force
& (Join-Path $PSScriptRoot 'Build-ShellGlassPreview.ps1') -OutputDirectory (Join-Path $OutputDirectory 'ShellPanels')
& (Join-Path $PSScriptRoot 'Build-ShellGlassPreview.ps1') -OutputDirectory (Join-Path $OutputDirectory 'ShellPanels/HardwareOsd') -HardwareConfirmator

& (Join-Path $PSScriptRoot 'Build-PinyinGlassPreview.ps1') -OutputDirectory (Join-Path $OutputDirectory 'ShellPanels/InputGlass')
& (Join-Path $PSScriptRoot 'Build-PtGlass.ps1') -OutputDirectory (Join-Path $OutputDirectory 'ShellPanels/PtGlass')
& (Join-Path $PSScriptRoot 'Build-PtSettingsShim.ps1') -OutputDirectory (Join-Path $OutputDirectory 'Modules/PowerToys')
Copy-Item -LiteralPath (Join-Path $dir 'Modules/PowerToys/PowerToys.exe') -Destination (New-Item -ItemType Directory -Force (Join-Path $dir 'Modules/ColorPicker')).FullName -Force
