using System.Globalization;
using System.Text;

namespace YDesktop.Core;

// R1 deliberately has no path, command line, Shell activation or real application identity.
public sealed record DemoEntry(string Id, string Chinese, string English, string Icon, string Color, string Group)
{
    public string Name(string language) => language == "zh-CN" ? Chinese : English;
    public bool IsSynthetic => true;
}

public static class DemoCatalog
{
    public static IReadOnlyList<DemoEntry> Entries { get; } = Array.AsReadOnly(new[]
    {
        new DemoEntry("notes", "灵感笔记", "Notes", "notes", "#C4DAF1", "create"),
        new DemoEntry("canvas", "绘画空间", "Canvas", "canvas", "#B8DACE", "create"),
        new DemoEntry("studio", "声音工作室", "Studio", "wave", "#D2C5EB", "create"),
        new DemoEntry("library", "阅读书架", "Library", "book", "#E9D3B1", "focus"),
        new DemoEntry("focus", "专注计时", "Focus", "clock", "#ACCBDD", "focus"),
        new DemoEntry("gallery", "影像收藏", "Gallery", "image", "#D6BCD1", "create"),
        new DemoEntry("journal", "日常记录", "Journal", "notes", "#C7D7AC", "focus"),
        new DemoEntry("planner", "轻量计划", "Planner", "grid", "#AECFDE", "focus"),
        new DemoEntry("weather", "晴空", "Weather", "sun", "#E8D09F", "daily"),
        new DemoEntry("map", "旅途地图", "Atlas", "compass", "#A9D2C8", "daily"),
        new DemoEntry("files", "收纳示意", "Collection", "folder", "#B1BFE4", "daily"),
        new DemoEntry("long-name", "用于检查中文长名称的演示应用", "A longer application name", "canvas", "#CCBFDF", "daily")
    });

    public static IReadOnlyList<DemoEntry> Search(string? query = null, string? group = null)
    {
        string term = (query ?? "").Normalize(NormalizationForm.FormKC).Trim();
        return Entries.Where(e => (group is null || e.Group == group) &&
            (term.Length == 0 || CultureInfo.InvariantCulture.CompareInfo.IndexOf(
                $"{e.Chinese} {e.English} {e.Id}", term, CompareOptions.IgnoreCase | CompareOptions.IgnoreNonSpace) >= 0)).ToArray();
    }
}
