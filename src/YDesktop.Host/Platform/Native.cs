using System.Runtime.InteropServices;
using System.Text;
using YDesktop.Core;

namespace YDesktop.Host.Platform;

internal static class Native
{
    [StructLayout(LayoutKind.Sequential)] internal struct Rect { public int Left, Top, Right, Bottom; public Area Area => new(Left, Top, Right-Left, Bottom-Top); }
    [StructLayout(LayoutKind.Sequential)] internal struct MonitorInfo { public int Size; public Rect Monitor, Work; public uint Flags; }
    [StructLayout(LayoutKind.Sequential)] internal struct QueueOptions { public int Size, ThreadType, ApartmentType; }
    [StructLayout(LayoutKind.Sequential)] internal struct GuiThreadInfo { public int Size; public uint Flags; public nint Active, Focus, Capture, MenuOwner, MoveSize, Caret; public Rect CaretRect; }
    [DllImport("user32.dll")] internal static extern nint GetForegroundWindow();
    [DllImport("user32.dll")] internal static extern uint GetWindowThreadProcessId(nint hwnd, out uint processId);
    [DllImport("user32.dll")] internal static extern bool GetWindowRect(nint hwnd, out Rect rect);
    [DllImport("user32.dll")] internal static extern bool IsZoomed(nint hwnd);
    [DllImport("user32.dll")] internal static extern bool IsWindowVisible(nint hwnd);
    [DllImport("user32.dll")] internal static extern nint MonitorFromWindow(nint hwnd, uint flags);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] internal static extern bool GetMonitorInfo(nint monitor, ref MonitorInfo info);
    [DllImport("user32.dll")] internal static extern uint GetDpiForWindow(nint hwnd);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetClassName(nint hwnd, StringBuilder name, int max);
    [DllImport("user32.dll")] internal static extern bool SetForegroundWindow(nint hwnd);
    [DllImport("user32.dll")] private static extern bool GetGUIThreadInfo(uint id, ref GuiThreadInfo info);
    [DllImport("user32.dll")] internal static extern bool ReleaseCapture();
    [DllImport("user32.dll")] internal static extern nint SendMessage(nint hwnd, uint msg, nint wparam, nint lparam);
    [DllImport("dwmapi.dll")] internal static extern int DwmSetWindowAttribute(nint hwnd, int attribute, ref int value, int size);
    [DllImport("dwmapi.dll")] private static extern int DwmGetWindowAttribute(nint hwnd, int attribute, out int value, int size);
    [DllImport("imm32.dll")] private static extern nint ImmGetContext(nint hwnd);
    [DllImport("imm32.dll")] private static extern bool ImmReleaseContext(nint hwnd, nint context);
    [DllImport("imm32.dll", CharSet=CharSet.Unicode)] private static extern int ImmGetCompositionStringW(nint context, uint index, nint buffer, uint length);
    [DllImport("CoreMessaging.dll")] internal static extern int CreateDispatcherQueueController(QueueOptions options, out nint controller);

    public static MonitorInfo Screen(nint hwnd)
    {
        var info = new MonitorInfo { Size = Marshal.SizeOf<MonitorInfo>() };
        if (!GetMonitorInfo(MonitorFromWindow(hwnd, 2), ref info)) throw new InvalidOperationException("Monitor work area unavailable.");
        return info;
    }
    public static bool IsOwn(nint hwnd) { GetWindowThreadProcessId(hwnd, out uint pid); return pid == Environment.ProcessId; }
    public static bool IsShell(nint hwnd)
    {
        var name = new StringBuilder(256); GetClassName(hwnd, name, name.Capacity);
        return name.ToString() is "Progman" or "WorkerW" or "Shell_TrayWnd" or "Shell_SecondaryTrayWnd";
    }
    public static bool IsBlockingForeground(nint ourWindow)
    {
        nint fg = GetForegroundWindow();
        if (fg == 0 || IsOwn(fg) || IsShell(fg) || !IsWindowVisible(fg)) return false;
        if (MonitorFromWindow(fg,2) != MonitorFromWindow(ourWindow,2)) return false;
        if (DwmGetWindowAttribute(fg,14,out int cloaked,4) == 0 && cloaked != 0) return false;
        if (IsZoomed(fg)) return true;
        if (!GetWindowRect(fg,out var rect)) return false;
        var screen = Screen(fg).Monitor;
        return rect.Left <= screen.Left + 2 && rect.Top <= screen.Top + 2 && rect.Right >= screen.Right - 2 && rect.Bottom >= screen.Bottom - 2;
    }
    public static bool ImeComposing(nint window)
    {
        var info = new GuiThreadInfo { Size = Marshal.SizeOf<GuiThreadInfo>() };
        uint thread = GetWindowThreadProcessId(window, out _);
        nint focus = GetGUIThreadInfo(thread, ref info) && info.Focus != 0 ? info.Focus : window;
        nint context = ImmGetContext(focus);
        if (context == 0) return false;
        try { return ImmGetCompositionStringW(context,8,0,0) > 0; }
        finally { ImmReleaseContext(focus,context); }
    }
}
