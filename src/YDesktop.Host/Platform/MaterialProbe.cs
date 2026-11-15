using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Windows.Graphics;
using YDesktop.Host.Presentation;

namespace YDesktop.Host.Platform;

// Optional, ordinary first-party test window. This is a known backdrop beneath the Dock,
// not a wallpaper change, a captured desktop image, or part of the product surface.
internal sealed class MaterialProbe : Window
{
    public MaterialProbe(Theme theme)
    {
        Title="Y Desktop R1 · material-probe";
        var presenter=OverlappedPresenter.Create();
        presenter.SetBorderAndTitleBar(false,false);
        presenter.IsResizable=false;presenter.IsMaximizable=false;presenter.IsMinimizable=false;
        AppWindow.SetPresenter(presenter);
        var root=new Grid();
        foreach(string color in new[]{"#D5B694","#86AACB","#9FC7B7","#D0A8B6"})
        {
            int index=root.ColumnDefinitions.Count;
            root.ColumnDefinitions.Add(new ColumnDefinition());
            var band=new Border{Background=new SolidColorBrush(Theme.Parse(color))};
            Grid.SetColumn(band,index);root.Children.Add(band);
        }
        var label=new TextBlock{Text=theme.T("materialProbe"),FontSize=13,
            Foreground=new SolidColorBrush(Theme.Parse("#263C50")),Margin=new Thickness(16,12,16,0)};
        Grid.SetColumnSpan(label,4);root.Children.Add(label);Content=root;
        nint handle=WinRT.Interop.WindowNative.GetWindowHandle(this);
        var work=Native.Screen(handle).Work;
        double scale=Native.GetDpiForWindow(handle)/96d;
        int width=(int)Math.Min(work.Right-work.Left,640*scale),height=(int)(176*scale);
        AppWindow.MoveAndResize(new RectInt32(work.Left+(work.Right-work.Left-width)/2,work.Bottom-height,width,height));
    }
}
