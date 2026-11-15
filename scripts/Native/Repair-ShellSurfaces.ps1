# Reviewed, field-level update of the two EXISTING shell stylers. No new mods,
# no Explorer restart, no taskbar configuration, no installed file writes.
# Default: preview. -Apply: elevated, journal first. -Restore: compare with
# our applied values; refuse conflicts before changing anything.
param([switch]$Apply, [switch]$Restore, [switch]$SearchOnly, [switch]$IncludeTaskbar,
      [string]$BatchDirectory = '.local\codex-repair-2026-11-03')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$work = [IO.Path]::GetFullPath((Join-Path $root $BatchDirectory))
if (-not $work.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) { throw 'Batch must be inside project .local.' }
$journalPath = Join-Path $work $(if ($SearchOnly) { 'search-repair.json' } else { 'shell-repair.json' })
$profile = Get-Content -LiteralPath (Join-Path $root 'modules\menu-bar\y-menu-bar.json') -Raw | ConvertFrom-Json
$baseline = Get-Content -LiteralPath (Join-Path $work 'y-menu-bar.before.json') -Raw | ConvertFrom-Json
$mods = 'SOFTWARE\Windhawk\Engine\Mods'

function Flatten($rules, [string]$theme) {
    $values = @{ theme = $theme }
    for ($i=0; $i -lt $rules.controlStyles.Count; $i++) {
        $values["controlStyles[$i].target"] = [string]$rules.controlStyles[$i].target
        for ($k=0; $k -lt $rules.controlStyles[$i].styles.Count; $k++) {
            $values["controlStyles[$i].styles[$k]"] = [string]$rules.controlStyles[$i].styles[$k]
        }
    }
    foreach ($array in @('styleConstants','themeResourceVariables')) {
        for ($i=0; $i -lt $rules.$array.Count; $i++) { $values["$array[$i]"] = [string]$rules.$array[$i] }
    }
    for ($i=0; $i -lt $rules.webContentStyles.Count; $i++) {
        $values["webContentStyles[$i].target"] = [string]$rules.webContentStyles[$i].target
        for ($k=0; $k -lt $rules.webContentStyles[$i].styles.Count; $k++) {
            $values["webContentStyles[$i].styles[$k]"] = [string]$rules.webContentStyles[$i].styles[$k]
        }
    }
    return $values
}
function Read-Value([string]$keyPath, [string]$name) {
    $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($keyPath, $false)
    if (-not $key) { throw "Missing existing mod: $keyPath" }
    try {
        $present = $key.GetValueNames() -contains $name
        [pscustomobject]@{ exists=$present; value=$(if ($present) { $key.GetValue($name) } else { $null }); kind=$(if ($present) { $key.GetValueKind($name).ToString() } else { 'String' }) }
    } finally { $key.Close() }
}
function Equal-Value($a,$b) { ($a.exists -eq $b.exists) -and ((-not $a.exists) -or ($a.kind -eq $b.kind -and $a.value -ceq $b.value)) }
function Write-Value($change,$value) {
    $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($change.key,$true)
    try {
        if ($value.exists) { $key.SetValue($change.name,$value.value,[Microsoft.Win32.RegistryValueKind]$value.kind) }
        else { $key.DeleteValue($change.name,$false) }
    } finally { $key.Close() }
}
function Reload-Mods($changes) {
    foreach ($path in @($changes.key | Sort-Object -Unique)) {
        $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey(($path -replace '\\Settings$',''),$true)
        try { $key.SetValue('SettingsChangeTime',[int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds(),[Microsoft.Win32.RegistryValueKind]::DWord) }
        finally { $key.Close() }
    }
}
if ($Restore) {
    if (-not (Test-Path -LiteralPath $journalPath)) { throw 'No repair journal exists.' }
    $journal = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
    if ($journal.restored) { 'Already restored.'; return }
    $changes = @($journal.changes)
    foreach ($c in $changes) {
        $current = Read-Value $c.key $c.name
        # An interrupted apply can leave either the before or applied state.
        if (-not (Equal-Value $current $c.after) -and -not (Equal-Value $current $c.before)) { throw "Conflict; preserving newer setting: $($c.name)" }
    }
} else {
    if (Test-Path -LiteralPath $journalPath) {
        $prior = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
        if (-not $prior.restored) { throw "Existing repair journal; restore or review it first: $journalPath" }
    }
    $specs = @(
        @{id='windows-11-start-menu-styler'; before=(Flatten $baseline.startMenuStyles $baseline.startMenuTheme); after=(Flatten $profile.startMenuStyles $profile.startMenuTheme)},
        @{id='windows-11-notification-center-styler'; before=(Flatten $baseline.notificationCenterStyles $baseline.notificationCenterTheme); after=(Flatten $profile.notificationCenterStyles $profile.notificationCenterTheme)}
    )
    if ($IncludeTaskbar) {
        $specs += @{id='windows-11-taskbar-styler'; before=(Flatten $baseline.styler $baseline.styler.theme); after=(Flatten $profile.styler $profile.styler.theme)}
    }
    $changes = @(foreach ($s in $specs) {
        if ($SearchOnly -and $s.id -ne 'windows-11-start-menu-styler') { continue }
        $searchKeys = @()
        if ($SearchOnly) {
            foreach ($n in $s.before.Keys) {
                if ($n -match '^controlStyles\[(\d+)\]\.target$' -and $s.before[$n] -eq 'StartMenu.SearchBoxToggleButton') {
                    $prefix = "controlStyles[$($Matches[1])]."
                    $searchKeys += @($s.before.Keys | Where-Object { $_.StartsWith($prefix) })
                }
            }
        }
        foreach ($n in @(($s.before.Keys + $s.after.Keys) | Sort-Object -Unique)) {
            if ($SearchOnly -and $searchKeys -notcontains $n) { continue }
            $b = [pscustomobject]@{exists=$s.before.ContainsKey($n); value=$s.before[$n]; kind='String'}
            $a = [pscustomobject]@{exists=$s.after.ContainsKey($n); value=$s.after[$n]; kind='String'}
            if (Equal-Value $a $b) { continue }
            $key = "$mods\$($s.id)\Settings"
            $current = Read-Value $key $n
            if (Equal-Value $current $a) { continue }
            if (-not (Equal-Value $current $b)) { throw "Preimage conflict; preserving current setting: $($s.id) / $n" }
            [pscustomobject]@{key=$key; name=$n; before=$current; after=$a}
        }
    })
}
$changes | Select-Object key,name,@{n='Before';e={$_.before.value}},@{n='After';e={$_.after.value}} | Format-Table -Wrap
if (-not $Apply) { "Preview only: $($changes.Count) fields. No Windows settings changed."; return }
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { throw 'Requires an explicitly approved elevated run; no changes made.' }
if (-not $changes.Count) { 'No changes needed.'; return }
if (-not $Restore) {
    $journal = [pscustomobject]@{created=[DateTimeOffset]::Now.ToString('o'); restored=$false; changes=$changes}
    New-Item -ItemType Directory -Force -Path $work | Out-Null
    $journal | ConvertTo-Json -Depth 9 | Set-Content -LiteralPath $journalPath -Encoding utf8
}
# Recheck immediately before the first write.
foreach ($c in $changes) {
    $current = Read-Value $c.key $c.name
    $expected = if ($Restore) {$c.after} else {$c.before}
    if (-not (Equal-Value $current $expected) -and -not ($Restore -and (Equal-Value $current $c.before))) { throw "Concurrent edit: $($c.name)" }
}
foreach ($c in $changes) { Write-Value $c $(if ($Restore) {$c.before} else {$c.after}) }
Reload-Mods $changes
foreach ($c in $changes) {
    $expected = if ($Restore) {$c.before} else {$c.after}
    if (-not (Equal-Value (Read-Value $c.key $c.name) $expected)) { throw "Verification failed: $($c.name). Recovery journal: $journalPath" }
}
if ($Restore) {
    $journal.restored = $true
    $journal | ConvertTo-Json -Depth 9 | Set-Content -LiteralPath $journalPath -Encoding utf8
}
"Verified $($changes.Count) fields. Journal: $journalPath"
