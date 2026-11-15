using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using YDesktop.Core;
using YDesktop.Host.Platform;

namespace YDesktop.Host.Presentation;

internal static class DesktopIcon
{
    public static FrameworkElement Create(DesktopApplication entry, double size)
    {
        var host = new Grid { Width = size, Height = size };
        host.Children.Add(IconArt.Create("folder", size, "#B7CDE3"));
        var image = new Image { Width = size, Height = size, Stretch = Stretch.Uniform };
        host.Children.Add(image);
        image.ImageOpened += (_, _) => host.Children[0].Visibility = Visibility.Collapsed;
        image.Loaded += async (_, _) => await DesktopApplications.LoadIconAsync(image, entry);
        return host;
    }
}
