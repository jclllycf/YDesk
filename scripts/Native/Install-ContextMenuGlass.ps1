# Installs only the reviewed local Context menu anchor mod. Default is a read-only plan.
# Restore disables our exact library; it preserves subsequent Windhawk edits.
param([switch]$Apply, [switch]$Restore)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$work = Join-Path $root '.local\shell-menu-glass-2026-11-03'
$journalPath = Join-Path $work 'context-install.json'
$id = 'windows-11-file-explorer-styler'
$keyPath = "HKLM:\SOFTWARE\Windhawk\Engine\Mods\$id"
function Hash([string]$p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash }
if ($Restore) {
    $j = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
    if ($j.restored) { 'Context menu mod already disabled.'; return }
    if (-not (Test-Path -LiteralPath $keyPath)) { throw 'Installed mod entry missing; inspect manually.' }
    if ((Get-ItemProperty -LiteralPath $keyPath).LibraryFileName -cne $j.library) { throw 'A newer mod is installed; preserving it.' }
    if (-not $Apply) { "Would disable only $id ($($j.library))."; return }
    New-ItemProperty -LiteralPath $keyPath -Name Disabled -PropertyType DWord -Value 1 -Force | Out-Null
    $j.restored = $true
    $j | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $journalPath -Encoding utf8
    'Context menu adapter disabled. Source and DLL retained for recovery.'
    return
}
$os = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
if ($os.CurrentBuildNumber -ne '26200' -or $os.UBR -ne 9711) { throw 'Context menu candidate supports only Windows 26200.9711.' }
if (Test-Path -LiteralPath $journalPath) { throw 'An installation journal already exists; review it before reinstalling.' }
if (Test-Path -LiteralPath $keyPath) { throw 'Existing Context menu mod preserved; this installer does not overwrite it.' }
$manifest = Get-Content -LiteralPath (Join-Path $work "explorer\latest-$id.json") -Raw | ConvertFrom-Json
$source = Join-Path $root '.local\third-party\file-explorer-styler\windows-11-file-explorer-styler.wh.cpp'
$built = Join-Path $work "explorer\64\$($manifest.library)"
if ($manifest.id -cne $id -or [IO.Path]::GetFileName($manifest.library) -cne $manifest.library) { throw 'Unexpected build identity.' }
if ((Hash $built) -cne $manifest.sha256 -or (Hash $source) -cne $manifest.sourceSha256) { throw 'Build/source hash mismatch.' }
$dll = Join-Path $env:ProgramData "Windhawk\Engine\Mods\64\$($manifest.library)"
$installedSource = Join-Path $env:ProgramData "Windhawk\ModsSource\$id.wh.cpp"
if ((Test-Path -LiteralPath $dll) -or (Test-Path -LiteralPath $installedSource)) { throw 'Destination already exists; preserving it.' }
"Context menu adapter: $id $($manifest.version), explorer.exe only, SHA256=$($manifest.sha256)"
if (-not $Apply) { 'Preview only. No files or registry settings changed.'; return }
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { throw 'Requires an elevated run.' }
$j = [pscustomobject]@{created=[DateTimeOffset]::Now.ToString('o'); library=$manifest.library; dll=$dll; source=$installedSource; sha256=$manifest.sha256; sourceSha256=$manifest.sourceSha256; restored=$false; state='prepared'}
$j | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $journalPath -Encoding utf8
try {
    Copy-Item -LiteralPath $built -Destination $dll
    Copy-Item -LiteralPath $source -Destination $installedSource
    if ((Hash $dll) -cne $manifest.sha256 -or (Hash $installedSource) -cne $manifest.sourceSha256) { throw 'Installed hash mismatch.' }
    # Keep it disabled until all fields have been written and checked.
    New-Item -Path $keyPath | Out-Null
    New-ItemProperty -LiteralPath $keyPath -Name Disabled -Value 1 -PropertyType DWord | Out-Null
    New-Item -Path (Join-Path $keyPath 'Settings') | Out-Null
    $config = Get-Content -LiteralPath (Join-Path $root 'modules\menu-bar\context-menu-glass.json') -Raw | ConvertFrom-Json
    $values = @{theme=$config.theme; backgroundTranslucentEffect=$config.backgroundTranslucentEffect; backgroundTranslucentEffectRegion=$config.backgroundTranslucentEffectRegion; xamlDiagnosticsHandling=$config.xamlDiagnosticsHandling}
    foreach ($array in @('styleConstants','themeResourceVariables')) {
        for ($i=0;$i -lt $config.$array.Count;$i++) {$values["$array[$i]"]=[string]$config.$array[$i]}
    }
    for ($i=0;$i -lt $config.controlStyles.Count;$i++) {
        $values["controlStyles[$i].target"]=$config.controlStyles[$i].target
        for ($k=0;$k -lt $config.controlStyles[$i].styles.Count;$k++) {$values["controlStyles[$i].styles[$k]"]=$config.controlStyles[$i].styles[$k]}
    }
    $settingsPath=Join-Path $keyPath 'Settings'
    foreach ($name in $values.Keys) {
        New-ItemProperty -LiteralPath $settingsPath -Name $name -Value $values[$name] -PropertyType String | Out-Null
        if ((Get-ItemPropertyValue -LiteralPath $settingsPath -Name $name) -cne $values[$name]) {throw "Setting verification failed: $name"}
    }
    New-ItemProperty -LiteralPath $settingsPath -Name explorerFrameContainerHeight -Value 0 -PropertyType DWord | Out-Null

    foreach ($pair in @(@('LibraryFileName',$manifest.library),@('Include','explorer.exe'),@('Exclude',''),@('Architecture','x86-64'),@('Version',$manifest.version))) {
        New-ItemProperty -LiteralPath $keyPath -Name $pair[0] -Value $pair[1] -PropertyType String | Out-Null
    }
    New-ItemProperty -LiteralPath $keyPath -Name SettingsChangeTime -Value ([int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) -PropertyType DWord | Out-Null
    $installed = Get-ItemProperty -LiteralPath $keyPath
    if ($installed.LibraryFileName -cne $manifest.library -or $installed.Include -cne 'explorer.exe') { throw 'Installed metadata mismatch.' }
    New-ItemProperty -LiteralPath $keyPath -Name Disabled -Value 0 -PropertyType DWord -Force | Out-Null
    $j.state = 'enabled'
    $j | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $journalPath -Encoding utf8
    "Context menu adapter enabled; no Explorer restart. Journal: $journalPath"
} catch {
    if (Test-Path -LiteralPath $keyPath) {
        $current = Get-ItemProperty -LiteralPath $keyPath
        if (-not $current.LibraryFileName -or $current.LibraryFileName -ceq $manifest.library) {
            New-ItemProperty -LiteralPath $keyPath -Name Disabled -Value 1 -PropertyType DWord -Force | Out-Null
        }
    }
    throw
}
