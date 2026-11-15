$ErrorActionPreference = 'Stop'
$script:ProjectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
if (-not (Test-Path -LiteralPath (Join-Path $script:ProjectRoot 'CODEX_DESKTOP_M1_R1_START.txt'))) { throw 'Project marker missing.' }
foreach ($taskDirectory in @('.cache/dotnet-home','.cache/nuget-http','.cache/temp','.packages','.artifacts/logs','.local')) {
    New-Item -ItemType Directory -Path (Join-Path $script:ProjectRoot $taskDirectory) -Force | Out-Null
}
$env:DOTNET_CLI_HOME = Join-Path $script:ProjectRoot '.cache/dotnet-home'
$env:DOTNET_ROOT = Join-Path $script:ProjectRoot '.tools/dotnet'
$env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'
$env:DOTNET_SKIP_FIRST_TIME_EXPERIENCE = '1'
$env:DOTNET_GENERATE_ASPNET_CERTIFICATE = 'false'
$env:DOTNET_NOLOGO = '1'
$env:MSBUILDDISABLENODEREUSE = '1'
$env:NUGET_PACKAGES = Join-Path $script:ProjectRoot '.packages'
$env:NUGET_HTTP_CACHE_PATH = Join-Path $script:ProjectRoot '.cache/nuget-http'
$env:TEMP = Join-Path $script:ProjectRoot '.cache/temp'
$env:TMP = $env:TEMP
$script:ProjectDotnet = Join-Path $env:DOTNET_ROOT 'dotnet.exe'
if (-not (Test-Path -LiteralPath $script:ProjectDotnet)) { throw 'Approved project-local .NET SDK is missing. No tools will be installed automatically.' }
