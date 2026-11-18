# Stages the PowerToys runtime YDesk ships for the selected modules: the official build files (MIT),
# minus the pieces of PowerToys YDesk replaces (Runner, Settings app, tray, updater) or does not ship
# (unselected modules). Output: <Dest>\Modules\PowerToys + <Dest>\Modules\ydesk-pt-host.exe
param([Parameter(Mandatory)][string]$Dest,
      [string]$Source = (Join-Path $PSScriptRoot '..\..\.local\modules-bulk-r19-2026-11-13\payload\PowerToys'),
      [string]$HostExe = (Join-Path $PSScriptRoot '..\..\.local\pt-host\ydesk-pt-host.exe'))
$ErrorActionPreference = 'Stop'
$Source = (Resolve-Path $Source).Path
$pt = Join-Path $Dest 'Modules\PowerToys'
New-Item -ItemType Directory -Force $pt | Out-Null
$excludeFiles = @('PowerToys.exe', 'PowerToys.ActionRunner.exe', 'PowerToys.Update.exe', 'PowerToys.Settings.exe', 'PowerToys.Settings.Cli.exe', 'PowerToys.QuickAccess.exe', 'PowerToys.PowerLauncher.exe', 'PowerToys.ZoomIt.exe',
    'PowerToys.FancyZones.exe', 'PowerToys.FancyZonesEditor.exe', 'FancyZonesCLI.exe', 'PowerToys.Workspaces*.exe', 'PowerToys.KeyboardManagerEditorUI.exe', 'PowerToys.Hosts.exe', 'PowerToys.MouseWithoutBorders*.exe', 'PowerToys.LightSwitch.Cli.exe',
    'PowerToys.PowerDisplay.exe', 'PowerToys.PowerDisplay.Cli.exe', 'PowerToys.MouseJump.WinUI3.exe', 'PowerToys.Awake.exe', 'PowerToys.ColorPickerUI.*', '*.msix', 'Microsoft.CmdPal.Ext.PowerToys.exe', 'PowerToys.DSC.exe',
    'PowerToys.*PreviewHandler.exe', 'PowerToys.*ThumbnailProvider.exe', 'FileLocksmithCLI.exe', 'PowerToys.ImageResizerCLI.exe', 'PowerToys.AdvancedPaste.Cli.exe', 'PowerToys.ShortcutGuide.IndexYmlGenerator.exe', 'PowerToys.CmdPalModuleInterface.dll')
$excludeDirs = @('CmdPal', 'Assets\Settings', 'Assets\Hosts', 'Assets\KeyboardManager', 'Assets\KeyboardManagerEditor', 'Assets\PowerDisplay', 'Assets\FileLocksmith', 'Assets\ImageResizer', 'Assets\NewPlus', 'Assets\PowerRename', 'Assets\Peek', 'Assets\RegistryPreview', 'Assets\ColorPicker')
$args = @($Source, $pt, '/E', '/NFL', '/NDL', '/NJH', '/NJS', '/NP', '/R:1', '/W:1', '/XF') + $excludeFiles + @('/XD') + ($excludeDirs | ForEach-Object { Join-Path $Source $_ })
& robocopy @args | Out-Null
Copy-Item $HostExe (Join-Path $Dest 'Modules\PowerToys\ydesk-pt-host.exe') -Force
$bytes = (Get-ChildItem (Join-Path $Dest 'Modules') -Recurse -File | Measure-Object Length -Sum).Sum
"staged $((Get-ChildItem $pt -Recurse -File | Measure-Object).Count) files, $([math]::Round($bytes / 1MB)) MB -> $Dest\Modules"
