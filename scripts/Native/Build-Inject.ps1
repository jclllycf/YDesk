# Builds the YDesk shell adapter: ydesk-inject.exe (controller) and Mods\ydmod-<id>.dll into .local\inject.
# Same llvm-mingw toolchain as the rest of YDesk; static runtime so the DLLs have no dependencies in the target process.
param([string]$OutputDirectory = '.local/inject')
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$bin = Join-Path $root '.tools\llvm-mingw\bin'
$cc = Join-Path $bin 'clang-20.exe'; $cxx = Join-Path $bin 'clang++.exe'
$src = Join-Path $root 'native\inject'; $out = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$out.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) { throw 'Inject build output must be within .local' }
New-Item -ItemType Directory -Force (Join-Path $out 'Mods'), (Join-Path $out 'obj') | Out-Null
$mh = Join-Path $src 'third_party\minhook'
$objs = @()
foreach ($c in 'src\buffer.c', 'src\hook.c', 'src\trampoline.c', 'src\hde\hde64.c') {
    $o = Join-Path $out ('obj\mh-' + [IO.Path]::GetFileNameWithoutExtension($c) + '.o')
    & $cc --target=x86_64-w64-mingw32 -O2 -c (Join-Path $mh $c) -I (Join-Path $mh 'include') -I (Join-Path $mh 'src') -o $o; if ($LASTEXITCODE) { throw "minhook: $c" }
    $objs += $o
}
& $cxx --target=x86_64-w64-mingw32 -std=c++20 -O2 -municode -static -mconsole -DUNICODE -D_UNICODE (Join-Path $src 'ydesk_inject.cpp') -o (Join-Path $out 'ydesk-inject.exe') -lole32 -lshell32 -lpsapi -luuid -ldbghelp
if ($LASTEXITCODE) { throw 'ydesk-inject.exe' }
& (Join-Path $PSScriptRoot 'Set-YDeskProcessIdentity.ps1') -Exe (Join-Path $out 'ydesk-inject.exe')
foreach ($mod in Get-ChildItem (Join-Path $src 'mods') -Filter *.cpp) {
    $id = $mod.BaseName
    $flags = if ($id -eq 'filesizes') { @('-fno-exceptions', '-fno-rtti', '-nostdlib++') } else { @() }
    & $cxx --target=x86_64-w64-mingw32 -std=c++20 -O2 -shared -static -DUNICODE -D_UNICODE @flags $mod.FullName $objs -I $src -o (Join-Path $out "Mods\ydmod-$id.dll") -lole32 -lshell32 -lshlwapi -luuid -loleaut32 -ladvapi32
    if ($LASTEXITCODE) { throw "mod $id" }
}
& $cxx --target=x86_64-w64-mingw32 -std=c++20 -O2 -municode -static -mconsole -DUNICODE -D_UNICODE (Join-Path $src 'filesizes_worker.cpp') -o (Join-Path $out 'Mods\ydesk-filesizes-worker.exe') -lshell32 -lole32 -luuid
if ($LASTEXITCODE) { throw 'ydesk-filesizes-worker.exe' }
Get-ChildItem $out -Recurse -Include *.exe, *.dll | Select-Object FullName, Length | Format-Table -AutoSize | Out-String
