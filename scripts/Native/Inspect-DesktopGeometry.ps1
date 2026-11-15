# Read-only geometry inventory. No input, window movement, or settings writes.
Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
using System.Collections.Generic;
public static class YDeskGeometry {
 [StructLayout(LayoutKind.Sequential)] public struct Rect { public int left,top,right,bottom; }
 [StructLayout(LayoutKind.Sequential)] public struct Monitor { public int size; public Rect screen,work; public uint flags; }
 public delegate bool EnumProc(IntPtr h, IntPtr p);
 [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr p);
 [DllImport("user32.dll")] static extern int GetClassName(IntPtr h,StringBuilder b,int n);
 [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h,out Rect r);
 [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
 [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr h);
 [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h,out uint pid);
 [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr h,uint flags);
 [DllImport("user32.dll")] static extern bool GetMonitorInfo(IntPtr h,ref Monitor m);
 [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c);
 [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr h);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h,string key);
 public static object[] Read() {
  var old=SetThreadDpiAwarenessContext(new IntPtr(-4)); var rows=new List<object>();
  EnumWindows((h,p)=>{var b=new StringBuilder(256); GetClassName(h,b,256); string c=b.ToString();
   if(c.StartsWith("YDesk")||c.Contains("TrayWnd")||c=="Chrome_WidgetWin_1"||c=="Windows.UI.Core.CoreWindow"||c=="Shell_InputSwitchTopLevelWindow") {
    uint pid;GetWindowThreadProcessId(h,out pid); Rect r;GetWindowRect(h,out r);
    var m=new Monitor{size=Marshal.SizeOf<Monitor>()};GetMonitorInfo(MonitorFromWindow(h,2),ref m);
    rows.Add(new {hwnd=h.ToInt64(),pid,cls=c,visible=IsWindowVisible(h),maximized=IsZoomed(h),dpi=GetDpiForWindow(h),rect=r,work=m.work,screen=m.screen,
      inputAnchorRight=GetPropW(h,"YDesk.InputAnchorRight").ToInt64(),
      quickSettingsAnchorRight=GetPropW(h,"YDesk.QuickSettingsAnchorRight").ToInt64(),
      notificationsAnchorRight=GetPropW(h,"YDesk.NotificationsAnchorRight").ToInt64()});
   } return true;},IntPtr.Zero);
  SetThreadDpiAwarenessContext(old);return rows.ToArray();
 }
}
'@
[YDeskGeometry]::Read() | ConvertTo-Json -Depth 4
