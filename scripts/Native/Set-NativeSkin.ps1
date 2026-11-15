# YDesk's look on Windows' own panels, Windows' functions kept (user, 2026-11-06: "所有原本的功能一个都
# 不能少"; "打开 Windows 原生的东西…ui效果全部换成我们的ydesk效果"; "先试试你说的混合方法").
# Hybrid prototype, Quick Settings first (docs/NATIVE_PANELS_ROUTE_2026-11-06.md):
#  - Windhawk `windows-11-notification-center-styler` on, with its saved YDesk skin (Y* colours,
#    glass tiles and sliders) kept as it is, plus three rules added after it: Quick Settings' cards
#    (main, media, footer) get an almost invisible background (alpha 3/255), no shadow, no border,
#    24-dip corners. YDesk (native_panel_skin.h) draws its liquid glass under them.
#  - Windhawk `taskbar-on-top` on (its own settings: top): Windows opens Quick Settings at the top
#    right, under YDesk's bar. It was on before the blank desktop too. YDesk keeps the taskbar hidden.
#
#   -Mode Preview   what would change (default; no writes)
#   -Mode Apply     make the change (UAC once); journal under .local\native-skin-2026-11-06
#   -Mode Update    after Apply: swap in this script's current rules (the saved skin kept as it was);
#                   refuses if the settings were changed since by anything else
#   -Mode Undo      put back exactly what Apply changed; refuses if either was changed since
#
# Not touched: Explorer is not restarted; no other mod is enabled or edited; YDesk settings,
# desktop files and wallpaper stay as they are.
param([ValidateSet('Preview', 'Apply', 'Update', 'Undo')][string]$Mode = 'Preview', [switch]$Elevated)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$work = Join-Path $root '.local/native-skin-2026-11-06'
$journal = Join-Path $work 'journal.json'
$modsKey = 'SOFTWARE\Windhawk\Engine\Mods'
$centre = 'windows-11-notification-center-styler'
$enable = @($centre, 'taskbar-on-top')
# Alpha 12/255 (~5% dark): faint enough to leave YDesk's glass as it is, strong enough that YDesk
# finds the cards while Windows is still fading them in (alpha 3 left them unseen for ~150 ms).
$clear = 'Background:=<SolidColorBrush Color="#0C000000"/>'
$overrides = @(
    @{ target = 'Grid#ControlCenterRegion'; styles = @($clear, 'BorderThickness=0', 'CornerRadius=24', 'Shadow:=') },
    @{ target = 'ControlCenter.MediaTransportControls#MediaTransportControls > Windows.UI.Xaml.Controls.Grid#MediaTransportControlsRegion'
       styles = @($clear, 'BorderThickness=0', 'CornerRadius=24', 'Shadow:=') },
    # The footer sits inside the main card, whose background already marks it: clear (with the
    # card's tint as well it showed a darker band), and no 1 px white top line from the theme.
    @{ target = 'Windows.UI.Xaml.Controls.Grid[AutomationProperties.LocalizedLandmarkType = Footer]'
       styles = @('Background:=<SolidColorBrush Color="Transparent"/>', 'BorderThickness=0') }
)

function Open-Key([string]$sub, [bool]$write = $false) {
    $k = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($sub, $write)
    if (-not $k) { throw "Missing HKLM\$sub" }
    $k
}
function Read-Values([string]$sub) {
    $k = Open-Key $sub
    try { @(foreach ($n in $k.GetValueNames() | Sort-Object) { [ordered]@{ name = $n; kind = $k.GetValueKind($n).ToString(); value = $k.GetValue($n, $null, 'DoNotExpandEnvironmentNames') } }) }
    finally { $k.Close() }
}
function Canon($values) {
    $normalized = @(foreach ($v in $values) { [pscustomobject][ordered]@{ name = [string]$v.name; kind = [string]$v.kind; value = $v.value } })
    ConvertTo-Json -InputObject @($normalized | Sort-Object name) -Depth 12 -Compress
}
# Exactly these values and no others (names taken literally: they contain [ and ]).
function Write-Values([string]$sub, $values) {
    $k = Open-Key $sub $true
    try {
        foreach ($n in $k.GetValueNames()) { $k.DeleteValue($n) }
        foreach ($v in $values) {
            $kind = [Microsoft.Win32.RegistryValueKind]$v.kind
            $value = if ($kind -eq 'DWord') { [int]$v.value } elseif ($kind -eq 'MultiString') { [string[]]$v.value } else { [string]$v.value }
            $k.SetValue([string]$v.name, $value, $kind)
        }
    } finally { $k.Close() }
}
function Set-Dword([string]$id, [string]$name, [int]$value) {
    $k = Open-Key "$modsKey\$id" $true
    try { $k.SetValue($name, $value, 'DWord') } finally { $k.Close() }
}
function Touch([string]$id) { Set-Dword $id 'SettingsChangeTime' ([int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) }
function Disabled([string]$id) { $k = Open-Key "$modsKey\$id"; try { [int]$k.GetValue('Disabled', 0) } finally { $k.Close() } }
function States { @(foreach ($id in $enable) { [ordered]@{ id = $id; disabled = Disabled $id } }) }
function With-Overrides($values) {
    $max = -1
    foreach ($v in $values) { if ($v.name -match '^controlStyles\[(\d+)\]') { $max = [Math]::Max($max, [int]$Matches[1]) } }
    $out = [Collections.Generic.List[object]]::new()
    foreach ($v in $values) { $out.Add($v) }
    $i = $max + 1
    foreach ($o in $overrides) {
        $out.Add([ordered]@{ name = "controlStyles[$i].target"; kind = 'String'; value = $o.target })
        for ($j = 0; $j -lt $o.styles.Count; $j++) { $out.Add([ordered]@{ name = "controlStyles[$i].styles[$j]"; kind = 'String'; value = $o.styles[$j] }) }
        $i++
    }
    return $out.ToArray()
}

foreach ($id in $enable) { [void](Disabled $id) }  # (throws if a mod is not installed)
$centreSettings = "$modsKey\$centre\Settings"

if ($Mode -eq 'Preview') {
    $now = Read-Values $centreSettings
    [ordered]@{
        mode = $Mode
        enable = @(States | Where-Object { $_.disabled -ne 0 } | ForEach-Object { $_.id })
        alreadyOn = @(States | Where-Object { $_.disabled -eq 0 } | ForEach-Object { $_.id })
        centreSettings = "$(@($now).Count) kept + $(@(With-Overrides $now).Count - @($now).Count) added for Quick Settings' cards"
        added = @($overrides | ForEach-Object { $_.target + ' { ' + ($_.styles -join '; ') + ' }' })
        notTouched = 'Explorer (no restart), every other mod, YDesk settings, desktop files, wallpaper'
        undo = 'scripts\Native\Set-NativeSkin.ps1 -Mode Undo'
    } | ConvertTo-Json -Depth 6
    return
}
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
    if ($Elevated) { throw 'Elevation was not granted.' }
    New-Item -ItemType Directory -Force -Path $work | Out-Null
    $resultFile = Join-Path $work ($Mode.ToLower() + '-result.json')
    Remove-Item -LiteralPath $resultFile -ErrorAction SilentlyContinue
    $hostExe = (Get-Process -Id $PID).Path
    Start-Process -FilePath $hostExe -Verb RunAs -WindowStyle Hidden -Wait -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', ('"' + $PSCommandPath + '"'), '-Mode', $Mode, '-Elevated') | Out-Null
    if (Test-Path -LiteralPath $resultFile) { Get-Content -LiteralPath $resultFile -Raw } else { 'No result (UAC declined?)'; exit 1 }
    return
}
New-Item -ItemType Directory -Force -Path $work | Out-Null
$result = [ordered]@{ mode = $Mode; started = [DateTimeOffset]::Now.ToString('o'); success = $false }
try {
    if ($Mode -eq 'Apply') {
        if (Test-Path -LiteralPath $journal) {
            $old = Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
            if ($old.stage -eq 'applied') { throw 'Already applied (Undo first to apply again).' }
        }
        $before = Read-Values $centreSettings
        $j = [ordered]@{ created = [DateTimeOffset]::Now.ToString('o'); beforeStates = States; beforeCentre = $before; stage = 'prepared' }
        $j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
        Write-Values $centreSettings (With-Overrides $before)
        foreach ($id in $enable) { Set-Dword $id 'Disabled' 0; Touch $id }
        $j.appliedCentre = Read-Values $centreSettings
        $j.stage = 'applied'
        $j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
    } elseif ($Mode -eq 'Update') {
        $j = Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
        if ($j.stage -ne 'applied') { throw "Not applied (stage $($j.stage)); use Apply." }
        if ((Canon (Read-Values $centreSettings)) -ne (Canon $j.appliedCentre)) { throw 'Notification centre styler settings changed since Apply; update refused.' }
        Write-Values $centreSettings (With-Overrides @($j.beforeCentre))
        # Off and on again, not only "settings changed": reloaded in place, the styler picked its
        # skin's light-theme tile colours under the dark panel (10:41 check).
        Set-Dword $centre 'Disabled' 1
        Touch $centre
        Start-Sleep -Seconds 2
        Set-Dword $centre 'Disabled' 0
        Touch $centre
        $j.appliedCentre = Read-Values $centreSettings
        $j | Add-Member -NotePropertyName updated -NotePropertyValue ([DateTimeOffset]::Now.ToString('o')) -Force
        $j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
    } else {
        $j = Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
        if ($j.stage -ne 'applied') { throw "Nothing to undo (stage $($j.stage))." }
        if ((Canon (Read-Values $centreSettings)) -ne (Canon $j.appliedCentre)) { throw 'Notification centre styler settings changed since Apply; undo refused.' }
        foreach ($s in $j.beforeStates) { if ((Disabled $s.id) -ne 0) { throw "Mod state changed since Apply: $($s.id); undo refused." } }
        Write-Values $centreSettings $j.beforeCentre
        foreach ($s in $j.beforeStates) { Set-Dword $s.id 'Disabled' ([int]$s.disabled); Touch $s.id }
        $j.stage = 'undone'
        $j | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath $journal -Encoding utf8
    }
    $result.success = $true
    $k = Open-Key $modsKey
    try { $result.enabledMods = @($k.GetSubKeyNames() | Where-Object { (Disabled $_) -eq 0 }) } finally { $k.Close() }
    $result.centreSettings = @(Read-Values $centreSettings).Count
} catch { $result.error = $_.Exception.Message }
$result.completed = [DateTimeOffset]::Now.ToString('o')
$result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $work ($Mode.ToLower() + '-result.json')) -Encoding utf8
$result | ConvertTo-Json -Depth 8
if (-not $result.success) { exit 1 }
