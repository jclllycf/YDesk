using System.Numerics;
using Microsoft.UI.Composition;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Hosting;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace YDesktop.Host.Presentation;

internal static class Ui
{
    public static TextBlock Text(Theme theme, string text, double size = 14, bool muted = false) => new()
    {
        Text = text, FontSize = size, Foreground = theme.Brush(muted ? "muted" : "text"),
        FontFamily = new FontFamily("Segoe UI Variable, Segoe UI, Microsoft YaHei UI"),
        TextWrapping = TextWrapping.Wrap, VerticalAlignment = VerticalAlignment.Center
    };
    public static StackPanel Stack(Orientation orientation = Orientation.Vertical, double spacing = 8) => new() { Orientation = orientation, Spacing = spacing };
    public static Button Button(Theme theme, string label, Action click, string id, bool quiet = true)
    {
        var button = new Button { Content = label, MinHeight = 40, CornerRadius = new CornerRadius(8),
            Background = theme.Brush("accent", quiet ? (byte)20 : (byte)42), Foreground = theme.Brush("text"),
            BorderThickness = new Thickness(0), Padding = new Thickness(12,6,12,6) };
        AutomationProperties.SetAutomationId(button,id); AutomationProperties.SetName(button,label);
        button.Click += (_,_) => click();
        return button;
    }
    public static Button IconButton(Theme theme, string symbol, string label, Action click, string id)
    {
        var button = Button(theme,symbol,click,id);
        button.Width = 40; button.Padding = new Thickness(0);
        AutomationProperties.SetName(button,label); ToolTipService.SetToolTip(button,label);
        return button;
    }
    public static void Hover(UIElement input, FrameworkElement artwork, Func<bool> reduced)
    {
        void Animate(float scale)
        {
            var visual = ElementCompositionPreview.GetElementVisual(artwork);
            visual.CenterPoint = new Vector3((float)artwork.ActualWidth/2,(float)artwork.ActualHeight/2,0);
            if (reduced()) { visual.StopAnimation("Scale"); visual.Scale = Vector3.One; return; }
            var animation = visual.Compositor.CreateVector3KeyFrameAnimation();
            animation.InsertKeyFrame(1,new Vector3(scale,scale,1), visual.Compositor.CreateCubicBezierEasingFunction(new Vector2(.2f,0),new Vector2(0,1)));
            animation.Duration = TimeSpan.FromMilliseconds(140);
            visual.StartAnimation("Scale",animation);
        }
        input.PointerEntered += (_,_) => Animate(1.18f);
        input.PointerExited += (_,_) => Animate(1);
        input.PointerCanceled += (_,_) => Animate(1);
    }
    public static void FadeIn(UIElement element, bool reduced)
    {
        if (reduced) return;
        var visual = ElementCompositionPreview.GetElementVisual(element);
        var animation = visual.Compositor.CreateScalarKeyFrameAnimation();
        animation.InsertKeyFrame(0,0); animation.InsertKeyFrame(1,1);
        animation.Duration = TimeSpan.FromMilliseconds(180); visual.StartAnimation("Opacity",animation);
    }
}
