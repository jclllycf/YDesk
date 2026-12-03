# Builds and packages Your Desk (YDesk) Modular Release Artifacts for GitHub Releases:
# 1. YDesk-Setup-v<Version>.exe      (~1.6 MB standalone bilingual GUI installer & modular updater)
# 2. YDesk-Core-v<Version>.zip       (~10 MB Component 1: Core & Glass Beautification)
# 3. YDesk-PowerToys-v<Version>.zip  (~486 MB Component 2: Curated PowerToys Suite — optional)
# 4. YDesk-Inject-v<Version>.zip     (~7 MB Component 3: System Injection & Shell Enhancements — optional)
# 5. YDesk-Update-v<Version>.zip     (~13 MB lightweight in-place auto-update payload for Settings)
# 6. SHA256SUMS.txt & release-manifest.json
param(
    [ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version = '1.0.2',
    [string]$OutputDirectory = '.local/release-v1.0.2',
    [string]$PowerToysHost,
    [string]$ShellBaselineDirectory,
    [string]$AcceptedFullArchive,
    [switch]$DeployLocalUpdater
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$outRoot = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$outRoot.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Release output directory must be within .local'
}

$buildDir    = Join-Path $OutputDirectory 'build'
$coreStage   = Join-Path $outRoot 'stage-core'
$ptStage     = Join-Path $outRoot 'stage-powertoys'
$injectStage = Join-Path $outRoot 'stage-inject'
$updateStage = Join-Path $outRoot 'stage-update'
$distDir     = Join-Path $outRoot 'dist'

if (Test-Path $outRoot) { throw "Release output already exists: $outRoot" }
New-Item -ItemType Directory -Force -Path $coreStage, $ptStage, $injectStage, $updateStage, $distDir | Out-Null

$builtDir = Join-Path $root $buildDir
$installedDir = Join-Path $env:LOCALAPPDATA 'Programs\YDesk'
$userDataDir = Join-Path $env:LOCALAPPDATA 'YDesk'
$defaultProfile = Join-Path $root 'native\ydesk\default-profile'

if ($AcceptedFullArchive) {
    $acceptedPath = [IO.Path]::GetFullPath($AcceptedFullArchive)
    if (!(Test-Path -LiteralPath $acceptedPath -PathType Leaf)) { throw "Accepted archive not found: $acceptedPath" }

    "=== [1/5] Building Modular YDesk Setup & Extracting Accepted Baseline Payload ==="
    & (Join-Path $PSScriptRoot 'Build-Setup.ps1') -OutputDirectory $buildDir
    & (Join-Path $PSScriptRoot 'Set-YDeskProcessIdentity.ps1') -Exe (Join-Path $builtDir 'ydesk-setup.exe') -Version "$Version.0"

    $acceptedDir = Join-Path $outRoot 'accepted-extracted'
    New-Item -ItemType Directory -Force -Path $acceptedDir | Out-Null
    & tar.exe -xf $acceptedPath -C $acceptedDir
    if ($LASTEXITCODE -ne 0) { throw 'Failed to extract accepted baseline archive' }

    "=== [2/5] Staging Modular Component 1: Core & Glass Beautification ==="
    foreach ($file in @('ydesk.exe', 'ydesk.exe.manifest', 'ydesk-settings.exe', 'ydesk-settings.exe.manifest', 'Grant-ShellPanelsAccess.ps1')) {
        $src = Join-Path $acceptedDir $file
        if (Test-Path -LiteralPath $src) { Copy-Item -LiteralPath $src -Destination $coreStage -Force }
    }
    Copy-Item -LiteralPath (Join-Path $builtDir 'ydesk-setup.exe'), (Join-Path $builtDir 'ydesk-setup.exe.manifest') -Destination $coreStage -Force
    Set-Content -LiteralPath (Join-Path $coreStage 'version.txt') -Value $Version -Encoding ascii

    foreach ($sub in @('ShellPanels', 'ShellGlass')) {
        $srcSub = Join-Path $acceptedDir $sub
        if (Test-Path -LiteralPath $srcSub) {
            & robocopy $srcSub (Join-Path $coreStage $sub) /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
            if ($LASTEXITCODE -ge 8) { throw "Failed copying $sub" }
        }
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $coreStage 'DefaultProfile') | Out-Null
    foreach ($pf in @('dock.tsv', 'launcher-layout.tsv', 'start-pins.txt', 'statusbar-layout.ini')) {
        $srcPf = Join-Path $acceptedDir "DefaultProfile\$pf"
        if (!(Test-Path -LiteralPath $srcPf)) { $srcPf = Join-Path $defaultProfile $pf }
        if (Test-Path -LiteralPath $srcPf) { Copy-Item -LiteralPath $srcPf -Destination (Join-Path $coreStage "DefaultProfile\$pf") -Force }
    }

    "=== [3/5] Staging Modular Component 2 (PowerToys) & Component 3 (System Injection) ==="
    foreach ($sub in @('Modules\PowerToys', 'Modules\ColorPicker')) {
        $srcSub = Join-Path $acceptedDir $sub
        if (Test-Path -LiteralPath $srcSub) {
            & robocopy $srcSub (Join-Path $ptStage $sub) /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 /XF *.old *.previous *.temporary *.log backup_restore_settings.json | Out-Null
            if ($LASTEXITCODE -ge 8) { throw "Failed copying $sub" }
        }
    }
    $pkgSrc = Join-Path $acceptedDir 'Modules\ydesk-pkg.exe'
    if (Test-Path -LiteralPath $pkgSrc) {
        New-Item -ItemType Directory -Force -Path (Join-Path $ptStage 'Modules') | Out-Null
        Copy-Item -LiteralPath $pkgSrc -Destination (Join-Path $ptStage 'Modules\ydesk-pkg.exe') -Force
    }

    $injSrc = Join-Path $acceptedDir 'Modules\Inject'
    if (Test-Path -LiteralPath $injSrc) {
        & robocopy $injSrc (Join-Path $injectStage 'Modules\Inject') /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
        if ($LASTEXITCODE -ge 8) { throw 'Failed copying Modules\Inject' }
    }
    $symSrc = Join-Path $acceptedDir 'DefaultProfile\inject'
    if (Test-Path -LiteralPath $symSrc) {
        & robocopy $symSrc (Join-Path $injectStage 'DefaultProfile\inject') /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
        if ($LASTEXITCODE -ge 8) { throw 'Failed copying DefaultProfile\inject' }
    }

    # Build backward-compatible lightweight YDesk-Update package (Core + Inject binaries + ydesk-pt-host + ydesk-pkg)
    & robocopy $coreStage $updateStage /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
    if (Test-Path -LiteralPath (Join-Path $injectStage 'Modules\Inject')) {
        & robocopy (Join-Path $injectStage 'Modules\Inject') (Join-Path $updateStage 'Modules\Inject') /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
    }
    $ptHostSrc = Join-Path $ptStage 'Modules\PowerToys\ydesk-pt-host.exe'
    if (Test-Path -LiteralPath $ptHostSrc) {
        New-Item -ItemType Directory -Force -Path (Join-Path $updateStage 'Modules\PowerToys') | Out-Null
        Copy-Item -LiteralPath $ptHostSrc -Destination (Join-Path $updateStage 'Modules\PowerToys\ydesk-pt-host.exe') -Force
    }
    if (Test-Path -LiteralPath $pkgSrc) {
        New-Item -ItemType Directory -Force -Path (Join-Path $updateStage 'Modules') | Out-Null
        Copy-Item -LiteralPath $pkgSrc -Destination (Join-Path $updateStage 'Modules\ydesk-pkg.exe') -Force
    }
} else {
    "=== [1/5] Building YDesk Core, Settings, Setup/Updater, Control Center & Inject Mods ==="
    & (Join-Path $PSScriptRoot 'Build-YDesk.ps1') -OutputDirectory $buildDir
    & (Join-Path $PSScriptRoot 'Build-Settings.ps1') -OutputDirectory $buildDir
    & (Join-Path $PSScriptRoot 'Build-Setup.ps1') -OutputDirectory $buildDir
    & (Join-Path $root 'scripts\ControlCenter\Build-ControlCenterStandalone.ps1') -OutDir (Join-Path $outRoot 'cc-build')
    & (Join-Path $PSScriptRoot 'Build-Inject.ps1') -OutputDirectory (Join-Path $OutputDirectory 'inject-build')

    $ccDll = Join-Path $outRoot 'cc-build\ydesk-control-center.dll'
    $injectBuild = Join-Path $outRoot 'inject-build'
    $shellBaselineEntries = @{
        'pinyin-glass-tap.dll'         = 'ShellPanels/InputGlass/pinyin-glass-tap.dll'
        'ydesk-hardware-osd-glass.dll' = 'ShellPanels/HardwareOsd/ydesk-hardware-osd-glass.dll'
        'ydesk-shell-glass-tap.dll'    = 'ShellGlass/ydesk-shell-glass-tap.dll'
        'xamldump.exe'                 = 'ShellGlass/xamldump.exe'
    }

    "=== [2/5] Staging Modular Component 1: Core & Glass Beautification ==="
    New-Item -ItemType Directory -Force -Path `
        (Join-Path $coreStage 'ShellPanels\Notification'), `
        (Join-Path $coreStage 'ShellPanels\InputGlass'), `
        (Join-Path $coreStage 'ShellPanels\HardwareOsd'), `
        (Join-Path $coreStage 'ShellPanels\PtGlass'), `
        (Join-Path $coreStage 'DefaultProfile') | Out-Null

    Copy-Item -LiteralPath `
        (Join-Path $builtDir 'ydesk.exe'), `
        (Join-Path $builtDir 'ydesk.exe.manifest'), `
        (Join-Path $builtDir 'ydesk-settings.exe'), `
        (Join-Path $builtDir 'ydesk-settings.exe.manifest'), `
        (Join-Path $builtDir 'ydesk-setup.exe'), `
        (Join-Path $builtDir 'ydesk-setup.exe.manifest'), `
        (Join-Path $PSScriptRoot 'Grant-ShellPanelsAccess.ps1') `
        -Destination $coreStage -Force

    Copy-Item -LiteralPath $ccDll -Destination (Join-Path $coreStage 'ShellPanels\ydesk-control-center.dll') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\xamldump.exe') -Destination (Join-Path $coreStage 'ShellPanels\xamldump.exe') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\ydesk-shell-panels-tap.dll') -Destination (Join-Path $coreStage 'ShellPanels\ydesk-shell-panels-tap.dll') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\Notification\xamldump.exe') -Destination (Join-Path $coreStage 'ShellPanels\Notification\xamldump.exe') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\Notification\ydesk-notification-panels-tap.dll') -Destination (Join-Path $coreStage 'ShellPanels\Notification\ydesk-notification-panels-tap.dll') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\InputGlass\pinyin-glass-preview.exe') -Destination (Join-Path $coreStage 'ShellPanels\InputGlass\pinyin-glass-preview.exe') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\InputGlass\pinyin-glass-tap.dll') -Destination (Join-Path $coreStage 'ShellPanels\InputGlass\pinyin-glass-tap.dll') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\HardwareOsd\xamldump.exe') -Destination (Join-Path $coreStage 'ShellPanels\HardwareOsd\xamldump.exe') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\HardwareOsd\ydesk-hardware-osd-glass.dll') -Destination (Join-Path $coreStage 'ShellPanels\HardwareOsd\ydesk-hardware-osd-glass.dll') -Force
    Copy-Item -Path (Join-Path $builtDir 'ShellPanels\PtGlass\*') -Destination (Join-Path $coreStage 'ShellPanels\PtGlass') -Force
    Set-Content -LiteralPath (Join-Path $coreStage 'version.txt') -Value $Version -Encoding ascii

    if ($ShellBaselineDirectory) {
        foreach ($name in $shellBaselineEntries.Keys) {
            $target = Join-Path $coreStage $shellBaselineEntries[$name]
            New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
            Copy-Item -LiteralPath (Join-Path $ShellBaselineDirectory $name) -Destination $target -Force
        }
    }
    foreach ($profileFile in @('dock.tsv', 'launcher-layout.tsv', 'start-pins.txt', 'statusbar-layout.ini')) {
        $srcProfile = Join-Path $defaultProfile $profileFile
        if (Test-Path $srcProfile) { Copy-Item -LiteralPath $srcProfile -Destination (Join-Path $coreStage "DefaultProfile\$profileFile") -Force }
    }

    "=== [3/5] Staging Modular Component 2 (PowerToys) & Component 3 (System Injection) ==="
    if (Test-Path (Join-Path $installedDir 'Modules\PowerToys')) {
        & robocopy (Join-Path $installedDir 'Modules\PowerToys') (Join-Path $ptStage 'Modules\PowerToys') /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 /XF *.old *.previous *.temporary *.log backup_restore_settings.json | Out-Null
        if ($LASTEXITCODE -ge 8) { throw 'Copying the PowerToys module payload failed' }
        if ($PowerToysHost) { Copy-Item -LiteralPath $PowerToysHost -Destination (Join-Path $ptStage 'Modules\PowerToys\ydesk-pt-host.exe') -Force }
    }
    if (Test-Path (Join-Path $installedDir 'Modules\ColorPicker')) {
        & robocopy (Join-Path $installedDir 'Modules\ColorPicker') (Join-Path $ptStage 'Modules\ColorPicker') /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 /XF *.old *.previous *.temporary *.log | Out-Null
    }
    $pkgExe = Join-Path $installedDir 'Modules\ydesk-pkg.exe'
    if (Test-Path $pkgExe) {
        New-Item -ItemType Directory -Force -Path (Join-Path $ptStage 'Modules') | Out-Null
        Copy-Item -LiteralPath $pkgExe -Destination (Join-Path $ptStage 'Modules\ydesk-pkg.exe') -Force
    }

    New-Item -ItemType Directory -Force -Path (Join-Path $injectStage 'Modules\Inject\Mods'), (Join-Path $injectStage 'DefaultProfile\inject') | Out-Null
    Copy-Item -LiteralPath (Join-Path $injectBuild 'ydesk-inject.exe') -Destination (Join-Path $injectStage 'Modules\Inject\ydesk-inject.exe') -Force
    Copy-Item -Path (Join-Path $injectBuild 'Mods\*.dll') -Destination (Join-Path $injectStage 'Modules\Inject\Mods') -Force
    Copy-Item -LiteralPath (Join-Path $injectBuild 'Mods\ydesk-filesizes-worker.exe') -Destination (Join-Path $injectStage 'Modules\Inject\Mods') -Force
    if (Test-Path (Join-Path $userDataDir 'inject\symbols')) {
        & robocopy (Join-Path $userDataDir 'inject\symbols') (Join-Path $injectStage 'DefaultProfile\inject\symbols') /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
    }

    & robocopy $coreStage $updateStage /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
    & robocopy (Join-Path $injectStage 'Modules\Inject') (Join-Path $updateStage 'Modules\Inject') /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
    if (Test-Path (Join-Path $ptStage 'Modules\PowerToys\ydesk-pt-host.exe')) {
        New-Item -ItemType Directory -Force -Path (Join-Path $updateStage 'Modules\PowerToys') | Out-Null
        Copy-Item -LiteralPath (Join-Path $ptStage 'Modules\PowerToys\ydesk-pt-host.exe') -Destination (Join-Path $updateStage 'Modules\PowerToys\ydesk-pt-host.exe') -Force
    }
    if (Test-Path $pkgExe) {
        New-Item -ItemType Directory -Force -Path (Join-Path $updateStage 'Modules') | Out-Null
        Copy-Item -LiteralPath $pkgExe -Destination (Join-Path $updateStage 'Modules\ydesk-pkg.exe') -Force
    }

    foreach ($stage in @($coreStage, $ptStage, $injectStage, $updateStage)) {
        $owned = @('ydesk.exe', 'ydesk-settings.exe', 'ydesk-setup.exe', 'Modules\Inject\ydesk-inject.exe',
            'Modules\PowerToys\ydesk-pt-host.exe', 'Modules\ydesk-pkg.exe', 'ShellPanels\InputGlass\pinyin-glass-preview.exe',
            'ShellPanels\PtGlass\ydesk-pt-attach.exe', 'ShellPanels\xamldump.exe', 'ShellPanels\Notification\xamldump.exe',
            'ShellPanels\HardwareOsd\xamldump.exe') |
            ForEach-Object { Join-Path $stage $_ } | Where-Object { Test-Path -LiteralPath $_ }
        if ($owned) { & (Join-Path $PSScriptRoot 'Set-YDeskProcessIdentity.ps1') -Exe $owned -Version "$Version.0" }
    }
}

"=== [4/5] Compressing Modular Release Archives ==="
$setupDist  = Join-Path $distDir "YDesk-Setup-v$Version.exe"
$coreZip    = Join-Path $distDir "YDesk-Core-v$Version.zip"
$ptZip      = Join-Path $distDir "YDesk-PowerToys-v$Version.zip"
$injectZip  = Join-Path $distDir "YDesk-Inject-v$Version.zip"
$updateZip  = Join-Path $distDir "YDesk-Update-v$Version.zip"

Copy-Item -LiteralPath (Join-Path $coreStage 'ydesk-setup.exe') -Destination $setupDist -Force

function New-ZipFromDir([string]$SourceDir, [string]$DestZip) {
    Push-Location $SourceDir
    try {
        & tar.exe -a -cf $DestZip *
        if ($LASTEXITCODE -ne 0) { throw "Failed to create archive $DestZip" }
    } finally { Pop-Location }
}

New-ZipFromDir $coreStage   $coreZip
New-ZipFromDir $ptStage     $ptZip
New-ZipFromDir $injectStage $injectZip
New-ZipFromDir $updateStage $updateZip

"=== [5/5] Writing Checksums and Release Manifest ==="
$artifacts = @(Get-ChildItem $distDir -File | Sort-Object Name)
$sums = foreach ($a in $artifacts) {
    $h = (Get-FileHash -LiteralPath $a.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    "$h  $($a.Name)"
}
$sums | Set-Content -LiteralPath (Join-Path $distDir 'SHA256SUMS.txt') -Encoding utf8

$manifest = [ordered]@{
    product     = 'Your Desk (YDesk)'
    shortName   = 'ydesk'
    version     = $Version
    generatedAt = [DateTime]::UtcNow.ToString('o')
    languages   = @('zh-CN', 'en-US')
    updateMode  = 'in-place-sync-preserve-user-state'
    components  = [ordered]@{
        core      = [ordered]@{ required = $true;  recommended = $true; archive = "YDesk-Core-v$Version.zip" }
        powertoys = [ordered]@{ required = $false; recommended = $true; archive = "YDesk-PowerToys-v$Version.zip" }
        inject    = [ordered]@{ required = $false; recommended = $true; archive = "YDesk-Inject-v$Version.zip" }
    }
    artifacts   = @(foreach ($a in $artifacts) {
        [ordered]@{
            name   = $a.Name
            bytes  = $a.Length
            sizeMB = [math]::Round($a.Length / 1MB, 2)
            sha256 = (Get-FileHash -LiteralPath $a.FullName -Algorithm SHA256).Hash
        }
    })
}
$manifest | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $distDir 'release-manifest.json') -Encoding utf8

if ($DeployLocalUpdater) {
    Copy-Item -LiteralPath (Join-Path $coreStage 'ydesk-setup.exe') -Destination (Join-Path $installedDir 'ydesk-setup.exe') -Force
    Copy-Item -LiteralPath (Join-Path $coreStage 'ydesk-setup.exe.manifest') -Destination (Join-Path $installedDir 'ydesk-setup.exe.manifest') -Force
}

$manifest.artifacts | Format-Table -AutoSize | Out-Host
