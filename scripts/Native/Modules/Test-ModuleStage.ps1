param([Parameter(Mandatory)][string]$Directory,[string]$HostExecutable,[switch]$RequireReleaseReady)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'PeMetadata.ps1')
$root=Get-WorkspaceModuleOutput $Directory
$manifest=Get-Content -LiteralPath (Join-Path $root 'module.json') -Raw|ConvertFrom-Json
if($manifest.schema -ne 1 -or $manifest.executionPolicy -ne 'map-only' -or $manifest.factoryAllowed -or $manifest.enableAllowed){throw 'Unsupported or unsafe staged execution policy'}
if($RequireReleaseReady -and -not $manifest.releaseReady){throw 'This inspection package is not release ready'}
foreach($file in $manifest.files){
    if([IO.Path]::IsPathRooted($file.path)){throw 'Absolute payload paths are forbidden'}
    $path=[IO.Path]::GetFullPath((Join-Path $root $file.path))
    if(-not $path.StartsWith($root.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Payload escapes stage'}
    $cursor=$path
    while($cursor -ne $root){if((Get-Item -LiteralPath $cursor -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Payload reparse point is forbidden'}; $cursor=[IO.Path]::GetDirectoryName($cursor)}
    if((Get-FileHash -LiteralPath $path).Hash -ne $file.sha256){throw ('Payload checksum mismatch: '+$file.path)}
}
foreach($notice in $manifest.noticeFiles){if(-not @($manifest.files|Where-Object path -eq $notice).Count){throw ('Unverified notice: '+$notice)}}
$entry=@($manifest.files|Where-Object {$_.path.Replace('\','/') -eq $manifest.entry.Replace('\','/')})
if($entry.Count -ne 1 -or $entry[0].sha256 -ne $manifest.entrySha256){throw 'Entry identity mismatch'}
$pe=Read-PeMetadata (Join-Path $root $manifest.entry)
if($pe.exports -notcontains 'powertoy_create'){throw 'Missing module factory'}
if($HostExecutable){
    & $HostExecutable --map-only (Join-Path $root $manifest.entry)
    if($LASTEXITCODE -ne 0){throw 'Nonexecuting module host inspection failed'}
}
[pscustomobject]@{id=$manifest.id;filesVerified=$manifest.files.Count;nativeImportsVerified=$manifest.nativeImportClosureComplete;factoryExecuted=$false;releaseReady=$manifest.releaseReady}
