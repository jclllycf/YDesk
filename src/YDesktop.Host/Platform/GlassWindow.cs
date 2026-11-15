using Microsoft.UI.Composition;
using Microsoft.UI.Composition.SystemBackdrops;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Windows.Graphics;
using YDesktop.Core;
using YDesktop.Host.Presentation;

namespace YDesktop.Host.Platform;

internal abstract class GlassWindow : Window
{
    protected readonly PreviewApp Session;
    protected readonly Border Surface;
    protected readonly Grid ContentRoot;
    private DesktopAcrylicController? _acrylic;
    private SystemBackdropConfiguration? _configuration;
    private bool _closed, _placing, _initialized;
    public string Id { get; }
    public nint Handle { get; }
    public bool IsActive { get; private set; }
    public new bool Visible => !_closed && AppWindow.IsVisible;
    public string MaterialState { get; private set; } = "Unknown";
    public event Action? MaterialChanged;
    public double Scale => Math.Max(1, Native.GetDpiForWindow(Handle)/96d);

    protected GlassWindow(PreviewApp session,string id,bool tool)
    {
        Session=session;Id=id;Title="Y Desktop R1 · " + id;
        Surface=new Border { BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(12) };
        ContentRoot=new Grid();Surface.Child=ContentRoot;Content=Surface;
        Handle=WinRT.Interop.WindowNative.GetWindowHandle(this);
        var presenter=tool ? OverlappedPresenter.CreateForToolWindow() : OverlappedPresenter.Create();
        presenter.SetBorderAndTitleBar(false,false);presenter.IsResizable=false;presenter.IsMaximizable=false;presenter.IsMinimizable=false;presenter.IsAlwaysOnTop=false;
        AppWindow.SetPresenter(presenter);AppWindow.IsShownInSwitchers=!tool;
        int corner=2;Native.DwmSetWindowAttribute(Handle,33,ref corner,4);
        // Suppress the extra native outline; the original XAML edge supplies the highlight.
        int borderColor=unchecked((int)0xFFFFFFFE);Native.DwmSetWindowAttribute(Handle,34,ref borderColor,4);
        Activated += (_,e) =>
        {
            IsActive=e.WindowActivationState!=WindowActivationState.Deactivated;
            if(_configuration is not null) _configuration.IsInputActive=MaterialInputPolicy;
            RuntimePaths.TryLog("activation",new{window=Id,active=IsActive,material=MaterialState});
            OnActivation(IsActive);MaterialChanged?.Invoke();
        };
        Closed += (_,_) =>
        {
            _closed=true;Session.Theme.Changed-=Refresh;
            DisposeBackdrop();RuntimePaths.TryLog("window-closed",new{window=Id});
        };
        AppWindow.Changed += (_,e) =>
        {
            if(!_placing && _initialized && e.DidPositionChange && Visible && Id is "clock" or "music")
            {
                var work=Native.Screen(Handle).Work;
                Session.SaveOffset(Id,new((AppWindow.Position.X-work.Left)/Scale,(AppWindow.Position.Y-work.Top)/Scale));
            }
        };
        Session.Theme.Changed += Refresh;
    }
    protected void Initialize()
    {
        _initialized=true;Refresh();Place();
    }
    private void Refresh()
    {
        if(_closed || !_initialized)return;
        Surface.RequestedTheme=Session.Theme.Element;
        var tokens=MaterialTokens.For(Session.Profile.Theme,Id=="dock");
        Surface.CornerRadius=new CornerRadius(tokens.Radius);
        Surface.BorderBrush=new LinearGradientBrush
        {
            StartPoint=new Windows.Foundation.Point(0,0),EndPoint=new Windows.Foundation.Point(.7,1),
            GradientStops={new GradientStop{Color=Session.Theme.Color("text",tokens.EdgeAlpha),Offset=0},
                new GradientStop{Color=Session.Theme.Color("text",16),Offset=.55},
                new GradientStop{Color=Session.Theme.Color("text",40),Offset=1}}
        };
        int dark=Session.Profile.Theme=="dark"?1:0;Native.DwmSetWindowAttribute(Handle,20,ref dark,4);
        ConfigureBackdrop();ContentRoot.Children.Clear();ContentRoot.Children.Add(BuildContent());
    }
    private void ConfigureBackdrop()
    {
        DisposeBackdrop();
        if(Session.Profile.SolidMaterial || !DesktopAcrylicController.IsSupported())
        {
            SetMaterial(Session.Profile.SolidMaterial?"Solid":"Unsupported");return;
        }
        try{SystemBackdrop=new AcrylicHost(this);}
        catch(Exception ex)
        {
            DisposeBackdrop();SetMaterial("Unsupported");
            RuntimePaths.TryLog("material-error",new{window=Id,type=ex.GetType().Name,ex.Message});
        }
    }
    private void ConnectBackdrop(ICompositionSupportsSystemBackdrop target)
    {
        try
        {
            var tokens=MaterialTokens.For(Session.Profile.Theme,Id=="dock");
            _configuration=new SystemBackdropConfiguration
            {
                // This is only the public material presentation policy, not input focus.
                // IsActive and foreground state remain genuine and are logged separately.
                IsInputActive=MaterialInputPolicy,
                Theme=Session.Profile.Theme=="dark"?SystemBackdropTheme.Dark:SystemBackdropTheme.Light
            };
            _acrylic=new DesktopAcrylicController
            {
                TintColor=Session.Theme.Color("tint"),TintOpacity=tokens.TintOpacity,LuminosityOpacity=tokens.LuminosityOpacity,
                FallbackColor=Session.Theme.Color("surface")
            };
            _acrylic.SetSystemBackdropConfiguration(_configuration);
            bool added=_acrylic.AddSystemBackdropTarget(target);
            if(!added) { DisposeController();SetMaterial("Unsupported");return; }
            _acrylic.StateChanged+=BackdropChanged;
            SetMaterial(_acrylic.State.ToString());
        }
        catch(Exception ex)
        {
            DisposeController();SetMaterial("Unsupported");
            RuntimePaths.TryLog("material-error",new{window=Id,type=ex.GetType().Name,ex.Message});
        }
    }
    private void BackdropChanged(ISystemBackdropControllerWithTargets sender, object args) => DispatcherQueue.TryEnqueue(() =>
    {
        if(!_closed && _acrylic is not null) SetMaterial(_acrylic.State.ToString());
    });
    private void SetMaterial(string state)
    {
        MaterialState=state;
        Surface.Background=state=="Active" ? new SolidColorBrush(Microsoft.UI.Colors.Transparent) : Session.Theme.Brush("surface");
        RuntimePaths.TryLog("material",new{window=Id,state,active=IsActive,materialInputPolicy=MaterialInputPolicy});
        MaterialChanged?.Invoke();
    }
    private bool MaterialInputPolicy => IsActive || (Session.Profile.PersistentGlass && Id is "dock" or "clock" or "music");
    public void RefreshContent() { Refresh();Place(); }
    private void DisposeBackdrop()
    {
        SystemBackdrop=null;
        DisposeController();
    }
    private void DisposeController()
    {
        if(_acrylic is not null){_acrylic.StateChanged-=BackdropChanged;_acrylic.Dispose();_acrylic=null;}
        _configuration=null;
    }
    private sealed class AcrylicHost(GlassWindow owner) : SystemBackdrop
    {
        protected override void OnTargetConnected(ICompositionSupportsSystemBackdrop target,XamlRoot xamlRoot)
        {
            base.OnTargetConnected(target,xamlRoot);
            owner.ConnectBackdrop(target);
        }
        protected override void OnTargetDisconnected(ICompositionSupportsSystemBackdrop target)
        {
            owner.DisposeController();
            base.OnTargetDisconnected(target);
        }
        protected override void OnDefaultSystemBackdropConfigurationChanged(ICompositionSupportsSystemBackdrop target,XamlRoot xamlRoot)
        {
            // We own a separate configuration, updated by activation and profile changes.
            // Do not query the framework's default target during queued disconnect callbacks.
        }
    }
    public string MaterialLabel => Session.Theme.T(MaterialState switch {"Active"=>"acrylic","Solid"=>"solid","Unknown"=>"unknownMaterial",_=>"fallback"});
    public void ShowSurface(bool activate=false)
    {
        if(_closed)return;
        Place();AppWindow.Show(activate);
        if(activate)Activate();
        Presentation.Ui.FadeIn(ContentRoot,Session.ReducedMotion);
    }
    public void HideSurface(){if(!_closed)AppWindow.Hide();}
    public void CloseSurface(){if(!_closed)Close();}
    public void Place()
    {
        if(_closed)return;
        var area=GetBounds(Native.Screen(Handle).Work.Area,Scale);
        _placing=true;
        try{AppWindow.MoveAndResize(new RectInt32((int)area.X,(int)area.Y,(int)area.Width,(int)area.Height));}
        finally{_placing=false;}
    }
    protected void EnableDrag(UIElement element)
    {
        element.PointerPressed+=(_,e)=>
        {
            if(!e.GetCurrentPoint(element).Properties.IsLeftButtonPressed)return;
            Native.ReleaseCapture();Native.SendMessage(Handle,0x00A1,2,0);e.Handled=true;
        };
    }
    protected virtual void OnActivation(bool active){}
    protected abstract UIElement BuildContent();
    protected abstract Area GetBounds(Area work,double scale);
}
