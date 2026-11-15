. (Join-Path $PSScriptRoot 'ProjectEnvironment.ps1')
& $script:ProjectDotnet build (Join-Path $script:ProjectRoot 'experiments/MaterialCompare/MaterialCompare.csproj') --configfile (Join-Path $script:ProjectRoot 'NuGet.Config') --nologo 2>&1 | Tee-Object -FilePath (Join-Path $script:ProjectRoot '.artifacts/logs/material-compare-build.txt')
if ($LASTEXITCODE -ne 0) { throw 'Material comparison build failed.' }
