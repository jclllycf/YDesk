# Shows live-blur material samples on the real desktop for a few seconds
# (plain non-elevated topmost windows), captures only their rectangles, then
# closes them. Nothing is installed or changed.
param([string]$OutDir = (Join-Path $PSScriptRoot '..\..\.artifacts\glass-materials'))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$exe = (Resolve-Path (Join-Path $PSScriptRoot '..\..\.local\glass-spike\glass_spike.exe')).Path
$log = Join-Path $OutDir 'materials.log'
Set-Content $log ''
Add-Type -AssemblyName System.Drawing
Add-Type -MemberDefinition '[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();' -Name Dpi -Namespace GlassTest -ErrorAction SilentlyContinue
[void][GlassTest.Dpi]::SetProcessDPIAware()
$variants = @(
    @{ label = '1-wall-light'; args = @('--material', 'wallpaper', '--tint', '1E0E1626', '--blur', '22', '--saturation', '1.6') },
    @{ label = '2-wall-ios'; args = @('--material', 'wallpaper', '--tint', '4A0E1626', '--blur', '30', '--saturation', '1.8') },
    @{ label = '3-wall-deep'; args = @('--material', 'wallpaper', '--tint', '700A1220', '--blur', '36', '--saturation', '1.9') },
    @{ label = '4-host-ref'; args = @('--material', 'host') }
)
$procs = @()
$x = 40
foreach ($v in $variants) {
    $procs += Start-Process $exe -PassThru -ArgumentList (@('--kind', 'dock', '--label', $v.label, '--x', $x, '--y', '330', '--w', '240', '--h', '150', '--radius', '28', '--log', ('"' + $log + '"')) + $v.args)
    $x += 275
}
try {
    Start-Sleep -Seconds 3
    $stamp = Get-Date -Format 'HHmmss'
    $shots = @()
    foreach ($line in Get-Content $log | Where-Object { $_ }) {
        if ($line -match 'label=(\S+).*rect=(\d+),(\d+) (\d+)x(\d+)') {
            $r = [Drawing.Rectangle]::new([int]$Matches[2], [int]$Matches[3], [int]$Matches[4], [int]$Matches[5])
            $bmp = New-Object Drawing.Bitmap $r.Width, $r.Height
            $g = [Drawing.Graphics]::FromImage($bmp)
            $g.CopyFromScreen($r.Location, [Drawing.Point]::Empty, $r.Size)
            $g.Dispose()
            $shots += $bmp
        }
    }
    $w = [int]($shots | Measure-Object Width -Sum).Sum; $h = [int]($shots | Measure-Object Height -Maximum).Maximum
    $sheet = New-Object Drawing.Bitmap $w, $h
    $g = [Drawing.Graphics]::FromImage($sheet); $cx = 0
    foreach ($s in $shots) { $g.DrawImage($s, $cx, 0, $s.Width, $s.Height); $cx += $s.Width; $s.Dispose() }
    $g.Dispose()
    $sheetPath = Join-Path $OutDir "sheet-$stamp.png"
    $sheet.Save($sheetPath); $sheet.Dispose()
    Get-Content $log
    "sheet: $sheetPath"
} finally {
    $procs | Stop-Process -Force -ErrorAction SilentlyContinue
}
