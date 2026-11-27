# Project-local preparation for optional, independently rebuilt adapters.
# Copies only selected x64 modules and their engine/symbol/runtime dependency
# closure. The installed manager, editor, compiler and other mods are excluded.
param(
    [string]$BundleDirectory='.local/modules-bulk-r19-2026-11-13',
    [string]$OutputDirectory='.local/modules-bulk-r19-2026-11-13/selected-windhawk-adapters'
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$bundle=Get-WorkspaceModuleOutput $BundleDirectory
$out=Get-WorkspaceModuleOutput $OutputDirectory
if(Test-Path -LiteralPath $out){throw 'Adapter stage must be new'}
$snapshot=Get-Content -LiteralPath (Join-Path $bundle 'bundle.json') -Raw|ConvertFrom-Json
$catalog=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'runtime-catalog.json') -Raw | ConvertFrom-Json
$modules=@($snapshot.modules | Where-Object { $_.provider -eq 'Windhawk' -and $_.id -notin $catalog.windhawk.retired })
if(!$modules.Count){throw 'No remaining adapters found in the audited bundle'}
$known=@{};foreach($file in $snapshot.files){$known[$file.path]=$file}
New-Item -ItemType Directory -Path $out|Out-Null
$records=[Collections.Generic.List[object]]::new()
function CopyFromBundle([string]$Relative,[string]$Destination,[string]$Role) {
    if(-not $known.ContainsKey($Relative)){throw ('Unverified source file: '+$Relative)}
    $record=$known[$Relative]
    $source=Join-Path $bundle $Relative
    if((Get-FileHash -LiteralPath $source).Hash -ne $record.sha256){throw ('Reference bundle changed: '+$Relative)}
    if([IO.Path]::IsPathRooted($Destination)){throw 'Relative target required'}
    $target=[IO.Path]::GetFullPath((Join-Path $out $Destination))
    if(-not $target.StartsWith($out+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Adapter destination escape'}
    New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force|Out-Null
    Copy-Item -LiteralPath $source -Destination $target
    if((Get-FileHash -LiteralPath $target).Hash -ne $record.sha256){throw ('Copy verification failed: '+$Destination)}
    $records.Add([pscustomobject]@{path=$Destination.Replace('\','/');bytes=$record.bytes;sha256=$record.sha256;role=$Role})
}
foreach($module in $modules){
    CopyFromBundle $module.entry ('runtime/x64/'+[IO.Path]::GetFileName($module.entry)) 'selected-feature'
    CopyFromBundle $module.source ('source/mods/'+[IO.Path]::GetFileName($module.source)) 'selected-feature-source'
}
foreach($file in $snapshot.files|Where-Object role -eq 'selected-mod-source-include'){
    CopyFromBundle $file.path ('source/mods/'+[IO.Path]::GetFileName($file.path)) 'selected-feature-source-include'
}
# Explicit engine dynamic dependencies, retained because the symbol resolver
# loads them at runtime. No controller/manager executable is copied.
foreach($name in 'windhawk.dll','msdia140_windhawk.dll','symsrv_windhawk.dll','symsrv.yes'){
    CopyFromBundle ('payload/Windhawk/Engine/1.7.3/64/'+$name) ('runtime/x64/'+$name) 'engine-or-symbol-dependency'
}
foreach($name in 'libc++.whl','libunwind.whl'){
    CopyFromBundle ('payload/Windhawk/Mods/64/'+$name) ('runtime/x64/'+$name) 'module-runtime-dependency'
}
CopyFromBundle 'source/Windhawk.LICENSE' 'LICENSES/Windhawk-GPL-3.0.txt' 'license'
$sourceRoot=Join-Path $bundle 'source/Windhawk'
$archive=Join-Path $out 'source/Windhawk-engine-shared-v1.7.3.zip'
& git -C $sourceRoot archive --format=zip ('--output='+$archive) HEAD LICENSE src/windhawk/engine src/windhawk/shared
if($LASTEXITCODE -ne 0){throw 'Selected engine corresponding-source archive failed'}
$records.Add([pscustomobject]@{path='source/Windhawk-engine-shared-v1.7.3.zip';bytes=(Get-Item -LiteralPath $archive).Length;sha256=(Get-FileHash -LiteralPath $archive).Hash;role='engine-corresponding-source'})
$runtime=@{};foreach($record in $records|Where-Object path -like 'runtime/x64/*'){$runtime[[IO.Path]::GetFileName($record.path)]=$record.path}
$system=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach($record in $records|Where-Object {$_.path -like 'runtime/x64/*' -and $_.path -notlike '*.yes'}){
    $pe=Read-PeMetadata (Join-Path $out $record.path)
    if($pe.machine -ne '8664'){throw ('Non-x64 runtime: '+$record.path)}
    foreach($name in @($pe.imports)+@($pe.delayImports)){
        if($runtime.ContainsKey($name)){continue}
        if($name -match '^(api-ms-|ext-ms-)' -or (Test-Path -LiteralPath (Join-Path $env:WINDIR ('System32/'+$name)))){$null=$system.Add($name);continue}
        throw ('Missing adapter native dependency: '+$record.path+' -> '+$name)
    }
}
$features=@(foreach($module in $modules){
    [pscustomobject]@{id=$module.id;runtime=('runtime/x64/'+[IO.Path]::GetFileName($module.entry));source=('source/mods/'+[IO.Path]::GetFileName($module.source));
        defaultEnabled=$false;optional=$true;settingsOwner='YDesk';
        category='existing-compatibility';
        runtimeOwner='bundled-upstream-engine';integrationState='pending-relocation-and-control-validation';enableAllowed=$false}
})
$manifest=[ordered]@{schema=1;purpose='Selected optional YDesk adapter preparation';architecture='x64';engineVersion='1.7.3';
    sourceCommit='c165997c54e71dad897460232d595db7cf2c06ab';features=$features;files=@($records|Sort-Object path);
    fileCount=$records.Count;bytes=($records|Measure-Object bytes -Sum).Sum;nativeImportClosureVerified=$true;
    systemPrerequisites=@($system|Sort-Object);providerExecuted=$false;defaultEnabled=$false;enableAllowed=$false;releaseReady=$false;
    excluded=@('Windhawk manager executable','Windhawk UI/editor','Compiler and developer tools','Unselected mods','x86/ARM64 binaries','Installed Windhawk configuration');
    pending=@('Retained upstream engine with selected-module launch/configuration integration','Per-feature enable/disable, coexistence and uninstall tests','Clean-machine and license closure validation')}
$manifest|ConvertTo-Json -Depth 10|Set-Content -LiteralPath (Join-Path $out 'adapters.json') -Encoding utf8
[pscustomobject]@{stage=$out;features=$features.Count;files=$records.Count;bytes=$manifest.bytes;nativeImportClosureVerified=$true;enableAllowed=$false}
