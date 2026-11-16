# Host side: runs the Color Picker chain in a disposable Windows Sandbox with NO PowerToys installed.
# The cached official PowerToys build is mapped read-only; results come back through a writable folder.
param([string]$Payload = (Join-Path $PSScriptRoot '..\..\.local\modules-bulk-r19-2026-11-13\payload\PowerToys'), [string]$Io = (Join-Path $PSScriptRoot '..\..\.local\modules-r31\sandbox-io'))
$ErrorActionPreference = 'Stop'
$Payload = (Resolve-Path $Payload).Path
if (Test-Path $Io) { Remove-Item $Io -Recurse -Force }
New-Item -ItemType Directory -Force "$Io\out" | Out-Null
$stage = Join-Path (Split-Path $Io) 'sandbox-stage'; New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item (Join-Path $PSScriptRoot 'ColorPicker-Guest.ps1') $stage -Force
$config = "<Configuration><vGPU>Enable</vGPU><Networking>Disable</Networking><MappedFolders>" +
 "<MappedFolder><HostFolder>$Payload</HostFolder><SandboxFolder>C:\PT</SandboxFolder><ReadOnly>true</ReadOnly></MappedFolder>" +
 "<MappedFolder><HostFolder>$stage</HostFolder><SandboxFolder>C:\PTStage</SandboxFolder><ReadOnly>true</ReadOnly></MappedFolder>" +
 "<MappedFolder><HostFolder>$((Resolve-Path $Io).Path)</HostFolder><SandboxFolder>C:\YIO</SandboxFolder><ReadOnly>false</ReadOnly></MappedFolder></MappedFolders>" +
 "<LogonCommand><Command>powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File C:\PTStage\ColorPicker-Guest.ps1</Command></LogonCommand></Configuration>"
$raw = & wsb start --config $config --raw | Out-String
$id = ($raw | ConvertFrom-Json).Id
if (-not $id) { throw "wsb start did not return an id: $raw" }
Start-Process wsb -ArgumentList @('connect', '--id', $id) -WindowStyle Hidden
"sandbox $id started"
$deadline = (Get-Date).AddMinutes(8)
while (-not (Test-Path "$Io\out\DONE") -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 5 }
if (Test-Path "$Io\out\result.json") { Get-Content "$Io\out\result.json" -Raw } else { 'NO RESULT within 8 minutes' }
& wsb stop --id $id | Out-Null
