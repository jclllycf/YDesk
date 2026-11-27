// Inserted before ydesk::ReadBackdrop in the generated mod (Build-ControlCenterStandalone.ps1).
// Win+N's panel runs in a sandbox that cannot read the screen, so the backdrop YDesk keeps for it
// (native/ydesk/src/backdrop_snapshot.h) stands in: the picture's pixels are kept here, ReadBackdrop analyses them instead of the
// screen, and the material choice YDesk writes in the picture's header is read from the same file.
struct YDeskSnapshotHead { uint32_t magic; int32_t x, y, w, h; uint32_t tick; uint32_t material; };
static thread_local std::vector<uint8_t> g_snapPixels;
static thread_local YDeskSnapshotHead g_snapHead{};

// Where YDesk keeps the picture: the notification host's own temp folder, which that sandbox may read. ShellHost (Quick Settings,
// an ordinary process) reads it from there too.
static std::wstring YDeskSnapshotPath() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    wchar_t const* name = wcsrchr(exe, L'\\');
    name = name ? name + 1 : exe;
    if (!_wcsicmp(name, L"ShellHost.exe")) {
        wchar_t* base = nullptr;
        std::wstring path;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base)) && base)
            path = std::wstring(base) + L"\\Packages\\Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy\\AC\\Temp\\ydesk-backdrop.raw";
        CoTaskMemFree(base);
        return path;
    }
    wchar_t temp[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temp)) return {};
    return std::wstring(temp) + L"ydesk-backdrop.raw";
}

// 0: YDesk's clear glass (as the dock and the status panels); 1: the frosted panel glass.
static int YDeskNotificationMaterial() {
    std::wstring path = YDeskSnapshotPath();
    if (path.empty()) return 0;
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return 0;
    YDeskSnapshotHead head{};
    bool ok = fread(&head, sizeof(head), 1, f) == 1 && head.magic == 0x4B424459u;
    fclose(f);
    return ok ? static_cast<int>(head.material) : 0;
}

static bool YDeskSnapshotBackdrop(RECT r, Backdrop& out) {
    if (g_snapPixels.empty()) return false;
    // The sample, moved into the picture (the strip beside the controls may lie left of it).
    int sw = r.right - r.left, sh = r.bottom - r.top;
    if (sw <= 0 || sh <= 0) return false;
    long left = std::clamp<long>(r.left, g_snapHead.x, g_snapHead.x + g_snapHead.w - 1);
    long top = std::clamp<long>(r.top, g_snapHead.y, g_snapHead.y + g_snapHead.h - 1);
    long right = std::clamp<long>(r.right, left + 1, g_snapHead.x + g_snapHead.w);
    long bottom = std::clamp<long>(r.bottom, top + 1, g_snapHead.y + g_snapHead.h);
    constexpr int n = 64;
    static uint32_t grid[n * n];
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            long x = left + (right - left) * (2 * i + 1) / (2 * n) - g_snapHead.x;
            long y = top + (bottom - top) * (2 * j + 1) / (2 * n) - g_snapHead.y;
            grid[j * n + i] = *reinterpret_cast<uint32_t const*>(g_snapPixels.data() + (static_cast<size_t>(y) * g_snapHead.w + x) * 4);
        }
    // The same reading as ReadBackdrop's: mean and bright (the 90th percentile) luminance, and how busy it is.
    std::vector<float> l(n * n);
    double sum = 0;
    for (int i = 0; i < n * n; i++) {
        l[i] = RelativeLuminance(grid[i]);
        sum += l[i];
    }
    Backdrop result;
    result.mean = static_cast<float>(sum / (n * n));
    double detail = 0;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float v = l[y * n + x];
            if (x + 1 < n) detail += std::fabs(v - l[y * n + x + 1]);
            if (y + 1 < n) detail += std::fabs(v - l[(y + 1) * n + x]);
        }
    result.busy = static_cast<float>(detail / (2.0 * n * (n - 1)));
    std::sort(l.begin(), l.end());
    result.bright = l[n * n * 9 / 10];
    result.valid = true;
    out = result;
    return true;
}
