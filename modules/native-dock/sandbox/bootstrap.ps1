# Logon script for the disposable Windows Sandbox test machine.
# Sets up portable Windhawk with the staged mods, a colourful test wallpaper,
# dark mode, then starts the command agent. Nothing here touches the host.
$ErrorActionPreference = 'Continue'
New-Item -ItemType Directory -Force -Path 'C:\YIO\out' | Out-Null
Start-Transcript -Path 'C:\YIO\out\bootstrap.log' -Force | Out-Null

function Write-Utf16Ini([string]$Path, [string[]]$Lines) {
    [IO.File]::WriteAllLines($Path, $Lines, [Text.UnicodeEncoding]::new($false, $true))
}

# Dark, transparent Windows look, like the user's desktop.
$personalize = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize'
New-Item -Path $personalize -Force | Out-Null
Set-ItemProperty -Path $personalize -Name AppsUseLightTheme -Value 0 -Type DWord
Set-ItemProperty -Path $personalize -Name SystemUsesLightTheme -Value 0 -Type DWord
Set-ItemProperty -Path $personalize -Name EnableTransparency -Value 1 -Type DWord

. 'C:\YStage\helpers.ps1'
$ErrorActionPreference = 'Continue'
Copy-Item 'C:\YStage\wallpaper\quiet-test.png' 'C:\Users\Public\quiet-test.png' -Force
Set-Wallpaper 'C:\Users\Public\quiet-test.png'

# Portable Windhawk (engine only; the editor UI and compiler are not needed).
$wh = 'C:\Windhawk'
Copy-Item 'C:\YStage\windhawk' $wh -Recurse -Force
Write-Utf16Ini "$wh\windhawk.ini" @('[Storage]', 'Portable=1', 'CompilerPath=Compiler', 'EnginePath=Engine\1.7.3', 'UIPath=UI', 'AppDataPath=AppData', 'RegistryKey=HKLM\SOFTWARE\Windhawk')
Write-Utf16Ini "$wh\Engine\1.7.3\engine.ini" @('[Storage]', 'Portable=1', 'AppDataPath=..\..\AppData\Engine', 'RegistryKey=HKLM\SOFTWARE\Windhawk\Engine')
$mods = "$wh\AppData\Engine\Mods"
New-Item -ItemType Directory -Force -Path "$mods\64" | Out-Null
Copy-Item 'C:\YStage\mods\64\*' "$mods\64\" -Force
Copy-Item 'C:\YIO\config\*.ini' "$mods\" -Force

# Sandbox-only Explorer restart so the dark theme reaches the taskbar.
Stop-Process -Name explorer -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 3
if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { Start-Process explorer.exe }
Start-Sleep -Seconds 4
Start-Process -FilePath "$wh\windhawk.exe" -ArgumentList '-tray-only'
"windhawk started $(Get-Date -Format s)"

# A few real apps so the dock shows running indicators and window switching.
Start-Sleep -Seconds 6
Start-Process explorer.exe 'C:\YStage'
Start-Process cmd.exe
Start-Sleep -Seconds 2

Start-Process -FilePath powershell.exe -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'C:\YStage\agent.ps1') -WindowStyle Hidden
"bootstrap done $(Get-Date -Format s)"
Stop-Transcript | Out-Null
