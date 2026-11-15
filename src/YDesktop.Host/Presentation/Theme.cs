using System.Text.Json;
using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media;
using Windows.UI;
using YDesktop.Core;

namespace YDesktop.Host.Presentation;

internal sealed class Theme
{
    private Dictionary<string, string> _colors = [], _strings = [];
    public PreviewProfile Profile { get; private set; } = new();
    public event Action? Changed;
    public void Apply(PreviewProfile profile)
    {
        Profile = profile;
        _colors = Read("Themes", profile.Theme);
        _strings = Read("Strings", profile.Language);
        Changed?.Invoke();
    }
    private static Dictionary<string, string> Read(string group, string name) =>
        JsonSerializer.Deserialize<Dictionary<string, string>>(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "Resources", group, name + ".json")))!;
    public string T(string key) => _strings.TryGetValue(key, out string? value) ? value : key;
    public string Format(string key, object value) => string.Format(T(key), value);
    public Color Color(string key, byte alpha = 255) => Parse(_colors[key], alpha);
    public SolidColorBrush Brush(string key, byte alpha = 255) => new(Color(key, alpha));
    public ElementTheme Element => Profile.Theme == "dark" ? ElementTheme.Dark : ElementTheme.Light;
    public static Color Parse(string hex, byte alpha = 255) => Windows.UI.Color.FromArgb(alpha,
        Convert.ToByte(hex[1..3],16), Convert.ToByte(hex[3..5],16), Convert.ToByte(hex[5..7],16));
}
