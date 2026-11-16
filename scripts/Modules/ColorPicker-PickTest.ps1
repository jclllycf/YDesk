param([string]$Exe, [string]$Out = "")
Add-Type -Namespace N -Name M -MemberDefinition '[DllImport("user32.dll")] public static extern void mouse_event(uint f,int dx,int dy,uint d,UIntPtr e); [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y); [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l); public delegate bool EnumProc(IntPtr h, IntPtr l); [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid); [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h); [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, System.Text.StringBuilder s, int n); [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r); public struct RECT{public int L,T,R,B;}'
function Windows($procId) { $list=@(); $cb=[N.M+EnumProc]{ param($h,$l) $pid2=0; [void][N.M]::GetWindowThreadProcessId($h,[ref]$pid2); if($pid2 -eq $procId -and [N.M]::IsWindowVisible($h)){ $sb=New-Object System.Text.StringBuilder 256; [void][N.M]::GetWindowText($h,$sb,256); $r=New-Object N.M+RECT; [void][N.M]::GetWindowRect($h,[ref]$r); $script:list += "'$($sb.ToString())' [$($r.L),$($r.T) $($r.R-$r.L)x$($r.B-$r.T)]" }; $true }; $script:list=@(); [void][N.M]::EnumWindows($cb,[IntPtr]::Zero); $script:list }
$p = Start-Process $Exe -PassThru
$ev=$null; for($i=0;$i -lt 60 -and -not $ev;$i++){ Start-Sleep -Milliseconds 500; try{ $ev=[System.Threading.EventWaitHandle]::OpenExisting('Local\ShowColorPickerEvent-8c46be2a-3e05-4186-b56b-4ae986ef2525') }catch{} }; 'process alive: ' + (-not $p.HasExited); [void]$ev.Set()
Start-Sleep 2
"after show:"; Windows $p.Id
[void][N.M]::SetCursorPos(800, 500); Start-Sleep -Milliseconds 400
[N.M]::mouse_event(2,0,0,0,[UIntPtr]::Zero); [N.M]::mouse_event(4,0,0,0,[UIntPtr]::Zero)   # left click
Start-Sleep 3
"after click:"; $after = Windows $p.Id; $after
Add-Type -AssemblyName System.Windows.Forms,System.Drawing
if (-not $Out) { $Out = Join-Path $env:TEMP "pick.png" }; $b=[System.Windows.Forms.SystemInformation]::VirtualScreen; $bmp=New-Object System.Drawing.Bitmap $b.Width,$b.Height
[System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location,[System.Drawing.Point]::Empty,$b.Size); $bmp.Save($Out)
$editor = [bool]($after | Where-Object { $_ -match "\s(\d+)x(\d+)\]" -and [int]$Matches[1] -ge 300 }); "EDITOR=$(if ($editor) { 'yes' } else { 'no' })"; $null = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\PowerToys\ColorPicker\Logs" -Recurse -File | Sort-Object LastWriteTime | Select-Object -Last 1 | ForEach-Object { Get-Content $_.FullName -Tail 14 }
try { $t = [System.Threading.EventWaitHandle]::OpenExisting('Local\TerminateColorPickerEvent-3d676258-c4d5-424e-a87a-4be22020e813'); [void]$t.Set(); [void]$p.WaitForExit(8000) } catch {}; if (-not $p.HasExited) { $p.Kill() }
