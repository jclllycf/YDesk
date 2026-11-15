# Read-mostly live check on the real desktop after an approved install:
# captures only the taskbar strip, glides the pointer along the dock (no
# clicks), measures shell Explorer CPU, then puts the pointer back.
param([string]$OutDir = (Join-Path $PSScriptRoot '..\..\.artifacts\native-dock\live'))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$liveOut = (Resolve-Path $OutDir).Path
# The helpers set $script:OutDir for the sandbox; point it back here.
. (Join-Path $PSScriptRoot '..\..\modules\native-dock\sandbox\helpers.ps1')
$script:OutDir = $liveOut
$stamp = Get-Date -Format 'HHmmss'

Add-Type -MemberDefinition '[DllImport("user32.dll")] public static extern bool GetCursorPos(out System.Drawing.Point p); [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);' -Name Live -Namespace YLive -ReferencedAssemblies System.Drawing.Primitives -ErrorAction SilentlyContinue
$saved = [Drawing.Point]::Empty; [void][YLive.Live]::GetCursorPos([ref]$saved)
$shellPid = [uint32]0; [void][YLive.Live]::GetWindowThreadProcessId([YSandbox.Native]::FindWindow('Shell_TrayWnd', $null), [ref]$shellPid)
$shell = Get-Process -Id $shellPid
function CpuMs { $shell.Refresh(); $shell.TotalProcessorTime.TotalMilliseconds }

$tb = Get-TaskbarRect
$buttons = @(Get-TaskbarButtons | Where-Object { $_.CY -gt $tb.Top -and $_.Class -notlike 'SystemTray*' -and $_.W -lt 200 } | Sort-Object X)
$result = [ordered]@{ taskbar = $tb; screen = (Get-ScreenBounds).ToString(); dockButtons = @($buttons | ForEach-Object { $_.Name }) }

try {
Move-Pointer $saved.X ([Math]::Max(0, $tb.Top - 300)); Start-Sleep -Milliseconds 700
Save-Screen -Name "live-$stamp-rest" -Region taskbar | Out-Null
$c0 = CpuMs; Start-Sleep -Seconds 8; $c1 = CpuMs
$result.idleCpuPctOfOneCore = [Math]::Round(($c1 - $c0) / 80, 2)

if ($buttons.Count -ge 2) {
    $y = $buttons[0].CY + 4
    $mid = $buttons[[int][Math]::Floor($buttons.Count / 2)]
    Move-Pointer $mid.CX $y; Start-Sleep -Milliseconds 700
    Save-Screen -Name "live-$stamp-hover" -Region taskbar | Out-Null
    $h0 = CpuMs; $t0 = Get-Date
    for ($x = $buttons[0].X; $x -lt $buttons[-1].X + $buttons[-1].W; $x += 6) { Move-Pointer $x $y; Start-Sleep -Milliseconds 8 }
    for ($x = $buttons[-1].X + $buttons[-1].W; $x -gt $buttons[0].X; $x -= 6) { Move-Pointer $x $y; Start-Sleep -Milliseconds 8 }
    $h1 = CpuMs
    $result.hoverCpuPctOfOneCore = [Math]::Round(($h1 - $h0) / (((Get-Date) - $t0).TotalSeconds * 10), 2)
}
} finally {
    Move-Pointer $saved.X $saved.Y
}
Start-Sleep -Milliseconds 800
Save-Screen -Name "live-$stamp-after" -Region taskbar | Out-Null
$result | ConvertTo-Json -Depth 4 | Tee-Object -FilePath (Join-Path $OutDir "live-$stamp.json")
