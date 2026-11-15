param([switch]$Smoke,[switch]$Quit)
. (Join-Path $PSScriptRoot 'ProjectEnvironment.ps1')
$taskExe = Join-Path $script:ProjectRoot 'experiments/MaterialCompare/bin/Debug/net10.0-windows/YDesktop.MaterialCompare.exe'
if (-not (Test-Path -LiteralPath $taskExe)) { throw 'Build scripts/Build-MaterialCompare.ps1 first.' }
$taskArguments = @('--project-root',('"' + $script:ProjectRoot + '"'))
if ($Smoke) { $taskArguments += '--smoke' }
if ($Quit) { $taskArguments += '--quit' }
$taskProcess = Start-Process -FilePath $taskExe -WorkingDirectory $script:ProjectRoot -ArgumentList $taskArguments -PassThru
"Material comparison PID=$($taskProcess.Id); exit via its button or Start-MaterialCompare.ps1 -Quit."
