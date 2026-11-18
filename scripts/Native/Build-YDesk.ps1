# Builds YDesk (native, per-user, no injection) into .local/ydesk with its
# application manifest next to the exe.
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$out = Join-Path $root '.local\ydesk\ydesk.exe'
$running = Get-Process ydesk -ErrorAction SilentlyContinue | Where-Object Path -eq $out
if ($running) { throw "YDesk is running (PID $($running.Id -join ',')). Quit it first: .local\ydesk\ydesk.exe --quit" }
& (Join-Path $PSScriptRoot 'Build-NativeExe.ps1') -Source (Join-Path $root 'native\ydesk\src\main.cpp') -Output $out `
    -Libraries @('ole32', 'oleaut32', 'runtimeobject', 'dwmapi', 'user32', 'gdi32', 'shell32', 'shlwapi', 'propsys', 'imm32', 'powrprof', 'secur32', 'advapi32', 'coremessaging', 'd3d11', 'd2d1', 'dxgi', 'dwrite', 'windowscodecs', 'version', 'uuid', 'wbemuuid', 'wlanapi', 'shcore', 'comctl32', 'wtsapi32', 'psapi', 'winmm')
Copy-Item -LiteralPath (Join-Path $root 'native\ydesk\ydesk.exe.manifest') -Destination "$out.manifest" -Force
