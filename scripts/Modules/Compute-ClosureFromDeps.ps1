# Computes the file closure of a self-contained .NET app from its .deps.json and copies it (plus the
# files that deps.json does not list: .pri/.xbf resources, runtimeconfig, assets) to a new folder.
# Usage: Compute-ClosureFromDeps.ps1 -SourceDir <dir with the exe> -Exe <name.exe> -Dest <new dir>
param([string[]]$Extra = @(), [Parameter(Mandatory)][string]$SourceDir, [Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Dest, [switch]$ListOnly)
$ErrorActionPreference = 'Stop'
$SourceDir = (Resolve-Path $SourceDir).Path
$base = [IO.Path]::GetFileNameWithoutExtension($Exe)
$deps = Get-Content (Join-Path $SourceDir "$base.deps.json") -Raw | ConvertFrom-Json
$files = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($ext in 'exe', 'dll', 'deps.json', 'runtimeconfig.json', 'pri') { if (Test-Path (Join-Path $SourceDir "$base.$ext")) { [void]$files.Add("$base.$ext") } }
foreach ($target in $deps.targets.PSObject.Properties) {
    foreach ($lib in $target.Value.PSObject.Properties) {
        foreach ($kind in 'runtime', 'native', 'resources') {
            $section = $lib.Value.$kind
            if ($section) { foreach ($f in $section.PSObject.Properties) { [void]$files.Add(($f.Name -replace '/', '\')) } }
        }
    }
}
# Windows App SDK native/runtime files are laid down by the SDK targets, not listed in deps.json
# (found by comparing against the modules a running instance really loads).
foreach ($pattern in @('Microsoft.UI*', 'Microsoft.WindowsAppRuntime*', 'Microsoft.ui.xaml.resources*', 'Microsoft.Windows.ApplicationModel.Resources.dll', 'Microsoft.Windows.Workloads.pri', 'Microsoft.Internal.FrameworkUdk.dll', 'Microsoft.InputStateManager.dll', 'Microsoft.DirectManipulation.dll', 'MRM.dll', 'CoreMessagingXP.dll', 'dcompi.dll', 'marshal.dll', 'dwmcorei.dll', 'wuceffectsi.dll') + $Extra) {
    foreach ($item in (Get-ChildItem $SourceDir -File -Filter $pattern)) { if ($item.Name -notlike 'Microsoft.CmdPal*' -and $item.Name -notlike '*.deps.json' -and $item.Name -notlike '*.runtimeconfig.json') { [void]$files.Add($item.Name) } }
}
$missing = @(); $present = @()
foreach ($rel in $files) {
    $src = Join-Path $SourceDir $rel
    if (Test-Path -LiteralPath $src) { $present += $rel }
    elseif (Test-Path -LiteralPath (Join-Path $SourceDir (Split-Path $rel -Leaf))) { $present += (Split-Path $rel -Leaf) }  # publish flattens package paths to the root
    else { $missing += $rel }
}
"listed=$($files.Count) present=$($present.Count) missing(not beside the exe)=$($missing.Count)"
if ($ListOnly) { $present; return }
if (Test-Path $Dest) { throw "Destination exists: $Dest" }
foreach ($rel in ($present | Select-Object -Unique)) {
    $dst = Join-Path $Dest $rel
    New-Item -ItemType Directory -Force -Path (Split-Path $dst) | Out-Null
    Copy-Item -LiteralPath (Join-Path $SourceDir $rel) -Destination $dst
}
$bytes = (Get-ChildItem $Dest -Recurse -File | Measure-Object Length -Sum).Sum
"copied $($present.Count) files, $([math]::Round($bytes/1MB,1)) MB -> $Dest"
if ($missing.Count) { "missing sample:"; $missing | Select-Object -First 10 }
