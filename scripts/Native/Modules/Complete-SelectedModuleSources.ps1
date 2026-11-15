# Finishes source/runtime records for an inert bulk bundle; never enables it.
param(
    [string]$BundleDirectory='.local/modules-bulk-r19-2026-11-13',
    [string]$PowerToysSource='.local/modules-r18-2026-11-13/source/PowerToys',
    [string]$WindhawkRoot=(Join-Path $env:ProgramFiles 'Windhawk')
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$bundle=Get-WorkspaceModuleOutput $BundleDirectory
$pt=Get-WorkspaceModuleOutput $PowerToysSource
$manifestPath=Join-Path $bundle 'bundle.json'
$manifest=Get-Content -LiteralPath $manifestPath -Raw|ConvertFrom-Json
if($manifest.state -ne 'copied-and-hash-verified' -or $manifest.enableAllowed){throw 'Expected completed, inert binary bundle'}
$records=[Collections.Generic.List[object]]::new()
foreach($record in $manifest.files){$records.Add($record)}
function AddFile([string]$File,[string]$Relative,[string]$Role) {
    if([IO.Path]::IsPathRooted($Relative)){throw 'Relative path required'}
    $dest=[IO.Path]::GetFullPath((Join-Path $bundle $Relative))
    if(-not $dest.StartsWith($bundle+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Bundle escape rejected'}
    $before=(Get-FileHash -LiteralPath $File).Hash
    if([IO.Path]::GetFullPath($File) -ne $dest){
        if(Test-Path -LiteralPath $dest){if((Get-FileHash -LiteralPath $dest).Hash -ne $before){throw ('Existing bundle file differs: '+$Relative)}}
        else {New-Item -ItemType Directory -Path (Split-Path -Parent $dest) -Force|Out-Null;Copy-Item -LiteralPath $File -Destination $dest}
    }
    if((Get-FileHash -LiteralPath $dest).Hash -ne $before -or (Get-FileHash -LiteralPath $File).Hash -ne $before){throw ('File changed during copy: '+$Relative)}
    $key=$Relative.Replace('\','/')
    $existing=@($records|Where-Object path -eq $key)
    if($existing.Count){if($existing.Count -ne 1 -or $existing[0].sha256 -ne $before){throw 'Existing manifest record differs'};return}
    $records.Add([pscustomobject]@{path=$key;bytes=(Get-Item -LiteralPath $dest).Length;sha256=$before;role=$Role})
}
$ptCommit=& git -C $pt rev-parse HEAD
$whSource=Join-Path $bundle 'source/Windhawk'
$whCommit=& git -C $whSource rev-parse HEAD
if($ptCommit -ne 'e84973c4f3724eeedd34d836559dac32734c3e22' -or $whCommit -ne 'c165997c54e71dad897460232d595db7cf2c06ab'){throw 'Pinned source commit mismatch'}
foreach($source in @(
    @{dir=$pt;name='PowerToys-v0.102.3101.zip'},
    @{dir=$whSource;name='Windhawk-v1.7.3.zip'}
)){
    $archive=Join-Path $bundle ('source/'+$source.name)
    if(-not(Test-Path -LiteralPath $archive)){& git -C $source.dir archive --format=zip ('--output='+$archive) HEAD;if($LASTEXITCODE -ne 0){throw 'Source archive failed'}}
    AddFile $archive ('source/'+$source.name) 'pinned-complete-source-archive'
}
AddFile (Join-Path $pt 'LICENSE') 'source/PowerToys.LICENSE' 'source-license'
AddFile (Join-Path $whSource 'LICENSE') 'source/Windhawk.LICENSE' 'source-license'
# Preserve the exact source delta separately from the unmodified source archive.
$patch=Join-Path $bundle 'source/FindMyMouse-owned.patch'
& git -C $pt diff --binary ('--output='+$patch)
if($LASTEXITCODE -ne 0){throw 'Owned patch export failed'}
AddFile $patch 'source/FindMyMouse-owned.patch' 'owned-source-delta'
AddFile (Join-Path $pt 'src/common/utils/ydesk_module_context.h') 'source/owned-new-files/src/common/utils/ydesk_module_context.h' 'owned-source-addition'
foreach($file in Get-ChildItem -LiteralPath $PSScriptRoot -File|Where-Object {$_.Name -in 'owned_module_host.cpp','owned_module_host.vcxproj','Build-OwnedModuleHost.ps1','Build-OwnedFindMyMouse.ps1','Apply-FindMyMouseBuildSupport.ps1','find-mouse-source-lock.json','find-mouse-buildtools.vsconfig'}){
    AddFile $file.FullName ('source/YDeskBuild/'+$file.Name) 'owned-build-source'
}
AddFile (Join-Path $PSScriptRoot 'native-vcpkg/vcpkg.json') 'source/YDeskBuild/native-vcpkg/vcpkg.json' 'owned-build-source'
# Include the installed mod-runtime filenames, which differ from the compiler's
# DLL names. They are required even when the engine DLL itself was copied.
foreach($arch in '64','32'){
    $dir=Join-Path $env:ProgramData ('Windhawk/Engine/Mods/'+$arch)
    foreach($name in 'libc++.whl','libunwind.whl'){
        $file=Join-Path $dir $name
        if(Test-Path -LiteralPath $file){AddFile $file ('payload/Windhawk/Mods/'+$arch+'/'+$name) 'installed-mod-runtime-reference'}
    }
}
foreach($arch in 'x86_64','i686'){
    foreach($name in 'libc++.dll','libunwind.dll','libwinpthread-1.dll','windhawk-mod-shim.dll'){
        $file=Join-Path $WindhawkRoot ('Compiler/'+$arch+'-w64-mingw32/bin/'+$name)
        if(Test-Path -LiteralPath $file){AddFile $file ('payload/Windhawk/CompilerRuntime/'+$arch+'/'+$name) 'installed-engine-runtime-reference'}
    }
}
$manifest.files=@($records|Sort-Object path)
$manifest.fileCount=$records.Count
$manifest.bytes=($records|Measure-Object bytes -Sum).Sum
$manifest.pending=@('Owned settings/IPC/lifecycle for every module','Per-module runtime and shell registration validation','Clean-machine validation and distribution license closure')
$manifest|Add-Member -Force NoteProperty sourceArchivesVerified $true
$manifest|Add-Member -Force NoteProperty sourceCommits ([pscustomobject]@{PowerToys=$ptCommit;Windhawk=$whCommit})
$manifest|Add-Member -Force NoteProperty completedUtc ([DateTime]::UtcNow.ToString('o'))
$manifest|ConvertTo-Json -Depth 14|Set-Content -LiteralPath $manifestPath -Encoding utf8
[pscustomobject]@{bundle=$bundle;modules=$manifest.modules.Count;files=$manifest.fileCount;bytes=$manifest.bytes;sourceArchivesVerified=$true;independentRuntimeVerified=$false}
