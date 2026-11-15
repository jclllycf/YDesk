using System.Runtime.InteropServices;
using System.Text.Json;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Windows.UI.ViewManagement;
using YDesktop.Core;
using YDesktop.Host.Platform;
using YDesktop.Host.Presentation;
using YDesktop.Host.Views;

namespace YDesktop.Host;

public sealed partial class PreviewApp : Application
{
    private readonly PreviewInstance _instance;
    private readonly bool _smoke;
    private readonly bool _materialProbe;
    private MaterialProbe? _probe;
    private readonly ProfileStore _store;
    private readonly bool _allowSave;
    private readonly UISettings _settings=new();
    private DockWindow? _dock;
    private LaunchpadWindow? _launchpad;
    private ClockWindow? _clock;
    private MusicWindow? _music;
    private DispatcherQueueTimer? _visibility;
    private nint _queueController;
    private bool _quitting,_suppressed;
    internal Theme Theme {get;}=new();
    public PreviewProfile Profile {get;private set;}
    public bool IsThemeChanging {get;private set;}
    public bool ReducedMotion=>Profile.ReduceMotion || !_settings.AnimationsEnabled;
    public DesktopCollectionResult DesktopApps {get;private set;} = new([],0,"loading");

    internal PreviewApp(PreviewInstance instance,bool smoke,bool materialProbe)
    {
        _instance=instance;_smoke=smoke;_materialProbe=materialProbe;
        RuntimePaths.TryLog("app-constructor");
        InitializeComponent();
        _store=new ProfileStore(RuntimePaths.Local);var loaded=_store.Load();Profile=loaded.Profile;_allowSave=loaded.Status!="invalid-preserved";
        Theme.Apply(Profile);RuntimePaths.TryLog("profile-load",new{loaded.Status});
        UnhandledException+=(_,e)=>RuntimePaths.TryLog("unhandled",new{e.Exception.Message,e.Exception.StackTrace});
    }
    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        if(Windows.System.DispatcherQueue.GetForCurrentThread() is null)
        {
            int result=Native.CreateDispatcherQueueController(new Native.QueueOptions{Size=Marshal.SizeOf<Native.QueueOptions>(),ThreadType=2,ApartmentType=2},out _queueController);
            Marshal.ThrowExceptionForHR(result);
        }
        try
        {
            RuntimePaths.TryLog("material-environment",new
            {
                advancedEffects=_settings.AdvancedEffectsEnabled,
                animations=_settings.AnimationsEnabled,
                highContrast=new AccessibilitySettings().HighContrast,
                energySaver=Windows.System.Power.PowerManager.EnergySaverStatus.ToString()
            });
        }
        catch(Exception ex){RuntimePaths.TryLog("material-environment-unavailable",new{type=ex.GetType().Name});}
        if(_materialProbe)
        {
            _probe=new(Theme);_probe.Closed+=(_,_)=>_probe=null;_probe.AppWindow.Show(false);
        }
        _dock=new(this);_launchpad=new(this);
        if(Profile.WidgetsVisible)EnsureWidgets();
        var queue=DispatcherQueue.GetForCurrentThread();
        _instance.Listen(()=>queue.TryEnqueue(ShowAll),()=>queue.TryEnqueue(Quit));
        _visibility=queue.CreateTimer();_visibility.Interval=TimeSpan.FromMilliseconds(600);
        _visibility.Tick+=(_,_)=>CheckVisibility();_visibility.Start();
        ShowAll();
        LoadDesktopAsync();
        if(_smoke)RunSmoke();
    }
    private void EnsureWidgets(){_clock??=new(this);_music??=new(this);}
    public void ShowAll()
    {
        if(_quitting)return;
        _suppressed=false;_dock?.ShowSurface();
        if(Profile.WidgetsVisible){EnsureWidgets();_clock?.ShowSurface();_music?.ShowSurface();}
        _launchpad?.Open();
    }
    public void ToggleLaunchpad(){if(_launchpad?.Visible==true)_launchpad.HideSurface();else _launchpad?.ShowDesktop();}
    public void SelectDemo(DemoEntry entry)
    {
        RuntimePaths.TryLog("demo-selected",new{entry.Id,synthetic=true});_launchpad?.ShowSelection(entry);
    }
    private async void LoadDesktopAsync()
    {
        try
        {
            var result=await DesktopApplications.ReadAsync();
            if(_quitting)return;
            DesktopApps=result;
            RuntimePaths.TryLog("desktop-collection",new{count=result.Entries.Count,result.Skipped,result.Status});
            _dock?.RefreshContent();_launchpad?.RefreshContent();
        }
        catch(Exception ex) when(ex is IOException or UnauthorizedAccessException)
        {
            DesktopApps=new([],0,"unavailable");RuntimePaths.TryLog("desktop-collection-unavailable",new{type=ex.GetType().Name});
            _launchpad?.RefreshContent();
        }
    }
    public void RefreshDesktop()=>LoadDesktopAsync();
    public void ToggleDesktopFavorite(string id)
    {
        var favorites=Profile.DesktopFavorites.Contains(id)?Profile.DesktopFavorites.Where(x=>x!=id).ToArray():Profile.DesktopFavorites.Append(id).Take(24).ToArray();
        Update(Profile with{DesktopFavorites=favorites});
    }
    public void OpenDesktopApplication(DesktopApplication entry)
    {
        if(!DesktopApps.Entries.Any(x=>x.Id==entry.Id && x.ShortcutPath==entry.ShortcutPath))return;
        try
        {
            if(DesktopApplications.Launch(entry))_launchpad?.HideSurface();
            else _launchpad?.ShowMessage(Theme.T("entryUnavailable"));
        }
        catch(Exception ex) when(ex is IOException or UnauthorizedAccessException or System.ComponentModel.Win32Exception)
        {
            _launchpad?.ShowMessage(Theme.T("entryUnavailable"));
            RuntimePaths.TryLog("desktop-launch-failed",new{type=ex.GetType().Name});
        }
    }
    private void Update(PreviewProfile profile)
    {
        profile.Validate();Profile=profile;IsThemeChanging=true;
        try{Theme.Apply(Profile);Save();}finally{IsThemeChanging=false;}
    }
    private void Save()
    {
        if(!_allowSave){RuntimePaths.TryLog("profile-save-skipped",new{reason="invalid-preserved"});return;}
        try{_store.Save(Profile);}catch(Exception ex) when(ex is IOException or UnauthorizedAccessException){RuntimePaths.TryLog("profile-save-failed",new{ex.Message});}
    }
    public void ToggleTheme()=>Update(Profile with{Theme=Profile.Theme=="dark"?"light":"dark"});
    public void ToggleLanguage()=>Update(Profile with{Language=Profile.Language=="zh-CN"?"en-US":"zh-CN"});
    public void ToggleFavorite(string id)
    {
        string[] favorites=Profile.Favorites.Contains(id)?Profile.Favorites.Where(x=>x!=id).ToArray():Profile.Favorites.Append(id).ToArray();
        Update(Profile with{Favorites=favorites});
    }
    public void SaveOffset(string id,PointOffset offset)
    {
        Profile=Profile with{WidgetOffsets=new(Profile.WidgetOffsets){[id]=offset}};Save();
    }
    public MenuFlyout Menu()
    {
        var menu=new MenuFlyout();
        void Item(string key,Action action){var item=new MenuFlyoutItem{Text=Theme.T(key)};item.Click+=(_,_)=>action();menu.Items.Add(item);}
        Item("allApps",()=>_launchpad?.ShowDesktop());Item("showAgain",ShowAll);menu.Items.Add(new MenuFlyoutSeparator());
        Item("theme",ToggleTheme);Item("language",ToggleLanguage);
        Item("glass",()=>Update(Profile with{SolidMaterial=!Profile.SolidMaterial}));
        var persistent=new ToggleMenuFlyoutItem{Text=Theme.T("persistentGlass"),IsChecked=Profile.PersistentGlass};
        persistent.Click+=(_,_)=>Update(Profile with{PersistentGlass=persistent.IsChecked});menu.Items.Add(persistent);
        Item("desktopCollection",()=>_launchpad?.ShowDesktop());Item("refreshCollection",RefreshDesktop);
        var motion=new ToggleMenuFlyoutItem{Text=Theme.T("motion"),IsChecked=Profile.ReduceMotion};motion.Click+=(_,_)=>Update(Profile with{ReduceMotion=motion.IsChecked});menu.Items.Add(motion);
        Item("widgets",()=>
        {
            Update(Profile with{WidgetsVisible=!Profile.WidgetsVisible});
            if(Profile.WidgetsVisible){EnsureWidgets();_clock?.ShowSurface();_music?.ShowSurface();}
            else{_clock?.CloseSurface();_music?.CloseSurface();_clock=null;_music=null;}
        });
        menu.Items.Add(new MenuFlyoutSeparator());Item("quit",Quit);return menu;
    }
    private void CheckVisibility()
    {
        if(_quitting||_dock is null)return;
        // An explicitly opened collection is the active desktop experience. Keep its companion
        // surfaces available without elevating their z-order; fullscreen applications can still cover them.
        bool blocking=(_launchpad?.Visible!=true) && Native.IsBlockingForeground(_dock.Handle);
        if(blocking && !_suppressed)
        {
            _suppressed=true;_dock.HideSurface();_clock?.HideSurface();_music?.HideSurface();
            RuntimePaths.TryLog("surface-suppressed",new{reason="foreground-maximized-or-fullscreen"});
        }
        else if(!blocking && _suppressed && Native.IsShell(Native.GetForegroundWindow()))
        {
            _suppressed=false;_dock.ShowSurface();if(Profile.WidgetsVisible){_clock?.ShowSurface();_music?.ShowSurface();}
        }
    }
    public void Quit()
    {
        if(_quitting)return;_quitting=true;_visibility?.Stop();
        _probe?.Close();_probe=null;
        _clock?.CloseSurface();_music?.CloseSurface();_launchpad?.CloseSurface();_dock?.CloseSurface();
        RuntimePaths.TryLog("session-exit",new{clean=true});
        if(_queueController!=0){Marshal.Release(_queueController);_queueController=0;}
        Exit();
    }
    private async void RunSmoke()
    {
        var results=new List<object>();
        PreviewProfile original=Profile;
        try
        {
            await Task.Delay(1500);
            results.Add(new{name="four-windows",passed=_dock?.Visible==true && _clock?.Visible==true && _music?.Visible==true && _launchpad?.Visible==true});
            results.Add(new{name="desktop-collection-loaded",passed=DesktopApps.Status!="loading",count=DesktopApps.Entries.Count,status=DesktopApps.Status});
            _launchpad!.ShowDemos();
            // The new TextBox must be attached before testing routed TextChanged delivery.
            // A fixed 100 ms after replacing a window's content raced its first Loaded event.
            await WaitFor(()=>_launchpad.SearchBox.IsLoaded);
            _launchpad.SearchBox.Text="笔记";await WaitFor(()=>_launchpad.ResultCount==1);
            results.Add(new{name="ui-chinese-filter",passed=_launchpad.ResultCount==1,count=_launchpad.ResultCount});
            _launchpad.SearchBox.Text="zzzz-no-result";await WaitFor(()=>_launchpad.ResultCount==0);
            results.Add(new{name="ui-empty-state",passed=_launchpad.ResultCount==0,count=_launchpad.ResultCount});
            _launchpad.SearchBox.Text="";ToggleTheme();ToggleLanguage();await Task.Delay(200);
            results.Add(new{name="theme-language",passed=Theme.Profile.Theme==Profile.Theme && Theme.T("allApps").Length>0});
            results.Add(new{name="material-observed",state=_launchpad.MaterialState,actualForeground=_launchpad.IsActive,visualVerified=false});
            File.WriteAllText(Path.Combine(RuntimePaths.Local,"ui-smoke.json"),JsonSerializer.Serialize(results,new JsonSerializerOptions{WriteIndented=true}));
        }
        catch(Exception ex){RuntimePaths.TryLog("smoke-failed",new{ex.Message});}
        finally{Update(original);Quit();}
    }
    private static async Task WaitFor(Func<bool> condition)
    {
        var deadline=DateTime.UtcNow.AddSeconds(3);
        while(!condition() && DateTime.UtcNow<deadline)await Task.Delay(50);
    }
}
