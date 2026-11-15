# Builds a standalone native C++ executable with the LLVM-mingw toolchain that
# ships with the local Windhawk install (no system-wide tools are installed).
# libc++/libunwind are linked statically so the exe has no extra runtime DLLs.
param(
    [Parameter(Mandatory)][string]$Source,
    [Parameter(Mandatory)][string]$Output,
    [string[]]$Libraries = @('ole32', 'oleaut32', 'runtimeobject', 'dwmapi', 'user32', 'gdi32', 'shell32', 'coremessaging'),
    # The LLVM-mingw toolchain: -CompilerRoot, else $env:YDESK_LLVM_MINGW, else the project's own
    # copy in .tools\llvm-mingw (an llvm-mingw release; clang 20.1.x is what the code is built
    # and tested with; .tools is not in Git), else, as a last resort only, the copy that ships
    # with a local Windhawk install. YDesk never needs Windhawk to build or to run.
    [string]$CompilerRoot = $(
        $own = Join-Path $PSScriptRoot '..\..\.tools\llvm-mingw'
        if ($env:YDESK_LLVM_MINGW) { $env:YDESK_LLVM_MINGW }
        elseif (Test-Path (Join-Path $own 'bin\clang++.exe')) { [IO.Path]::GetFullPath($own) }
        else { 'C:\Program Files\Windhawk\Compiler' }),
    [switch]$Console
)
$ErrorActionPreference = 'Stop'
$clang = Join-Path $CompilerRoot 'bin\clang++.exe'
if (-not (Test-Path -LiteralPath $clang)) { throw "clang++ not found at $clang (set YDESK_LLVM_MINGW to an llvm-mingw folder)" }
"Toolchain: $CompilerRoot ($((& $clang --version 2>$null | Select-Object -First 1)))"
$Source = (Resolve-Path -LiteralPath $Source).Path
New-Item -ItemType Directory -Force -Path (Split-Path $Output) | Out-Null
$arguments = @(
    '-std=c++23', '-O2', '-target', 'x86_64-w64-mingw32',
    '-DUNICODE', '-D_UNICODE', '-DWINVER=0x0A00', '-D_WIN32_WINNT=0x0A00', '-DNTDDI_VERSION=0x0A000008', '-D__USE_MINGW_ANSI_STDIO=0',
    '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-cast-function-type-mismatch',
    '-municode', $Source, '-o', $Output, '-static'
) + ($Libraries | ForEach-Object { "-l$_" })
if (-not $Console) { $arguments += '-mwindows' }
& $clang @arguments 2>&1 | Out-Host
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $Output)) { throw "Build failed: $Source" }
"Built $Output ($([math]::Round((Get-Item $Output).Length / 1KB)) KB) sha256=$((Get-FileHash $Output -Algorithm SHA256).Hash)"
