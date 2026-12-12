@echo off
rem Builds ydesk-pt-host.exe (MSVC: the original module DLLs share its vtable ABI) into .local\pt-host.
rem runner.manifest = the PowerToys Runner's embedded manifest (WinAppSDK activatable classes); the host must sit
rem beside the runtime files (Modules\PowerToys) so that side-by-side activation resolves them.
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
set HERE=%~dp0
set OUT=%HERE%..\..\.local\pt-host
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /W3 "%HERE%ydesk_pt_host.cpp" /Fe:"%OUT%\ydesk-pt-host.exe" /Fo:"%OUT%\\" user32.lib ole32.lib shell32.lib /link /MANIFEST:EMBED /MANIFESTINPUT:"%HERE%runner.manifest"
