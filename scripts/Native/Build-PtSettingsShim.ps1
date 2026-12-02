# Builds PowerToys.exe settings-redirect shim into .local/ydesk/Modules/PowerToys/PowerToys.exe
param([string]$OutputDirectory = '.local/ydesk/Modules/PowerToys')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$dir = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$dir.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Shim build output must be within .local'
}
$out = Join-Path $dir 'PowerToys.exe'
& (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') `
    -Source (Join-Path $root 'native\ydesk\tools\pt_settings_shim.cpp') `
    -Output $out `
    -Libraries @('ole32', 'dwmapi', 'user32', 'shell32', 'advapi32', 'uuid')
