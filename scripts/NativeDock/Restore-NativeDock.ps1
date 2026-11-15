# Reverts Install-NativeDock.ps1 using its journal: disables and removes the
# local@y-quiet-dock mod, then restores Taskbar Styler's exact previous
# settings. Settings the user changed after the install are kept unless -Force.
param(
    [string]$Journal,
    [switch]$Force,
    [string]$RegistryRoot = 'HKLM:\SOFTWARE\Windhawk\Engine\Mods',
    [string]$JournalDir
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'NativeDock.psm1') -Force
$root = Get-NativeDockProjectRoot
if (-not $JournalDir) { $JournalDir = Join-Path $root '.artifacts\native-dock\journal' }
if (-not $Journal) {
    $Journal = (Get-ChildItem -LiteralPath $JournalDir -Directory -Filter 'apply-*' | Sort-Object Name | Select-Object -Last 1).FullName
}
if (-not $Journal) { throw "No install journal found in $JournalDir." }
$j = Get-Content -LiteralPath (Join-Path $Journal 'journal.json') -Raw | ConvertFrom-Json
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run from an elevated PowerShell (Windhawk settings live under HKLM).' }

$report = [Collections.Generic.List[string]]::new()
$now = [int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()

# 1. Mod off first: Windhawk unloads it from Explorer within a moment, and the
#    mod restores every icon it touched on the way out.
$modKey = Join-Path $RegistryRoot $j.modKey
if (Test-Path $modKey) {
    New-ItemProperty -Path $modKey -Name Disabled -Value 1 -PropertyType DWord -Force | Out-Null
    Start-Sleep -Seconds 3
    Remove-Item -Path $modKey -Recurse -Force
    $writable = $modKey -replace '\\Mods\\', '\ModsWritable\'
    if (Test-Path $writable) { Remove-Item -Path $writable -Recurse -Force }
    $report.Add("Removed $($j.modKey) registration.")
}
foreach ($file in @($j.source, $j.dll) + @($j.previousDlls)) {
    if ($file -and (Test-Path -LiteralPath $file)) {
        try { Remove-Item -LiteralPath $file -Force; $report.Add("Deleted $file") }
        catch { $report.Add("Left $file in place (still loaded; harmless, Windhawk ignores unregistered DLLs).") }
    }
}

# 2. Taskbar Styler: only restore if its settings are still what we applied.
$stylerKey = Join-Path $RegistryRoot 'windows-11-taskbar-styler'
$settingsKey = Get-Item (Join-Path $stylerKey 'Settings')
$applied = $j.stylerSettingsApplied.PSObject.Properties
$untouched = $true
foreach ($p in $applied) {
    if ([string]$settingsKey.GetValue($p.Name) -ne [string]$p.Value) { $untouched = $false; break }
}
if (-not $untouched -and -not $Force) {
    $report.Add('Taskbar Styler settings were changed after the install; left as they are (use -Force to restore the journaled settings).')
} else {
    Clear-HklmKeyValues -KeyPath $settingsKey.PSPath
    foreach ($p in $j.stylerSettingsBefore.PSObject.Properties) {
        New-ItemProperty -Path $settingsKey.PSPath -Name $p.Name -Value $p.Value.value -PropertyType $p.Value.kind -Force | Out-Null
    }
    New-ItemProperty -Path $stylerKey -Name SettingsChangeTime -Value $now -PropertyType DWord -Force | Out-Null
    $report.Add("Restored $(@($j.stylerSettingsBefore.PSObject.Properties).Count) Taskbar Styler settings to the pre-install state.")
}

$regPath = ($RegistryRoot -replace '^HKLM:\\', 'HKLM\') -replace '\\Mods$', ''
reg.exe export $regPath (Join-Path $Journal 'restored.reg') /y | Out-Null
$report
"Restore export: $(Join-Path $Journal 'restored.reg')"
