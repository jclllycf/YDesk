# Update only our existing Win+X adapter. Each loaded DLL has a unique name.
param([switch]$Apply,[switch]$Restore,[switch]$Elevated)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$work=Join-Path $root '.local\winx-modern-2026-11-03'
$journal=Join-Path $work 'update.json'
$status=Join-Path $work $(if($Restore){'restore-status.json'}else{'deploy-status.json'})
$id='local@y-winx-at-dock'
$key='HKLM:\SOFTWARE\Windhawk\Engine\Mods\'+$id
$source=Join-Path $root 'modules\menu-bar\mods\y-winx-at-dock.wh.cpp'
$installedSource=Join-Path $env:ProgramData "Windhawk\ModsSource\$id.wh.cpp"
$dllDir=Join-Path $env:ProgramData 'Windhawk\Engine\Mods\64'
function Hash($p){(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash}
$current=Get-ItemProperty -LiteralPath $key
if($Restore){
    $j=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
    if($j.restored){'Already restored';return}
    if($current.LibraryFileName -cne $j.afterLibrary -or (Hash $installedSource) -cne $j.afterSource){throw 'Newer Win+X adapter preserved.'}
    if((Hash $j.backup) -cne $j.beforeSource){throw 'Backup hash mismatch'}
}else{
    if(Test-Path -LiteralPath $journal){throw 'Update journal already exists'}
    $m=Get-Content -LiteralPath (Join-Path $work "build\latest-$id.json") -Raw | ConvertFrom-Json
    $built=Join-Path $work "build\64\$($m.library)"
    if($m.id -cne $id -or $m.version -cne '0.2.0' -or [IO.Path]::GetFileName($m.library) -cne $m.library){throw 'Unexpected candidate identity'}
    if((Hash $built) -cne $m.sha256 -or (Hash $source) -cne $m.sourceSha256){throw 'Candidate hash mismatch'}
    $prior=Get-Content -LiteralPath (Join-Path $root '.local\codex-repair-2026-11-03\winx-install.json') -Raw | ConvertFrom-Json
    if($current.LibraryFileName -cne $prior.library -or $current.Disabled -ne 0 -or (Hash $installedSource) -cne $prior.sourceSha256){throw 'Installed Win+X adapter differs from approved baseline'}
    if(Test-Path -LiteralPath (Join-Path $dllDir $m.library)){throw 'Candidate DLL destination already exists'}
    $j=[pscustomobject]@{beforeLibrary=$current.LibraryFileName;beforeVersion=$current.Version;beforeSource=(Hash $installedSource);afterLibrary=$m.library;afterVersion=$m.version;afterSource=$m.sourceSha256;afterDll=$m.sha256;backup=(Join-Path $work 'source-before.wh.cpp');restored=$false}
}
"Win+X: $($j.beforeLibrary) -> $($j.afterLibrary); restore=$Restore"
if(-not $Apply){'Preview only.';return}
if(-not $Elevated){
    $args=@('-NoProfile','-ExecutionPolicy','Bypass','-File',('"'+$PSCommandPath+'"'),'-Apply','-Elevated')
    if($Restore){$args+='-Restore'}
    $started=[DateTimeOffset]::Now
    $child=Start-Process -FilePath (Get-Process -Id $PID).Path -Verb RunAs -WindowStyle Hidden -ArgumentList $args -PassThru
    $child.WaitForExit()
    $result=Get-Content -LiteralPath $status -Raw | ConvertFrom-Json
    if(-not $result.success -or [DateTimeOffset]$result.completed -lt $started){throw "Win+X update failed: $($result.error)"}
    $result;return
}
Start-Transcript -LiteralPath (Join-Path $work 'update.log') -Force | Out-Null
try{
    if(-not $Restore){
        Copy-Item -LiteralPath $installedSource -Destination $j.backup
        if((Hash $j.backup) -cne $j.beforeSource){throw 'Backup verification failed'}
        $j | ConvertTo-Json | Set-Content -LiteralPath $journal -Encoding utf8
        Copy-Item -LiteralPath $built -Destination (Join-Path $dllDir $j.afterLibrary)
        if((Hash (Join-Path $dllDir $j.afterLibrary)) -cne $j.afterDll){throw 'DLL copy verification failed'}
    }
    New-ItemProperty -LiteralPath $key -Name Disabled -PropertyType DWord -Value 1 -Force | Out-Null
    $deadline=[DateTime]::Now.AddSeconds(30)
    $old=if($Restore){$j.afterLibrary}else{$j.beforeLibrary}
    do{
        $loaded=@(Get-Process explorer | ForEach-Object {$_.Modules} | Where-Object ModuleName -ceq $old)
        if($loaded.Count){Start-Sleep -Milliseconds 250}
    }while($loaded.Count -and [DateTime]::Now -lt $deadline)
    if($loaded.Count){throw 'Old adapter did not unload; update stopped without restarting Explorer'}
    Copy-Item -LiteralPath $(if($Restore){$j.backup}else{$source}) -Destination $installedSource -Force
    New-ItemProperty -LiteralPath $key -Name LibraryFileName -PropertyType String -Value $(if($Restore){$j.beforeLibrary}else{$j.afterLibrary}) -Force | Out-Null
    New-ItemProperty -LiteralPath $key -Name Version -PropertyType String -Value $(if($Restore){$j.beforeVersion}else{$j.afterVersion}) -Force | Out-Null
    New-ItemProperty -LiteralPath $key -Name Disabled -PropertyType DWord -Value 0 -Force | Out-Null
    if($Restore){$j.restored=$true;$j | ConvertTo-Json | Set-Content -LiteralPath $journal -Encoding utf8}
    @{success=$true;completed=[DateTimeOffset]::Now.ToString('o')} | ConvertTo-Json | Set-Content -LiteralPath $status -Encoding utf8
}catch{
    @{success=$false;completed=[DateTimeOffset]::Now.ToString('o');error=$_.Exception.Message} | ConvertTo-Json | Set-Content -LiteralPath $status -Encoding utf8
    throw
}finally{Stop-Transcript | Out-Null}
