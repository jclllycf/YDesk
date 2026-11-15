$ErrorActionPreference = 'Stop'
$taskRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$taskExe = Join-Path $taskRoot 'src/YDesktop.Host/bin/Debug/net10.0-windows10.0.26100.0/win-x64/YDesktop.Preview.exe'
if (-not (Test-Path -LiteralPath $taskExe)) { throw 'Preview executable not found.' }
# This asks the matching project instance to close its own windows; it does not terminate Explorer or other programs.
& $taskExe --project-root $taskRoot --quit
