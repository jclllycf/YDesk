param([string]$OutputDirectory='.local/modules-r18-2026-11-13/host',
      [string]$CompilerRoot=$(if($env:YDESK_LLVM_MINGW){$env:YDESK_LLVM_MINGW}else{Join-Path $PSScriptRoot '../../../.tools/llvm-mingw'}))
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$out=Get-WorkspaceModuleOutput $OutputDirectory
$clang=Join-Path $CompilerRoot 'bin/clang++.exe'
if(-not(Test-Path -LiteralPath $clang)){throw 'Use an already installed LLVM-mingw compiler via -CompilerRoot; this script installs nothing'}
New-Item -ItemType Directory -Path $out -Force|Out-Null
& (Join-Path $PSScriptRoot '../Build-NativeExe.ps1') -Source (Join-Path $PSScriptRoot 'module_host.cpp') -Output (Join-Path $out 'ydesk-module-host.exe') -Console -CompilerRoot $CompilerRoot -Libraries @('kernel32')
$args=@('-std=c++23','-O2','-target','x86_64-w64-mingw32','-DUNICODE','-D_UNICODE','-shared','-static',
    (Join-Path $PSScriptRoot 'module_fixture.cpp'),'-o',(Join-Path $out 'ydesk-module-fixture.dll'))
& $clang @args
if($LASTEXITCODE -ne 0){throw 'Fixture build failed'}
& (Join-Path $out 'ydesk-module-host.exe') --fixture (Join-Path $out 'ydesk-module-fixture.dll')
if($LASTEXITCODE -ne 0){throw 'Owned module lifecycle failed'}
Get-FileHash -LiteralPath (Join-Path $out 'ydesk-module-host.exe'),(Join-Path $out 'ydesk-module-fixture.dll')
