# Embeds an .ico (PNG or BMP frames) into an exe as its icon (RT_GROUP_ICON + RT_ICON), without a resource compiler.
param([Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Icon)
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class ResWriter {
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] public static extern IntPtr BeginUpdateResource(string file, bool deleteExisting);
    [DllImport("kernel32.dll", SetLastError = true)] public static extern bool UpdateResource(IntPtr h, IntPtr type, IntPtr name, ushort language, byte[] data, uint size);
    [DllImport("kernel32.dll", SetLastError = true)] public static extern bool EndUpdateResource(IntPtr h, bool discard);
}
'@
$bytes = [IO.File]::ReadAllBytes($Icon)
$count = [BitConverter]::ToUInt16($bytes, 4)
$h = [ResWriter]::BeginUpdateResource($Exe, $false)
if ($h -eq [IntPtr]::Zero) { throw "BeginUpdateResource failed for $Exe" }
$group = New-Object IO.MemoryStream; $gw = New-Object IO.BinaryWriter $group
$gw.Write([uint16]0); $gw.Write([uint16]1); $gw.Write([uint16]$count)
for ($i = 0; $i -lt $count; $i++) {
    $e = 6 + 16 * $i
    $size = [BitConverter]::ToUInt32($bytes, $e + 8); $off = [BitConverter]::ToUInt32($bytes, $e + 12)
    $frame = New-Object byte[] $size; [Array]::Copy($bytes, $off, $frame, 0, $size)
    $id = $i + 1
    if (-not [ResWriter]::UpdateResource($h, [IntPtr]3, [IntPtr]$id, 1033, $frame, $size)) { throw 'UpdateResource RT_ICON failed' }
    $gw.Write($bytes[$e]); $gw.Write($bytes[$e + 1]); $gw.Write($bytes[$e + 2]); $gw.Write($bytes[$e + 3])
    $gw.Write([uint16]1); $gw.Write([uint16]32); $gw.Write([uint32]$size); $gw.Write([uint16]$id)
}
$g = $group.ToArray()
if (-not [ResWriter]::UpdateResource($h, [IntPtr]14, [IntPtr]1, 1033, $g, $g.Length)) { throw 'UpdateResource RT_GROUP_ICON failed' }
if (-not [ResWriter]::EndUpdateResource($h, $false)) { throw 'EndUpdateResource failed' }
"Icon set on $Exe ($count frames)"
