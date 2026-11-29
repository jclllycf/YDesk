# Builds ShellPanels\WinASecond: the saved Win+A "second theme" (the unchanged Windhawk-compiled
# local@ydesk-control-center_0.1.0_134059.dll), YDesk's windhawk.dll stand-in, the boot DLL that starts it
# (ydesk-control-center.dll) and a copy of the loader (xamldump.exe). Output: <OutDir>. Nothing is installed.
param([Parameter(Mandatory)][string]$OutDir, [string]$Loader)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$compiler = if ($env:YDESK_LLVM_MINGW) { $env:YDESK_LLVM_MINGW } else { Join-Path $root '.tools/llvm-mingw' }
$cxx = Join-Path $compiler 'bin/clang++.exe'; $cc = Join-Path $compiler 'bin/clang-20.exe'
$out = (New-Item -ItemType Directory -Force -Path $OutDir).FullName
$src = Join-Path $root 'modules/control-center/wina-second'
$saved = Join-Path $root '.local/round-2026-11-07a/local@ydesk-control-center_0.1.0_134059.dll'
$savedHash = '7D2435DB54EB0942274D3787CA75CC2B234930B6471781086D3173AA54D5757D'
if ((Get-FileHash -LiteralPath $saved).Hash -ne $savedHash) { throw 'The saved Win+A binary is not the original.' }
Copy-Item -LiteralPath $saved -Destination $out -Force
# Windhawk 1.7.3's own runtime that the saved binary links against (64-bit, kept from this machine's Windhawk in .local/sandbox/stage).
foreach ($lib in 'libc++.whl', 'libunwind.whl') { Copy-Item -LiteralPath (Join-Path $root ".local/sandbox/stage/mods/64/$lib") -Destination $out -Force }

$mh = Join-Path $root 'native/inject/third_party/minhook'
$objs = @()
foreach ($c in 'src\buffer.c', 'src\hook.c', 'src\trampoline.c', 'src\hde\hde64.c') {
    $o = Join-Path $out ('mh-' + [IO.Path]::GetFileNameWithoutExtension($c) + '.o')
    & $cc --target=x86_64-w64-mingw32 -O2 -c (Join-Path $mh $c) -I (Join-Path $mh 'include') -I (Join-Path $mh 'src') -o $o
    if ($LASTEXITCODE) { throw "minhook: $c" }
    $objs += $o
}
& $cxx --target=x86_64-w64-mingw32 -std=c++23 -O2 -shared -static -DUNICODE -D_UNICODE -I (Join-Path $mh 'include') `
    (Join-Path $src 'windhawk_shim.cpp') $objs -o (Join-Path $out 'windhawk.dll') -luser32 -lshell32
if ($LASTEXITCODE) { throw 'windhawk.dll stand-in failed' }
& $cxx --target=x86_64-w64-mingw32 -std=c++23 -O2 -shared -static -DUNICODE -D_UNICODE `
    (Join-Path $src 'wina_second_boot.cpp') -o (Join-Path $out 'ydesk-control-center.dll')
if ($LASTEXITCODE) { throw 'boot DLL failed' }
Remove-Item (Join-Path $out 'mh-*.o')
if ($Loader) { Copy-Item -LiteralPath $Loader -Destination (Join-Path $out 'xamldump.exe') -Force }
Get-ChildItem $out -File | ForEach-Object { '{0}  {1}' -f (Get-FileHash $_.FullName).Hash, $_.Name }
