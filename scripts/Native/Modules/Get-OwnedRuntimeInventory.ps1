# Read-only provider audit. Writes metadata under this project's .local only.
# Does not load DLLs, start providers, read clipboard/secrets, or copy settings.
param(
    [Parameter(Mandatory)][string]$PowerToysRoot,
    [string]$WindhawkRoot=(Join-Path $env:ProgramFiles 'Windhawk'),
    [string]$OutputDirectory='.local/modules-r18-2026-11-13/inventory'
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$out=Get-WorkspaceModuleOutput $OutputDirectory
$pt=(Resolve-Path -LiteralPath $PowerToysRoot).Path
$catalog=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'runtime-catalog.json') -Raw|ConvertFrom-Json
$settings=Join-Path $env:LOCALAPPDATA 'Microsoft/PowerToys/settings.json'
$enabled=@{}
if(Test-Path -LiteralPath $settings){
    $general=Get-Content -LiteralPath $settings -Raw|ConvertFrom-Json
    foreach($p in $general.enabled.PSObject.Properties){$enabled[$p.Name]=[bool]$p.Value}
}
function Record([string]$Path) {
    $file=Get-Item -LiteralPath $Path
    $record=[ordered]@{relative=[IO.Path]::GetRelativePath($pt,$file.FullName);bytes=$file.Length;sha256=(Get-FileHash -LiteralPath $Path).Hash;version=$file.VersionInfo.FileVersion}
    if($file.Extension -in '.dll','.exe'){
        try{$record.pe=Read-PeMetadata $Path}catch{$record.peError=$_.Exception.Message}
    }
    return [pscustomobject]$record
}
function PackageMetadata([string]$Path) {
    $zip=[IO.Compression.ZipFile]::OpenRead($Path)
    try {
        $entry=$zip.GetEntry('AppxManifest.xml')
        if(-not $entry){return [pscustomobject]@{path=[IO.Path]::GetRelativePath($pt,$Path);error='No AppxManifest.xml'}}
        $reader=[IO.StreamReader]::new($entry.Open())
        try{[xml]$xml=$reader.ReadToEnd()}finally{$reader.Dispose()}
        $identity=$xml.SelectSingleNode('/*[local-name()="Package"]/*[local-name()="Identity"]')
        [pscustomobject]@{path=[IO.Path]::GetRelativePath($pt,$Path);identity=$identity.GetAttribute('Name');version=$identity.GetAttribute('Version');publisher=$identity.GetAttribute('Publisher');
            dependencies=@($xml.SelectNodes('//*[local-name()="PackageDependency"]')|ForEach-Object {[pscustomobject]@{name=$_.GetAttribute('Name');minVersion=$_.GetAttribute('MinVersion')}});
            extensions=@($xml.SelectNodes('//*[local-name()="Extension"]')|ForEach-Object {$_.GetAttribute('Category')}|Sort-Object -Unique)}
    } finally {$zip.Dispose()}
}
$allFiles=@(Get-ChildItem -LiteralPath $pt -File -Recurse)
$components=@(foreach($module in $catalog.modules){
    $entry=Join-Path $pt $module.entry
    $selectedFiles=@($allFiles|Where-Object {
        $relative=[IO.Path]::GetRelativePath($pt,$_.FullName).Replace('\','/')
        $relative -eq $module.entry -or @($module.resources|Where-Object {$relative -like $_}).Count -gt 0
    })
    $runtime=@(foreach($file in $selectedFiles|Where-Object Name -like '*.runtimeconfig.json'){
        $r=(Get-Content -LiteralPath $file.FullName -Raw|ConvertFrom-Json).runtimeOptions
        [pscustomobject]@{relative=[IO.Path]::GetRelativePath($pt,$file.FullName);tfm=$r.tfm;
            frameworks=@(if($r.PSObject.Properties['includedFrameworks']){$r.includedFrameworks};if($r.PSObject.Properties['framework']){$r.framework};if($r.PSObject.Properties['frameworks']){$r.frameworks});
            selfContained=[bool]$r.PSObject.Properties['includedFrameworks']}
    })
    [pscustomobject]@{id=$module.id;selection=$module.selection;selected=$enabled[$module.selection];kind=$module.kind;
        entryPresent=(Test-Path -LiteralPath $entry);files=@($selectedFiles|ForEach-Object {Record $_.FullName});runtime=$runtime;
        packages=@($selectedFiles|Where-Object Extension -eq '.msix'|ForEach-Object {PackageMetadata $_.FullName});
        closureComplete=$false;factoryAllowed=$false;enableAllowed=$false}
})
$whMods=@()
$key='Registry::HKEY_LOCAL_MACHINE\SOFTWARE\Windhawk\Engine\Mods'
if(Test-Path -LiteralPath $key){
    $whMods=@(foreach($sub in Get-ChildItem -LiteralPath $key){
        $v=Get-ItemProperty -LiteralPath $sub.PSPath
        $source=Join-Path $env:ProgramData ('Windhawk/ModsSource/'+$sub.PSChildName+'.wh.cpp')
        $license='unknown';$sourceHash=$null;$api=@()
        if(Test-Path -LiteralPath $source){
            $text=Get-Content -LiteralPath $source -Raw
            $match=[regex]::Match($text,'(?m)^//\s*@license\s+([^\r\n]+)')
            if($match.Success){$license=$match.Groups[1].Value.Trim()}
            elseif($text -match 'GNU General Public License v3'){ $license='GPL-3.0' }
            $sourceHash=(Get-FileHash -LiteralPath $source).Hash
            $api=@([regex]::Matches($text,'\bWh_[A-Za-z0-9_]+\b')|ForEach-Object Value|Sort-Object -Unique)
        }
        $dll=Join-Path $env:ProgramData ('Windhawk/Engine/Mods/64/'+$v.LibraryFileName)
        $binary=$null
        if(Test-Path -LiteralPath $dll){$binary=[pscustomobject]@{name=$v.LibraryFileName;sha256=(Get-FileHash -LiteralPath $dll).Hash;pe=(Read-PeMetadata $dll)}}
        [pscustomobject]@{id=$sub.PSChildName;enabled=($v.Disabled -eq 0);requiredByRequest=($sub.PSChildName -in $catalog.windhawk.required);
            include=$v.Include;exclude=$v.Exclude;license=$license;sourceSha256=$sourceHash;engineApis=$api;binary=$binary}
    })
}
$notices=@(foreach($name in 'License.rtf','Notice.md'){$path=Join-Path $pt $name;if(Test-Path -LiteralPath $path){Record $path}})
$summary=[ordered]@{schema=1;generatedUtc=[DateTime]::UtcNow.ToString('o');powerToysRoot=$pt;powerToysVersion=(Get-Item -LiteralPath (Join-Path $pt 'PowerToys.exe')).VersionInfo.FileVersion;
    selectedNames=@($enabled.Keys|Where-Object {$enabled[$_]}|Sort-Object);components=$components;licenseFiles=$notices;windhawk=$whMods;
    limitations=@('Static direct/delay imports do not include all COM/WinRT/resource/plugin/runtime dependencies.','Native Explorer column migration is not replaced by a YDesk file-size view.','No provider code was executed and no provider settings were copied or changed.','Factory and enable gates remain closed until owned settings and IPC namespaces are built and tested.')}
New-Item -ItemType Directory -Path $out -Force|Out-Null
$summary|ConvertTo-Json -Depth 16|Set-Content -LiteralPath (Join-Path $out 'runtime-inventory.json') -Encoding utf8
[pscustomobject]@{output=(Join-Path $out 'runtime-inventory.json');selectedPowerToys=$summary.selectedNames.Count;catalogEntries=$components.Count;activeWindhawk=@($whMods|Where-Object enabled).Count;providerExecuted=$false}
