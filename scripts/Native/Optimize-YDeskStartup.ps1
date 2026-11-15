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
    if($j.previousRun){Set-ItemProperty -LiteralPath $run -Name YDesk -Value $j.previousRun}
    if($existing){$folder.DeleteTask($name,0)}
    $j.status='rolled-back'; $j|ConvertTo-Json|Set-Content -LiteralPath $journal -Encoding utf8
    $j|ConvertTo-Json
    return
}
if(-not(Test-Path -LiteralPath $exe)){throw 'Installed YDesk missing.'}
if($existing){throw 'A task with this name already exists; refusing to overwrite it.'}
if($runValue -ne ('"'+$exe.Replace('/','\')+'"')){throw 'YDesk Run entry differs from the known installed command.'}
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
$task.Settings.MultipleInstances=2 # ignore duplicate launches; YDesk also has its mutex
$task.Settings.Priority=5
$trigger=$task.Triggers.Create(9) # TASK_TRIGGER_LOGON
$trigger.UserId=$sid
$trigger.Delay='PT0S'
$action=$task.Actions.Create(0)
$action.Path=$exe.Replace('/','\')
$action.Arguments='--login'
$action.WorkingDirectory=Split-Path $exe
New-Item -ItemType Directory -Force -Path $batch | Out-Null
$task.XmlText | Set-Content -LiteralPath (Join-Path $batch 'startup-candidate.xml') -Encoding utf8
if($Mode -eq 'Preview') {
    [ordered]@{taskName=$name;previousRun=$runValue;executable=$action.Path;arguments=$action.Arguments;trigger='current-user logon';delay='PT0S';runLevel='least privilege';passwordStored=$false;candidate=(Join-Path $batch 'startup-candidate.xml')}|ConvertTo-Json
    return
}
if(Test-Path -LiteralPath $journal){throw 'Deployment journal already exists.'}
$record=[ordered]@{status='prepared';taskName=$name;previousRun=$runValue;taskHash='';at=(Get-Date -Format o)}
$record|ConvertTo-Json|Set-Content -LiteralPath $journal -Encoding utf8
$registered=$folder.RegisterTaskDefinition($name,$task,2,$sid,$null,3,$null)
$record.taskHash=Text-Hash $registered.Xml
$record.status='task-created'
$record|ConvertTo-Json|Set-Content -LiteralPath $journal -Encoding utf8
if((Get-ItemProperty -LiteralPath $run -Name YDesk).YDesk -ne $runValue){throw 'YDesk Run entry changed during deployment.'}
Remove-ItemProperty -LiteralPath $run -Name YDesk
$record.status='installed-awaiting-next-logon'
$record|ConvertTo-Json|Set-Content -LiteralPath $journal -Encoding utf8
$record|ConvertTo-Json
