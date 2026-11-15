param([switch]$Smoke,[switch]$MaterialProbe,[ValidateSet('Glass','Saved')][string]$Preset='Glass')
$ErrorActionPreference = 'Stop'
$taskRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$taskExe = Join-Path $taskRoot 'src/YDesktop.Host/bin/Debug/net10.0-windows10.0.26100.0/win-x64/YDesktop.Preview.exe'
if (-not (Test-Path -LiteralPath $taskExe)) { throw 'Preview has not been built. Run scripts/Build.ps1 first.' }
$taskIdentity = [Security.Principal.WindowsIdentity]::GetCurrent()
$taskPrincipal = [Security.Principal.WindowsPrincipal]::new($taskIdentity)
if ($taskPrincipal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run the preview from a non-elevated PowerShell window.' }
$taskArguments = @('--project-root', ('"' + $taskRoot + '"'))
if ($Smoke) { $taskArguments += '--smoke' }
if ($MaterialProbe) { $taskArguments += '--material-probe' }
if ($Preset -eq 'Glass') { $taskArguments += '--glass-preview' }
# This is the visible, interactive prototype requested by the user, not a background service.
$taskProcess = Start-Process -FilePath $taskExe -WorkingDirectory $taskRoot -ArgumentList $taskArguments -PassThru
"Preview started: PID=$($taskProcess.Id). Use Dock menu > Exit preview, or scripts/Stop-Preview.ps1."
