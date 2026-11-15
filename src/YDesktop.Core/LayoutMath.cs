namespace YDesktop.Core;

public readonly record struct Area(double X, double Y, double Width, double Height);
public static class LayoutMath
{
    public static Area Clamp(Area window, Area work)
    {
        double width = Math.Clamp(window.Width, 1, Math.Max(1, work.Width));
        double height = Math.Clamp(window.Height, 1, Math.Max(1, work.Height));
        return new(Math.Clamp(window.X, work.X, work.X + work.Width - width),
            Math.Clamp(window.Y, work.Y, work.Y + work.Height - height), width, height);
    }
    public static Area Dock(Area work, double scale) => Clamp(new(
        work.X + (work.Width - 480 * scale) / 2, work.Y + work.Height - 96 * scale,
        480 * scale, 80 * scale), work);
    public static Area Launchpad(Area work, double scale)
    {
        double width = Math.Min(960 * scale, work.Width * .88);
        double height = Math.Min(640 * scale, work.Height * .80);
        return Clamp(new(work.X + (work.Width - width) / 2, work.Y + (work.Height - height) / 2, width, height), work);
    }
}
