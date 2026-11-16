# Guest side of the Color Picker isolation test. Runs inside Windows Sandbox (no PowerToys installed).
$ErrorActionPreference = 'Continue'
$out = 'C:\YIO\out'; New-Item -ItemType Directory -Force $out | Out-Null
$r = [ordered]@{ started = (Get-Date).ToString('o'); steps = @() }
function Step($name, $ok, $detail) { $script:r.steps += [ordered]@{ step = $name; ok = [bool]$ok; detail = "$detail" }; ($name + ' ok=' + $ok + ' ' + $detail) | Add-Content "$out\guest.log" }
$r.os = (Get-CimInstance Win32_OperatingSystem).Caption + ' ' + (Get-CimInstance Win32_OperatingSystem).BuildNumber
Step 'no-powertoys-installed' (-not (Test-Path 'C:\Program Files\PowerToys') -and -not (Test-Path "$env:LOCALAPPDATA\PowerToys") -and -not (Get-Process -Name 'PowerToys*' -ErrorAction SilentlyContinue)) 'no install dir, no process'
$exe = 'C:\PT\WinUI3Apps\PowerToys.ColorPickerUI.exe'
Step 'exe-present' (Test-Path $exe) $exe
# YDesk-owned data root: redirect LOCALAPPDATA for the child only.
$data = 'C:\YData'; New-Item -ItemType Directory -Force "$data\Local" | Out-Null
$psi = New-Object System.Diagnostics.ProcessStartInfo $exe
$psi.UseShellExecute = $false; $psi.WorkingDirectory = Split-Path $exe
$psi.EnvironmentVariables['LOCALAPPDATA'] = "$data\Local"
$p = [System.Diagnostics.Process]::Start($psi)
Start-Sleep -Seconds 8
Step 'process-alive-detached' (-not $p.HasExited) ("pid=" + $p.Id + " exited=" + $p.HasExited + $(if ($p.HasExited) { " code=" + $p.ExitCode }))
if (-not $p.HasExited) {
    $p.Refresh(); $r.idle = [ordered]@{ workingSetMB = [math]::Round($p.WorkingSet64/1MB,1); privateMB = [math]::Round($p.PrivateMemorySize64/1MB,1); threads = $p.Threads.Count }
    # Stock named events (from src/common/interop/shared_constants.h).
    $show = [System.Threading.EventWaitHandle]::OpenExisting('Local\ShowColorPickerEvent-8c46be2a-3e05-4186-b56b-4ae986ef2525') 2>$null
    Step 'show-event-exists' ($null -ne $show) 'opened by name'
    if ($show) {
        [void]$show.Set(); Start-Sleep -Seconds 3
        Add-Type -AssemblyName System.Windows.Forms, System.Drawing
        $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
        $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
        [System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
        $bmp.Save("$out\after-show.png"); $bmp.Dispose()
        $p.Refresh(); $r.shown = [ordered]@{ workingSetMB = [math]::Round($p.WorkingSet64/1MB,1); privateMB = [math]::Round($p.PrivateMemorySize64/1MB,1); mainWindowHandle = $p.MainWindowHandle.ToInt64() }
        Step 'show-event-handled' (-not $p.HasExited) 'process alive after show; see after-show.png'
    }
    $settings = "$data\Local\Microsoft\PowerToys\ColorPicker\settings.json"
    Step 'settings-in-ydesk-data' (Test-Path $settings) $settings
    Step 'no-write-to-default-appdata' (-not (Test-Path "C:\Users\$env:USERNAME\AppData\Local\Microsoft\PowerToys")) 'default PowerToys data root not created'
    $term = [System.Threading.EventWaitHandle]::OpenExisting('Local\TerminateColorPickerEvent-3d676258-c4d5-424e-a87a-4be22020e813') 2>$null
    Step 'terminate-event-exists' ($null -ne $term) 'opened by name'
    if ($term) { [void]$term.Set(); $null = $p.WaitForExit(8000) }
    Step 'exits-on-terminate-event' $p.HasExited ("exited=" + $p.HasExited)
    if (-not $p.HasExited) { $p.Kill() }
}
Step 'no-leftover-process' (-not (Get-Process -Name 'PowerToys.ColorPickerUI' -ErrorAction SilentlyContinue)) 'process gone'
Step 'no-extra-tray-process' (-not (Get-Process -Name 'PowerToys' -ErrorAction SilentlyContinue)) 'no runner'
$r.finished = (Get-Date).ToString('o')
$r | ConvertTo-Json -Depth 5 | Set-Content "$out\result.json" -Encoding utf8
'done' | Set-Content "$out\DONE"
