# Regenerates the mod INI files from the Quiet Glass profile and pushes them
# into the running sandbox; Windhawk notices the change and re-applies live.
param([switch]$StylerOnly, [switch]$MotionOnly, [switch]$DisableAll)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\NativeDock\NativeDock.psm1') -Force
$root = Get-NativeDockProjectRoot
$configDir = Join-Path $root '.local\sandbox\io\config'
$dockProfile = Read-QuietGlassProfile
$stylerKey = Get-ItemProperty 'HKLM:\SOFTWARE\Windhawk\Engine\Mods\windows-11-taskbar-styler'
$latest = Get-Content -LiteralPath (Join-Path $root '.local\native-dock\build\latest.json') -Raw | ConvertFrom-Json
$stagedDock = Get-ChildItem -LiteralPath (Join-Path $root '.local\sandbox\stage\mods\64') -Filter 'y-quiet-dock_*.dll' | Sort-Object LastWriteTime | Select-Object -Last 1

if (-not $MotionOnly) {
    Write-WindhawkModIni -Path (Join-Path $configDir 'windows-11-taskbar-styler.ini') -LibraryFileName $stylerKey.LibraryFileName `
        -Version $stylerKey.Version -Disabled $DisableAll.IsPresent -Settings (Get-StylerSettings -DockProfile $dockProfile)
}
if (-not $StylerOnly) {
    Write-WindhawkModIni -Path (Join-Path $configDir 'y-quiet-dock.ini') -LibraryFileName $stagedDock.Name -Version $latest.version `
        -Disabled $DisableAll.IsPresent -Settings (Get-MotionSettings -DockProfile $dockProfile -DiagnosticsPath 'C:\YIO\out\taskbar-tree.txt')
}
& (Join-Path $PSScriptRoot 'Invoke-DockSandbox.ps1') -Name sync -TimeoutSec 60 -Script @'
Copy-Item 'C:\YIO\config\*.ini' 'C:\Windhawk\AppData\Engine\Mods\' -Force
Start-Sleep -Seconds 2
'synced'
'@
