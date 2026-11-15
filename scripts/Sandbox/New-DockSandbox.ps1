# Prepares (and optionally launches) the disposable Windows Sandbox test
# machine for the native dock: portable Windhawk engine copied from the local
# install, the freshly built Y Quiet Dock mod, the user's compiled Taskbar
# Styler DLL and the Quiet Glass profile. Host Windhawk/registry are only read.
param(
    [switch]$Launch,
    [switch]$NoStyler,
    [switch]$NoMotion,
    [string]$WindhawkRoot = 'C:\Program Files\Windhawk',
    [string]$WindhawkData = 'C:\ProgramData\Windhawk'
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\NativeDock\NativeDock.psm1') -Force
$root = Get-NativeDockProjectRoot
$sandboxRoot = Join-Path $root '.local\sandbox'
$stage = Join-Path $sandboxRoot 'stage'
$io = Join-Path $sandboxRoot 'io'

if (Get-Process WindowsSandboxRemoteSession, WindowsSandboxServer -ErrorAction SilentlyContinue) {
    throw 'A Windows Sandbox is already running. Close it first (its contents are discarded).'
}
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
if (Test-Path -LiteralPath $io) { Remove-Item -LiteralPath $io -Recurse -Force }
foreach ($d in 'windhawk', 'mods\64', 'wallpaper') { New-Item -ItemType Directory -Force -Path (Join-Path $stage $d) | Out-Null }
foreach ($d in 'config', 'cmd', 'out', 'running') { New-Item -ItemType Directory -Force -Path (Join-Path $io $d) | Out-Null }

# Portable engine: executables + Engine folder only.
Copy-Item -LiteralPath (Join-Path $WindhawkRoot 'windhawk.exe'), (Join-Path $WindhawkRoot 'windhawk-x64-helper.exe') -Destination (Join-Path $stage 'windhawk')
Copy-Item -LiteralPath (Join-Path $WindhawkRoot 'Engine') -Destination (Join-Path $stage 'windhawk') -Recurse

$hostMods = Join-Path $WindhawkData 'Engine\Mods\64'
foreach ($runtime in 'libc++.whl', 'libunwind.whl', 'windhawk-mod-shim.dll') {
    Copy-Item -LiteralPath (Join-Path $hostMods $runtime) -Destination (Join-Path $stage 'mods\64')
}

$dockProfile = Read-QuietGlassProfile
$configDir = Join-Path $io 'config'

if (-not $NoMotion) {
    $latest = Get-Content -LiteralPath (Join-Path $root '.local\native-dock\build\latest.json') -Raw | ConvertFrom-Json
    Copy-Item -LiteralPath (Join-Path $root ".local\native-dock\build\64\$($latest.library)") -Destination (Join-Path $stage 'mods\64')
    Write-WindhawkModIni -Path (Join-Path $configDir 'y-quiet-dock.ini') -LibraryFileName $latest.library -Version $latest.version `
        -Settings (Get-MotionSettings -DockProfile $dockProfile -DiagnosticsPath 'C:\YIO\out\taskbar-tree.txt')
}

if (-not $NoStyler) {
    $stylerKey = Get-ItemProperty 'HKLM:\SOFTWARE\Windhawk\Engine\Mods\windows-11-taskbar-styler'
    Copy-Item -LiteralPath (Join-Path $hostMods $stylerKey.LibraryFileName) -Destination (Join-Path $stage 'mods\64')
    Write-WindhawkModIni -Path (Join-Path $configDir 'windows-11-taskbar-styler.ini') -LibraryFileName $stylerKey.LibraryFileName `
        -Version $stylerKey.Version -Settings (Get-StylerSettings -DockProfile $dockProfile)
}

Copy-Item -Path (Join-Path $root 'modules\native-dock\sandbox\*.ps1') -Destination $stage
& (Join-Path $PSScriptRoot 'New-TestWallpaper.ps1') -Path (Join-Path $stage 'wallpaper\quiet-test.png')

$wsb = Join-Path $sandboxRoot 'YQuietDock.wsb'
@"
<Configuration>
  <VGpu>Enable</VGpu>
  <Networking>Enable</Networking>
  <MemoryInMB>6144</MemoryInMB>
  <ClipboardRedirection>Disable</ClipboardRedirection>
  <MappedFolders>
    <MappedFolder><HostFolder>$stage</HostFolder><SandboxFolder>C:\YStage</SandboxFolder><ReadOnly>true</ReadOnly></MappedFolder>
    <MappedFolder><HostFolder>$io</HostFolder><SandboxFolder>C:\YIO</SandboxFolder><ReadOnly>false</ReadOnly></MappedFolder>
  </MappedFolders>
  <LogonCommand><Command>powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File C:\YStage\bootstrap.ps1</Command></LogonCommand>
</Configuration>
"@ | Out-File -LiteralPath $wsb -Encoding utf8

"Stage ready: $stage"
"Sandbox config: $wsb"
if ($Launch) {
    Start-Process -FilePath (Join-Path $env:SystemRoot 'System32\WindowsSandbox.exe') -ArgumentList ('"' + $wsb + '"')
    'Windows Sandbox launching. Closing its window discards everything inside it.'
}
