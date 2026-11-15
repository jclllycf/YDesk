# Run normally. Windows requests elevation only for the shell configuration;
# the installed YDesk process is restored/restarted with the invoking user.
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$work = Join-Path $root '.local\codex-repair-2026-11-03'
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if ($admin) { throw 'Run this entry point without elevation so YDesk remains an ordinary user process.' }
# Check file ownership/backups before restoring any system setting.
& (Join-Path $PSScriptRoot 'Update-YDeskCandidate.ps1') -Restore
$hostExe = (Get-Process -Id $PID).Path
$wrapper = Join-Path $PSScriptRoot 'Invoke-RepairDeployment.ps1'
$started = [DateTimeOffset]::Now
$child = Start-Process -FilePath $hostExe -Verb RunAs -WindowStyle Hidden -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-File',('"' + $wrapper + '"'),'-Restore') -PassThru
$child.WaitForExit()
$result = Get-Content -LiteralPath (Join-Path $work 'elevated-restore-status.json') -Raw | ConvertFrom-Json
if (-not $result.success -or [DateTimeOffset]::Parse($result.completed) -lt $started) { throw 'Shell restore did not succeed; see the elevated restore log.' }
& (Join-Path $PSScriptRoot 'Update-YDeskCandidate.ps1') -Restore -Apply
'This repair batch was restored. YDesk continues to use the pre-deployment version.'
