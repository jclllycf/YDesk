# Starts a disposable Windows Sandbox with the current YDesk build, for tests
# that need real clicks and keys (drag to reorder, menus, Start, Apps) without
# touching the user's desktop. Commands are sent with Invoke-YDeskSandbox.ps1;
# closing the sandbox window discards everything inside it.
# -MenuBar also sets up portable Windhawk with the menu-bar mods
# (modules/menu-bar/y-menu-bar.json): the user's compiled Taskbar, Start Menu
# and Notification Center Styler DLLs, plus Taskbar on top built from its
# official source (.local/third-party/build). Host Windhawk is only read.
param([switch]$MenuBar)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\NativeDock\NativeDock.psm1') -Force
$root = Get-NativeDockProjectRoot
$base = Join-Path $root '.local\sandbox-ydesk'
$stage = Join-Path $base 'stage'
$io = Join-Path $base 'io'
foreach ($d in $stage, $io) { if (Test-Path -LiteralPath $d) { Remove-Item -LiteralPath $d -Recurse -Force } }
foreach ($d in 'ydesk', 'wallpaper') { New-Item -ItemType Directory -Force -Path (Join-Path $stage $d) | Out-Null }
foreach ($d in 'cmd', 'out', 'running') { New-Item -ItemType Directory -Force -Path (Join-Path $io $d) | Out-Null }

$built = Join-Path $root '.local\ydesk\ydesk.exe'
if (-not (Test-Path -LiteralPath $built)) { throw 'Build YDesk first: scripts\Native\Build-YDesk.ps1' }
Copy-Item -LiteralPath $built, "$built.manifest" -Destination (Join-Path $stage 'ydesk')
Copy-Item -LiteralPath (Join-Path $root 'modules\native-dock\sandbox\helpers.ps1'), (Join-Path $root 'modules\native-dock\sandbox\agent.ps1') -Destination $stage
& (Join-Path $PSScriptRoot 'New-TestWallpaper.ps1') -Path (Join-Path $stage 'wallpaper\quiet-test.png')

$engineRel = 'Engine\1.7.3'
if ($MenuBar) {
    $windhawkRoot = 'C:\Program Files\Windhawk'
    $hostMods = 'C:\ProgramData\Windhawk\Engine\Mods\64'
    $ini = Get-Content -LiteralPath (Join-Path $windhawkRoot 'windhawk.ini') -Encoding Unicode
    $engineRel = ($ini | Where-Object { $_ -like 'EnginePath=*' }) -replace '^EnginePath=', ''
    foreach ($d in 'windhawk', 'mods\64', 'mods-config') { New-Item -ItemType Directory -Force -Path (Join-Path $stage $d) | Out-Null }
    Copy-Item -LiteralPath (Join-Path $windhawkRoot 'windhawk.exe'), (Join-Path $windhawkRoot 'windhawk-x64-helper.exe') -Destination (Join-Path $stage 'windhawk')
    Copy-Item -LiteralPath (Join-Path $windhawkRoot 'Engine') -Destination (Join-Path $stage 'windhawk') -Recurse
    foreach ($runtime in 'libc++.whl', 'libunwind.whl', 'windhawk-mod-shim.dll') { Copy-Item -LiteralPath (Join-Path $hostMods $runtime) -Destination (Join-Path $stage 'mods\64') }

    $menu = Get-Content -LiteralPath (Join-Path $root 'modules\menu-bar\y-menu-bar.json') -Raw -Encoding utf8 | ConvertFrom-Json
    $configDir = Join-Path $stage 'mods-config'
    # The user's own compiled stylers, with the menu-bar settings.
    $stylers = [ordered]@{
        'windows-11-taskbar-styler' = Get-StylerSettings -DockProfile $menu
        'windows-11-start-menu-styler' = [ordered]@{ theme = $menu.startMenuTheme }
        'windows-11-notification-center-styler' = [ordered]@{ theme = $menu.notificationCenterTheme }
    }
    foreach ($id in $stylers.Keys) {
        $key = Get-ItemProperty "HKLM:\SOFTWARE\Windhawk\Engine\Mods\$id"
        Copy-Item -LiteralPath (Join-Path $hostMods $key.LibraryFileName) -Destination (Join-Path $stage 'mods\64')
        Write-WindhawkModIni -Path (Join-Path $configDir "$id.ini") -LibraryFileName $key.LibraryFileName -Version $key.Version -Include $key.Include -Settings $stylers[$id]
    }
    # Taskbar on top, taskbar height and the clock, built from their official sources.
    $built = [ordered]@{
        'taskbar-on-top' = @{ settings = $menu.taskbarOnTop; include = 'explorer.exe|StartMenuExperienceHost.exe|ShellExperienceHost.exe|ShellHost.exe'; exclude = $menu.taskbarOnTopExcludeCustom }
        'taskbar-icon-size' = @{ settings = $menu.taskbarHeight; include = 'explorer.exe'; exclude = '' }
        'taskbar-clock-customization' = @{ settings = $menu.clock; include = 'explorer.exe'; exclude = '' }
    }
    foreach ($id in $built.Keys) {
        $latest = Get-Content -LiteralPath (Join-Path $root ".local\third-party\build\latest-$id.json") -Raw | ConvertFrom-Json
        Copy-Item -LiteralPath (Join-Path $root ".local\third-party\build\64\$($latest.library)") -Destination (Join-Path $stage 'mods\64')
        $settings = [ordered]@{}
        foreach ($p in $built[$id].settings.PSObject.Properties) { $settings[$p.Name] = $p.Value }
        Write-WindhawkModIni -Path (Join-Path $configDir "$id.ini") -LibraryFileName $latest.library -Version $latest.version `
            -Include $built[$id].include -ExcludeCustom $built[$id].exclude -Settings $settings
    }
}

@'
# Logon script: theme, a colourful wallpaper, animations on (the sandbox turns
# them off), portable Windhawk if staged, a few windows, YDesk, then the agent.
$ErrorActionPreference = 'Continue'
New-Item -ItemType Directory -Force -Path 'C:\YIO\out' | Out-Null
Start-Transcript -Path 'C:\YIO\out\bootstrap.log' -Force | Out-Null
$light = [int](Test-Path 'C:\YStage\windhawk')   # the menu-bar test matches the user's light mode
$personalize = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize'
New-Item -Path $personalize -Force | Out-Null
Set-ItemProperty -Path $personalize -Name AppsUseLightTheme -Value $light -Type DWord
Set-ItemProperty -Path $personalize -Name SystemUsesLightTheme -Value $light -Type DWord
Set-ItemProperty -Path $personalize -Name EnableTransparency -Value 1 -Type DWord
. 'C:\YStage\helpers.ps1'
$ErrorActionPreference = 'Continue'
Copy-Item 'C:\YStage\wallpaper\quiet-test.png' 'C:\Users\Public\quiet-test.png' -Force
Set-Wallpaper 'C:\Users\Public\quiet-test.png'
Add-Type -Namespace YB -Name Spi -MemberDefinition '[DllImport("user32.dll")] public static extern bool SystemParametersInfo(uint a, uint b, IntPtr c, uint d);'
[void][YB.Spi]::SystemParametersInfo(0x1043, 0, [IntPtr]1, 3)  # SPI_SETCLIENTAREAANIMATION on
if (Test-Path 'C:\YStage\windhawk') {
    function Write-Utf16Ini([string]$Path, [string[]]$Lines) { [IO.File]::WriteAllLines($Path, $Lines, [Text.UnicodeEncoding]::new($false, $true)) }
    $wh = 'C:\Windhawk'
    Copy-Item 'C:\YStage\windhawk' $wh -Recurse -Force
    Write-Utf16Ini "$wh\windhawk.ini" @('[Storage]', 'Portable=1', 'CompilerPath=Compiler', 'EnginePath=__ENGINE__', 'UIPath=UI', 'AppDataPath=AppData', 'RegistryKey=HKLM\SOFTWARE\Windhawk')
    Write-Utf16Ini "$wh\__ENGINE__\engine.ini" @('[Storage]', 'Portable=1', 'AppDataPath=..\..\AppData\Engine', 'RegistryKey=HKLM\SOFTWARE\Windhawk\Engine')
    $mods = "$wh\AppData\Engine\Mods"
    New-Item -ItemType Directory -Force -Path "$mods\64" | Out-Null
    Copy-Item 'C:\YStage\mods\64\*' "$mods\64\" -Force
    Copy-Item 'C:\YStage\mods-config\*.ini' "$mods\" -Force
    # Sandbox-only Explorer restart so the theme reaches the taskbar.
    Stop-Process -Name explorer -Force -ErrorAction SilentlyContinue
    Start-Sleep -Seconds 3
    if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { Start-Process explorer.exe }
    Start-Sleep -Seconds 4
    Start-Process -FilePath "$wh\windhawk.exe" -ArgumentList '-tray-only'
    "windhawk started $(Get-Date -Format s)"
    Start-Sleep -Seconds 8
}
Copy-Item 'C:\YStage\ydesk' 'C:\YDesk' -Recurse -Force
New-Item -ItemType Directory -Force -Path "$env:USERPROFILE\Desktop\Projects" | Out-Null
'notes' | Out-File "$env:USERPROFILE\Desktop\notes.txt"
Start-Process explorer.exe 'C:\YStage'
Start-Process cmd.exe
Start-Sleep -Seconds 3
$env:YDESK_TRACE = '1'
Start-Process 'C:\YDesk\ydesk.exe'
Start-Process -FilePath powershell.exe -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'C:\YStage\agent.ps1') -WindowStyle Hidden
"bootstrap done $(Get-Date -Format s)"
Stop-Transcript | Out-Null
'@.Replace('__ENGINE__', $engineRel) | Out-File -LiteralPath (Join-Path $stage 'bootstrap.ps1') -Encoding utf8

# Windhawk mods that hook Explorer by symbol download Microsoft's public symbols, so the menu-bar test needs the network.
$networking = if ($MenuBar) { 'Enable' } else { 'Disable' }
$config = "<Configuration><VGpu>Enable</VGpu><Networking>$networking</Networking><MemoryInMB>6144</MemoryInMB><ClipboardRedirection>Disable</ClipboardRedirection>" +
    "<MappedFolders><MappedFolder><HostFolder>$stage</HostFolder><SandboxFolder>C:\YStage</SandboxFolder><ReadOnly>true</ReadOnly></MappedFolder>" +
    "<MappedFolder><HostFolder>$io</HostFolder><SandboxFolder>C:\YIO</SandboxFolder><ReadOnly>false</ReadOnly></MappedFolder></MappedFolders>" +
    "<LogonCommand><Command>powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File C:\YStage\bootstrap.ps1</Command></LogonCommand></Configuration>"
$raw = & wsb start --config $config --raw | Out-String
$id = [regex]::Match($raw, '[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}').Value
if (-not $id) { throw "wsb start did not return a sandbox id: $raw" }
"Sandbox $id started; connecting (the logon script runs once the window opens)."
Start-Process -FilePath wsb -ArgumentList @('connect', '--id', $id) -WindowStyle Hidden
$id
