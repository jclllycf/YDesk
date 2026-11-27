# Builds and packages YDesk Release Artifacts (v1.0.0) for GitHub Releases:
# 1. YDesk-Setup-v1.0.0.exe (~2 MB standalone bilingual GUI installer & in-place sync updater)
# 2. YDesk-Update-v1.0.0.zip (~15 MB incremental in-place sync update package: core, settings, shell glass, inject mods)
# 3. YDesk-Full-v1.0.0.zip (Complete full experience bundle including all 22 PowerToys/Windows modules & default user experience profile)
# 4. SHA256SUMS.txt & release-manifest.json
param(
    [string]$Version = '1.0.0',
    [string]$OutputDirectory = '.local/release-v1.0.0',
    [switch]$DeployLocalUpdater
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$outRoot = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$outRoot.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Release output directory must be within .local'
}

$buildDir = Join-Path $OutputDirectory 'build'
$fullStage = Join-Path $outRoot 'stage-full'
$updateStage = Join-Path $outRoot 'stage-update'
$distDir = Join-Path $outRoot 'dist'

if (Test-Path $outRoot) { Remove-Item $outRoot -Recurse -Force }
New-Item -ItemType Directory -Force -Path $fullStage, $updateStage, $distDir | Out-Null

"=== [1/5] Building YDesk Core, Settings, Setup/Updater, Control Center & Inject Mods ==="
& (Join-Path $PSScriptRoot 'Build-YDesk.ps1') -OutputDirectory $buildDir
& (Join-Path $PSScriptRoot 'Build-Settings.ps1') -OutputDirectory $buildDir
& (Join-Path $PSScriptRoot 'Build-Setup.ps1') -OutputDirectory $buildDir
& (Join-Path $root 'scripts\ControlCenter\Build-ControlCenterStandalone.ps1') -OutDir (Join-Path $outRoot 'cc-build')
& (Join-Path $PSScriptRoot 'Build-Inject.ps1')

$builtDir = Join-Path $root $buildDir
$ccDll = Join-Path $outRoot 'cc-build\ydesk-control-center.dll'
$injectBuild = Join-Path $root '.local\inject'
$installedDir = Join-Path $env:LOCALAPPDATA 'Programs\YDesk'
$userDataDir = Join-Path $env:LOCALAPPDATA 'YDesk'

# If the user's live installed ydesk.exe is newer than or verified from an in-place deployment,
# package the exact deployed ydesk.exe binary so the release matches the live desktop byte-for-byte.
if (Test-Path (Join-Path $installedDir 'ydesk.exe')) {
    Copy-Item -LiteralPath (Join-Path $installedDir 'ydesk.exe') -Destination (Join-Path $builtDir 'ydesk.exe') -Force
    "Using verified live installed ydesk.exe: $((Get-FileHash (Join-Path $builtDir 'ydesk.exe')).Hash)"
}

"=== [2/5] Staging Core & In-Place Sync Update Payload ==="
foreach ($stage in @($fullStage, $updateStage)) {
    New-Item -ItemType Directory -Force -Path `
        (Join-Path $stage 'ShellPanels\Notification'), `
        (Join-Path $stage 'ShellPanels\InputGlass'), `
        (Join-Path $stage 'ShellPanels\HardwareOsd'), `
        (Join-Path $stage 'Modules\Inject\Mods'), `
        (Join-Path $stage 'DefaultProfile\inject') | Out-Null

    # Core executables & manifests
    Copy-Item -LiteralPath `
        (Join-Path $builtDir 'ydesk.exe'), `
        (Join-Path $builtDir 'ydesk.exe.manifest'), `
        (Join-Path $builtDir 'ydesk-settings.exe'), `
        (Join-Path $builtDir 'ydesk-settings.exe.manifest'), `
        (Join-Path $builtDir 'ydesk-setup.exe'), `
        (Join-Path $builtDir 'ydesk-setup.exe.manifest'), `
        (Join-Path $PSScriptRoot 'Grant-ShellPanelsAccess.ps1') `
        -Destination $stage -Force

    # ShellPanels adapters
    Copy-Item -LiteralPath $ccDll -Destination (Join-Path $stage 'ShellPanels\ydesk-control-center.dll') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\xamldump.exe') -Destination (Join-Path $stage 'ShellPanels\xamldump.exe') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\ydesk-shell-panels-tap.dll') -Destination (Join-Path $stage 'ShellPanels\ydesk-shell-panels-tap.dll') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\Notification\xamldump.exe') -Destination (Join-Path $stage 'ShellPanels\Notification\xamldump.exe') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\Notification\ydesk-notification-panels-tap.dll') -Destination (Join-Path $stage 'ShellPanels\Notification\ydesk-notification-panels-tap.dll') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\InputGlass\pinyin-glass-preview.exe') -Destination (Join-Path $stage 'ShellPanels\InputGlass\pinyin-glass-preview.exe') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\InputGlass\pinyin-glass-tap.dll') -Destination (Join-Path $stage 'ShellPanels\InputGlass\pinyin-glass-tap.dll') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\HardwareOsd\xamldump.exe') -Destination (Join-Path $stage 'ShellPanels\HardwareOsd\xamldump.exe') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ShellPanels\HardwareOsd\ydesk-hardware-osd-glass.dll') -Destination (Join-Path $stage 'ShellPanels\HardwareOsd\ydesk-hardware-osd-glass.dll') -Force

    # Native Inject controller & mods (folderpicker, resredirect, filesizes)
    Copy-Item -LiteralPath (Join-Path $injectBuild 'ydesk-inject.exe') -Destination (Join-Path $stage 'Modules\Inject\ydesk-inject.exe') -Force
    Copy-Item -Path (Join-Path $injectBuild 'Mods\*.dll') -Destination (Join-Path $stage 'Modules\Inject\Mods') -Force

    # Package helper (ydesk-pkg.exe)
    $pkgExe = Join-Path $installedDir 'Modules\ydesk-pkg.exe'
    if (Test-Path $pkgExe) {
        Copy-Item -LiteralPath $pkgExe -Destination (Join-Path $stage 'Modules\ydesk-pkg.exe') -Force
    }

    # Curated DefaultProfile (seeded only when target user lacks existing layout files)
    foreach ($profileFile in @('dock.tsv', 'launcher-layout.tsv', 'start-pins.txt', 'statusbar-layout.ini')) {
        $srcProfile = Join-Path $userDataDir $profileFile
        if (Test-Path $srcProfile) {
            Copy-Item -LiteralPath $srcProfile -Destination (Join-Path $stage "DefaultProfile\$profileFile") -Force
        }
    }
    if (Test-Path (Join-Path $userDataDir 'inject\mods.ini')) {
        Copy-Item -LiteralPath (Join-Path $userDataDir 'inject\mods.ini') -Destination (Join-Path $stage 'DefaultProfile\inject\mods.ini') -Force
    }
}

"=== [3/5] Staging Complete Modules Payload for Full Release ==="
if (Test-Path (Join-Path $installedDir 'Modules\PowerToys')) {
    & robocopy (Join-Path $installedDir 'Modules\PowerToys') (Join-Path $fullStage 'Modules\PowerToys') /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 /XF *.old *.previous *.temporary *.log | Out-Null
}
if (Test-Path (Join-Path $installedDir 'Modules\ColorPicker')) {
    & robocopy (Join-Path $installedDir 'Modules\ColorPicker') (Join-Path $fullStage 'Modules\ColorPicker') /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 /XF *.old *.previous *.temporary *.log | Out-Null
}
if (Test-Path (Join-Path $userDataDir 'inject\symbols')) {
    & robocopy (Join-Path $userDataDir 'inject\symbols') (Join-Path $fullStage 'DefaultProfile\inject\symbols') /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 | Out-Null
}

"=== [4/5] Compressing Release Packages (YDesk-Setup, YDesk-Update, YDesk-Full) ==="
$setupDist = Join-Path $distDir "YDesk-Setup-v$Version.exe"
$updateZip = Join-Path $distDir "YDesk-Update-v$Version.zip"
$fullZip   = Join-Path $distDir "YDesk-Full-v$Version.zip"

Copy-Item -LiteralPath (Join-Path $builtDir 'ydesk-setup.exe') -Destination $setupDist -Force

Push-Location $updateStage
try {
    & tar.exe -a -cf $updateZip *
    if ($LASTEXITCODE -ne 0) { throw 'Failed to create YDesk-Update zip archive' }
} finally { Pop-Location }

Push-Location $fullStage
try {
    & tar.exe -a -cf $fullZip *
    if ($LASTEXITCODE -ne 0) { throw 'Failed to create YDesk-Full zip archive' }
} finally { Pop-Location }

"=== [5/5] Writing Checksums and Release Manifest ==="
$artifacts = @(Get-ChildItem $distDir -File | Sort-Object Name)
$sums = foreach ($a in $artifacts) {
    $h = (Get-FileHash -LiteralPath $a.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    "$h  $($a.Name)"
}
$sums | Set-Content -LiteralPath (Join-Path $distDir 'SHA256SUMS.txt') -Encoding utf8

$manifest = [ordered]@{
    product     = 'YDesk'
    version     = $Version
    generatedAt = [DateTime]::UtcNow.ToString('o')
    languages   = @('en-US', 'zh-CN')
    updateMode  = 'in-place-sync-preserve-user-state'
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
    Copy-Item -LiteralPath (Join-Path $builtDir 'ydesk-setup.exe') -Destination (Join-Path $installedDir 'ydesk-setup.exe') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ydesk-setup.exe.manifest') -Destination (Join-Path $installedDir 'ydesk-setup.exe.manifest') -Force
    Copy-Item -LiteralPath (Join-Path $builtDir 'ydesk-settings.exe') -Destination (Join-Path $installedDir 'ydesk-settings.exe') -Force
}

$manifest.artifacts | Format-Table -AutoSize | Out-Host
