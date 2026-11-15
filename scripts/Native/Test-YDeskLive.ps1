# Starts YDesk if needed and records the dock on the real desktop: the bottom
# strip at rest, then while the pointer glides across the dock (no clicks),
# then the pointer is put back. Also reports YDesk's memory and CPU.
param([switch]$NoHover, [string]$Tag = (Get-Date -Format 'HHmmss'))
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$shots = Join-Path $root '.artifacts\ydesk'
New-Item -ItemType Directory -Force -Path $shots | Out-Null
. (Join-Path $root 'modules\native-dock\sandbox\helpers.ps1')
$script:OutDir = $shots
if (-not (Get-Process ydesk -ErrorAction SilentlyContinue)) {
    Start-Process (Join-Path $root '.local\ydesk\ydesk.exe') | Out-Null
    Start-Sleep -Seconds 4
}
$proc = Get-Process ydesk
Add-Type -MemberDefinition '[DllImport("user32.dll")] public static extern bool GetCursorPos(out System.Drawing.Point p); [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindow(string c, string t); [StructLayout(LayoutKind.Sequential)] public struct R { public int L, T, Rt, B; } [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);' -Name Live -Namespace YDeskLive -ReferencedAssemblies System.Drawing.Primitives -ErrorAction SilentlyContinue
Add-Type -TypeDefinition @'
using System; using System.Text; using System.Runtime.InteropServices;
namespace YDeskFind { public static class Win {
  delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc p, IntPtr l);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  public static IntPtr DockOf(uint pid) { IntPtr found = IntPtr.Zero; EnumWindows((h, x) => { uint p; GetWindowThreadProcessId(h, out p); var c = new StringBuilder(64); GetClassName(h, c, 64); if (p == pid && c.ToString() == "YDeskDock") { found = h; return false; } return true; }, IntPtr.Zero); return found; }
} }
'@ -ErrorAction SilentlyContinue
$saved = [Drawing.Point]::Empty; [void][YDeskLive.Live]::GetCursorPos([ref]$saved)
$screen = Get-ScreenBounds
function Strip([string]$name) {
    $h = 460
    $bmp = New-Object Drawing.Bitmap $screen.Width, $h
    $g = [Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen(0, $screen.Height - $h, 0, 0, $bmp.Size); $g.Dispose()
    $path = Join-Path $shots "$Tag-$name.png"; $bmp.Save($path); $bmp.Dispose(); $path
}
$c0 = $proc.TotalProcessorTime.TotalMilliseconds
Strip 'rest' | Out-Null
$result = [ordered]@{ pid = $proc.Id; workingSetMB = [math]::Round($proc.WorkingSet64 / 1MB, 1) }
if (-not $NoHover) {
    # FindWindow cannot see other processes' windows from this shell; enumerate instead.
    $dock = [YDeskFind.Win]::DockOf([uint32]$proc.Id)
    $r = New-Object YDeskLive.Live+R; [void][YDeskLive.Live]::GetWindowRect($dock, [ref]$r)
    # The shelf's icon row sits about 135 px (at 150%) above the window bottom.
    $y = $r.B - [int](($r.B - $r.T) * 0.33)
    try {
        $x0 = [int]($screen.Width * 0.30); $x1 = [int]($screen.Width * 0.70)
        Move-Pointer $x0 $y; Start-Sleep -Milliseconds 120
        $h0 = $proc.TotalProcessorTime.TotalMilliseconds; $t0 = Get-Date
        for ($x = $x0; $x -le $x1; $x += 8) { Move-Pointer $x $y; Start-Sleep -Milliseconds 10 }
        $proc.Refresh(); $result.hoverCpuPctOneCore = [math]::Round(($proc.TotalProcessorTime.TotalMilliseconds - $h0) / (((Get-Date) - $t0).TotalSeconds * 10), 1)
        Move-Pointer ([int]($screen.Width * 0.5)) $y; Start-Sleep -Milliseconds 450
        Strip 'hover' | Out-Null
    } finally { Move-Pointer $saved.X $saved.Y }
    Start-Sleep -Milliseconds 600
}
$proc.Refresh(); $i0 = $proc.TotalProcessorTime.TotalMilliseconds; Start-Sleep -Seconds 5; $proc.Refresh()
$result.idleCpuPctOneCore = [math]::Round(($proc.TotalProcessorTime.TotalMilliseconds - $i0) / 50, 2)
$result | ConvertTo-Json
