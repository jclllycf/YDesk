param([string]$OutputDirectory = '.local/osd-native-preview')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$out = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$out.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Hardware OSD preview output must be within .local.'
}
$compiler = if ($env:YDESK_LLVM_MINGW) { $env:YDESK_LLVM_MINGW } else { Join-Path $root '.tools/llvm-mingw' }
$clang = Join-Path $compiler 'bin/clang++.exe'
$null = New-Item -ItemType Directory -Force -Path $out
$tap = Join-Path $out 'hardware-osd-style-tap.dll'
& $clang --target=x86_64-w64-mingw32 -std=c++23 -O2 -shared -static -DUNICODE -D_UNICODE `
    -Wall -Wextra -Wno-dll-attribute-on-redeclaration `
    (Join-Path $root 'native/inject/tools/hardware_osd_style_tap.cpp') -o $tap -lole32 -loleaut32 -lruntimeobject -luser32 -luuid
if ($LASTEXITCODE -ne 0) { throw 'Hardware OSD visual adapter build failed.' }
Get-FileHash -LiteralPath $tap
& (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') -CompilerRoot $compiler -Console `
    -Source (Join-Path $root 'native/inject/tools/hardware_osd_style_preview.cpp') `
    -Output (Join-Path $out 'hardware-osd-style-preview.exe') -Libraries @('ole32','user32')
