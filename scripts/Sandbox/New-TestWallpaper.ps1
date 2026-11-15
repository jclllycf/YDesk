# Generates an original, deliberately colourful test wallpaper with fine
# stripes in the dock zone, so real blur (smoothing) and tint are measurable.
param([Parameter(Mandatory)][string]$Path, [int]$Width = 2560, [int]$Height = 1440)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$bmp = New-Object Drawing.Bitmap $Width, $Height
$g = [Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = 'AntiAlias'
$bg = New-Object Drawing.Drawing2D.LinearGradientBrush ([Drawing.Point]::new(0, 0)), ([Drawing.Point]::new($Width, $Height)), ([Drawing.Color]::FromArgb(255, 18, 32, 78)), ([Drawing.Color]::FromArgb(255, 8, 74, 92))
$g.FillRectangle($bg, 0, 0, $Width, $Height)
$blobs = @(
    @(0.15, 0.30, 0.38, 255, 92, 120), @(0.55, 0.20, 0.30, 255, 196, 64), @(0.85, 0.45, 0.34, 64, 210, 160),
    @(0.35, 0.80, 0.42, 120, 90, 255), @(0.70, 0.88, 0.36, 255, 120, 40), @(0.05, 0.95, 0.28, 40, 180, 255)
)
foreach ($b in $blobs) {
    $r = [int]($b[2] * $Height); $cx = [int]($b[0] * $Width); $cy = [int]($b[1] * $Height)
    $shape = New-Object Drawing.Drawing2D.GraphicsPath
    $shape.AddEllipse($cx - $r, $cy - $r, 2 * $r, 2 * $r)
    $pgb = New-Object Drawing.Drawing2D.PathGradientBrush $shape
    $pgb.CenterColor = [Drawing.Color]::FromArgb(230, $b[3], $b[4], $b[5])
    $pgb.SurroundColors = @([Drawing.Color]::FromArgb(0, $b[3], $b[4], $b[5]))
    $g.FillPath($pgb, $shape)
}
# High-frequency stripes across the bottom band: a sharp reference that real
# blur must soften wherever the glass covers it.
$band = [int]($Height * 0.90)
for ($x = 0; $x -lt $Width; $x += 12) {
    $c = if (($x / 12) % 2 -eq 0) { [Drawing.Color]::FromArgb(255, 250, 250, 250) } else { [Drawing.Color]::FromArgb(255, 255, 60, 140) }
    $g.FillRectangle((New-Object Drawing.SolidBrush $c), $x, $band, 6, $Height - $band)
}
$g.Dispose()
$bmp.Save($Path, [Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
"Wallpaper: $Path"
