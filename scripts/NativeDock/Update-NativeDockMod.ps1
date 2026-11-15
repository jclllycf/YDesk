# Updates an installed local@y-quiet-dock to the latest local build (elevated),
# optionally setting its diagnostics path. Only the mod's own files and key
# are touched; the install journal is updated so Restore removes every DLL.
param(
    [string]$Journal,
    [string]$DiagnosticsPath,
    [string]$WindhawkData = 'C:\ProgramData\Windhawk',
    [string]$RegistryRoot = 'HKLM:\SOFTWARE\Windhawk\Engine\Mods',
    [string]$JournalDir
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'NativeDock.psm1') -Force
$root = Get-NativeDockProjectRoot
if (-not $JournalDir) { $JournalDir = Join-Path $root '.artifacts\native-dock\journal' }
if (-not $Journal) { $Journal = (Get-ChildItem -LiteralPath $JournalDir -Directory -Filter 'apply-*' | Sort-Object Name | Select-Object -Last 1).FullName }
$journalFile = Join-Path $Journal 'journal.json'
$j = Get-Content -LiteralPath $journalFile -Raw | ConvertFrom-Json
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run elevated (Windhawk settings live under HKLM).' }

$modKey = Join-Path $RegistryRoot $j.modKey
if (-not (Test-Path $modKey)) { throw "$($j.modKey) is not installed." }
$latest = Get-Content -LiteralPath (Join-Path $root '.local\native-dock\build\latest-local.json') -Raw | ConvertFrom-Json
$dllSource = Join-Path $root ".local\native-dock\build\64\$($latest.library)"
if ((Get-FileHash -LiteralPath $dllSource -Algorithm SHA256).Hash -ne $latest.sha256) { throw 'Built DLL hash does not match latest-local.json.' }

$dllTarget = Join-Path $WindhawkData "Engine\Mods\64\$($latest.library)"
Copy-Item -LiteralPath $dllSource -Destination $dllTarget -Force
Copy-Item -LiteralPath (Join-Path $root 'modules\native-dock\mod\y-quiet-dock.wh.cpp') -Destination $j.source -Force

$previous = @($j.previousDlls) + @($j.dll) | Where-Object { $_ -and $_ -ne $dllTarget } | Select-Object -Unique
$j | Add-Member -NotePropertyName previousDlls -NotePropertyValue @($previous) -Force
$j.dll = $dllTarget
$j.dllSha256 = $latest.sha256
$j | Add-Member -NotePropertyName updatedAt -NotePropertyValue (Get-Date).ToString('s') -Force
$j | ConvertTo-Json -Depth 6 | Out-File -LiteralPath $journalFile -Encoding utf8

if ($PSBoundParameters.ContainsKey('DiagnosticsPath')) {
    New-ItemProperty -Path (Join-Path $modKey 'Settings') -Name diagnosticsPath -Value $DiagnosticsPath -PropertyType String -Force | Out-Null
}
New-ItemProperty -Path $modKey -Name Version -Value $latest.version -PropertyType String -Force | Out-Null
New-ItemProperty -Path $modKey -Name LibraryFileName -Value $latest.library -PropertyType String -Force | Out-Null
New-ItemProperty -Path $modKey -Name SettingsChangeTime -Value ([int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) -PropertyType DWord -Force | Out-Null
"Updated $($j.modKey) to $($latest.version) ($($latest.library)); journal $journalFile"
