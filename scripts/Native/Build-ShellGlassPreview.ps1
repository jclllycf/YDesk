# Builds the independent visual adapter into the workspace. It does not attach
# it to a process, stage it in the installed application or change settings.
param([string]$OutputDirectory = '.local/shell-glass-preview', [switch]$HardwareConfirmator)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$compiler = if ($env:YDESK_LLVM_MINGW) { $env:YDESK_LLVM_MINGW } else { Join-Path $root '.tools/llvm-mingw' }
$clang = Join-Path $compiler 'bin/clang++.exe'
if (!(Test-Path -LiteralPath $clang)) { throw 'Set YDESK_LLVM_MINGW to the project LLVM-mingw toolchain.' }
$requested = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$requested.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) { throw 'Shell glass output must be within .local' }
$out = (New-Item -ItemType Directory -Force -Path $requested).FullName
$dll = Join-Path $out 'ydesk-shell-panels-tap.dll'
$nativeFlags = @()
if ($HardwareConfirmator) {
    $dll = Join-Path $out 'ydesk-hardware-osd-glass.dll'
    $hook = Join-Path $root 'native/inject/third_party/minhook'
    $nativeFlags = @('-DYDESK_HARDWARE_CONFIRMATOR_PREVIEW', '-I', (Join-Path $hook 'include'))
    foreach ($source in @('buffer.c', 'hook.c', 'trampoline.c', 'hde/hde64.c')) {
        $object = Join-Path $out ([IO.Path]::GetFileNameWithoutExtension($source) + '.o')
        & $clang --target=x86_64-w64-mingw32 -x c -O2 -c (Join-Path $hook "src/$source") -o $object
        if ($LASTEXITCODE -ne 0) { throw "Hook support compilation failed ($source)." }
        $nativeFlags += $object
    }
    $nativeFlags += @('-ld3d11', '-ld2d1', '-ldxgi', '-ldwrite', '-lwindowscodecs', '-lshlwapi', '-lshell32', '-lcoremessaging', '-lgdi32', '-lcomctl32')
}
& $clang --target=x86_64-w64-mingw32 -std=c++23 -O2 -shared -static -DUNICODE -D_UNICODE `
    (Join-Path $root 'native/inject/tools/shell_glass_tap.cpp') @nativeFlags -o $dll -lole32 -loleaut32 -lruntimeobject -ldwmapi -luuid
if ($LASTEXITCODE -ne 0) { throw 'Shell visual adapter compilation failed.' }
Get-FileHash -LiteralPath $dll
& (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') -CompilerRoot $compiler -Console `
    -Source (Join-Path $root 'native/inject/tools/xamldump.cpp') -Output (Join-Path $out 'xamldump.exe')
if ($HardwareConfirmator) {
    & (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') -CompilerRoot $compiler -Console `
        -Source (Join-Path $root 'native/ydesk/tools/hardware_jelly_preview.cpp') -Output (Join-Path $out 'hardware-jelly-preview.exe') `
        -Libraries @('ole32','oleaut32','runtimeobject','dwmapi','user32','gdi32','shell32','shlwapi','coremessaging','d3d11','d2d1','dxgi','dwrite','windowscodecs','uuid')
    return
}
$notification = (New-Item -ItemType Directory -Force -Path (Join-Path $out 'Notification')).FullName
Copy-Item -LiteralPath (Join-Path $out 'xamldump.exe') -Destination $notification -Force
Copy-Item -LiteralPath $dll -Destination (Join-Path $notification 'ydesk-notification-panels-tap.dll') -Force
