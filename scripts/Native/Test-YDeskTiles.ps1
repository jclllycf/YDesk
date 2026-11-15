# Exercises the dock's own tiles on the real desktop: opens Apps, types a
# filter, closes it with Esc, then opens and closes Start from the Windows
# tile. Captures each step; puts the pointer back.
param([string]$Tag = (Get-Date -Format 'HHmmss'))
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$shots = Join-Path $root '.artifacts\ydesk'
. (Join-Path $root 'modules\native-dock\sandbox\helpers.ps1')
$script:OutDir = $shots
Add-Type -TypeDefinition @'
using System; using System.Text; using System.Runtime.InteropServices;
namespace YDeskTiles { public static class Win {
  delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc p, IntPtr l);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [StructLayout(LayoutKind.Sequential)] public struct R { public int L, T, Rt, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  [StructLayout(LayoutKind.Sequential)] struct KEYBDINPUT { public ushort vk, scan; public uint flags, time; public IntPtr extra; }
  [StructLayout(LayoutKind.Sequential)] struct INPUT { public uint type; public KEYBDINPUT ki; public long pad; }
  [DllImport("user32.dll")] static extern uint SendInput(uint n, INPUT[] inputs, int size);
  public static void TypeText(string s) { foreach (char c in s) { var d = new INPUT { type = 1 }; d.ki.scan = c; d.ki.flags = 4; var u = d; u.ki.flags = 6; SendInput(2, new[] { d, u }, Marshal.SizeOf(typeof(INPUT))); System.Threading.Thread.Sleep(40); } }
  public static IntPtr Find(uint pid, string cls) { IntPtr found = IntPtr.Zero; EnumWindows((h, x) => { uint p; GetWindowThreadProcessId(h, out p); var c = new StringBuilder(64); GetClassName(h, c, 64); if (p == pid && c.ToString() == cls) { found = h; return false; } return true; }, IntPtr.Zero); return found; }
} }
'@ -ErrorAction SilentlyContinue
$proc = Get-Process ydesk
$saved = New-Object YDeskTiles.Win+POINT; [void][YDeskTiles.Win]::GetCursorPos([ref]$saved)
$dock = [YDeskTiles.Win]::Find([uint32]$proc.Id, 'YDeskDock')
$r = New-Object YDeskTiles.Win+R; [void][YDeskTiles.Win]::GetWindowRect($dock, [ref]$r)
$screen = Get-ScreenBounds
# Rest layout (dips x 1.5): pad 14, icon 50, gap 12, two separators of 2.
$s = 1.5; $count = @(Get-TaskbarButtons | Where-Object { $_.Class -eq 'Taskbar.TaskListButtonAutomationPeer' }).Count
$width = $s * (2 * 14 + ($count + 4) * 50 + 2 * 2 + ($count + 5) * 12)  # tiles: Start, Apps | apps | Quick Settings, Notifications
$left = ($r.Rt - $r.L - $width) / 2 + $r.L
$startX = [int]($left + $s * (14 + 25)); $appsX = [int]($startX + $s * 62)
$y = [int]($r.B - $s * (44 + 18 + 36))
function Full([string]$name) { Save-Screen -Name "$Tag-$name" -Region full | Out-Null }
try {
    Move-Pointer $appsX $y; Start-Sleep -Milliseconds 500
    Save-Screen -Name "$Tag-hover-apps" -Region dock | Out-Null
    Invoke-Click $appsX $y; Start-Sleep -Milliseconds 1500
    Move-Pointer ([int]($screen.Width / 2)) ([int]($screen.Height / 2)); Start-Sleep -Milliseconds 300
    Full 'apps-open'
    [YDeskTiles.Win]::TypeText('chr'); Start-Sleep -Milliseconds 700
    Full 'apps-filter'
    Send-Chord 'esc'; Start-Sleep -Milliseconds 300; Send-Chord 'esc'; Start-Sleep -Milliseconds 800
    "apps window after Esc: $([YDeskTiles.Win]::Find([uint32]$proc.Id, 'YDeskApps'))"
    Move-Pointer $startX $y; Start-Sleep -Milliseconds 500
    Invoke-Click $startX $y; Start-Sleep -Milliseconds 1500
    Full 'start-open'
    "foreground after Windows tile: $((Get-ForegroundInfo).Class)"
    Send-Chord 'esc'; Start-Sleep -Milliseconds 700
} finally { Move-Pointer $saved.X $saved.Y }
Get-Content "$env:LOCALAPPDATA\YDesk\ydesk.log" -Tail 5
