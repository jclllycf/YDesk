# Draws YDesk Settings' icon (a jelly-glass blue tile with a white gear) into native\ydesk\settings.ico:
# PNG frames at 256, 64, 48, 32 and 16 px. Our own artwork, no system icon is copied.
Add-Type -AssemblyName System.Drawing
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$out = Join-Path $root 'native\ydesk\settings.ico'

function New-Frame([int]$size) {
    $scale = 4; $px = $size * $scale   # drawn large, then reduced: smooth edges
    $bmp = New-Object Drawing.Bitmap $px, $px, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'; $g.Clear([Drawing.Color]::Transparent)
    $r = $px * 0.23
    $tile = New-Object Drawing.Drawing2D.GraphicsPath
    $m = $px * 0.04; $w = $px - 2 * $m
    $tile.AddArc($m, $m, 2 * $r, 2 * $r, 180, 90); $tile.AddArc($m + $w - 2 * $r, $m, 2 * $r, 2 * $r, 270, 90)
    $tile.AddArc($m + $w - 2 * $r, $m + $w - 2 * $r, 2 * $r, 2 * $r, 0, 90); $tile.AddArc($m, $m + $w - 2 * $r, 2 * $r, 2 * $r, 90, 90); $tile.CloseFigure()
    $fill = New-Object Drawing.Drawing2D.LinearGradientBrush ([Drawing.PointF]::new(0, $m)), ([Drawing.PointF]::new(0, $m + $w)), ([Drawing.Color]::FromArgb(255, 94, 178, 255)), ([Drawing.Color]::FromArgb(255, 18, 104, 232))
    $g.FillPath($fill, $tile)
    # the light on top of the glass
    $gloss = New-Object Drawing.Drawing2D.GraphicsPath
    $gloss.AddEllipse($m + $w * 0.08, $m - $w * 0.30, $w * 0.84, $w * 0.62)
    $g.SetClip($tile); $g.FillPath((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(70, 255, 255, 255))), $gloss); $g.ResetClip()
    # the gear: a ring with eight teeth and a hole
    $cx = $px / 2; $cy = $px / 2; $outer = $px * 0.30; $inner = $px * 0.22; $hole = $px * 0.10
    $gear = New-Object Drawing.Drawing2D.GraphicsPath
    $points = New-Object "System.Collections.Generic.List[Drawing.PointF]"
    for ($i = 0; $i -lt 8; $i++) {
        foreach ($t in @(@(-0.20, $inner), @(-0.13, $outer), @(0.13, $outer), @(0.20, $inner))) {
            $a = ($i * 45 + $t[0] * 45 * 2.5) * [math]::PI / 180
            $points.Add([Drawing.PointF]::new($cx + [math]::Cos($a) * $t[1], $cy + [math]::Sin($a) * $t[1]))
        }
    }
    $gear.AddPolygon($points.ToArray())
    $gear.AddEllipse($cx - $hole, $cy - $hole, 2 * $hole, 2 * $hole)
    $g.FillPath((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(245, 255, 255, 255))), $gear)
    $g.Dispose()
    $final = New-Object Drawing.Bitmap $size, $size, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $fg = [Drawing.Graphics]::FromImage($final); $fg.InterpolationMode = 'HighQualityBicubic'; $fg.DrawImage($bmp, 0, 0, $size, $size); $fg.Dispose(); $bmp.Dispose()
    $ms = New-Object IO.MemoryStream; $final.Save($ms, [Drawing.Imaging.ImageFormat]::Png); $final.Dispose()
    ,$ms.ToArray()
}

$sizes = 256, 64, 48, 32, 16
$frames = $sizes | ForEach-Object { , (New-Frame $_) }
$ms = New-Object IO.MemoryStream; $bw = New-Object IO.BinaryWriter $ms
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]; $data = $frames[$i]
    $bw.Write([byte]($(if ($s -ge 256) { 0 } else { $s }))); $bw.Write([byte]($(if ($s -ge 256) { 0 } else { $s })))
    $bw.Write([byte]0); $bw.Write([byte]0); $bw.Write([uint16]1); $bw.Write([uint16]32); $bw.Write([uint32]$data.Length); $bw.Write([uint32]$offset)
    $offset += $data.Length
}
foreach ($data in $frames) { $bw.Write($data) }
[IO.File]::WriteAllBytes($out, $ms.ToArray())
"Wrote $out ($([math]::Round($ms.Length / 1KB)) KB)"
