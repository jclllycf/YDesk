param(
    [string]$BatchDirectory = '.local/modules-r18-2026-11-13',
    [string]$BuildToolsPath = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools'
)
$ErrorActionPreference = 'Stop'
$workspace = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..'))
$batch = [IO.Path]::GetFullPath((Join-Path $workspace $BatchDirectory))
if (-not $batch.StartsWith($workspace + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Build output must remain in project workspace' }
$msbuild = Join-Path $BuildToolsPath 'MSBuild/Current/Bin/MSBuild.exe'
if (-not (Test-Path -LiteralPath $msbuild)) { throw 'Authorized Visual Studio Build Tools installation is required' }
$source = Join-Path $batch 'source/PowerToys'
$interface = Join-Path $source 'src/modules/interface/powertoy_module_interface.h'
if (-not (Test-Path -LiteralPath $interface)) { throw 'Pinned PowerToys source interface is missing' }
$env:NUGET_PACKAGES = Join-Path $batch 'nuget/packages'
$env:NUGET_HTTP_CACHE_PATH = Join-Path $batch 'nuget/http-cache'
$env:DOTNET_CLI_HOME = Join-Path $batch 'nuget/dotnet-home'
$output = Join-Path $batch 'owned/find-mouse'
$intermediate = Join-Path $batch 'owned/host-obj'
New-Item -ItemType Directory -Force -Path $output,$intermediate | Out-Null
$project = Join-Path $PSScriptRoot 'owned_module_host.vcxproj'
& $msbuild $project /restore /m /v:minimal /p:Configuration=Release /p:Platform=x64 "/p:PowerToysSourceRoot=$source\" "/p:OutDir=$output\" "/p:IntDir=$intermediate\" /p:NuGetAudit=false
if ($LASTEXITCODE -ne 0) { throw "Owned host build failed ($LASTEXITCODE)" }
$exe = Join-Path $output 'ydesk-owned-module-host.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw 'Owned host executable absent after build' }
[ordered]@{ sourceInterface = $interface; interfaceSha256 = (Get-FileHash -LiteralPath $interface).Hash; executable = $exe; executableSha256 = (Get-FileHash -LiteralPath $exe).Hash; builtUtc = [DateTime]::UtcNow.ToString('o') } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $intermediate 'host-build.json') -Encoding utf8
Get-FileHash -LiteralPath $exe
