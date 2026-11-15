# Switches Windows' Quick Settings from the hybrid (YDesk's glass in YDesk's own window under the
# panel, styler rules) to YDesk Control Center, YDesk's own Windhawk mod inside ShellHost
# (scripts/ControlCenter/Build-ControlCenterMod.ps1). User, 2026-11-06: "先不使用这个混合版。我想
# 尝试你直接使用windhawk的注入能力".
#
#   -Mode Preview   what would change (default; no writes)
#   -Mode Apply     one UAC: undo the hybrid's styler rules (Set-NativeSkin.ps1 -Mode Undo, if applied),
#                   keep taskbar-on-top on (Quick Settings under YDesk's bar), install the mod (DLL in
#                   Windhawk's mods folder, source in ModsSource, registry entry: ShellHost.exe, enabled,
#                   look YDesk, glass and motion on); YDesk's own underlay off ([skin] quicksettings=0).
#                   Windhawk loads it live; nothing is restarted.
#   -Mode Restore   the mod removed, taskbar-on-top / the styler / [skin] as they were before Apply
#                   (the hybrid's styler rules are not put back: Set-NativeSkin.ps1 -Mode Apply does that).
#   -Mode Update    after Apply: the latest build in place of the installed one (Windhawk reloads it)
param([ValidateSet('Preview', 'Apply', 'Update', 'Reload', 'Restore')][string]$Mode = 'Preview', [switch]$Elevated)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$work = Join-Path $root '.local/control-center'
$journalPath = Join-Path $work 'install-journal.json'
$id = 'local@ydesk-control-center'
$modsKey = 'SOFTWARE\Windhawk\Engine\Mods'
$data = 'C:\ProgramData\Windhawk'
$latest = Get-Content -LiteralPath (Join-Path $work "build/latest-$id.json") -Raw | ConvertFrom-Json
$built = Join-Path $work "build/64/$($latest.library)"
$source = Join-Path $work 'ydesk-control-center.wh.cpp'
$targets = ((Get-Content -LiteralPath $source -TotalCount 20 | Where-Object {$_ -match '^// @include\s+'}) -replace '^// @include\s+','') -join '|'
if ($targets -ne 'ShellHost.exe' -and $targets -ne 'ShellHost.exe|ShellExperienceHost.exe') { throw "Unexpected target scope: $targets" }
$ini = Join-Path $env:LOCALAPPDATA 'YDesk\settings.ini'
Add-Type -Namespace YDesk -Name Ini -MemberDefinition @'
[DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern int GetPrivateProfileString(string s, string k, string d, System.Text.StringBuilder r, int n, string f);
[DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern bool WritePrivateProfileString(string s, string k, string v, string f);
'@
function Get-Ini([string]$s, [string]$k) { $b = [Text.StringBuilder]::new(64); [void][YDesk.Ini]::GetPrivateProfileString($s, $k, "`u{1}", $b, 64, $ini); if ($b.ToString() -eq "`u{1}") { $null } else { $b.ToString() } }
function Open-Key([string]$sub, [bool]$write = $false) { [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($sub, $write) }
function Disabled([string]$mod) { $k = Open-Key "$modsKey\$mod"; if (-not $k) { return $null }; try { [int]$k.GetValue('Disabled', 0) } finally { $k.Close() } }
function Set-Mod([string]$mod, [int]$disabled) {
    $k = Open-Key "$modsKey\$mod" $true
    try { $k.SetValue('Disabled', $disabled, 'DWord'); $k.SetValue('SettingsChangeTime', [int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds(), 'DWord') } finally { $k.Close() }
}
if ((Get-FileHash -LiteralPath $built -Algorithm SHA256).Hash -ne $latest.sha256) { throw 'The built mod does not match its record; rebuild it.' }
if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash -ne $latest.sourceSha256) { throw 'The generated source does not match its record; rebuild it.' }

if ($Mode -eq 'Preview') {
    [ordered]@{
        mode = $Mode
        install = "$id $($latest.version) ($($latest.library), sha256 $($latest.sha256.Substring(0, 12))…) for $targets"
        alreadyInstalled = $null -ne (Disabled $id)
        hybridStylerRules = (Test-Path (Join-Path $root '.local/native-skin-2026-11-06/journal.json')) -and ((Get-Content (Join-Path $root '.local/native-skin-2026-11-06/journal.json') -Raw | ConvertFrom-Json).stage -eq 'applied')
        notificationCentreStyler = if ((Disabled 'windows-11-notification-center-styler') -eq 0) { 'on -> off' } else { 'off' }
        taskbarOnTop = if ((Disabled 'taskbar-on-top') -eq 0) { 'on (kept)' } else { 'off -> on' }
        ydeskUnderlay = "[skin] quicksettings=$(Get-Ini 'skin' 'quicksettings') -> 0"
        restore = 'scripts\ControlCenter\Install-ControlCenterMod.ps1 -Mode Restore'
    } | ConvertTo-Json
    return
}

# YDesk's own settings are the user's (not elevated): written here, before and after the elevated part.
if (-not $Elevated) {
    New-Item -ItemType Directory -Force -Path $work | Out-Null
    $iniBefore = Get-Ini 'skin' 'quicksettings'
    $resultFile = Join-Path $work ($Mode.ToLower() + '-result.json')
    Remove-Item -LiteralPath $resultFile -ErrorAction SilentlyContinue
    $hostExe = (Get-Process -Id $PID).Path
    Start-Process -FilePath $hostExe -Verb RunAs -WindowStyle Hidden -Wait -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', ('"' + $PSCommandPath + '"'), '-Mode', $Mode, '-Elevated') | Out-Null
    if (-not (Test-Path -LiteralPath $resultFile)) { 'No result (UAC declined?)'; exit 1 }
    $result = Get-Content -LiteralPath $resultFile -Raw | ConvertFrom-Json
    if ($result.success) {
        if ($Mode -eq 'Apply') {
            $j = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
            $j | Add-Member -NotePropertyName skinBefore -NotePropertyValue $iniBefore -Force
            $j | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $journalPath -Encoding utf8
            [void][YDesk.Ini]::WritePrivateProfileString('skin', 'quicksettings', '0', $ini)
        } elseif ($Mode -eq 'Restore') {
            $j = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
            [void][YDesk.Ini]::WritePrivateProfileString('skin', 'quicksettings', $j.skinBefore, $ini)  # (null removes it)
        }
    }
    Get-Content -LiteralPath $resultFile -Raw
    if (-not $result.success) { exit 1 }
    return
}

$result = [ordered]@{ mode = $Mode; started = [DateTimeOffset]::Now.ToString('o'); success = $false }
try {
    if ($Mode -eq 'Apply') {
        if (Test-Path -LiteralPath $journalPath) {
            $old = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
            if ($old.stage -eq 'installed') { throw 'Already installed (Restore first, or install a newer build with Restore + Apply).' }
        }
        $skin = Join-Path $root '.local/native-skin-2026-11-06/journal.json'
        $hybridUndone = $false
        if ((Test-Path $skin) -and ((Get-Content $skin -Raw | ConvertFrom-Json).stage -eq 'applied')) {
            & (Join-Path $root 'scripts/Native/Set-NativeSkin.ps1') -Mode Undo -Elevated | Out-Null
            if ((Get-Content $skin -Raw | ConvertFrom-Json).stage -ne 'undone') { throw 'Undoing the hybrid styler rules failed (see .local/native-skin-2026-11-06/undo-result.json).' }
            $hybridUndone = $true
        }
        $j = [ordered]@{
            created = [DateTimeOffset]::Now.ToString('o'); stage = 'prepared'; hybridUndone = $hybridUndone
            before = [ordered]@{ topBar = Disabled 'taskbar-on-top'; styler = Disabled 'windows-11-notification-center-styler' }
            library = $latest.library; dll = (Join-Path $data "Engine\Mods\64\$($latest.library)"); source = (Join-Path $data "ModsSource\$id.wh.cpp")
        }
        if ($null -ne (Disabled $id)) { throw "$id is already in Windhawk (not by this script's journal); left alone." }
        $j | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $journalPath -Encoding utf8
        if ((Disabled 'windows-11-notification-center-styler') -eq 0) { Set-Mod 'windows-11-notification-center-styler' 1 }
        if ((Disabled 'taskbar-on-top') -ne 0) { Set-Mod 'taskbar-on-top' 0 }
        Copy-Item -LiteralPath $built -Destination $j.dll -Force
        Copy-Item -LiteralPath $source -Destination $j.source -Force
        $k = [Microsoft.Win32.Registry]::LocalMachine.CreateSubKey("$modsKey\$id")
        try {
            $k.SetValue('LibraryFileName', $latest.library, 'String'); $k.SetValue('Include', $targets, 'String'); $k.SetValue('Exclude', '', 'String')
            $k.SetValue('Architecture', 'x86-64', 'String'); $k.SetValue('Version', $latest.version, 'String')
            $settings = $k.CreateSubKey('Settings')
            try { $settings.SetValue('theme', 'YDesk', 'String'); $settings.SetValue('glass', 1, 'DWord'); $settings.SetValue('motion', 1, 'DWord') } finally { $settings.Close() }
            $k.SetValue('SettingsChangeTime', [int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds(), 'DWord'); $k.SetValue('Disabled', 0, 'DWord')
        } finally { $k.Close() }
        $j.stage = 'installed'
        $j | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $journalPath -Encoding utf8
    } elseif ($Mode -eq 'Reload') {
        # Re-evaluate the newly expanded process scope, without restarting a host.
        $j = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
        $k = Open-Key "$modsKey\$id"
        try { $library=$k.GetValue('LibraryFileName') } finally { $k.Close() }
        if ($j.stage -ne 'installed' -or $library -ne $latest.library -or $latest.version -ne '0.3.0') { throw 'Reload requires the verified 0.3.0 lifecycle build.' }
        if ((Disabled $id) -ne 0) { throw 'Module was already disabled; left unchanged.' }
        try { Set-Mod $id 1; Start-Sleep -Milliseconds 1500 }
        finally { Set-Mod $id 0 }
        $result.library=$library
    } elseif ($Mode -eq 'Update') {
        $j = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
        if ($j.stage -ne 'installed') { throw "Not installed by this script (stage $($j.stage)); use Apply." }
        $k = Open-Key "$modsKey\$id"
        if (-not $k) { throw "$id is not in Windhawk any more." }
        $library = $k.GetValue('LibraryFileName'); $k.Close()
        if ($library -ne $j.library) { throw "$id was changed since (library $library); left alone." }
        if ($library -eq $latest.library) { throw 'The installed build is already the latest.' }
        if ($library -match '_0\.2\.0_(024814|025113|030150)\.dll$') { throw 'The registered old build has unsafe page ownership. Do not hot-unload it; preserve current session and use a verified safe migration.' }
        $newDll = Join-Path $data "Engine\Mods\64\$($latest.library)"
        Copy-Item -LiteralPath $built -Destination $newDll -Force
        Copy-Item -LiteralPath $source -Destination $j.source -Force
        $k = Open-Key "$modsKey\$id" $true
        try {
            $k.SetValue('LibraryFileName', $latest.library, 'String'); $k.SetValue('Version', $latest.version, 'String')
            $k.SetValue('Include', $targets, 'String')
            $k.SetValue('SettingsChangeTime', [int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds(), 'DWord')
        } finally { $k.Close() }
        $oldDll = $j.dll
        $j.library = $latest.library
        $j.dll = $newDll
        $j | Add-Member -NotePropertyName updated -NotePropertyValue ([DateTimeOffset]::Now.ToString('o')) -Force
        $j | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $journalPath -Encoding utf8
        Start-Sleep -Milliseconds 1500
        # Keep the previous DLL for dump symbolization and a deliberate rollback.
        # A settings write alone does not prove every target completed unloading.
        $result.previousDll = $oldDll
        $result.targets = $targets
    } else {
        $j = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
        if ($j.stage -ne 'installed') { throw "Nothing to restore (stage $($j.stage))." }
        $k = Open-Key "$modsKey\$id"
        if ($k) {
            $library = $k.GetValue('LibraryFileName'); $k.Close()
            if ($library -ne $j.library) { throw "$id was changed since (library $library); left alone." }
            Set-Mod $id 1
            Start-Sleep -Milliseconds 1500  # Windhawk unloads it from ShellHost first
            [Microsoft.Win32.Registry]::LocalMachine.DeleteSubKeyTree("$modsKey\$id")
        }
        Remove-Item -LiteralPath $j.source -Force -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath $j.dll -Force -ErrorAction SilentlyContinue  # (kept if still loaded; Windhawk cleans it later)
        if ($null -ne $j.before.topBar) { Set-Mod 'taskbar-on-top' ([int]$j.before.topBar) }
        if ($null -ne $j.before.styler) { Set-Mod 'windows-11-notification-center-styler' ([int]$j.before.styler) }
        $j.stage = 'restored'
        $j | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $journalPath -Encoding utf8
    }
    $result.success = $true
    $k = Open-Key $modsKey
    try { $result.enabledMods = @($k.GetSubKeyNames() | Where-Object { (Disabled $_) -eq 0 }) } finally { $k.Close() }
} catch { $result.error = $_.Exception.Message }
$result.completed = [DateTimeOffset]::Now.ToString('o')
$result | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $work ($Mode.ToLower() + '-result.json')) -Encoding utf8
