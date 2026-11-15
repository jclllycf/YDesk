# Sends one PowerShell command to the YDesk sandbox agent and waits for its result.
# Example: ./Invoke-YDeskSandbox.ps1 -Name shot -Script 'Save-Screen -Name dock1 -Region full'
param(
    [Parameter(Mandatory)][string]$Name,
    [Parameter(Mandatory)][string]$Script,
    [int]$TimeoutSec = 200
)
$ErrorActionPreference = 'Stop'
$io = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\.local\sandbox-ydesk\io'))
$stamp = Get-Date -Format 'HHmmssfff'
$id = "$stamp-$Name"
$done = Join-Path $io "out\$id.done"
Set-Content -LiteralPath (Join-Path $io "cmd\$id.ps1") -Value $Script -Encoding utf8
$deadline = (Get-Date).AddSeconds($TimeoutSec)
while (-not (Test-Path -LiteralPath $done)) {
    if ((Get-Date) -gt $deadline) { throw "Sandbox did not finish '$id' within $TimeoutSec s (is the agent running?)" }
    Start-Sleep -Milliseconds 250
}
$code = (Get-Content -LiteralPath $done -Raw).Trim()
$log = Join-Path $io "out\$id.log"
if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log }
$err = "$log.err"
if ((Test-Path -LiteralPath $err) -and (Get-Item -LiteralPath $err).Length -gt 0) { 'STDERR:'; Get-Content -LiteralPath $err }
"[exit $code]"
