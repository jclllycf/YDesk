using System.IO;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;
using YDesktop.Host;

namespace YDesktop.MaterialCompare;

internal static class Program
{
    [DllImport("dwmapi.dll")] private static extern int DwmSetWindowAttribute(nint window,int attribute,ref int value,int size);
    private static string _log="";
    private static void Log(string name,object? data=null)=>File.AppendAllText(_log,JsonSerializer.Serialize(new{at=DateTimeOffset.Now,name,data})+Environment.NewLine);
    [STAThread] private static int Main(string[] args)
    {
        if(new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator))return 3;
        int index=Array.IndexOf(args,"--project-root");if(index<0||index+1>=args.Length)return 2;
        string root=Path.GetFullPath(args[index+1]);
        if(!File.Exists(Path.Combine(root,"CODEX_DESKTOP_M1_R1_START.txt")))return 2;
        using var instance=new PreviewInstance(root+".material-compare");
        if(args.Contains("--quit")){instance.SignalQuit();return 0;}
        if(!instance.IsOwner){instance.SignalShow();return 0;}
        string local=Path.Combine(root,".local","material-compare");Directory.CreateDirectory(local);_log=Path.Combine(local,"events.jsonl");
        string language=args.Contains("--en")?"en-US":"zh-CN";
        var words=JsonSerializer.Deserialize<Dictionary<string,string>>(File.ReadAllText(Path.Combine(root,"ui","strings",language+".json")))!;
        string T(string key)=>words.GetValueOrDefault(key,key);
        var app=new Application{ShutdownMode=ShutdownMode.OnExplicitShutdown};
        var work=SystemParameters.WorkArea;
        var board=new Window{Title="Y Desktop · WPF material backdrop",WindowStyle=WindowStyle.None,ResizeMode=ResizeMode.NoResize,
            Width=640,Height=176,Left=work.Left+(work.Width-640)/2,Top=work.Bottom-176,Background=Brushes.White};
        var bands=new Grid();
        foreach(string color in new[]{"#D5B694","#86AACB","#9FC7B7","#D0A8B6"})
        {
            int column=bands.ColumnDefinitions.Count;bands.ColumnDefinitions.Add(new ColumnDefinition());
            var band=new Border{Background=(Brush)new BrushConverter().ConvertFromString(color)!};Grid.SetColumn(band,column);bands.Children.Add(band);
        }
        var label=new TextBlock{Text=T("materialProbe"),Margin=new Thickness(16,12,16,0),Foreground=Brushes.Black};Grid.SetColumnSpan(label,4);bands.Children.Add(label);board.Content=bands;
        var glass=new Window{Title="Y Desktop · WPF material compare",WindowStyle=WindowStyle.SingleBorderWindow,ResizeMode=ResizeMode.CanResize,
            Width=480,Height=88,Left=work.Left+(work.Width-480)/2,Top=work.Bottom-104,Background=Brushes.Transparent};
        WindowChrome.SetWindowChrome(glass,new WindowChrome{CaptionHeight=0,ResizeBorderThickness=new Thickness(0),
            GlassFrameThickness=WindowChrome.GlassFrameCompleteThickness,CornerRadius=new CornerRadius(20),UseAeroCaptionButtons=false});
        var row=new StackPanel{Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center};
        row.Children.Add(new TextBlock{Text=T("compareTitle"),Foreground=Brushes.White,FontSize=18,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(12)});
        var quit=new Button{Content=T("compareExit"),Padding=new Thickness(12,8,12,8),Margin=new Thickness(12)};quit.Click+=(_,_)=>app.Shutdown();row.Children.Add(quit);
        glass.Content=new Border{CornerRadius=new CornerRadius(20),BorderThickness=new Thickness(1),BorderBrush=new SolidColorBrush(Color.FromArgb(80,225,238,250)),
            Background=new SolidColorBrush(Color.FromArgb(12,36,60,86)),Child=row};
        WindowChrome.SetIsHitTestVisibleInChrome(row,true);
        glass.SourceInitialized+=(_,_)=>
        {
            nint handle=new WindowInteropHelper(glass).Handle;
            if(HwndSource.FromHwnd(handle)?.CompositionTarget is { } target)target.BackgroundColor=Colors.Transparent;
            int dark=1,type=3,corner=2;
            int a=DwmSetWindowAttribute(handle,20,ref dark,4),b=DwmSetWindowAttribute(handle,38,ref type,4),c=DwmSetWindowAttribute(handle,33,ref corner,4);
            Log("native-backdrop",new{dark=a,backdrop=b,corner=c,layered=false,visualVerified=false});
        };
        glass.Activated+=(_,_)=>Log("activation",new{active=true});glass.Deactivated+=(_,_)=>Log("activation",new{active=false});
        glass.KeyDown+=(_,e)=>{if(e.Key==System.Windows.Input.Key.Escape)app.Shutdown();};
        board.Closed+=(_,_)=>app.Shutdown();glass.Closed+=(_,_)=>app.Shutdown();
        instance.Listen(()=>app.Dispatcher.BeginInvoke(()=>{board.Show();glass.Show();glass.Activate();}),()=>app.Dispatcher.BeginInvoke(()=>app.Shutdown()));
        app.Exit+=(_,_)=>Log("exit",new{clean=true});
        Log("start",new{pid=Environment.ProcessId,framework="WPF",scope="material-only"});
        board.Show();glass.Show();
        if(args.Contains("--smoke"))
        {
            var timer=new DispatcherTimer{Interval=TimeSpan.FromSeconds(4)};timer.Tick+=(_,_)=>{timer.Stop();app.Shutdown();};timer.Start();
        }
        app.Run();return 0;
    }
}
