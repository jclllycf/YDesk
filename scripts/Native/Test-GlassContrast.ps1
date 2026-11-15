# Measures text readability on a YDesk glass surface as it really appears on
# screen (the composited result, not the material's own numbers): captures
# the visible window of the given class, leaves out its transparent margin,
# and reports the backdrop luminance under the glass and the WCAG contrast
# white text gets against it. The thin white text strokes are kept out of the
# estimate by using the 80th percentile (text covers far less than a fifth of
# a menu). Pass: >= 4.5:1 for body text (3:1 for large text).
# Read-only: one screenshot in memory, only the numbers are printed.
param(
    [string]$Class = 'YDeskMenu',
    [int]$Margin = 42,          # the window's transparent margin, in physical pixels (28 dips at 150%)
    [double]$Target = 4.5
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
if (-not ('GlassContrast' -as [type])) {
    Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class GlassContrast {
    [StructLayout(LayoutKind.Sequential)] public struct R { public int L, T, Rr, B; }
    [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "FindWindowW")] public static extern IntPtr Find(string c, IntPtr t);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    static double Lin(int c) { double v = c / 255.0; return v <= 0.04045 ? v / 12.92 : Math.Pow((v + 0.055) / 1.055, 2.4); }
    public static double Luminance(int argb) { return 0.2126 * Lin((argb >> 16) & 255) + 0.7152 * Lin((argb >> 8) & 255) + 0.0722 * Lin(argb & 255); }
}
'@
}
[GlassContrast]::SetProcessDPIAware() | Out-Null
$h = [GlassContrast]::Find($Class, [IntPtr]::Zero)
if ($h -eq [IntPtr]::Zero -or -not [GlassContrast]::IsWindowVisible($h)) { "No visible $Class window."; return }
$r = New-Object GlassContrast+R; [GlassContrast]::GetWindowRect($h, [ref]$r) | Out-Null
$x = $r.L + $Margin; $y = $r.T + $Margin; $w = $r.Rr - $r.L - 2 * $Margin; $hh = $r.B - $r.T - 2 * $Margin
if ($w -le 0 -or $hh -le 0) { 'Window too small.'; return }
$bmp = New-Object System.Drawing.Bitmap $w, $hh
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($x, $y, 0, 0, $bmp.Size)
$values = New-Object System.Collections.Generic.List[double]
# Inside the rounded corners only; every 3rd pixel.
$inset = [int]([Math]::Min($w, $hh) * 0.08)
for ($py = $inset; $py -lt $hh - $inset; $py += 3) {
    for ($px = $inset; $px -lt $w - $inset; $px += 3) { $values.Add([GlassContrast]::Luminance($bmp.GetPixel($px, $py).ToArgb())) }
}
$g.Dispose(); $bmp.Dispose()
$sorted = $values.ToArray(); [Array]::Sort($sorted)
function Pct([double]$q) { $sorted[[int](($sorted.Length - 1) * $q)] }
$p50 = Pct 0.5; $p80 = Pct 0.8
$contrast = 1.05 / ($p80 + 0.05)
[pscustomobject]@{
    Surface = $Class
    Pixels = $sorted.Length
    MedianLuminance = [Math]::Round($p50, 3)
    P80Luminance = [Math]::Round($p80, 3)
    WhiteTextContrast = [Math]::Round($contrast, 2)
    Target = $Target
    Pass = $contrast -ge $Target
}
