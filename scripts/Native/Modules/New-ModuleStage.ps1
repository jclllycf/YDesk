# Extracts a hash-locked, inspect-only component package into project .local.
# No provider is loaded, enabled, stopped or configured. Dynamic/COM/runtime
# dependencies remain explicit release gates, never silently declared complete.
param(
    [Parameter(Mandatory)][string]$Inventory,
    [Parameter(Mandatory)][string]$ModuleId,
    [Parameter(Mandatory)][string]$OutputDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$out=Get-WorkspaceModuleOutput $OutputDirectory
if(Test-Path -LiteralPath $out){throw 'Stage destination must be new; existing artifacts are never overwritten'}
$audit=Get-Content -LiteralPath $Inventory -Raw|ConvertFrom-Json
$catalog=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'runtime-catalog.json') -Raw|ConvertFrom-Json
$definition=@($catalog.modules|Where-Object id -eq $ModuleId)
$component=@($audit.components|Where-Object id -eq $ModuleId)
if($definition.Count -ne 1 -or $component.Count -ne 1){throw 'Select exactly one catalog component'}
$definition=$definition[0]; $component=$component[0]
$root=(Resolve-Path -LiteralPath $audit.powerToysRoot).Path
if((Get-Item -LiteralPath (Join-Path $root 'PowerToys.exe')).VersionInfo.FileVersion -ne $audit.powerToysVersion){throw 'Provider version changed; regenerate inventory'}
function SourcePath([string]$relative) {
    if([IO.Path]::IsPathRooted($relative)){throw 'Relative package path required'}
    $full=[IO.Path]::GetFullPath((Join-Path $root $relative))
    if(-not $full.StartsWith($root.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Source escapes provider directory'}
    $cursor=$full
    while($cursor -ne $root){if((Get-Item -LiteralPath $cursor -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Provider path traverses a reparse point'}; $cursor=[IO.Path]::GetDirectoryName($cursor)}
    return $full
}
$pending=[Collections.Generic.Queue[string]]::new();$files=@{};$system=@{};$unresolved=[Collections.Generic.List[string]]::new()
foreach($file in @($component.files)+@($audit.licenseFiles)){
    $path=SourcePath $file.relative
    if((Get-FileHash -LiteralPath $path).Hash -ne $file.sha256){throw ('Audited file changed: '+$file.relative)}
    $pending.Enqueue($file.relative)
}
foreach($required in 'License.rtf','Notice.md'){
    if(-not @($audit.licenseFiles|Where-Object relative -eq $required).Count){throw ('Missing provider notice: '+$required)}
}
while($pending.Count){
    $relative=$pending.Dequeue();if($files.ContainsKey($relative)){continue}
    $path=SourcePath $relative;$file=Get-Item -LiteralPath $path
    $record=[ordered]@{path=$relative;sha256=(Get-FileHash -LiteralPath $path).Hash;bytes=$file.Length;imports=@();delayImports=@();exports=@();role='dependency'}
    if($relative.Replace('\','/') -eq $definition.entry){$record.role='entry'}
    elseif($relative -in 'License.rtf','Notice.md'){$record.role='notice'}
    if($file.Extension -in '.dll','.exe'){
        $pe=Read-PeMetadata $path
        if($pe.machine -ne '8664'){throw ('Non-x64 payload needs a separate package: '+$relative)}
        $record.imports=$pe.imports;$record.delayImports=$pe.delayImports;$record.exports=$pe.exports
        foreach($name in @($pe.imports)+@($pe.delayImports)){
            if($name -match '^(api-ms-|ext-ms-)'){$system[$name]='Windows API-set contract';continue}
            $candidates=@((Join-Path $file.DirectoryName $name),(Join-Path $root $name),(Join-Path $root ('WinUI3Apps/'+$name)))|Select-Object -Unique
            $resolved=@($candidates|Where-Object {Test-Path -LiteralPath $_})
            if($resolved.Count){$pending.Enqueue([IO.Path]::GetRelativePath($root,$resolved[0]));continue}
            if(Test-Path -LiteralPath (Join-Path $env:WINDIR ('System32/'+$name))){$system[$name]='Windows system prerequisite (not copied)';continue}
            $unresolved.Add($relative+' -> '+$name)
        }
    }
    $files[$relative]=[pscustomobject]$record
}
if($unresolved.Count){throw ('Static dependency closure is incomplete: '+($unresolved -join '; '))}
$entryRecord=@($files.Values|Where-Object role -eq 'entry')
if($entryRecord.Count -ne 1 -or $entryRecord[0].exports -notcontains 'powertoy_create'){throw 'Entry does not expose the expected module factory'}
# Create only after validation. Each staged file is verified again after copy.
New-Item -ItemType Directory -Path $out|Out-Null
foreach($record in $files.Values){
    $source=SourcePath $record.path
    if((Get-FileHash -LiteralPath $source).Hash -ne $record.sha256){throw ('Source changed during staging: '+$record.path)}
    $target=Join-Path $out $record.path
    New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force|Out-Null
    Copy-Item -LiteralPath $source -Destination $target
    if((Get-FileHash -LiteralPath $target).Hash -ne $record.sha256){throw ('Staged hash mismatch: '+$record.path)}
}
$manifest=[ordered]@{schema=1;id=$ModuleId;provider='Microsoft PowerToys';providerVersion=$audit.powerToysVersion;
    architecture='x64';entry=$definition.entry;entrySha256=$entryRecord[0].sha256;generatedUtc=[DateTime]::UtcNow.ToString('o');
    executionPolicy='map-only';factoryAllowed=$false;enableAllowed=$false;releaseReady=$false;nativeImportClosureComplete=$true;runtimeClosureComplete=$false;
    license='MIT';noticeFiles=@('License.rtf','Notice.md');thirdPartyLicenseReview='pending per-component closure review';
    settingsIsolation='required: source rebuild';ipcIsolation='required: source rebuild';
    files=@($files.Values|Sort-Object path);systemPrerequisites=@($system.Keys|Sort-Object|ForEach-Object {[pscustomobject]@{name=$_;kind=$system[$_]}});
    unresolvedReleaseGates=@('Factory constructors access original PowerToys settings/logs; do not call them.','Dynamic COM/WinRT/resources/runtime/plugin dependencies need a clean-machine test.','Rebuild with YDesk data roots, IPC names, helper executable names and owned process handles.','License/notices and exact corresponding source versions must be reviewed before redistribution.')}
$manifest|ConvertTo-Json -Depth 12|Set-Content -LiteralPath (Join-Path $out 'module.json') -Encoding utf8
[pscustomobject]@{stage=$out;files=$files.Count;bytes=($files.Values|Measure-Object bytes -Sum).Sum;factoryAllowed=$false;releaseReady=$false}
