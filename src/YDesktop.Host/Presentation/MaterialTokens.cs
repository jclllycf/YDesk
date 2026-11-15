namespace YDesktop.Host.Presentation;

internal readonly record struct MaterialTokens(float TintOpacity, float LuminosityOpacity, double Radius, byte EdgeAlpha)
{
    public static MaterialTokens For(string theme, bool dock) => theme == "dark"
        ? new(.13f, .30f, dock ? 24 : 20, 74)
        : new(.09f, .52f, dock ? 24 : 20, 110);
}
