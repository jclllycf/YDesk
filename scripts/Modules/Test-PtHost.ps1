# Loads one original PowerToys module DLL into ydesk-pt-host.exe, enables it, lists hotkeys, optionally fires a hotkey, disables, quits.
param([Parameter(Mandatory)][string]$Dll, [Parameter(Mandatory)][string]$PtDir, [string]$HostExe = (Join-Path $PSScriptRoot '..\..\.local\pt-host\ydesk-pt-host.exe'), [int]$HotkeyIndex = -1, [int]$Seconds = 4, [string[]]$Watch = @(), [scriptblock]$AfterEnable = $null)
$ErrorActionPreference = 'Stop'
$psi = New-Object System.Diagnostics.ProcessStartInfo (Resolve-Path $HostExe).Path
$psi.Arguments = "`"$PtDir`" `"$Dll`""
$psi.UseShellExecute = $false; $psi.RedirectStandardInput = $true; $psi.RedirectStandardOutput = $true; $psi.CreateNoWindow = $true
$before = @{}; foreach ($n in $Watch) { $before[$n] = @(Get-Process -Name $n -ErrorAction SilentlyContinue).Count }
$p = [System.Diagnostics.Process]::Start($psi)
$lines = New-Object System.Collections.Generic.List[string]
$script:readTask = $null
function Drain([int]$ms) {
    $end = (Get-Date).AddMilliseconds($ms)
    while ((Get-Date) -lt $end) {
        if ($null -eq $script:readTask) { $script:readTask = $p.StandardOutput.ReadLineAsync() }
        if ($script:readTask.Wait(100)) { $l = $script:readTask.Result; $script:readTask = $null; if ($null -eq $l) { return }; $lines.Add($l) }
    }
}
Drain 3000
$p.StandardInput.WriteLine('enable'); Drain ($Seconds * 1000)
foreach ($n in $Watch) { "process '$n' running while enabled: $(@(Get-Process -Name $n -ErrorAction SilentlyContinue).Count) (before: $($before[$n]))" }
if ($AfterEnable) { & $AfterEnable }
if ($HotkeyIndex -ge 0) { $p.StandardInput.WriteLine("hotkey $HotkeyIndex"); Drain 1500 }
$p.StandardInput.WriteLine('disable'); Drain 2500
foreach ($n in $Watch) { "process '$n' after disable: $(@(Get-Process -Name $n -ErrorAction SilentlyContinue).Count)" }
$p.StandardInput.WriteLine('quit'); [void]$p.WaitForExit(6000)
if (-not $p.HasExited) { 'host did not exit; stopping own host process'; $p.Kill() }
$lines
"host exit code: $($p.ExitCode)"
foreach ($n in $Watch) { "process '$n' after host exit: $(@(Get-Process -Name $n -ErrorAction SilentlyContinue).Count)" }
