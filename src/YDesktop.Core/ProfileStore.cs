using System.Text.Json;

namespace YDesktop.Core;

public sealed record PointOffset(double X, double Y);
public sealed record PreviewProfile
{
    public int SchemaVersion { get; init; } = 1;
    public string Theme { get; init; } = "dark";
    public string Language { get; init; } = "zh-CN";
    public bool SolidMaterial { get; init; }
    public bool PersistentGlass { get; init; } = true;
    public bool ReduceMotion { get; init; }
    public bool WidgetsVisible { get; init; } = true;
    public string[] Favorites { get; init; } = ["notes", "canvas", "studio", "library"];
    public string[] DesktopFavorites { get; init; } = [];
    public Dictionary<string, PointOffset> WidgetOffsets { get; init; } = [];

    public void Validate()
    {
        if (SchemaVersion != 1) throw new InvalidDataException("Unsupported profile schema.");
        if (Theme is not ("dark" or "light") || Language is not ("zh-CN" or "en-US"))
            throw new InvalidDataException("Unsupported theme or language.");
        if (Favorites is null || Favorites.Length > 12 || Favorites.Distinct().Count() != Favorites.Length ||
            Favorites.Any(id => !DemoCatalog.Entries.Any(e => e.Id == id)))
            throw new InvalidDataException("Invalid demo favorite identities.");
        if (DesktopFavorites is null || DesktopFavorites.Length > 24 || DesktopFavorites.Distinct().Count() != DesktopFavorites.Length ||
            DesktopFavorites.Any(id => !System.Text.RegularExpressions.Regex.IsMatch(id, "^desktop:[A-F0-9]{24}$")))
            throw new InvalidDataException("Invalid desktop favorite identities.");
        if (WidgetOffsets is null || WidgetOffsets.Count > 2 || WidgetOffsets.Any(p =>
            p.Key is not ("clock" or "music") || p.Value is null || !double.IsFinite(p.Value.X) || !double.IsFinite(p.Value.Y)))
            throw new InvalidDataException("Invalid widget layout.");
    }
}

public sealed record ProfileLoad(PreviewProfile Profile, string Status);

public sealed class ProfileStore(string directory)
{
    private readonly string _directory = Path.GetFullPath(directory);
    private string FilePath => Path.Combine(_directory, "profile.json");
    private static readonly JsonSerializerOptions JsonOptions = new() { WriteIndented = true };

    public ProfileLoad Load()
    {
        if (!File.Exists(FilePath)) return new(new(), "default");
        try
        {
            RejectReparsePoints();
            if (new FileInfo(FilePath).Length > 64 * 1024) throw new InvalidDataException("Profile is too large.");
            var profile = JsonSerializer.Deserialize<PreviewProfile>(File.ReadAllText(FilePath)) ?? throw new InvalidDataException("Empty profile.");
            profile.Validate();
            return new(profile, "loaded");
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or InvalidDataException)
        {
            // Do not rewrite a corrupt or newer-schema file silently.
            return new(new(), "invalid-preserved");
        }
    }

    public void Save(PreviewProfile profile)
    {
        profile.Validate();
        RejectReparsePoints();
        Directory.CreateDirectory(_directory);
        string pending = Path.Combine(_directory, "profile.pending");
        if (File.Exists(pending) && (File.GetAttributes(pending) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Refusing linked profile staging file.");
        File.WriteAllText(pending, JsonSerializer.Serialize(profile, JsonOptions));
        File.Move(pending, FilePath, overwrite: true);
    }

    private void RejectReparsePoints()
    {
        for (DirectoryInfo? d = new(_directory); d is not null; d = d.Parent)
            if (d.Exists && (d.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Refusing linked profile directory.");
        if (File.Exists(FilePath) && (File.GetAttributes(FilePath) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Refusing linked profile file.");
    }
}
