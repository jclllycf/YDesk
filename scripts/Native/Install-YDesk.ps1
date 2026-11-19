# Installs YDesk for the current user only (no admin): copies it to
# %LOCALAPPDATA%\Programs\YDesk, starts it with Windows (HKCU Run), and adds
# Start menu entries for YDesk and for restoring the Windows taskbar/desktop.
# Without -Apply it only prints what it would do. -Uninstall reverses it.
param([switch]$Apply, [switch]$Uninstall)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$dest = Join-Path $env:LOCALAPPDATA 'Programs\YDesk'
$menu = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\YDesk'
$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$exe = Join-Path $dest 'ydesk.exe'
$startupTaskName='YDesk-Startup-'+[Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$startupTask=Get-ScheduledTask -TaskName $startupTaskName -ErrorAction SilentlyContinue
if($startupTask -and (@($startupTask.Actions).Count -ne 1 -or $startupTask.Actions.Execute -ne $exe)) {
    throw 'YDesk startup task points at a different command; inspect it before installing or uninstalling.'
}

function Stop-YDesk {
    $running = Get-Process ydesk -ErrorAction SilentlyContinue
    if (-not $running) { return }
    $path = ($running | Select-Object -First 1).Path
    & $path --quit
    $deadline = (Get-Date).AddSeconds(8)
    while ((Get-Process ydesk -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 200 }
    Get-Process ydesk -ErrorAction SilentlyContinue | Stop-Process -Force
}

function New-Shortcut([string]$Path, [string]$Target, [string]$Arguments, [string]$Description) {
    $shell = New-Object -ComObject WScript.Shell
    $link = $shell.CreateShortcut($Path)
    $link.TargetPath = $Target
    $link.Arguments = $Arguments
    $link.Description = $Description
    $link.WorkingDirectory = $dest
    $link.Save()
}

if ($Uninstall) {
    "Uninstalling YDesk for $env:USERNAME"
    if (-not $Apply) { 'Dry run: would quit YDesk, remove the Run entry, Start menu folder and program files.'; return }
    Stop-YDesk
    if (Test-Path $exe) { & $exe --restore-native }  # the Windows taskbar as before YDesk, if a crash left it covered
    Remove-ItemProperty -Path $runKey -Name YDesk -ErrorAction SilentlyContinue
    if($startupTask){Unregister-ScheduledTask -TaskName $startupTaskName -Confirm:$false}
    if (Test-Path $menu) { Remove-Item $menu -Recurse -Force }
    if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
    'YDesk uninstalled (your settings and log in %LOCALAPPDATA%\YDesk are kept).'
    return
}

$built = Join-Path $root '.local\ydesk\ydesk.exe'
if (-not (Test-Path $built)) { throw 'Build YDesk first: scripts\Native\Build-YDesk.ps1' }
$builtSettings = Join-Path $root '.local\ydesk\ydesk-settings.exe'
if (-not (Test-Path $builtSettings)) { throw 'Build YDesk Settings first: scripts\Native\Build-Settings.ps1' }
"Install YDesk for $env:USERNAME"
"  program : $dest"
"  autostart: HKCU Run\YDesk"
"  Start menu: $menu (YDesk, Restore Windows taskbar and desktop)"
if (-not $Apply) { 'Dry run only. Re-run with -Apply.'; return }

Stop-YDesk
New-Item -ItemType Directory -Force -Path $dest, $menu | Out-Null
Copy-Item -LiteralPath $built, "$built.manifest", $builtSettings, "$builtSettings.manifest" -Destination $dest -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Set-CleanDesktop.ps1'), (Join-Path $PSScriptRoot 'Set-MenuBar.ps1'), (Join-Path $PSScriptRoot 'Install-MenuBarMods.ps1'),
    (Join-Path $root 'modules\menu-bar\y-menu-bar.json') -Destination $dest -Force
$pwsh = (Get-Command pwsh -ErrorAction SilentlyContinue).Source
if (-not $pwsh) { $pwsh = (Get-Command powershell).Source }
New-Shortcut (Join-Path $menu 'YDesk.lnk') $exe '' 'YDesk desktop: dock, Start and Apps'
# YDesk Settings is an app of its own (ydesk-settings.exe): in the Start menu (so in Apps) and on the desktop.
$settingsExe = Join-Path $dest 'ydesk-settings.exe'
New-Shortcut (Join-Path $menu 'YDesk Settings.lnk') $settingsExe '' 'YDesk Settings: control everything YDesk does'
New-Shortcut (Join-Path ([Environment]::GetFolderPath('Desktop')) 'YDesk Settings.lnk') $settingsExe '' 'YDesk Settings: control everything YDesk does'
New-Shortcut (Join-Path $menu 'Restore Windows taskbar and desktop.lnk') $pwsh "-NoProfile -ExecutionPolicy Bypass -File `"$dest\Set-CleanDesktop.ps1`" -Restore" 'Bring back the Windows taskbar and desktop icons'
if(-not $startupTask){Set-ItemProperty -Path $runKey -Name YDesk -Value "`"$exe`""}
$journal = Join-Path $env:LOCALAPPDATA 'YDesk\install.json'
[ordered]@{ installedAt = (Get-Date).ToString('s'); program = $dest; startMenu = $menu; runValue = "`"$exe`""; sha256 = (Get-FileHash $exe).Hash } |
    ConvertTo-Json | Out-File -LiteralPath $journal -Encoding utf8
Start-Process -FilePath $exe
"Installed and started: $exe"
