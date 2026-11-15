# G1 functional pass for the native dock, run inside the sandbox by the agent
# (helpers already loaded). Every check talks to the real Windows taskbar via
# real input and UI Automation; results go to C:\YIO\out\g1-results.json.
$ErrorActionPreference = 'Continue'
$results = [ordered]@{}
function Note($key, $value) { $results[$key] = $value; "$key = $($value | ConvertTo-Json -Compress -Depth 4)" }
function Rest { Move-Pointer 1000 500; Start-Sleep -Milliseconds 600 }

$buttons = @(Get-TaskbarButtons | Where-Object { $_.CY -gt 1100 })
$byName = { param($pattern) $buttons | Where-Object { $_.Name -like $pattern } | Select-Object -First 1 }
$explorerBtn = & $byName 'File Explorer*'
$cmdBtn = & $byName 'Command Prompt*'
$clockBtn = & $byName 'Clock*'
$chevronBtn = & $byName 'Show Hidden Icons*'
Note 'buttonCount' $buttons.Count

# 1. Click activates the real window; clicking the active one minimises it.
Rest
Invoke-Click $cmdBtn.CX $cmdBtn.CY; Start-Sleep -Milliseconds 900
$fg1 = Get-ForegroundInfo
Invoke-Click $explorerBtn.CX $explorerBtn.CY; Start-Sleep -Milliseconds 900
$fg2 = Get-ForegroundInfo
Invoke-Click $explorerBtn.CX $explorerBtn.CY; Start-Sleep -Milliseconds 900
$fg3 = Get-ForegroundInfo
Note 'clickActivate' @{ afterCmd = $fg1.Class; afterExplorer = $fg2.Class; afterExplorerAgain = $fg3.Class }
Save-Screen -Name g1-01-after-clicks -Region full | Out-Null

# 2. Right-click opens the native Jump List.
Rest
Invoke-Click $explorerBtn.CX $explorerBtn.CY -Right; Start-Sleep -Milliseconds 1200
Save-Screen -Name g1-02-jumplist -Region full | Out-Null
Note 'jumpListForeground' (Get-ForegroundInfo).Class
Send-Chord 'esc'; Start-Sleep -Milliseconds 500

# 3. Tray: hidden icons flyout and clock / notification centre.
Invoke-Click $chevronBtn.CX $chevronBtn.CY; Start-Sleep -Milliseconds 1000
Save-Screen -Name g1-03-tray-overflow -Region full | Out-Null
Send-Chord 'esc'; Start-Sleep -Milliseconds 500
Invoke-Click $clockBtn.CX $clockBtn.CY; Start-Sleep -Milliseconds 1400
Save-Screen -Name g1-04-clock-flyout -Region full | Out-Null
Note 'clockFlyoutForeground' (Get-ForegroundInfo).Class
Send-Chord 'esc'; Start-Sleep -Milliseconds 700

# 4. Win+D shows the desktop and keeps the dock; Win+D again restores.
Send-Chord 'win+d'; Start-Sleep -Milliseconds 1200
Save-Screen -Name g1-05-win-d -Region full | Out-Null
$afterWinD = Get-ForegroundInfo
Send-Chord 'win+d'; Start-Sleep -Milliseconds 1200
Note 'winD' @{ desktopForeground = $afterWinD.Class; restoredForeground = (Get-ForegroundInfo).Class }

# 5. Alt+Tab switcher with the dock present.
[YSandbox.Native]::Key(0x12, $true); Start-Sleep -Milliseconds 60
[YSandbox.Native]::Key(0x09, $true); [YSandbox.Native]::Key(0x09, $false); Start-Sleep -Milliseconds 900
Save-Screen -Name g1-06-alt-tab -Region full | Out-Null
[YSandbox.Native]::Key(0x12, $false); Start-Sleep -Milliseconds 600

# 6. Hit map while magnified: the button under every pointer x must match the
#    button's native slot, i.e. enlarged icons never steal clicks.
$dockButtons = @($buttons | Where-Object { $_.W -lt 100 -and $_.X -lt 1500 } | Sort-Object X)
#    UI Automation cannot hit-test inside the XAML island, so this uses real
#    clicks 8 px either side of each boundary between running apps, reached by
#    gliding along the magnified dock, and checks which window comes forward.
$y = $dockButtons[0].CY + 6
$titleFor = @{ 'File Explorer*' = 'File Explorer|Home'; 'Command Prompt*' = 'cmd.exe'; 'Task Manager*' = 'Task Manager'; 'Control Panel*' = 'Control Panel' }
$running = @($dockButtons | Where-Object { $n = $_.Name; @($titleFor.Keys | Where-Object { $n -like $_ }).Count -gt 0 })
$checks = @()
for ($i = 0; $i -lt $running.Count - 1; $i++) {
    $left = $running[$i]; $right = $running[$i + 1]
    if ($right.X -ne $left.X + $left.W) { continue }
    $boundary = $right.X
    foreach ($side in @(@{ off = -8; btn = $left }, @{ off = 8; btn = $right })) {
        Send-Chord 'win+d'; Start-Sleep -Milliseconds 700
        $target = $boundary + $side.off
        for ($gx = $left.CX; $gx -ne $target; $gx += [Math]::Sign($target - $gx)) { Move-Pointer $gx $y; Start-Sleep -Milliseconds 4 }
        Start-Sleep -Milliseconds 450
        Invoke-Click $target $y; Start-Sleep -Milliseconds 900
        $pattern = $titleFor[($titleFor.Keys | Where-Object { $side.btn.Name -like $_ } | Select-Object -First 1)]
        $title = (Get-ForegroundInfo).Title
        $checks += [pscustomobject]@{ x = $target; expected = $side.btn.Name; foreground = $title; pass = ($title -match $pattern) }
    }
}
Send-Chord 'win+d'; Start-Sleep -Milliseconds 600; Send-Chord 'win+d'; Start-Sleep -Milliseconds 600
Note 'boundaryClicks' @{ total = $checks.Count; passed = @($checks | Where-Object pass).Count; detail = $checks }
Rest

# 7. Real-time glass: slide a real window (Control Panel) under the dock in
#    steps; the glass must follow what is behind it (live blur, not a static
#    wallpaper crop), and return to the wallpaper look once it leaves.
$tb = Get-TaskbarRect
Send-Chord 'win+d'; Start-Sleep -Milliseconds 900
$cp = [YSandbox.Native]::FindWindow('CabinetWClass', 'Control Panel')
[void][YSandbox.Native]::ShowWindow($cp, 9); Start-Sleep -Milliseconds 400
$frames = @()
$frames += Save-Screen -Name 'g1-07-glass-0-wallpaper' -Region taskbar
$step = 0
foreach ($left in @(-1400, -900, -400)) {
    $step++
    [void][YSandbox.Native]::SetWindowPos($cp, [IntPtr]::Zero, $left, $tb.Top - 260, 1500, 420, 0x0040)
    Start-Sleep -Milliseconds 500
    $frames += Save-Screen -Name "g1-07-glass-$step-window" -Region taskbar
}
[void][YSandbox.Native]::SetWindowPos($cp, [IntPtr]::Zero, 200, 120, 1100, 700, 0x0040)
Start-Sleep -Milliseconds 500
$frames += Save-Screen -Name 'g1-07-glass-4-wallpaper-again' -Region taskbar
Add-Type -AssemblyName System.Drawing
function DockDelta($a, $b, $x0, $x1, $y0, $y1) {
    $ia = [Drawing.Bitmap]::FromFile($a); $ib = [Drawing.Bitmap]::FromFile($b); $sum = 0; $n = 0
    for ($x = $x0; $x -lt $x1; $x += 2) { for ($yy = $y0; $yy -lt $y1; $yy += 3) {
        $pa = $ia.GetPixel($x, $yy); $pb = $ib.GetPixel($x, $yy)
        $sum += [Math]::Abs($pa.R - $pb.R) + [Math]::Abs($pa.G - $pb.G) + [Math]::Abs($pa.B - $pb.B); $n++ } }
    $ia.Dispose(); $ib.Dispose(); [Math]::Round($sum / [Math]::Max(1, $n), 2)
}
$shotTop = [Math]::Max(0, $tb.Top - 72)
$dockY0 = $tb.Top - $shotTop + 10; $dockY1 = $tb.Top - $shotTop + $tb.Height - 10
# Sample pure glass: the dock padding just left of the Start icon.
$gx0 = $dockButtons[0].X - 8; $gx1 = $dockButtons[0].X + 12
Note 'liveGlass' @{
    wallpaperToWindow = (DockDelta $frames[0] $frames[3] $gx0 $gx1 $dockY0 $dockY1)
    windowStep1to2 = (DockDelta $frames[1] $frames[2] $gx0 $gx1 $dockY0 $dockY1)
    windowStep2to3 = (DockDelta $frames[2] $frames[3] $gx0 $gx1 $dockY0 $dockY1)
    wallpaperBeforeVsAfter = (DockDelta $frames[0] $frames[4] $gx0 $gx1 $dockY0 $dockY1)
}

# 8. Fullscreen: a borderless window covering the monitor must put the dock away.
$fs = @"
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
`$f = New-Object Windows.Forms.Form
`$f.FormBorderStyle = 'None'; `$f.WindowState = 'Maximized'; `$f.BackColor = [Drawing.Color]::FromArgb(255, 20, 140, 90); `$f.Text = 'YFullscreen'
`$t = New-Object Windows.Forms.Timer; `$t.Interval = 4000; `$t.Add_Tick({ `$f.Close() }); `$t.Start()
[Windows.Forms.Application]::Run(`$f)
"@
$fsPath = 'C:\YIO\running\fullscreen.ps1'
Set-Content -LiteralPath $fsPath -Value $fs
Start-Process powershell.exe -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $fsPath)
Start-Sleep -Milliseconds 2200
Save-Screen -Name g1-08-fullscreen -Region full | Out-Null
Start-Sleep -Seconds 3

$results | ConvertTo-Json -Depth 5 | Out-File 'C:\YIO\out\g1-results.json' -Encoding utf8
'g1 done'
