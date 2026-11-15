using System.Numerics;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Hosting;
using Windows.Foundation;

namespace YDesktop.Host.Presentation;

// The visual stays inside the fixed 64 DIP button slot, including its neighboring displacement.
// The buttons remain stationary, so fast pointer movement cannot exchange click identities.
internal sealed class DockMotion
{
    private readonly StackPanel _row;
    private readonly Func<bool> _reduced;
    private readonly List<(Button Button, FrameworkElement Art)> _items = [];
    public DockMotion(StackPanel row, Func<bool> reduced)
    {
        _row = row; _reduced = reduced;
        row.PointerMoved += (_, e) => Update(e.GetCurrentPoint(row).Position.X);
        row.PointerExited += (_, _) => Reset();
        row.PointerCanceled += (_, _) => Reset();
        row.Unloaded += (_, _) => Reset();
    }
    public void Add(Button button, FrameworkElement art)
    {
        ElementCompositionPreview.SetIsTranslationEnabled(art, true);
        ElementCompositionPreview.GetElementVisual(art).Properties.InsertVector3("Translation", Vector3.Zero);
        _items.Add((button, art));
    }
    private void Update(double pointer)
    {
        foreach (var item in _items)
        {
            double center = item.Button.TransformToVisual(_row).TransformPoint(new Point(item.Button.ActualWidth / 2, 0)).X;
            double delta = center - pointer;
            double influence = Math.Pow(Math.Max(0, 1 - Math.Abs(delta) / 120), 1.65);
            Animate(item.Art, _reduced() ? 1 : 1 + .42 * influence,
                _reduced() ? 0 : Math.Sign(delta) * 3 * influence,
                _reduced() ? 0 : -5 * influence);
        }
    }
    private void Reset() { foreach (var item in _items) Animate(item.Art, 1, 0, 0); }
    private void Animate(FrameworkElement art, double scale, double x, double y)
    {
        var visual = ElementCompositionPreview.GetElementVisual(art);
        visual.CenterPoint = new Vector3((float)art.ActualWidth / 2, (float)art.ActualHeight / 2, 0);
        if (_reduced()) { visual.StopAnimation("Scale"); visual.Properties.StopAnimation("Translation"); visual.Scale = Vector3.One; visual.Properties.InsertVector3("Translation", Vector3.Zero); return; }
        var easing = visual.Compositor.CreateCubicBezierEasingFunction(new Vector2(.18f, .65f), new Vector2(.28f, 1));
        var zoom = visual.Compositor.CreateVector3KeyFrameAnimation();
        zoom.InsertKeyFrame(1, new Vector3((float)scale, (float)scale, 1), easing);
        zoom.Duration = TimeSpan.FromMilliseconds(150);
        var offset = visual.Compositor.CreateVector3KeyFrameAnimation();
        offset.InsertKeyFrame(1, new Vector3((float)x, (float)y, 0), easing); offset.Duration = zoom.Duration;
        // Replacing the current animation starts from its current presentation, rather than queuing transitions.
        visual.StartAnimation("Scale", zoom); visual.Properties.StartAnimation("Translation", offset);
    }
}
