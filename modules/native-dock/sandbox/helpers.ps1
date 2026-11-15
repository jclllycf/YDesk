# Test helpers dot-sourced by every sandbox command (Windows PowerShell 5.1).
# Runs only inside the disposable Windows Sandbox.
$ErrorActionPreference = 'Stop'
$script:OutDir = 'C:\YIO\out'
Add-Type -AssemblyName System.Drawing, System.Windows.Forms, UIAutomationClient, UIAutomationTypes

if (-not ('YSandbox.Native' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
namespace YSandbox {
public static class Native {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] struct MOUSEINPUT { public int dx, dy; public uint mouseData, dwFlags, time; public IntPtr dwExtraInfo; }
    [StructLayout(LayoutKind.Sequential)] struct KEYBDINPUT { public ushort wVk, wScan; public uint dwFlags, time; public IntPtr dwExtraInfo; }
    [StructLayout(LayoutKind.Explicit)] struct INPUTUNION { [FieldOffset(0)] public MOUSEINPUT mi; [FieldOffset(0)] public KEYBDINPUT ki; }
    [StructLayout(LayoutKind.Sequential)] struct INPUT { public uint type; public INPUTUNION u; }
    [DllImport("user32.dll")] static extern uint SendInput(uint n, INPUT[] inputs, int size);
    [DllImport("user32.dll")] public static extern IntPtr FindWindow(string cls, string title);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, System.Text.StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassName(IntPtr h, System.Text.StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern bool SystemParametersInfo(uint a, uint b, string c, uint d);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
    public static void Move(int x, int y) {
        int vx = GetSystemMetrics(76), vy = GetSystemMetrics(77), vw = GetSystemMetrics(78), vh = GetSystemMetrics(79);
        var i = new INPUT { type = 0 };
        i.u.mi.dx = (int)Math.Round((x - vx) * 65535.0 / (vw - 1));
        i.u.mi.dy = (int)Math.Round((y - vy) * 65535.0 / (vh - 1));
        i.u.mi.dwFlags = 0x0001 | 0x8000 | 0x4000;
        SendInput(1, new[] { i }, Marshal.SizeOf(typeof(INPUT)));
    }
    public static void Button(bool right, bool down) {
        var i = new INPUT { type = 0 };
        i.u.mi.dwFlags = right ? (down ? 0x0008u : 0x0010u) : (down ? 0x0002u : 0x0004u);
        SendInput(1, new[] { i }, Marshal.SizeOf(typeof(INPUT)));
    }
    public static void Key(ushort vk, bool down) {
        var i = new INPUT { type = 1 };
        i.u.ki.wVk = vk;
        i.u.ki.dwFlags = down ? 0u : 0x0002u;
        SendInput(1, new[] { i }, Marshal.SizeOf(typeof(INPUT)));
    }
}
}
'@
}
[void][YSandbox.Native]::SetProcessDPIAware()

function Get-ScreenBounds { [System.Windows.Forms.Screen]::PrimaryScreen.Bounds }

function Get-TaskbarRect {
    $h = [YSandbox.Native]::FindWindow('Shell_TrayWnd', $null)
    $r = New-Object YSandbox.Native+RECT
    [void][YSandbox.Native]::GetWindowRect($h, [ref]$r)
    [pscustomobject]@{ Left = $r.Left; Top = $r.Top; Right = $r.Right; Bottom = $r.Bottom; Width = $r.Right - $r.Left; Height = $r.Bottom - $r.Top }
}

function Save-Screen {
    param([Parameter(Mandatory)][string]$Name, [ValidateSet('full', 'taskbar', 'dock')][string]$Region = 'full')
    $b = Get-ScreenBounds
    switch ($Region) {
        'full' { $rect = $b }
        'taskbar' { $tb = Get-TaskbarRect; $top = [Math]::Max(0, $tb.Top - 72); $rect = [Drawing.Rectangle]::new($b.Left, $top, $b.Width, $b.Bottom - $top) }
        'dock' { $tb = Get-TaskbarRect; $top = [Math]::Max(0, $tb.Top - 72); $w = [int]($b.Width * 0.7); $rect = [Drawing.Rectangle]::new($b.Left + [int](($b.Width - $w) / 2), $top, $w, $b.Bottom - $top) }
    }
    $bmp = New-Object Drawing.Bitmap $rect.Width, $rect.Height
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($rect.Location, [Drawing.Point]::Empty, $rect.Size)
    $path = Join-Path $script:OutDir "$Name.png"
    $bmp.Save($path, [Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
    $path
}

function Move-Pointer { param([int]$X, [int]$Y) [YSandbox.Native]::Move($X, $Y) }

function Invoke-Click {
    param([int]$X, [int]$Y, [switch]$Right)
    Move-Pointer $X $Y; Start-Sleep -Milliseconds 120
    [YSandbox.Native]::Button($Right.IsPresent, $true); Start-Sleep -Milliseconds 40
    [YSandbox.Native]::Button($Right.IsPresent, $false)
}

$script:VirtualKeys = @{ win = 0x5B; ctrl = 0x11; shift = 0x10; alt = 0x12; tab = 0x09; esc = 0x1B; enter = 0x0D; d = 0x44; m = 0x4D; space = 0x20; f11 = 0x7A; up = 0x26; down = 0x28 }
function Send-Chord {
    param([Parameter(Mandatory)][string]$Chord)
    $keys = $Chord.ToLower().Split('+') | ForEach-Object { $script:VirtualKeys[$_] }
    foreach ($k in $keys) { [YSandbox.Native]::Key([uint16]$k, $true); Start-Sleep -Milliseconds 30 }
    [array]::Reverse($keys)
    foreach ($k in $keys) { [YSandbox.Native]::Key([uint16]$k, $false); Start-Sleep -Milliseconds 30 }
}

function Get-ForegroundInfo {
    $h = [YSandbox.Native]::GetForegroundWindow()
    $t = New-Object Text.StringBuilder 256; $c = New-Object Text.StringBuilder 256
    [void][YSandbox.Native]::GetWindowText($h, $t, 256); [void][YSandbox.Native]::GetClassName($h, $c, 256)
    [pscustomobject]@{ Handle = $h; Title = $t.ToString(); Class = $c.ToString() }
}

# Native taskbar buttons as UI Automation sees them (identity comes from Windows).
function Get-TaskbarButtons {
    $tray = [Windows.Automation.AutomationElement]::RootElement.FindFirst([Windows.Automation.TreeScope]::Children,
        (New-Object Windows.Automation.PropertyCondition ([Windows.Automation.AutomationElement]::ClassNameProperty), 'Shell_TrayWnd'))
    if (-not $tray) { return @() }
    $cond = New-Object Windows.Automation.PropertyCondition ([Windows.Automation.AutomationElement]::ControlTypeProperty), ([Windows.Automation.ControlType]::Button)
    $tray.FindAll([Windows.Automation.TreeScope]::Descendants, $cond) | ForEach-Object {
        $r = $_.Current.BoundingRectangle
        [pscustomobject]@{ Name = $_.Current.Name; AutomationId = $_.Current.AutomationId; Class = $_.Current.ClassName
            X = [int]$r.X; Y = [int]$r.Y; W = [int]$r.Width; H = [int]$r.Height; CX = [int]($r.X + $r.Width / 2); CY = [int]($r.Y + $r.Height / 2) }
    }
}

function Set-Wallpaper {
    param([Parameter(Mandatory)][string]$Path)
    [void][YSandbox.Native]::SystemParametersInfo(0x0014, 0, $Path, 3)
}
