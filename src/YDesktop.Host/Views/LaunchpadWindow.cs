using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.System;
using YDesktop.Core;
using YDesktop.Host.Platform;
using YDesktop.Host.Presentation;

namespace YDesktop.Host.Views;

internal sealed class LaunchpadWindow : GlassWindow
{
    private TextBox? _search;
    private GridView? _grid;
    private TextBlock? _status,_empty,_material;
    private string _query="";
    private string? _group;
    private bool _favoritesOnly;
    private bool _dismissArmed;
    private bool _demoMode;
    public int ResultCount {get;private set;}
    public TextBox SearchBox=>_search!;
    public void ShowDesktop(){_demoMode=false;_favoritesOnly=false;_query="";RefreshContent();Open();}
    public void ShowDemos(){_demoMode=true;_favoritesOnly=false;_query="";RefreshContent();Open();}
    public LaunchpadWindow(PreviewApp session):base(session,"launchpad",false)
    {
        MaterialChanged+=UpdateMaterial;
        Initialize();
    }
    protected override Area GetBounds(Area work,double scale)=>LayoutMath.Launchpad(work,scale);
    protected override void OnActivation(bool active)
    {
        // Search panel has no global overlay. Native deactivation leaves the user's target click untouched.
        if(!active && Visible && _dismissArmed)DispatcherQueue.TryEnqueue(()=>{if(!IsActive && !Session.IsThemeChanging)HideSurface();});
    }
    public void Open()
    {
        // Initial programmatic activation can be denied by Windows. Keep a reachable window
        // until the first real pointer/keyboard interaction instead of disappearing at startup.
        _dismissArmed=false;
        ShowSurface(true);
        DispatcherQueue.TryEnqueue(()=>_search?.Focus(FocusState.Programmatic));
    }
    protected override UIElement BuildContent()
    {
        var theme=Session.Theme;
        var root=new Grid{Padding=new Thickness(24)};
        root.AddHandler(UIElement.PointerPressedEvent,new PointerEventHandler((_,_)=>_dismissArmed=true),true);
        foreach(var height in new[]{GridLength.Auto,GridLength.Auto,new GridLength(1,GridUnitType.Star),GridLength.Auto,GridLength.Auto})
            root.RowDefinitions.Add(new RowDefinition{Height=height});
        var header=new Grid{Margin=new Thickness(0,0,0,16)};
        header.ColumnDefinitions.Add(new ColumnDefinition{Width=new GridLength(1,GridUnitType.Star)});
        header.ColumnDefinitions.Add(new ColumnDefinition{Width=GridLength.Auto});
        var title=Ui.Stack(spacing:4);title.Children.Add(Ui.Text(theme,theme.T("desktopCollection"),24));title.Children.Add(Ui.Text(theme,theme.T(_demoMode?"catalogHint":"desktopHint"),12,true));
        header.Children.Add(title);
        var close=Ui.IconButton(theme,"×",theme.T("close"),HideSurface,"launchpad-close");Grid.SetColumn(close,1);header.Children.Add(close);
        root.Children.Add(header);
        var searchArea=Ui.Stack(spacing:12);searchArea.Margin=new Thickness(0,0,0,16);
        _search=new TextBox{PlaceholderText=theme.T(_demoMode?"search":"searchDesktop"),Text=_query,MinHeight=44,FontSize=16,CornerRadius=new CornerRadius(10)};
        AutomationProperties.SetAutomationId(_search,"app-search");AutomationProperties.SetName(_search,theme.T(_demoMode?"search":"searchDesktop"));
        _search.TextChanged+=(_,_)=>{_query=_search.Text;Populate();};
        _search.KeyDown+=SearchKeyDown;
        searchArea.Children.Add(_search);
        var filters=Ui.Stack(Orientation.Horizontal,8);
        foreach(string key in new[]{"desktopTab","favoriteFilter","demoTab"})
        {
            string filter=key;
            filters.Children.Add(Ui.Button(theme,theme.T(key),()=>
            {
                _group=null;_favoritesOnly=filter=="favoriteFilter";if(filter!="favoriteFilter")_demoMode=filter=="demoTab";RefreshContent();
            },"filter-"+key));
        }
        searchArea.Children.Add(new ScrollViewer{Content=filters,HorizontalScrollBarVisibility=ScrollBarVisibility.Auto,VerticalScrollBarVisibility=ScrollBarVisibility.Disabled});
        Grid.SetRow(searchArea,1);root.Children.Add(searchArea);
        _grid=new GridView{SelectionMode=ListViewSelectionMode.None,IsItemClickEnabled=false,HorizontalAlignment=HorizontalAlignment.Stretch,
            Padding=new Thickness(0),Margin=new Thickness(-6,0,-6,0)};
        ScrollViewer.SetHorizontalScrollBarVisibility(_grid,ScrollBarVisibility.Disabled);
        ScrollViewer.SetVerticalScrollBarVisibility(_grid,ScrollBarVisibility.Auto);
        AutomationProperties.SetAutomationId(_grid,"demo-grid");
        _empty=Ui.Text(theme,theme.T("empty")+"\n"+theme.T("emptyHint"),16,true);_empty.HorizontalAlignment=HorizontalAlignment.Center;
        var resultHost=new Grid();resultHost.Children.Add(_grid);resultHost.Children.Add(_empty);Grid.SetRow(resultHost,2);root.Children.Add(resultHost);
        _status=Ui.Text(theme,"",12,true);_status.Margin=new Thickness(0,10,0,8);Grid.SetRow(_status,3);root.Children.Add(_status);
        var footer=Ui.Stack(Orientation.Horizontal,8);
        footer.Children.Add(Ui.IconButton(theme,"◐",theme.T("theme"),Session.ToggleTheme,"theme-toggle"));
        footer.Children.Add(Ui.Button(theme,Session.Profile.Language=="zh-CN"?"EN":"中文",Session.ToggleLanguage,"language-toggle"));
        footer.Children.Add(Ui.Button(theme,theme.T("preview"),()=>{Session.Menu().ShowAt(_search);},"preview-settings"));
        footer.Children.Add(Ui.Button(theme,theme.T("quit"),Session.Quit,"launchpad-exit"));
        _material=Ui.Text(theme,"",11,true);_material.Margin=new Thickness(8,0,0,0);footer.Children.Add(_material);
        var footerScroll=new ScrollViewer{Content=footer,HorizontalScrollBarVisibility=ScrollBarVisibility.Auto,VerticalScrollBarVisibility=ScrollBarVisibility.Disabled};
        Grid.SetRow(footerScroll,4);root.Children.Add(footerScroll);
        root.KeyDown+=(_,e)=>
        {
            _dismissArmed=true;
            if(e.Key==VirtualKey.Escape && !e.Handled && !Native.ImeComposing(Handle))
            {HandleEscape();e.Handled=true;}
        };
        Populate();UpdateMaterial();return root;
    }
    private void SearchKeyDown(object sender,KeyRoutedEventArgs e)
    {
        if(Native.ImeComposing(Handle))return;
        if(e.Key==VirtualKey.Escape){HandleEscape();e.Handled=true;}
        // Enter is intentionally left to IME/TextBox in R1; selecting a tile is explicit.
    }
    private void HandleEscape()
    {
        if(_search is not null && _search.Text.Length>0)_search.Text="";
        else HideSurface();
    }
    private void Populate()
    {
        if(_grid is null || _empty is null || _status is null)return;
        if(!_demoMode){PopulateDesktop();return;}
        _empty.Text=Session.Theme.T("empty")+"\n"+Session.Theme.T("emptyHint");
        var results=DemoCatalog.Search(_query,_group).Where(e=>!_favoritesOnly||Session.Profile.Favorites.Contains(e.Id)).ToArray();
        _grid.Items.Clear();ResultCount=results.Length;
        foreach(var entry in results)
        {
            var column=Ui.Stack(spacing:10);column.HorizontalAlignment=HorizontalAlignment.Center;
            var icon=IconArt.Create(entry.Icon,48,entry.Color);icon.HorizontalAlignment=HorizontalAlignment.Center;
            column.Children.Add(icon);
            var name=Ui.Text(Session.Theme,entry.Name(Session.Profile.Language),13);name.MaxLines=2;name.TextTrimming=TextTrimming.CharacterEllipsis;name.TextAlignment=TextAlignment.Center;name.Width=96;
            column.Children.Add(name);
            var button=new Button{Content=column,Width=116,Height=116,Margin=new Thickness(4),Padding=new Thickness(8),
                Background=Session.Theme.Brush("accent",0),BorderThickness=new Thickness(0),CornerRadius=new CornerRadius(14)};
            AutomationProperties.SetName(button,entry.Name(Session.Profile.Language)+" · "+Session.Theme.T("demoLabel"));
            AutomationProperties.SetAutomationId(button,"tile-"+entry.Id);ToolTipService.SetToolTip(button,entry.Name(Session.Profile.Language));
            button.Click+=(_,_)=>Session.SelectDemo(entry);
            var flyout=new MenuFlyout();var favorite=new MenuFlyoutItem{Text=Session.Theme.T(Session.Profile.Favorites.Contains(entry.Id)?"unfavorite":"favorite")};
            favorite.Click+=(_,_)=>Session.ToggleFavorite(entry.Id);flyout.Items.Add(favorite);button.ContextFlyout=flyout;
            Ui.Hover(button,icon,()=>Session.ReducedMotion);_grid.Items.Add(button);
        }
        _empty.Visibility=ResultCount==0?Visibility.Visible:Visibility.Collapsed;
        _status.Text=Session.Theme.Format("previewCount",ResultCount);
    }
    public void ShowSelection(DemoEntry entry)
    {
        Open();if(_status is not null)_status.Text=Session.Theme.Format("selected",entry.Name(Session.Profile.Language));
    }
    private void PopulateDesktop()
    {
        var results=DesktopCollection.Search(Session.DesktopApps.Entries,_query).Where(e=>!_favoritesOnly||Session.Profile.DesktopFavorites.Contains(e.Id)).ToArray();
        _grid!.Items.Clear();ResultCount=results.Length;
        foreach(var entry in results)
        {
            var column=Ui.Stack(spacing:10);column.HorizontalAlignment=HorizontalAlignment.Center;
            var icon=DesktopIcon.Create(entry,48);icon.HorizontalAlignment=HorizontalAlignment.Center;column.Children.Add(icon);
            var name=Ui.Text(Session.Theme,entry.Name,13);name.MaxLines=2;name.TextTrimming=TextTrimming.CharacterEllipsis;name.TextAlignment=TextAlignment.Center;name.Width=96;column.Children.Add(name);
            var button=new Button{Content=column,Width=116,Height=116,Margin=new Thickness(4),Padding=new Thickness(8),
                Background=Session.Theme.Brush("accent",0),BorderThickness=new Thickness(0),CornerRadius=new CornerRadius(14)};
            AutomationProperties.SetName(button,entry.Name);AutomationProperties.SetAutomationId(button,"entry-"+entry.Id);ToolTipService.SetToolTip(button,entry.Name);
            button.Click+=(_,_)=>Session.OpenDesktopApplication(entry);
            var flyout=new MenuFlyout();var favorite=new MenuFlyoutItem{Text=Session.Theme.T(Session.Profile.DesktopFavorites.Contains(entry.Id)?"unfavorite":"favorite")};
            favorite.Click+=(_,_)=>Session.ToggleDesktopFavorite(entry.Id);flyout.Items.Add(favorite);button.ContextFlyout=flyout;
            Ui.Hover(button,icon,()=>Session.ReducedMotion);_grid.Items.Add(button);
        }
        _empty!.Text=Session.Theme.T(Session.DesktopApps.Status=="loading"?"collecting":"desktopEmpty");
        _empty.Visibility=ResultCount==0?Visibility.Visible:Visibility.Collapsed;
        _status!.Text=Session.Theme.Format("desktopCount",ResultCount)+(Session.DesktopApps.Skipped>0?" · "+Session.Theme.T("collectionPartial"):"");
    }
    public void ShowMessage(string message){Open();if(_status is not null)_status.Text=message;}
    private void UpdateMaterial(){if(_material is not null)_material.Text=MaterialLabel+" · "+Session.Theme.T(IsActive?"active":"inactive");}
}
