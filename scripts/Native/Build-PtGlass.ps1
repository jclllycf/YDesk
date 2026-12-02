# Builds ydesk-pt-tap.dll and ydesk-pt-attach.exe into <OutputDirectory> (default .local/ydesk/ShellPanels/PtGlass).
param([string]$OutputDirectory = '.local/ydesk/ShellPanels/PtGlass')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$out = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$out.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) {
    throw 'PtGlass output must be within .local'
}
$compiler = if ($env:YDESK_LLVM_MINGW) { $env:YDESK_LLVM_MINGW } else { Join-Path $root '.tools/llvm-mingw' }
$clang = Join-Path $compiler 'bin/clang++.exe'
New-Item -ItemType Directory -Force -Path $out | Out-Null

$tapDll = Join-Path $out 'ydesk-pt-tap.dll'
& $clang --target=x86_64-w64-mingw32 -std=c++23 -O2 -shared -static -DUNICODE -D_UNICODE `
    -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000008 `
    -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers `
    (Join-Path $root 'native/inject/tools/pt_glass_tap.cpp') `
    (Join-Path $root 'native/inject/tools/pt_glass_tap.def') `
    -o $tapDll -lole32 -loleaut32 -ldwmapi -lcomctl32 -luser32 -lgdi32 -luuid
if ($LASTEXITCODE -ne 0) { throw 'ydesk-pt-tap.dll compilation failed.' }

& (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') -CompilerRoot $compiler -Console `
    -Source (Join-Path $root 'native/inject/tools/pt_glass_attach.cpp') `
    -Output (Join-Path $out 'ydesk-pt-attach.exe') `
    -Libraries @('ole32', 'user32', 'uuid')
