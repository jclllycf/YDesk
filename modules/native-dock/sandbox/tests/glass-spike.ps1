# Glass + Win+D spike checks (runs inside the sandbox with helpers loaded).
# Row 1: four live-blur mechanisms side by side. Row 2: three ways to attach a
# widget to the desktop. Bottom: the dock (topmost tool window).
$ErrorActionPreference = 'Continue'
$exe = 'C:\YStage\glass\glass_spike.exe'
$log = 'C:\YIO\out\glass-spike.log'
Get-Process glass_spike -ErrorAction SilentlyContinue | Stop-Process -Force
Set-Content $log ''
Add-Type -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindow(string c, string t);
'@ -Name W -Namespace Spike -ErrorAction SilentlyContinue
function Spike([string[]]$a) { Start-Process $exe -ArgumentList ($a + @('--log', $log)) }
$x = 40
foreach ($m in 'host', 'accent-blur', 'accent-acrylic', 'sbt-acrylic') {
    Spike @('--kind', 'widget', '--parent', 'none', '--material', $m, '--x', $x, '--y', '50', '--w', '290', '--h', '150', '--radius', '28')
    $x += 320
}
$x = 40
foreach ($p in 'desktop-owner', 'desktop-child', 'none') {
    Spike @('--kind', 'widget', '--parent', $p, '--material', 'accent-acrylic', '--x', $x, '--y', '250', '--w', '290', '--h', '150', '--radius', '28')
    $x += 320
}
Spike @('--kind', 'dock', '--material', 'accent-acrylic', '--w', '720', '--h', '92', '--radius', '30')
Start-Sleep -Seconds 4
Get-Content $log
Move-Pointer 1000 300
Save-Screen -Name 'gs-01-launch' -Region full | Out-Null
$ex = Get-TaskbarButtons | Where-Object { $_.Name -like 'File Explorer*' } | Select-Object -First 1
Invoke-Click $ex.CX $ex.CY; Start-Sleep -Milliseconds 1200
"foreground: $((Get-ForegroundInfo).Class)"
Save-Screen -Name 'gs-02-other-app-active' -Region full | Out-Null
Send-Chord 'win+d'; Start-Sleep -Milliseconds 1500
Save-Screen -Name 'gs-03-after-win-d' -Region full | Out-Null
"after Win+D foreground=$((Get-ForegroundInfo).Class)"
Send-Chord 'win+d'; Start-Sleep -Milliseconds 1200
Save-Screen -Name 'gs-04-after-win-d-again' -Region full | Out-Null
