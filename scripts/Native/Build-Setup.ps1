# Builds Your Desk (YDesk) Native Windows Setup Wizard (ydesk-setup.exe) into .local\ydesk
# Embeds both the app icon (RT_GROUP_ICON) and ComCtl32 v6 PerMonitorV2 manifest (RT_MANIFEST)
# directly inside the PE binary so standalone downloaded YDesk-Setup-*.exe renders native Windows 11 styles.
param([string]$OutputDirectory = '.local/ydesk')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$dir = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$dir.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) { throw 'YDesk build output must be within .local' }
$out = Join-Path $dir 'ydesk-setup.exe'
$running = Get-Process ydesk-setup, YDesk-Setup -ErrorAction SilentlyContinue | Where-Object Path -eq $out
if ($running) { throw "YDesk Setup is running (PID $($running.Id -join ',')). Close it first." }
& (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') -Source (Join-Path $root 'native\ydesk\src\setup_main.cpp') -Output $out `
    -Libraries @('ole32', 'oleaut32', 'dwmapi', 'user32', 'gdi32', 'msimg32', 'shell32', 'shlwapi', 'comdlg32', 'comctl32', 'advapi32', 'uuid')
$manifestSrc = Join-Path $root 'native\ydesk\ydesk.exe.manifest'
Copy-Item -LiteralPath $manifestSrc -Destination "$out.manifest" -Force
$icon = Join-Path $root 'native\ydesk\settings.ico'
if (Test-Path $icon) { & (Join-Path $PSScriptRoot 'Set-ExeIcon.ps1') -Exe $out -Icon $icon }

# Embed RT_MANIFEST (type=24, id=1, lang=1033) directly inside ydesk-setup.exe
if (-not ('SetupManifestWriter' -as [type])) {
    Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class SetupManifestWriter {
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] public static extern IntPtr BeginUpdateResource(string file, bool deleteExisting);
    [DllImport("kernel32.dll", SetLastError = true)] public static extern bool UpdateResource(IntPtr h, IntPtr type, IntPtr name, ushort language, byte[] data, uint size);
    [DllImport("kernel32.dll", SetLastError = true)] public static extern bool EndUpdateResource(IntPtr h, bool discard);
}
'@
}
$mBytes = [IO.File]::ReadAllBytes($manifestSrc)
$mh = [SetupManifestWriter]::BeginUpdateResource($out, $false)
if ($mh -eq [IntPtr]::Zero) { throw "BeginUpdateResource (manifest) failed for $out" }
if (-not [SetupManifestWriter]::UpdateResource($mh, [IntPtr]24, [IntPtr]1, 1033, $mBytes, [uint32]$mBytes.Length)) { throw 'UpdateResource RT_MANIFEST failed' }
if (-not [SetupManifestWriter]::EndUpdateResource($mh, $false)) { throw 'EndUpdateResource (manifest) failed' }
"Manifest embedded in $out ($($mBytes.Length) bytes)"
