# Packs YDesk Settings' icon (native\ydesk\art\settings-icon.png, made by art\make-art.js: our own artwork) into
# native\ydesk\settings.ico: PNG frames at 256, 128, 64, 48, 32 and 16 px.
Add-Type -AssemblyName System.Drawing
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$out = Join-Path $root 'native\ydesk\settings.ico'
$art = [Drawing.Image]::FromFile((Join-Path $root 'native\ydesk\art\settings-icon.png'))

function New-Frame([int]$size) {
    $final = New-Object Drawing.Bitmap $size, $size, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $fg = [Drawing.Graphics]::FromImage($final); $fg.InterpolationMode = 'HighQualityBicubic'; $fg.PixelOffsetMode = 'HighQuality'
    $fg.DrawImage($art, 0, 0, $size, $size); $fg.Dispose()
    $ms = New-Object IO.MemoryStream; $final.Save($ms, [Drawing.Imaging.ImageFormat]::Png); $final.Dispose()
    ,$ms.ToArray()
}

$sizes = 256, 128, 64, 48, 32, 16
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
