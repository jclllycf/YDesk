# Copies the complete installed dependency pool once, then maps every selected
# module to it. This is an inert migration bundle: no DLL loading, registration,
# provider startup, or changes to the installed providers or their settings.
param(
    [string]$Inventory='.local/modules-r18-2026-11-13/inventory/runtime-inventory.json',
    [string]$OutputDirectory='.local/modules-bulk-r19-2026-11-13',
    [string]$WindhawkRoot=(Join-Path $env:ProgramFiles 'Windhawk')
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$out=Get-WorkspaceModuleOutput $OutputDirectory
if(Test-Path -LiteralPath $out){throw 'Bundle destination must be new'}
$audit=Get-Content -LiteralPath $Inventory -Raw|ConvertFrom-Json
$catalog=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'runtime-catalog.json') -Raw|ConvertFrom-Json
$pt=(Resolve-Path -LiteralPath $audit.powerToysRoot).Path
$wh=(Resolve-Path -LiteralPath $WindhawkRoot).Path
if((Get-Item -LiteralPath (Join-Path $pt 'PowerToys.exe')).VersionInfo.FileVersion -ne $audit.powerToysVersion){throw 'PowerToys version changed; refresh inventory first'}
foreach($name in 'License.rtf','Notice.md'){
    $expected=@($audit.licenseFiles|Where-Object relative -eq $name)
    if($expected.Count -ne 1 -or (Get-FileHash -LiteralPath (Join-Path $pt $name)).Hash -ne $expected[0].sha256){throw ('Notice missing or changed: '+$name)}
}
New-Item -ItemType Directory -Path $out|Out-Null
$records=[Collections.Generic.List[object]]::new()
function CopyVerified([string]$Source,[string]$Relative,[string]$Role,[string]$Expected='') {
    $sourceFile=Get-Item -LiteralPath $Source -Force
    if($sourceFile.PSIsContainer -or ($sourceFile.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw ('Non-regular source: '+$Source)}
    $cursor=$sourceFile.Directory
    while($cursor){if($cursor.Attributes -band [IO.FileAttributes]::ReparsePoint){throw ('Source traverses reparse point: '+$Source)};$cursor=$cursor.Parent}
    if([IO.Path]::IsPathRooted($Relative)){throw 'Bundle paths must be relative'}
    $target=[IO.Path]::GetFullPath((Join-Path $out $Relative))
    if(-not $target.StartsWith($out+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Bundle target escapes output'}
    $hash=(Get-FileHash -LiteralPath $Source -Algorithm SHA256).Hash
    if($Expected -and $hash -ne $Expected){throw ('Audited source changed: '+$Source)}
    New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force|Out-Null
    Copy-Item -LiteralPath $Source -Destination $target -ErrorAction Stop
    if((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $hash -or (Get-FileHash -LiteralPath $Source -Algorithm SHA256).Hash -ne $hash){throw ('Copy/source verification failed: '+$Relative)}
    $record=[pscustomobject]@{path=$Relative.Replace('\','/');bytes=$sourceFile.Length;sha256=$hash;role=$Role}
    $records.Add($record)
    return $record
}
$modules=[Collections.Generic.List[object]]::new()
try {
    # Keep framework, PRI, localization, plugin, apphost and MSIX files together.
    # Static import walking alone misses managed/dynamic dependencies. A shared
    # pool avoids making 22 duplicate copies of the common frameworks.
    $all=@(Get-ChildItem -LiteralPath $pt -File -Recurse -Force)
    $index=0
    foreach($file in $all){
        $relative=[IO.Path]::GetRelativePath($pt,$file.FullName)
        $null=CopyVerified $file.FullName ('payload/PowerToys/'+$relative) 'installed-reference-payload'
        $index++
        if($index%200 -eq 0){Write-Host ('PowerToys payload '+$index+'/'+$all.Count)}
    }
    $pool=@{};foreach($record in $records){$pool[$record.path]=$record}
    foreach($definition in $catalog.modules){
        $component=@($audit.components|Where-Object id -eq $definition.id)
        if($component.Count -ne 1 -or -not $component[0].selected){throw ('Selected module inventory mismatch: '+$definition.id)}
        $moduleFiles=@(foreach($file in $component[0].files){
            $key='payload/PowerToys/'+$file.relative.Replace('\','/')
            if(-not $pool.ContainsKey($key) -or $pool[$key].sha256 -ne $file.sha256){throw ('Module payload missing or changed: '+$key)}
            $key
        })
        $modules.Add([pscustomobject]@{id=$definition.id;selection=$definition.selection;provider='PowerToys';version=$audit.powerToysVersion;
            entry=('payload/PowerToys/'+$definition.entry);files=$moduleFiles;sharedDependencyPool='payload/PowerToys';
            aliasOf=$(if($definition.id -eq 'explorer-preview'){'explorer-addons'}else{$null});
            source='PowerToys v0.102.3101 e84973c4f3724eeedd34d836559dac32734c3e22';
            copied=$true;ownedNamespaceReady=$false;independentRuntimeVerified=$false;enableAllowed=$false})
    }
    $selectedMods=@($audit.windhawk|Where-Object {$_.enabled -or $_.requiredByRequest})
    foreach($mod in $selectedMods){
        if(-not $mod.binary -or -not $mod.sourceSha256){throw ('Windhawk source/binary missing: '+$mod.id)}
        $source=Join-Path $env:ProgramData ('Windhawk/ModsSource/'+$mod.id+'.wh.cpp')
        $null=CopyVerified $source ('source/WindhawkMods/'+$mod.id+'.wh.cpp') 'selected-mod-source' $mod.sourceSha256
        foreach($arch in '64','32'){
            $file=Join-Path $env:ProgramData ('Windhawk/Engine/Mods/'+$arch+'/'+$mod.binary.name)
            if(Test-Path -LiteralPath $file){$null=CopyVerified $file ('payload/Windhawk/Mods/'+$arch+'/'+$mod.binary.name) 'selected-mod-binary' $(if($arch -eq '64'){$mod.binary.sha256}else{''})}
        }
        # Copy quoted local source includes, resolving them only inside the
        # existing ModsSource folder. No unrelated mod source is copied.
        $pending=[Collections.Generic.Queue[string]]::new();$pending.Enqueue($source)
        $seen=@{}
        while($pending.Count){
            $current=$pending.Dequeue()
            foreach($match in [regex]::Matches((Get-Content -LiteralPath $current -Raw),'(?m)^\s*#\s*include\s*"([^"]+)"')){
                $include=$match.Groups[1].Value
                if($seen.ContainsKey($include)){continue};$seen[$include]=$true
                $base=[IO.Path]::GetFullPath((Join-Path $env:ProgramData 'Windhawk/ModsSource'))
                $included=[IO.Path]::GetFullPath((Join-Path $base $include))
                if(-not $included.StartsWith($base+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Quoted include escapes mod source folder'}
                if(Test-Path -LiteralPath $included){
                    $dest='source/WindhawkMods/'+[IO.Path]::GetRelativePath($base,$included)
                    if(-not @($records|Where-Object path -eq $dest.Replace('\','/')).Count){$null=CopyVerified $included $dest 'selected-mod-source-include'}
                    $pending.Enqueue($included)
                }
            }
        }
        $modules.Add([pscustomobject]@{id=$mod.id;selection=$mod.id;provider='Windhawk';entry=('payload/Windhawk/Mods/64/'+$mod.binary.name);
            source=('source/WindhawkMods/'+$mod.id+'.wh.cpp');license=$mod.license;enabledInProvider=$mod.enabled;requested=$mod.requiredByRequest;
            copied=$true;ownedNamespaceReady=$false;independentRuntimeVerified=$false;enableAllowed=$false})
    }
    foreach($file in Get-ChildItem -LiteralPath (Join-Path $wh 'Engine') -Recurse -File){
        $null=CopyVerified $file.FullName ('payload/Windhawk/Engine/'+[IO.Path]::GetRelativePath((Join-Path $wh 'Engine'),$file.FullName)) 'installed-engine-reference'
    }
    foreach($name in 'windhawk.exe','windhawk-x64-helper.exe'){
        $null=CopyVerified (Join-Path $wh $name) ('payload/Windhawk/'+$name) 'installed-engine-reference'
    }
    # The installed modules import this compiler runtime. Copy just their
    # runtime dependencies, not the complete development toolchain.
    foreach($arch in 'x86_64','i686'){
        $dir=Join-Path $wh ('Compiler/'+$arch+'-w64-mingw32/bin')
        if(Test-Path -LiteralPath $dir){
            foreach($file in Get-ChildItem -LiteralPath $dir -File|Where-Object {$_.Name -in 'libc++.dll','libc++.whl','libunwind.dll','libwinpthread-1.dll','windhawk-mod-shim.dll'}){
                $null=CopyVerified $file.FullName ('payload/Windhawk/CompilerRuntime/'+$arch+'/'+$file.Name) 'installed-engine-runtime-reference'
            }
        }
    }
    foreach($arch in '64','32'){
        $dir=Join-Path $env:ProgramData ('Windhawk/Engine/Mods/'+$arch)
        foreach($file in Get-ChildItem -LiteralPath $dir -File|Where-Object {$_.Name -in 'libc++.whl','libunwind.whl','libwinpthread-1.dll'}){
            $null=CopyVerified $file.FullName ('payload/Windhawk/Mods/'+$arch+'/'+$file.Name) 'installed-mod-runtime-reference'
        }
    }
    $manifest=[ordered]@{schema=1;generatedUtc=[DateTime]::UtcNow.ToString('o');state='copied-and-hash-verified';
        purpose='Inert complete selected-module migration bundle';providerExecuted=$false;providerConfigurationChanged=$false;
        settingsPanelChanged=$false;enableAllowed=$false;releaseReady=$false;
        powerToysSelectionCount=@($modules|Where-Object provider -eq 'PowerToys').Count;
        windhawkModuleCount=$selectedMods.Count;fileCount=$records.Count;bytes=($records|Measure-Object bytes -Sum).Sum;
        modules=@($modules);files=@($records|Sort-Object path);
        pending=@('Pinned source and source dependency verification','Owned settings/IPC/lifecycle for every module','Per-module runtime and shell registration validation','Clean-machine validation and distribution license closure')}
    $manifest|ConvertTo-Json -Depth 12|Set-Content -LiteralPath (Join-Path $out 'bundle.json') -Encoding utf8
    [pscustomobject]@{bundle=$out;powerToysSelections=$manifest.powerToysSelectionCount;windhawkModules=$manifest.windhawkModuleCount;files=$records.Count;bytes=$manifest.bytes;state=$manifest.state;enableAllowed=$false}
} catch {
    [pscustomobject]@{state='incomplete';filesCopied=$records.Count;error=$_.Exception.Message;enableAllowed=$false}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $out 'failure.json') -Encoding utf8
    throw
}
