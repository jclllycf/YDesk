# Compiles a Windhawk mod (by default the original Y Quiet Dock) with the
# locally installed Windhawk toolchain, using the same flags the Windhawk
# editor uses. Output stays inside the project (.local/native-dock/build by
# default); nothing is installed, registered or injected.
param(
    [string]$WindhawkRoot = 'C:\Program Files\Windhawk',
    # Production builds use the id Windhawk gives user-created mods: local@<id>.
    [switch]$LocalMod,
    # Another mod's .wh.cpp (e.g. an official mod for the sandbox) and where its DLL goes.
    [string]$Source,
    [string]$OutDir
)
$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$source = if ($Source) { [IO.Path]::GetFullPath($Source) } else { Join-Path $projectRoot 'modules\native-dock\mod\y-quiet-dock.wh.cpp' }
$outDir = if ($OutDir) { [IO.Path]::GetFullPath($OutDir) } else { Join-Path $projectRoot '.local\native-dock\build\64' }
New-Item -ItemType Directory -Path $outDir -Force | Out-Null

$ini = Get-Content -LiteralPath (Join-Path $WindhawkRoot 'windhawk.ini') -Encoding Unicode
$engineRel = ($ini | Where-Object { $_ -like 'EnginePath=*' }) -replace '^EnginePath=', ''
$compilerRel = ($ini | Where-Object { $_ -like 'CompilerPath=*' }) -replace '^CompilerPath=', ''
$engine = Join-Path $WindhawkRoot $engineRel
$compiler = Join-Path $WindhawkRoot $compilerRel
$clang = Join-Path $compiler 'bin\clang++.exe'
if (-not (Test-Path -LiteralPath $clang)) { throw "Windhawk compiler not found at $clang" }

$header = Get-Content -LiteralPath $source -TotalCount 15
$modId = (($header | Where-Object { $_ -match '^// @id\s' }) -replace '^// @id\s+', '').Trim()
if ($LocalMod) { $modId = "local@$modId" }
$modVersion = (($header | Where-Object { $_ -match '^// @version\s' }) -replace '^// @version\s+', '').Trim()
$compilerOptions = (($header | Where-Object { $_ -match '^// @compilerOptions\s' }) -replace '^// @compilerOptions\s+', '').Trim() -split '\s+'

# Unique suffix, like Windhawk itself, so a loaded DLL is never overwritten.
$suffix = Get-Date -Format 'HHmmss'
$dllName = "${modId}_${modVersion}_$suffix.dll"
$dllPath = Join-Path $outDir $dllName

$arguments = @(
    '-std=c++23', '-O2', '-shared', '-DUNICODE', '-D_UNICODE',
    '-DWINVER=0x0A00', '-D_WIN32_WINNT=0x0A00', '-D_WIN32_IE=0x0A00', '-DNTDDI_VERSION=0x0A000008',
    '-D__USE_MINGW_ANSI_STDIO=0', '-DWH_MOD',
    "-DWH_MOD_ID=L`"$modId`"", "-DWH_MOD_VERSION=L`"$modVersion`"",
    (Join-Path $engine '64\windhawk.lib'),
    '-x', 'c++', $source,
    '-include', 'windhawk_api.h',
    '-target', 'x86_64-w64-mingw32',
    '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-cast-function-type-mismatch',
    '-Wl,--export-all-symbols',
    '-o', $dllPath
) + $compilerOptions

Push-Location $compiler
try {
    $started = Get-Date
    & $clang @arguments 2>&1 | Tee-Object -Variable compileLog | Out-Host
    $exitCode = $LASTEXITCODE
} finally {
    Pop-Location
}
$logPath = Join-Path $outDir '..\last-build.log'
$compileLog | Out-File -LiteralPath $logPath -Encoding utf8
if ($exitCode -ne 0 -or -not (Test-Path -LiteralPath $dllPath)) { throw "Compile failed (exit $exitCode). See $logPath" }

$hash = (Get-FileHash -LiteralPath $dllPath -Algorithm SHA256).Hash
$manifest = [ordered]@{
    id = $modId; version = $modVersion; library = $dllName
    sha256 = $hash; source = $source.Substring($projectRoot.Length).TrimStart('\').Replace('\', '/')
    sourceSha256 = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
    windhawkEngine = $engineRel; builtAt = (Get-Date).ToString('s'); seconds = [math]::Round(((Get-Date) - $started).TotalSeconds, 1)
}
$manifestName = if ($Source) { "latest-$modId.json" } elseif ($LocalMod) { 'latest-local.json' } else { 'latest.json' }
$manifest | ConvertTo-Json | Out-File -LiteralPath (Join-Path $outDir "..\$manifestName") -Encoding utf8
"Built $dllName  sha256=$hash"
