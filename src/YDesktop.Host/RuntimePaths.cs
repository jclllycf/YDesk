using System.Text.Json;

namespace YDesktop.Host;

internal static class RuntimePaths
{
    public static string Root { get; private set; } = "";
    public static string ProfileName { get; private set; } = "r1-preview";
    public static string Local => Path.Combine(Root, ".local", ProfileName);
    private static readonly object LogLock = new();
    public static string ValidateRoot(string[] args)
    {
        int index = Array.IndexOf(args, "--project-root");
        if (index < 0 || index + 1 >= args.Length) throw new ArgumentException("Use scripts/Start-Preview.ps1.");
        string root = Path.GetFullPath(args[index + 1]);
        if (!File.Exists(Path.Combine(root, "CODEX_DESKTOP_M1_R1_START.txt")) ||
            !Path.GetFullPath(AppContext.BaseDirectory).StartsWith(root + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("Preview must run inside this project.");
        for (DirectoryInfo? dir = new(root); dir is not null; dir = dir.Parent)
            if ((dir.Attributes & FileAttributes.ReparsePoint) != 0) throw new IOException("Linked project root is not supported.");
        string local = Path.Combine(root, ".local");
        foreach (string path in new[] { local, Path.Combine(local, "r1-preview"), Path.Combine(local, "glass-preview") })
            if (Directory.Exists(path) && (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0) throw new IOException("Linked runtime directory is not supported.");
        return root;
    }
    public static void Initialize(string root, bool glassPreview = false)
    {
        Root = root;
        ProfileName = glassPreview ? "glass-preview" : "r1-preview";
        Directory.CreateDirectory(Local);
    }
    public static void TryLog(string name, object? data = null)
    {
        if (Root.Length == 0) return;
        try
        {
            lock (LogLock)
            {
                string path = Path.Combine(Local, "events.jsonl");
                if (File.Exists(path) && ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0 || new FileInfo(path).Length > 2_000_000)) return;
                File.AppendAllText(path, JsonSerializer.Serialize(new { at = DateTimeOffset.Now, name, data }) + Environment.NewLine);
            }
        }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }
}
