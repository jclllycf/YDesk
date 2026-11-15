# Synchronize the installed profile and its existing settings script only.
# No YDesk or Explorer restart. Default previews; restore protects newer files.
param([switch]$Apply,[switch]$Restore)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$work=Join-Path $root '.local\shell-menu-glass-2026-11-03'
$journal=Join-Path $work 'profile-sync.json'
$destination=Join-Path $env:LOCALAPPDATA 'Programs\YDesk'
function Hash($p){(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash}
if($Restore){
    $j=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
    if($j.restored){'Already restored';return}
    foreach($f in $j.files){if((Hash $f.target) -cne $f.after -or (Hash $f.backup) -cne $f.before){throw 'Newer installed file or changed backup preserved'}}
}else{
    if(Test-Path -LiteralPath $journal){throw 'Profile sync journal already exists'}
    $files=@(foreach($relative in @('modules\menu-bar\y-menu-bar.json','scripts\Native\Set-MenuBar.ps1')){
        $source=Join-Path $root $relative
        $name=[IO.Path]::GetFileName($source)
        $target=Join-Path $destination $name
        [pscustomobject]@{source=$source;target=$target;before=(Hash $target);after=(Hash $source);backup=(Join-Path $work ('installed-before-'+$name))}
    })
    $j=[pscustomobject]@{files=$files;restored=$false}
}
$j.files | Select-Object target,before,after | Format-List
if(-not $Apply){'Preview only';return}
if(-not $Restore){
    foreach($f in $j.files){Copy-Item -LiteralPath $f.target -Destination $f.backup;if((Hash $f.backup) -cne $f.before){throw 'Backup verification failed'}}
    $j | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $journal -Encoding utf8
}
foreach($f in $j.files){
    $expected=if($Restore){$f.after}else{$f.before}
    if((Hash $f.target) -cne $expected){throw 'Concurrent installed-file change preserved'}
    Copy-Item -LiteralPath $(if($Restore){$f.backup}else{$f.source}) -Destination $f.target -Force
    if((Hash $f.target) -cne $(if($Restore){$f.before}else{$f.after})){throw 'Installed file verification failed'}
}
if($Restore){$j.restored=$true;$j | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $journal -Encoding utf8}
'Installed profile and settings script verified.'
