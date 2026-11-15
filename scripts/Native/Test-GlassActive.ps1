# Checks whether the host backdrop needs the window to be active: shows one
# activatable glass sample, captures it inactive, clicks it once (making it
# the active window), captures again, restores the pointer and closes it.
param(
    [string]$OutDir = (Join-Path $PSScriptRoot '..\..\.artifacts\glass-materials'),
    [string[]]$Variant = @('--material', 'host', '--layered', '1', '--region', '0'),
    [string]$Label = 'host'
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$glassOut = (Resolve-Path $OutDir).Path
$exe = (Resolve-Path (Join-Path $PSScriptRoot '..\..\.local\glass-spike\glass_spike.exe')).Path
$log = Join-Path $glassOut 'active.log'
Set-Content $log ''
. (Join-Path $PSScriptRoot '..\..\modules\native-dock\sandbox\helpers.ps1')
Add-Type -MemberDefinition '[DllImport("user32.dll")] public static extern bool GetCursorPos(out System.Drawing.Point p);' -Name Cur -Namespace GlassActive -ReferencedAssemblies System.Drawing.Primitives -ErrorAction SilentlyContinue
$saved = [Drawing.Point]::Empty; [void][GlassActive.Cur]::GetCursorPos([ref]$saved)
$p = Start-Process $exe -PassThru -ArgumentList (@('--kind', 'dock', '--activate', '1', '--x', '500', '--y', '330', '--w', '420', '--h', '150', '--radius', '28', '--tint', '30101830', '--log', ('"' + $log + '"')) + $Variant)
function Grab([string]$name) {
    $line = Get-Content $log | Where-Object { $_ } | Select-Object -Last 1
    if ($line -match 'rect=(\d+),(\d+) (\d+)x(\d+)') {
        $r = [Drawing.Rectangle]::new([int]$Matches[1], [int]$Matches[2], [int]$Matches[3], [int]$Matches[4])
        $bmp = New-Object Drawing.Bitmap $r.Width, $r.Height
        $g = [Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen($r.Location, [Drawing.Point]::Empty, $r.Size); $g.Dispose()
        $path = Join-Path $glassOut "active-$Label-$name.png"; $bmp.Save($path); $bmp.Dispose(); $path
        return $r
    }
}
try {
    Start-Sleep -Seconds 2
    $r = Grab 'inactive'
    $cx = $r[1].X + [int]($r[1].Width / 2); $cy = $r[1].Y + [int]($r[1].Height / 2)
    Invoke-Click $cx $cy; Start-Sleep -Milliseconds 900
    "foreground after click: $((Get-ForegroundInfo).Title)"
    Grab 'active' | Out-Null
} finally {
    Move-Pointer $saved.X $saved.Y
    $p | Stop-Process -Force -ErrorAction SilentlyContinue
}
