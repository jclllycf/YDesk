# Installs the Windhawk mods the slim menu bar needs: the official "Taskbar
# height and icon size" and "Taskbar Clock Customization" (both by m417z,
# built unchanged from their published source with Windhawk's own compiler by
# scripts/NativeDock/Build-NativeDockMod.ps1 into .local/third-party/build),
# and YDesk's own "Y Start at the Dock" (Start opens above the dock), the way
# Windhawk installs a mod: the DLL in its mods folder, the source in
# ModsSource, the registry entry (enabled, explorer.exe). Windhawk loads them
# live; Explorer is not restarted. Mods already installed are left alone.
# Run elevated (Windhawk lives under HKLM / ProgramData). -Restore removes
# exactly what this script added, from its journal.
param([switch]$Apply, [switch]$Restore)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$build = Join-Path $root '.local\third-party\build'
$data = 'C:\ProgramData\Windhawk'
$mods = 'HKLM:\SOFTWARE\Windhawk\Engine\Mods'
$journalPath = Join-Path $env:LOCALAPPDATA 'YDesk\menu-bar-mods.json'
# Official mods built from their published source, and YDesk's own
# (modules/menu-bar/mods, built with -LocalMod into .local/menu-bar/build).
$catalog = @(
    @{ id = 'taskbar-icon-size'; build = $build; source = Join-Path $root '.local\third-party\taskbar-icon-size\taskbar-icon-size.wh.cpp'; include = 'explorer.exe' },
    @{ id = 'taskbar-clock-customization'; build = $build; source = Join-Path $root '.local\third-party\taskbar-clock-customization\taskbar-clock-customization.wh.cpp'; include = 'explorer.exe' },
    @{ id = 'local@y-start-at-dock'; build = Join-Path $root '.local\menu-bar\build'; source = Join-Path $root 'modules\menu-bar\mods\y-start-at-dock.wh.cpp'; include = 'StartMenuExperienceHost.exe' },
    # Opens a tray app's own menu from the menu bar's pinned items.
    @{ id = 'local@y-tray-menu'; build = Join-Path $root '.local\menu-bar\build'; source = Join-Path $root 'modules\menu-bar\mods\y-tray-menu.wh.cpp'; include = 'explorer.exe' }
)
$previous = if (Test-Path $journalPath) { @((Get-Content $journalPath -Raw | ConvertFrom-Json).installed) } else { @() }
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)

if ($Restore) {
    if (-not (Test-Path $journalPath)) { 'No menu-bar mods journal; nothing to remove.'; return }
    if (-not $admin) { throw 'Run elevated.' }
    $j = Get-Content $journalPath -Raw | ConvertFrom-Json
    foreach ($m in $j.installed) {
        $key = Join-Path $mods $m.id
        # Only what this script put there (a later reinstall from Windhawk is kept).
        if ((Test-Path $key) -and (Get-ItemProperty $key).LibraryFileName -eq $m.library) {
            New-ItemProperty -Path $key -Name Disabled -Value 1 -PropertyType DWord -Force | Out-Null
            Start-Sleep -Milliseconds 800  # let Windhawk unload it first
            Remove-Item $key -Recurse -Force
            Remove-Item -LiteralPath $m.dll, $m.source -Force -ErrorAction SilentlyContinue
            "removed $($m.id)"
        }
    }
    Rename-Item $journalPath ("menu-bar-mods.removed-{0}.json" -f (Get-Date -Format 'yyyyMMdd-HHmmss'))
    return
}

$plan = foreach ($entry in $catalog) {
    $id = $entry.id
    $latest = Get-Content -LiteralPath (Join-Path $entry.build "latest-$id.json") -Raw | ConvertFrom-Json
    $key = Join-Path $mods $id
    if (Test-Path $key) {
        # A mod this script installed is updated to a newer build; any other is left alone.
        $installedLibrary = (Get-ItemProperty $key).LibraryFileName
        $ours = $previous | Where-Object { $_.id -eq $id -and $_.library -eq $installedLibrary }
        if (-not $ours -or $installedLibrary -eq $latest.library) { "  $id : already installed, left alone"; continue }
    }
    $dll = Join-Path $entry.build "64\$($latest.library)"
    if ((Get-FileHash -LiteralPath $dll).Hash -ne $latest.sha256) { throw "$id build does not match its record." }
    if ((Get-FileHash -LiteralPath $entry.source).Hash -ne $latest.sourceSha256) { throw "$id source does not match its record." }
    [pscustomobject]@{ id = $id; version = $latest.version; library = $latest.library; built = $dll; sourceFile = $entry.source; include = $entry.include }
}
"Menu-bar Windhawk mods:"
$plan | ForEach-Object { if ($_ -is [string]) { $_ } else { "  $($_.id) $($_.version) : install $($_.library)" } }
$todo = @($plan | Where-Object { $_ -isnot [string] })
if (-not $Apply) { 'Dry run only. Re-run elevated with -Apply.'; return }
if (-not $admin) { throw 'Run elevated.' }
if (-not $todo) { 'Nothing to install.'; return }

$journal = if (Test-Path $journalPath) { Get-Content $journalPath -Raw | ConvertFrom-Json } else { [pscustomobject]@{ createdAt = (Get-Date).ToString('s'); installed = @() } }
$now = [int][DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
foreach ($m in $todo) {
    $dll = Join-Path $data "Engine\Mods\64\$($m.library)"
    $source = Join-Path $data "ModsSource\$($m.id).wh.cpp"
    Copy-Item -LiteralPath $m.built -Destination $dll -Force
    Copy-Item -LiteralPath $m.sourceFile -Destination $source -Force
    $key = Join-Path $mods $m.id
    New-Item -Path (Join-Path $key 'Settings') -Force | Out-Null
    foreach ($v in @(
            @('LibraryFileName', $m.library, 'String'), @('Include', $m.include, 'String'), @('Exclude', '', 'String'),
            @('Architecture', 'x86-64', 'String'), @('Version', $m.version, 'String'), @('SettingsChangeTime', $now, 'DWord'), @('Disabled', 0, 'DWord'))) {
        New-ItemProperty -Path $key -Name $v[0] -Value $v[1] -PropertyType $v[2] -Force | Out-Null
    }
    # An update replaces this script's earlier entry (the old DLL stays until Windhawk lets go of it).
    $journal.installed = @(@($journal.installed | Where-Object { $_.id -ne $m.id }) + [pscustomobject]@{ id = $m.id; version = $m.version; library = $m.library; dll = $dll; source = $source })
    "installed $($m.id) $($m.version)"
}
New-Item -ItemType Directory -Force -Path (Split-Path $journalPath) | Out-Null
$journal | ConvertTo-Json -Depth 5 | Out-File -LiteralPath $journalPath -Encoding utf8
"Journal: $journalPath (undo: this script with -Restore)"
