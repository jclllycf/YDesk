param([string]$BundleDirectory='.local/modules-bulk-r19-2026-11-13')
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$bundle=Get-WorkspaceModuleOutput $BundleDirectory
$manifest=Get-Content -LiteralPath (Join-Path $bundle 'bundle.json') -Raw|ConvertFrom-Json
if($manifest.enableAllowed -or $manifest.releaseReady -or $manifest.providerExecuted -or -not $manifest.sourceArchivesVerified){throw 'Invalid migration bundle state'}
if($manifest.modules.Count -ne 28 -or $manifest.powerToysSelectionCount -ne 22 -or $manifest.windhawkModuleCount -ne 6){throw 'Selected module count mismatch'}
$map=@{}
foreach($record in $manifest.files){
    if([IO.Path]::IsPathRooted($record.path) -or $map.ContainsKey($record.path)){throw 'Absolute or duplicate bundle path'}
    $path=[IO.Path]::GetFullPath((Join-Path $bundle $record.path))
    if(-not $path.StartsWith($bundle+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Bundle path traversal'}
    $cursor=$path
    while($cursor -ne $bundle){if((Get-Item -LiteralPath $cursor -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Bundle reparse path'};$cursor=[IO.Path]::GetDirectoryName($cursor)}
    $file=Get-Item -LiteralPath $path
    if($file.Length -ne $record.bytes -or (Get-FileHash -LiteralPath $path).Hash -ne $record.sha256){throw ('Bundle hash mismatch: '+$record.path)}
    $map[$record.path]=$true
}
foreach($module in $manifest.modules){
    if(-not $module.copied -or $module.enableAllowed -or $module.independentRuntimeVerified -or -not $map.ContainsKey($module.entry.Replace('\','/'))){throw ('Module record incomplete: '+$module.id)}
    if($module.provider -eq 'PowerToys'){
        foreach($path in $module.files){if(-not $map.ContainsKey($path)){throw ('Module file missing: '+$path)}}
    } elseif(-not $map.ContainsKey($module.source)){throw ('Mod source missing: '+$module.id)}
}
foreach($archive in 'PowerToys-v0.102.3101.zip','Windhawk-v1.7.3.zip'){
    $zip=[IO.Compression.ZipFile]::OpenRead((Join-Path $bundle ('source/'+$archive)))
    try {if(-not $zip.GetEntry('LICENSE')){throw ('Source license missing: '+$archive)};if($zip.Entries.Count -lt 50){throw ('Truncated source archive: '+$archive)}}finally{$zip.Dispose()}
}
$payloadFiles=@(Get-ChildItem -LiteralPath (Join-Path $bundle 'payload') -File -Recurse)
foreach($file in $payloadFiles){$relative=[IO.Path]::GetRelativePath($bundle,$file.FullName).Replace('\','/');if(-not $map.ContainsKey($relative)){throw ('Unlisted payload file: '+$relative)}}
$report=[ordered]@{schema=1;passed=$true;checkedUtc=[DateTime]::UtcNow.ToString('o');modules=$manifest.modules.Count;verifiedFiles=$map.Count;payloadFiles=$payloadFiles.Count;
    bytes=$manifest.bytes;sourceCommits=$manifest.sourceCommits;copied=$true;providerExecuted=$false;independentRuntimeVerified=$false;releaseReady=$false}
$report|ConvertTo-Json -Depth 5|Set-Content -LiteralPath (Join-Path $bundle 'verification.json') -Encoding utf8
[pscustomobject]$report
