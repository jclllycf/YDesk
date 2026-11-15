# Moving colour bands behind the dock: proves the glass blurs live content.
param([int]$Top, [int]$Width, [int]$Height, [int]$Seconds = 12)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$form = New-Object Windows.Forms.Form
$form.FormBorderStyle = 'None'; $form.StartPosition = 'Manual'; $form.ShowInTaskbar = $false
$form.Bounds = New-Object Drawing.Rectangle 0, $Top, $Width, $Height
$form.Text = 'YMotionBackdrop'
$form.TopMost = $false
$script:phase = 0
$colors = @([Drawing.Color]::FromArgb(255, 255, 70, 90), [Drawing.Color]::FromArgb(255, 255, 200, 40), [Drawing.Color]::FromArgb(255, 40, 220, 140), [Drawing.Color]::FromArgb(255, 60, 120, 255))
$form.Add_Paint({
    param($s, $e)
    for ($x = -160; $x -lt $form.Width + 160; $x += 40) {
        $c = $colors[[int](($x + 160) / 40) % $colors.Count]
        $b = New-Object Drawing.SolidBrush $c
        $e.Graphics.FillRectangle($b, $x + $script:phase, 0, 40, $form.Height)
        $b.Dispose()
    }
})
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 16
$started = Get-Date
Add-Type -MemberDefinition '[DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);' -Name Win -Namespace YBackdrop
$timer.Add_Tick({
    # The hidden-console launch hides the first ShowWindow; show explicitly.
    if (-not $script:shown) { [void][YBackdrop.Win]::ShowWindow($form.Handle, 5); $script:shown = $true }
    $script:phase = ($script:phase + 5) % 160
    $form.Invalidate()
    if (((Get-Date) - $started).TotalSeconds -gt $Seconds) { $form.Close() }
})
$timer.Start()
[Windows.Forms.Application]::Run($form)
