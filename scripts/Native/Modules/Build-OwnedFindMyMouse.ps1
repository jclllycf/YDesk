# Builds the namespace-isolated source; never loads or enables its output.
param(
    [string]$SourceDirectory='.local/modules-r18-2026-11-13/source/PowerToys',
    [string]$BuildDirectory='.local/modules-r18-2026-11-13/build/find-mouse',
    [switch]$RestoreOnly
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$source=Get-WorkspaceModuleOutput $SourceDirectory
$build=Get-WorkspaceModuleOutput $BuildDirectory
$expected='e84973c4f3724eeedd34d836559dac32734c3e22'
$head=& git -C $source rev-parse HEAD
if($LASTEXITCODE -ne 0 -or $head -ne $expected){throw 'Source commit mismatch'}
$project=Join-Path $source 'src/modules/MouseUtils/FindMyMouse/FindMyMouse.vcxproj'
if((Get-Content -LiteralPath $project -Raw) -notmatch '<TargetName>YDesk\.FindMyMouse</TargetName>'){throw 'Apply reviewed namespace isolation patches before building this candidate'}
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if(-not(Test-Path -LiteralPath $vswhere)){throw 'Approved Visual Studio Build Tools installation is not complete'}
$vsRoot=& $vswhere -latest -products Microsoft.VisualStudio.Product.BuildTools -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.Windows11SDK.26100 Microsoft.VisualStudio.Component.Vcpkg -property installationPath
if(-not $vsRoot){throw 'Required C++/SDK26100/vcpkg component set not found'}
$msbuild=Join-Path $vsRoot 'MSBuild/Current/Bin/MSBuild.exe'
$cache=Get-WorkspaceModuleOutput '.local/modules-r18-2026-11-13/nuget'
$nativeCache=Get-WorkspaceModuleOutput '.local/modules-r18-2026-11-13/vcpkg'
New-Item -ItemType Directory -Path $build,$cache,$nativeCache -Force|Out-Null
$manifestRoot=Join-Path $build 'native-manifest'
New-Item -ItemType Directory -Path $manifestRoot -Force|Out-Null
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'native-vcpkg/vcpkg.json') -Destination (Join-Path $manifestRoot 'vcpkg.json') -Force
# Preserve the pinned upstream spdlog overlay (including wchar filenames).
# Using the registry's newer default port changes both the logging ABI and
# consteval formatting behavior and is not the pinned module's build closure.
@{'overlay-ports'=@((Join-Path $source 'deps/vcpkg-overlays'))}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $manifestRoot 'vcpkg-configuration.json') -Encoding utf8
$envNames=@('NUGET_PACKAGES','NUGET_HTTP_CACHE_PATH','DOTNET_CLI_HOME','VCPKG_DOWNLOADS','VCPKG_BINARY_SOURCES')
$previous=@{}
foreach($name in $envNames){$previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
try {
    $env:NUGET_PACKAGES=Join-Path $cache 'packages'
    $env:NUGET_HTTP_CACHE_PATH=Join-Path $cache 'http-cache'
    $env:DOTNET_CLI_HOME=Join-Path $cache 'dotnet-home'
    $env:VCPKG_DOWNLOADS=Join-Path $nativeCache 'downloads'
    $env:VCPKG_BINARY_SOURCES='clear;files,'+(Join-Path $nativeCache 'binary-cache')+',readwrite'
    $buildArguments=@($project,'/restore','/m','/nologo','/v:minimal',
        '/p:Configuration=Release','/p:Platform=x64','/p:RestorePackagesConfig=true',
        '/p:BuildTests=false','/p:SkipCppCodeAnalysis=true',
        ('/p:SolutionDir='+$source+'\'),('/p:RestoreRepositoryPath='+(Join-Path $source 'packages')),
        ('/p:VcpkgRoot='+(Join-Path $vsRoot 'VC/vcpkg')),
        ('/p:VcpkgManifestRoot='+$manifestRoot+'\'),
        ('/p:VcpkgInstalledDir='+(Join-Path $nativeCache 'installed')+'\'),
        ('/bl:'+(Join-Path $build 'find-mouse.binlog')))
    if($RestoreOnly){$buildArguments+=' /t:Restore'.Trim()}
    & $msbuild @buildArguments 2>&1|Tee-Object -FilePath (Join-Path $build 'build.log')
    if($LASTEXITCODE -ne 0){throw ('MSBuild failed: '+$LASTEXITCODE)}
    [pscustomobject]@{source=$source;buildLog=(Join-Path $build 'build.log');restoreOnly=[bool]$RestoreOnly;providerExecuted=$false}
} finally {
    foreach($name in $envNames){[Environment]::SetEnvironmentVariable($name,$previous[$name],'Process')}
}
