# Builds YDesk Setup & In-Place Sync Updater (ydesk-setup.exe) into .local\ydesk
param([string]$OutputDirectory = '.local/ydesk')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$dir = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$dir.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) { throw 'YDesk build output must be within .local' }
$out = Join-Path $dir 'ydesk-setup.exe'
$running = Get-Process ydesk-setup, YDesk-Setup -ErrorAction SilentlyContinue | Where-Object Path -eq $out
if ($running) { throw "YDesk Setup is running (PID $($running.Id -join ',')). Close it first." }
& (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') -Source (Join-Path $root 'native\ydesk\src\setup_main.cpp') -Output $out `
    -Libraries @('ole32', 'oleaut32', 'dwmapi', 'user32', 'gdi32', 'shell32', 'shlwapi', 'comdlg32', 'comctl32', 'd2d1', 'dwrite', 'advapi32', 'uuid')
Copy-Item -LiteralPath (Join-Path $root 'native\ydesk\ydesk.exe.manifest') -Destination "$out.manifest" -Force
$icon = Join-Path $root 'native\ydesk\settings.ico'
if (Test-Path $icon) { & (Join-Path $PSScriptRoot 'Set-ExeIcon.ps1') -Exe $out -Icon $icon }
