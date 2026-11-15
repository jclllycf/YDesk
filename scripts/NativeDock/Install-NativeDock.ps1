# Applies the Y Quiet Dock native taskbar change to an installed (registry
# mode) Windhawk. Without -Apply it only checks preconditions and prints the
# exact change set. With -Apply (elevated) it journals the before-state, then:
#   1. adds the original mod as local@y-quiet-dock (DLL + source + registry),
#   2. replaces Windows 11 Taskbar Styler's settings with the Quiet Glass profile.
# Windhawk applies both live; Explorer is not restarted. Undo with
# Restore-NativeDock.ps1 (uses the journal) or, in an emergency, `windhawk.exe -exit`.
param(
    [switch]$Apply,
    [string]$WindhawkRoot = 'C:\Program Files\Windhawk',
    [string]$WindhawkData = 'C:\ProgramData\Windhawk',
    [string]$RegistryRoot = 'HKLM:\SOFTWARE\Windhawk\Engine\Mods',
    [string]$JournalDir
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'NativeDock.psm1') -Force
$root = Get-NativeDockProjectRoot
if (-not $JournalDir) { $JournalDir = Join-Path $root '.artifacts\native-dock\journal' }
$modKeyName = 'local@y-quiet-dock'
$stylerKeyName = 'windows-11-taskbar-styler'
$supportedBuilds = @(26100, 26200)

# ---- Preconditions (all read-only) -----------------------------------------
$problems = [Collections.Generic.List[string]]::new()
$build = [int](Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion').CurrentBuild
if ($supportedBuilds -notcontains $build) { $problems.Add("Windows build $build is not in the tested set ($($supportedBuilds -join ', ')).") }
$whIni = Get-Content -LiteralPath (Join-Path $WindhawkRoot 'windhawk.ini') -Encoding Unicode
$engineRel = ($whIni | Where-Object { $_ -like 'EnginePath=*' }) -replace '^EnginePath=', ''
if ($engineRel -notmatch '1\.7\.\d+$') { $problems.Add("Windhawk engine '$engineRel' is not the tested 1.7.x line.") }
if (($whIni | Where-Object { $_ -like 'Portable=*' }) -ne 'Portable=0') { $problems.Add('Windhawk is portable; this installer targets the registry install.') }
$stylerKey = Join-Path $RegistryRoot $stylerKeyName
if (-not (Test-Path $stylerKey)) { $problems.Add('Windows 11 Taskbar Styler is not installed.') }
else {
    $styler = Get-ItemProperty $stylerKey
    if ($styler.Version -ne '1.10') { $problems.Add("Taskbar Styler $($styler.Version) differs from the tested 1.10.") }
}
foreach ($rival in Get-ChildItem $RegistryRoot | Where-Object { $_.PSChildName -match 'dock-animation|mac-island-dock' }) {
    if ((Get-ItemProperty $rival.PSPath).Disabled -ne 1) { $problems.Add("$($rival.PSChildName) is enabled; two mods must not animate the same taskbar.") }
}
$latestPath = Join-Path $root '.local\native-dock\build\latest-local.json'
if (-not (Test-Path -LiteralPath $latestPath)) { $problems.Add('No local@ build found. Run Build-NativeDockMod.ps1 -LocalMod first.') }
else {
    $latest = Get-Content -LiteralPath $latestPath -Raw | ConvertFrom-Json
    $dllSource = Join-Path $root ".local\native-dock\build\64\$($latest.library)"
    if (-not (Test-Path -LiteralPath $dllSource) -or (Get-FileHash -LiteralPath $dllSource -Algorithm SHA256).Hash -ne $latest.sha256) { $problems.Add('Built DLL is missing or its hash does not match latest-local.json.') }
}
if (Test-Path (Join-Path $RegistryRoot $modKeyName)) { $problems.Add("$modKeyName already exists; run Restore-NativeDock.ps1 first.") }

$dockProfile = Read-QuietGlassProfile
$stylerSettings = Get-StylerSettings -DockProfile $dockProfile
$motionSettings = Get-MotionSettings -DockProfile $dockProfile

"== Y Quiet Dock change set =="
"Windows build $build, Windhawk $engineRel"
"1. Copy  $($latest.library)  ->  $WindhawkData\Engine\Mods\64\"
"2. Copy  mod source  ->  $WindhawkData\ModsSource\$modKeyName.wh.cpp"
"3. Create registry  $RegistryRoot\$modKeyName  (enabled, explorer.exe, $($motionSettings.Count) settings)"
$currentTheme = if ($styler) { (Get-ItemProperty (Join-Path $stylerKey 'Settings')).theme } else { '' }
"4. Replace Taskbar Styler settings (current theme: '$currentTheme') with Quiet Glass $($dockProfile.version) ($($stylerSettings.Count) values)"
"   Unchanged: every other Windhawk mod, wallpaper, desktop icons, Explorer process."
if ($problems.Count) { "BLOCKED:"; $problems | ForEach-Object { "  - $_" }; if ($Apply) { throw 'Preconditions failed; nothing was changed.' }; return }
if (-not $Apply) { 'Dry run only. Re-run elevated with -Apply to perform these steps.'; return }

$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run from an elevated PowerShell to apply (Windhawk settings live under HKLM).' }

# ---- Journal the before-state ------------------------------------------------
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$journalPath = Join-Path $JournalDir "apply-$stamp"
New-Item -ItemType Directory -Force -Path $journalPath | Out-Null
$regPath = ($RegistryRoot -replace '^HKLM:\\', 'HKLM\') -replace '\\Mods$', ''
reg.exe export $regPath (Join-Path $journalPath 'before.reg') /y | Out-Null
$stylerSettingsKey = Get-Item (Join-Path $stylerKey 'Settings')
$before = [ordered]@{}
foreach ($name in $stylerSettingsKey.GetValueNames()) {
    $before[$name] = @{ kind = $stylerSettingsKey.GetValueKind($name).ToString(); value = $stylerSettingsKey.GetValue($name) }
}
$dllTarget = Join-Path $WindhawkData "Engine\Mods\64\$($latest.library)"
$sourceTarget = Join-Path $WindhawkData "ModsSource\$modKeyName.wh.cpp"
$journal = [ordered]@{
    schema = 1; createdAt = (Get-Date).ToString('s'); build = $build; windhawkEngine = $engineRel
    modKey = $modKeyName; dll = $dllTarget; dllSha256 = $latest.sha256; source = $sourceTarget
    stylerVersion = $styler.Version; stylerSettingsChangeTimeBefore = $styler.SettingsChangeTime
    stylerSettingsBefore = $before; stylerSettingsApplied = $stylerSettings; motionSettingsApplied = $motionSettings
}
$journal | ConvertTo-Json -Depth 6 | Out-File (Join-Path $journalPath 'journal.json') -Encoding utf8

function Set-ModValues([string]$KeyPath, [Collections.IDictionary]$Values) {
    foreach ($name in $Values.Keys) {
        $value = $Values[$name]
        $kind = if ($value -is [int]) { 'DWord' } else { 'String' }
        New-ItemProperty -Path $KeyPath -Name $name -Value $value -PropertyType $kind -Force | Out-Null
    }
}

# ---- Apply ------------------------------------------------------------------------
Copy-Item -LiteralPath $dllSource -Destination $dllTarget
Copy-Item -LiteralPath (Join-Path $root 'modules\native-dock\mod\y-quiet-dock.wh.cpp') -Destination $sourceTarget
$now = [int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()

$modKey = Join-Path $RegistryRoot $modKeyName
New-Item -Path $modKey -Force | Out-Null
New-Item -Path (Join-Path $modKey 'Settings') -Force | Out-Null
Set-ModValues (Join-Path $modKey 'Settings') $motionSettings
Set-ModValues $modKey ([ordered]@{ LibraryFileName = $latest.library; Include = 'explorer.exe'; Exclude = ''; Architecture = 'x86-64'; Version = $latest.version; SettingsChangeTime = $now })
New-ItemProperty -Path $modKey -Name Disabled -Value 0 -PropertyType DWord -Force | Out-Null

Clear-HklmKeyValues -KeyPath $stylerSettingsKey.PSPath
Set-ModValues $stylerSettingsKey.PSPath $stylerSettings
New-ItemProperty -Path $stylerKey -Name SettingsChangeTime -Value $now -PropertyType DWord -Force | Out-Null

reg.exe export $regPath (Join-Path $journalPath 'after.reg') /y | Out-Null
"Applied. Journal: $journalPath"
"Undo: Restore-NativeDock.ps1 -Journal '$journalPath'   (emergency: `"$WindhawkRoot\windhawk.exe`" -exit)"
