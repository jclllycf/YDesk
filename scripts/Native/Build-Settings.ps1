# Builds YDesk Settings: ydesk-settings.exe (native/ydesk/src/settings_main.cpp), the app that controls all of YDesk,
# into .local\ydesk beside ydesk.exe, with its manifest and its icon (scripts\Native\Set-ExeIcon.ps1).
param([string]$OutputDirectory = '.local/ydesk')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$dir = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$dir.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) { throw 'YDesk build output must be within .local' }
$out = Join-Path $dir 'ydesk-settings.exe'
$running = Get-Process ydesk-settings -ErrorAction SilentlyContinue | Where-Object Path -eq $out
if ($running) { throw "YDesk Settings is running (PID $($running.Id -join ',')). Close it first." }
& (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') -Source (Join-Path $root 'native\ydesk\src\settings_main.cpp') -Output $out `
    -Libraries @('ole32', 'oleaut32', 'runtimeobject', 'dwmapi', 'user32', 'gdi32', 'shell32', 'shlwapi', 'propsys', 'imm32', 'powrprof', 'secur32', 'advapi32', 'coremessaging', 'd3d11', 'd2d1', 'dxgi', 'dwrite', 'windowscodecs', 'version', 'uuid', 'wbemuuid', 'wlanapi', 'shcore', 'comctl32', 'wtsapi32', 'psapi', 'winmm')
Copy-Item -LiteralPath (Join-Path $root 'native\ydesk\ydesk.exe.manifest') -Destination "$out.manifest" -Force
$icon = Join-Path $root 'native\ydesk\settings.ico'
if (Test-Path $icon) { & (Join-Path $PSScriptRoot 'Set-ExeIcon.ps1') -Exe $out -Icon $icon }
