# Computes the file closure of a self-contained .NET app from its .deps.json and copies it (plus the
# files that deps.json does not list: .pri/.xbf resources, runtimeconfig, assets) to a new folder.
# Usage: Compute-ClosureFromDeps.ps1 -SourceDir <dir with the exe> -Exe <name.exe> -Dest <new dir>
param([Parameter(Mandatory)][string]$SourceDir, [Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Dest, [switch]$ListOnly)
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
$missing = @(); $present = @()
foreach ($rel in $files) {
    $src = Join-Path $SourceDir $rel
    if (Test-Path -LiteralPath $src) { $present += $rel } else { $missing += $rel }
}
"listed=$($files.Count) present=$($present.Count) missing(not beside the exe)=$($missing.Count)"
if ($ListOnly) { $present; return }
if (Test-Path $Dest) { throw "Destination exists: $Dest" }
foreach ($rel in $present) {
    $dst = Join-Path $Dest $rel
    New-Item -ItemType Directory -Force -Path (Split-Path $dst) | Out-Null
    Copy-Item -LiteralPath (Join-Path $SourceDir $rel) -Destination $dst
}
$bytes = (Get-ChildItem $Dest -Recurse -File | Measure-Object Length -Sum).Sum
"copied $($present.Count) files, $([math]::Round($bytes/1MB,1)) MB -> $Dest"
if ($missing.Count) { "missing sample:"; $missing | Select-Object -First 10 }
