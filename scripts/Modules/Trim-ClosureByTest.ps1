# Removes candidate file groups from a module folder one group at a time and keeps the removal only
# if the real module test still passes. Evidence-based trimming (no guessing about what is "unused").
# Usage: Trim-ClosureByTest.ps1 -Dir <closure dir> -Exe <name.exe> -TestExe <colorpicker_module_test.exe> -Result <file>
param([Parameter(Mandatory)][string]$Dir, [Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$TestExe, [Parameter(Mandatory)][string]$Result,
      [string[][]]$Groups = @(@('onnxruntime*', 'DirectML*', 'Microsoft.Windows.AI*', 'Microsoft.ML*'),
                              @('PresentationFramework*', 'PresentationCore*', 'Presentation*', 'WindowsBase.dll', 'System.Xaml.dll', 'UIAutomation*', 'ReachFramework.dll', 'System.Printing.dll'),
                              @('System.Windows.Forms*', 'System.Design.dll'),
                              @('Microsoft.CmdPal*', 'Microsoft.Extensions.AI*', 'OpenAI*', 'Azure.*', 'Markdig*')))
$ErrorActionPreference = 'Stop'
$Dir = (Resolve-Path $Dir).Path
function Passes {
    & $TestExe (Join-Path $Dir $Exe) $Result *> $null
    if ($LASTEXITCODE -ne 0) { return $false }
    # Launch/show/exit is not enough: a real pick must open the editor window (XAML resources).
    $pick = & (Join-Path $PSScriptRoot 'ColorPicker-PickTest.ps1') -Exe (Join-Path $Dir $Exe) 2>&1 | Out-String
    return ($pick -match 'EDITOR=yes')
}
if (-not (Passes)) { throw 'The folder does not pass the module test before trimming.' }
foreach ($group in $Groups) {
    $hits = @(foreach ($pattern in $group) { Get-ChildItem $Dir -Recurse -File -Filter $pattern -ErrorAction SilentlyContinue }) | Sort-Object FullName -Unique
    if (-not $hits.Count) { "group [$($group -join ', ')]: nothing to remove"; continue }
    $stash = Join-Path ([IO.Path]::GetTempPath()) ("trim-" + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force $stash | Out-Null
    $moved = @()
    foreach ($f in $hits) { $rel = $f.FullName.Substring($Dir.Length + 1); $to = Join-Path $stash $rel; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Move-Item -LiteralPath $f.FullName -Destination $to; $moved += $rel }
    $mb = [math]::Round((($hits | Measure-Object Length -Sum).Sum) / 1MB, 1)
    if (Passes) { "group [$($group -join ', ')]: REMOVED $($moved.Count) files, $mb MB, test still passes"; Remove-Item $stash -Recurse -Force }
    else {
        foreach ($rel in $moved) { Move-Item -LiteralPath (Join-Path $stash $rel) -Destination (Join-Path $Dir $rel) }
        Remove-Item $stash -Recurse -Force
        "group [$($group -join ', ')]: KEPT (test failed without it), $mb MB"
    }
}
"final size: $([math]::Round(((Get-ChildItem $Dir -Recurse -File | Measure-Object Length -Sum).Sum) / 1MB, 1)) MB"
