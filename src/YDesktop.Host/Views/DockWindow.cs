using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using YDesktop.Core;
using YDesktop.Host.Platform;
using YDesktop.Host.Presentation;

namespace YDesktop.Host.Views;

internal sealed class DockWindow : GlassWindow
{
    private DockMotion? _motion;
    public DockWindow(PreviewApp session):base(session,"dock",true) => Initialize();
    private IReadOnlyList<DesktopApplication> Pinned => Session.DesktopApps.Entries
        .OrderByDescending(e=>Session.Profile.DesktopFavorites.Contains(e.Id)).Take(5).ToArray();
    protected override Area GetBounds(Area work,double scale)
    {
        double width=Math.Max(244,64*(Pinned.Count+1)+96);
        width=Math.Min(width*scale,work.Width*.86);
        return LayoutMath.Clamp(new(work.X+(work.Width-width)/2,work.Y+work.Height-104*scale,width,88*scale),work);
    }
    protected override UIElement BuildContent()
    {
        var row=Ui.Stack(Orientation.Horizontal,0);row.HorizontalAlignment=HorizontalAlignment.Center;row.VerticalAlignment=VerticalAlignment.Center;
        _motion=new DockMotion(row,()=>Session.ReducedMotion);
        var collection=new Grid{Width=40,Height=40};collection.Children.Add(IconArt.Create("grid",40,"#D6E6F4"));
        if(Session.DesktopApps.Entries.Count>0)
        {
            var count=Ui.Text(Session.Theme,Session.DesktopApps.Entries.Count.ToString(),10);
            count.HorizontalAlignment=HorizontalAlignment.Right;count.VerticalAlignment=VerticalAlignment.Bottom;
            count.Padding=new Thickness(4,1,4,1);
            collection.Children.Add(new Border{Background=Session.Theme.Brush("surface"),CornerRadius=new CornerRadius(6),
                Child=count,HorizontalAlignment=HorizontalAlignment.Right,VerticalAlignment=VerticalAlignment.Bottom});
        }
        row.Children.Add(Item(collection,Session.Theme.T("desktopCollection"),()=>Session.ToggleLaunchpad(),"dock-all-apps"));
        if(Pinned.Count>0)
        {
            row.Children.Add(new Border{Width=1,Height=30,Margin=new Thickness(8,0,8,0),Background=Session.Theme.Brush("text",38)});
            foreach(var entry in Pinned)row.Children.Add(Item(DesktopIcon.Create(entry,40),entry.Name,()=>Session.OpenDesktopApplication(entry),"dock-"+entry.Id));
        }
        var menu=Ui.IconButton(Session.Theme,"···",Session.Theme.T("menu"),()=>{},"dock-menu");
        menu.Margin=new Thickness(4,0,6,0);menu.Click+=(_,_)=>Session.Menu().ShowAt(menu);row.Children.Add(menu);
        ToolTipService.SetToolTip(row,Session.Theme.T("dockHint"));
        return row;
    }
    private Button Item(FrameworkElement art,string name,Action action,string id)
    {
        var button=new Button{Content=art,Width=64,Height=64,Padding=new Thickness(12),CornerRadius=new CornerRadius(14),
            Background=Session.Theme.Brush("accent",0),BorderThickness=new Thickness(0)};
        AutomationProperties.SetName(button,name);AutomationProperties.SetAutomationId(button,id);ToolTipService.SetToolTip(button,name);
        button.Click+=(_,_)=>action();_motion!.Add(button,art);return button;
    }
}
