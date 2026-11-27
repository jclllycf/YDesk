# Build only. The running YDesk and Windows input experience are untouched.
param([string]$OutputDirectory = '.local/pinyin-glass-preview', [switch]$Test)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$out = [IO.Path]::GetFullPath((Join-Path $root $OutputDirectory))
if (!$out.StartsWith((Join-Path $root '.local\'), [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Pinyin preview output must be within .local.'
}
$compiler = if ($env:YDESK_LLVM_MINGW) { $env:YDESK_LLVM_MINGW } else { Join-Path $root '.tools/llvm-mingw' }
$clang = Join-Path $compiler 'bin/clang++.exe'
$null = New-Item -ItemType Directory -Force -Path $out
$tap = Join-Path $out 'pinyin-glass-tap.dll'
& $clang --target=x86_64-w64-mingw32 -std=c++23 -O2 -shared -static -DUNICODE -D_UNICODE `
    -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000008 `
    -Wall -Wextra -Wno-dll-attribute-on-redeclaration `
    (Join-Path $root 'native/inject/tools/pinyin_glass_tap.cpp') -o $tap -lole32 -loleaut32 -lruntimeobject -ldwmapi -luuid `
    -luser32 -lgdi32 -lshell32 -lshlwapi -ld3d11 -ld2d1 -ldxgi -ldwrite -lwindowscodecs
if ($LASTEXITCODE -ne 0) { throw 'Pinyin background adapter compilation failed.' }
Get-FileHash -LiteralPath $tap
& (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') -CompilerRoot $compiler -Console `
    -Source (Join-Path $root 'native/ydesk/tools/pinyin_glass_preview.cpp') `
    -Output (Join-Path $out 'pinyin-glass-preview.exe') `
    -Libraries @('ole32','oleaut32','runtimeobject','dwmapi','user32','gdi32','shell32','shlwapi','coremessaging','d3d11','d2d1','dxgi','dwrite','windowscodecs','uuid')

if ($Test) {
    $fixture = Join-Path $out 'tests/pinyin-glass-brush-test.exe'
    $protocol = Join-Path $out 'tests/shell-glass-protocol-test.exe'
    $field = Join-Path $out 'tests/glass-field-registration-test.exe'
    $build = Join-Path $PSScriptRoot 'Build-NativeExe.ps1'
    & $build -CompilerRoot $compiler -Console -Source (Join-Path $root 'native/ydesk/tests/pinyin_glass_brush_test.cpp') `
        -Output $fixture -Libraries @('ole32','oleaut32','runtimeobject','dwmapi','user32','uuid')
    & $build -CompilerRoot $compiler -Console -Source (Join-Path $root 'native/ydesk/tests/shell_glass_protocol_test.cpp') `
        -Output $protocol -Libraries @('user32')
    & $build -CompilerRoot $compiler -Console -Source (Join-Path $root 'native/ydesk/tests/glass_field_registration_test.cpp') `
        -Output $field -Libraries @('ole32','oleaut32','runtimeobject','d2d1','user32','shell32','uuid')
    & $field
    if ($LASTEXITCODE -ne 0) { throw "Glass field registration fixture failed ($LASTEXITCODE)." }
    # The system XAML island checks the manifest embedded in the fixture executable.
    if (!('YDeskPinyinFixtureManifest' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class YDeskPinyinFixtureManifest {
    [DllImport("kernel32", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern IntPtr BeginUpdateResource(string file, bool replace);
    [DllImport("kernel32", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool UpdateResource(IntPtr update, IntPtr type, IntPtr name, ushort language, byte[] data, uint size);
    [DllImport("kernel32", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool EndUpdateResource(IntPtr update, bool discard);
    public static void Embed(string file, byte[] manifest) {
        IntPtr update = BeginUpdateResource(file, false);
        if (update == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
        if (!UpdateResource(update, (IntPtr)24, (IntPtr)1, 0, manifest, (uint)manifest.Length)) {
            int error = Marshal.GetLastWin32Error();
            EndUpdateResource(update, true);
            throw new Win32Exception(error);
        }
        if (!EndUpdateResource(update, false)) throw new Win32Exception(Marshal.GetLastWin32Error());
    }
}
'@
    }
    [YDeskPinyinFixtureManifest]::Embed($fixture, [IO.File]::ReadAllBytes((Join-Path $root 'native/ydesk/ydesk.exe.manifest')))
    & $fixture
    if ($LASTEXITCODE -ne 0) { throw "Pinyin brush fixture failed ($LASTEXITCODE)." }
    & $protocol
    if ($LASTEXITCODE -ne 0) { throw "Shell glass protocol fixture failed ($LASTEXITCODE)." }
}
