# Only YDesk's per-user startup entry. No global Explorer startup-delay settings.
param([ValidateSet('Preview','Apply','Rollback')][string]$Mode='Preview',
      [string]$BatchDirectory='.local/interaction-r6-2026-11-11')
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$batch=[IO.Path]::GetFullPath((Join-Path $root $BatchDirectory))
if(-not $batch.StartsWith((Join-Path $root '.local\'),[StringComparison]::OrdinalIgnoreCase)){throw 'Batch must be inside project .local.'}
$exe=Join-Path $env:LOCALAPPDATA 'Programs/YDesk/ydesk.exe'
$sid=[Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$name='YDesk-Startup-'+$sid
$run='HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$journal=Join-Path $batch 'startup-deployment.json'
$service=New-Object -ComObject Schedule.Service
$service.Connect()
$folder=$service.GetFolder('\')
$registrationFlags = 2 # TASK_CREATE
$updateFlags = 4 -bor 16 # TASK_UPDATE | TASK_DONT_ADD_PRINCIPAL_ACE
function Read-Task {
    try { $folder.GetTask($name) } catch {
        $cause=$_.Exception
        while($cause.InnerException){$cause=$cause.InnerException}
        if($cause.HResult -eq -2147024894){return $null}
        throw
    }
}
function Text-Hash([string]$value) {
    $sha=[Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($value))).Replace('-','') } finally { $sha.Dispose() }
}
$existing=Read-Task
$runValue=(Get-ItemProperty -LiteralPath $run -Name YDesk -ErrorAction SilentlyContinue).YDesk
if($Mode -eq 'Rollback') {
    $j=Get-Content -LiteralPath $journal -Raw | ConvertFrom-Json
    if($j.taskName -ne $name){throw 'Startup journal belongs to another user.'}
    if($existing -and (Text-Hash $existing.Xml) -ne $j.taskHash){throw 'Task changed after deployment; refusing overwrite.'}
    if($runValue -and $runValue -ne $j.previousRun){throw 'YDesk Run entry changed after deployment.'}
    if($j.previousTaskXml) {
        if(!$existing){throw 'The updated YDesk task is missing.'}
        $null=$folder.RegisterTask($name,$j.previousTaskXml,$updateFlags,$sid,$null,3,$null)
        if((Text-Hash (Read-Task).Xml) -ne (Text-Hash $j.previousTaskXml)){throw 'Previous task definition did not verify after rollback.'}
    } elseif($existing) {
        $folder.DeleteTask($name,0)
    }
    if(!$runValue -and $j.previousRun){Set-ItemProperty -LiteralPath $run -Name YDesk -Value $j.previousRun}
    $j.status='rolled-back'; $j|ConvertTo-Json|Set-Content -LiteralPath $journal -Encoding utf8
    $j|ConvertTo-Json
    return
}
if(-not(Test-Path -LiteralPath $exe)){throw 'Installed YDesk missing.'}
if($runValue -and $runValue -ne ('"'+$exe.Replace('/','\')+'"')){throw 'YDesk Run entry differs from the known installed command.'}
if($existing) {
    $task=$existing.Definition
    if($task.RegistrationInfo.Author -ne 'YDesk' -or $task.Actions.Count -ne 1 -or
        $task.Actions.Item(1).Path -ne $exe -or $task.Actions.Item(1).Arguments -ne '--login' -or
        $task.Principal.LogonType -ne 3 -or $task.Principal.RunLevel -ne 0 -or
        $task.Triggers.Count -ne 1 -or $task.Triggers.Item(1).Type -ne 9) {
        throw 'Existing login task differs from the known current-user YDesk task.'
    }
    $registrationFlags=$updateFlags
} else {
    $task=$service.NewTask(0)
    $task.RegistrationInfo.Author='YDesk'
    $task.RegistrationInfo.Description='Start YDesk in the current user session when the desktop is ready.'
    $task.Principal.UserId=$sid
    $task.Principal.LogonType=3 # TASK_LOGON_INTERACTIVE_TOKEN, no stored password
    $task.Principal.RunLevel=0 # TASK_RUNLEVEL_LUA
    $task.Settings.Enabled=$true
    $task.Settings.AllowDemandStart=$true
    $task.Settings.StartWhenAvailable=$true
    $task.Settings.RunOnlyIfIdle=$false
    $task.Settings.DisallowStartIfOnBatteries=$false
    $task.Settings.StopIfGoingOnBatteries=$false
    $task.Settings.ExecutionTimeLimit='PT0S'
    $task.Settings.MultipleInstances=2 # YDesk's process mutex also covers the HKCU fallback.
    $task.Settings.Priority=5
    $trigger=$task.Triggers.Create(9) # TASK_TRIGGER_LOGON
    $trigger.UserId=$sid
    $trigger.Delay='PT0S'
    $action=$task.Actions.Create(0)
    $action.Path=$exe.Replace('/','\')
    $action.Arguments='--login'
    $action.WorkingDirectory=Split-Path $exe
}
[xml]$candidate=if($existing){$existing.Xml}else{$task.XmlText}
$ns=$candidate.DocumentElement.NamespaceURI
$namespaces=[Xml.XmlNamespaceManager]::new($candidate.NameTable)
$namespaces.AddNamespace('t',$ns)
$principal=$candidate.SelectSingleNode('/t:Task/t:Principals/t:Principal/t:UserId',$namespaces)
if($principal.InnerText -ne $sid){throw 'YDesk task principal does not match the current user SID.'}
$logon=$candidate.SelectSingleNode('/t:Task/t:Triggers/t:LogonTrigger',$namespaces)
$expectedAccount=[Security.Principal.WindowsIdentity]::GetCurrent().Name
if($logon.UserId -notin @($sid,$expectedAccount) -or $logon.Enabled -eq 'false' -or
    $logon.Delay -notin @($null,'PT0S','PT0M','PT0H')){throw 'Existing YDesk login trigger has a different user, state or delay.'}
$settings=$candidate.SelectSingleNode('/t:Task/t:Settings',$namespaces)
$engine=$settings.SelectSingleNode('t:UseUnifiedSchedulingEngine',$namespaces)
if(!$engine) {
    $engine=$candidate.CreateElement('UseUnifiedSchedulingEngine',$ns)
    $null=$settings.AppendChild($engine)
}
$engine.InnerText='true'
if([version]$candidate.DocumentElement.GetAttribute('version') -lt [version]'1.3'){
    $candidate.DocumentElement.SetAttribute('version','1.3')
}
$xml=$candidate.OuterXml
$null=$folder.RegisterTask($name,$xml,1,$sid,$null,3,$null) # TASK_VALIDATE_ONLY
New-Item -ItemType Directory -Force -Path $batch | Out-Null
$candidatePath=Join-Path $batch 'startup-candidate.xml'
$xml | Set-Content -LiteralPath $candidatePath -Encoding Unicode
if($Mode -eq 'Preview') {
    [ordered]@{taskName=$name;fallbackRun=$runValue;executable=$exe;arguments='--login';trigger='current-user logon';delay='PT0S';scheduler='unified';runLevel='least privilege';passwordStored=$false;candidate=$candidatePath}|ConvertTo-Json
    return
}
if(Test-Path -LiteralPath $journal){throw 'Deployment journal already exists.'}
$record=[ordered]@{status='prepared';taskName=$name;previousRun=$runValue;previousTaskXml=$existing.Xml;taskHash='';at=(Get-Date -Format o)}
$record|ConvertTo-Json|Set-Content -LiteralPath $journal -Encoding utf8
$latest=Read-Task
if($record.previousTaskXml -ne $latest.Xml){throw 'YDesk login task changed during deployment.'}
$registered=$folder.RegisterTask($name,$xml,$registrationFlags,$sid,$null,3,$null)
$record.taskHash=Text-Hash $registered.Xml
$record.status='installed-awaiting-next-logon'
$record|ConvertTo-Json|Set-Content -LiteralPath $journal -Encoding utf8
[ordered]@{status=$record.status;taskName=$name;taskHash=$record.taskHash;fallbackRun=$runValue;journal=$journal}|ConvertTo-Json
