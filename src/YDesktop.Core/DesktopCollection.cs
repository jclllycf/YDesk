using System.Globalization;
using System.Security.Cryptography;
using System.Text;

namespace YDesktop.Core;

public sealed record DesktopApplication(string Id, string Name, string ShortcutPath, string Source)
{
    public static bool IsApplicationShortcut(string path) => Path.GetExtension(path).ToLowerInvariant() is ".lnk" or ".exe" or ".appref-ms";
    public static DesktopApplication FromPath(string path, string source)
    {
        if (!IsApplicationShortcut(path)) throw new ArgumentException("Not an application shortcut.");
        string full = Path.GetFullPath(path);
        string id = "desktop:" + Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(full.ToUpperInvariant())))[..24];
        return new(id, Path.GetFileNameWithoutExtension(full), full, source);
    }
}

public sealed record DesktopCollectionResult(IReadOnlyList<DesktopApplication> Entries, int Skipped, string Status);

public static class DesktopCollection
{
    // Only explicitly supplied desktop folders; no recursive scan, file movement, shortcut resolution or execution.
    public static DesktopCollectionResult Read(IEnumerable<(string Path, string Source)> roots)
    {
        var entries = new Dictionary<string, DesktopApplication>(StringComparer.Ordinal);
        int skipped = 0;
        foreach (var root in roots)
        {
            if (string.IsNullOrWhiteSpace(root.Path) || !Directory.Exists(root.Path)) continue;
            try
            {
                foreach (string path in Directory.EnumerateFiles(root.Path, "*", SearchOption.TopDirectoryOnly))
                {
                    if (!DesktopApplication.IsApplicationShortcut(path)) continue;
                    try
                    {
                        var attributes = File.GetAttributes(path);
                        const FileAttributes recallOnDataAccess = (FileAttributes)0x400000;
                        if ((attributes & (FileAttributes.Offline | FileAttributes.ReparsePoint | recallOnDataAccess)) != 0)
                        { skipped++; continue; }
                        var entry = DesktopApplication.FromPath(path, root.Source);
                        entries.TryAdd(entry.Id, entry);
                    }
                    catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { skipped++; }
                }
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { skipped++; }
        }
        return new(entries.Values.OrderBy(e => e.Name, StringComparer.CurrentCultureIgnoreCase).ToArray(), skipped, skipped == 0 ? "ready" : "partial");
    }

    public static IReadOnlyList<DesktopApplication> Search(IEnumerable<DesktopApplication> entries, string? query)
    {
        string term = (query ?? "").Normalize(NormalizationForm.FormKC).Trim();
        return entries.Where(e => term.Length == 0 || CultureInfo.InvariantCulture.CompareInfo.IndexOf(
            e.Name.Normalize(NormalizationForm.FormKC), term, CompareOptions.IgnoreCase | CompareOptions.IgnoreNonSpace) >= 0).ToArray();
    }
}
