// Inserted before ApplyBeacon in the generated mod (Build-ControlCenterStandalone.ps1): at each opening of Win+N the newest
// backdrop picture from YDesk becomes the still the glass inside the panel refracts, and what ReadBackdrop analyses.
// The same complete desktop backdrop also drives Quick Settings, avoiding a separate shell-thread capture.
static bool YDeskReadBackdropSnapshot() {
    auto& s = State();
    std::wstring path = ydesk::YDeskSnapshotPath();
    if (path.empty()) return false;
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) { ydesk::Log(L"YDesk: Win+N: no backdrop picture from YDesk (%ls)", path.c_str()); return false; }
    ydesk::YDeskSnapshotHead head{};
    if (fread(&head, sizeof(head), 1, f) != 1 || head.magic != 0x4B424459u ||
        head.w < 16 || head.h < 16 || head.w > 8192 || head.h > 8192 || GetTickCount() - head.tick > 1000) { fclose(f); return false; }
    MONITORINFO monitor{sizeof(monitor)};
    auto window = QuickSettingsWindow();
    if (!window || !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) ||
        head.y != monitor.rcMonitor.top || head.x < monitor.rcMonitor.left || head.x + head.w != monitor.rcMonitor.right) {
        fclose(f);
        return false;
    }
    auto& pixels = ydesk::g_snapPixels;
    pixels.resize(static_cast<size_t>(head.w) * head.h * 4);
    size_t got = fread(pixels.data(), 1, pixels.size(), f);
    fclose(f);
    if (got != pixels.size()) return false;
    winrt::com_ptr<ID2D1Bitmap1> bitmap;
    auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    if (FAILED(s.gpu->Dc()->CreateBitmap({static_cast<UINT32>(head.w), static_cast<UINT32>(head.h)}, pixels.data(), static_cast<UINT32>(head.w) * 4, &props, bitmap.put()))) {
        ydesk::Log(L"YDesk: Win+N: the backdrop picture could not be made into a bitmap");
        return false;
    }
    ydesk::g_snapHead = head;
    s.wallpaper->UseStill(bitmap, POINT{head.x, head.y});
    ydesk::Log(L"YDesk: Win+N: backdrop picture %dx%d at %d,%d, %u ms old, material %u", head.w, head.h, head.x, head.y,
               static_cast<unsigned>(GetTickCount() - head.tick), head.material);
    return true;
}
static void YDeskLoadBackdropSnapshot() {
    auto& s = State();
    if (!s.gpu || !s.wallpaper || YDeskReadBackdropSnapshot()) return;
    ydesk::g_snapPixels.clear();
    ydesk::g_snapHead = {};
    if (s.wallpaper->Bitmap()) s.wallpaper->UseStill(nullptr, {});
}

// The live feed YDesk writes beside the still (native/ydesk/src/backdrop_snapshot.h, LiveHead): mapped once, read on every frame
// while Win+N is open. (Probe: only counts the frames that arrive during an opening and logs them when it closes.)
struct YDeskLiveHead { uint32_t magic; volatile LONG seq; int32_t x, y, w, h; uint32_t tick; uint32_t stride; uint32_t reserved[8]; };
static thread_local YDeskLiveHead const* g_ydLive = nullptr;
static YDeskLiveHead const* YDeskLiveMap() {
    if (g_ydLive) return g_ydLive;
    static thread_local ULONGLONG nextTry = 0;
    auto now = GetTickCount64();
    if (now < nextTry) return nullptr;
    nextTry = now + 250;
    // (beside the still: Win+N's own temp folder, which Quick Settings' host reads too)
    std::wstring path = ydesk::YDeskSnapshotPath();
    if (path.empty()) return nullptr;
    path = path.substr(0, path.find_last_of(L'\\') + 1) + L"ydesk-live.raw";
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) { ydesk::Log(L"YDesk: live feed: cannot open %ls (%lu)", path.c_str(), GetLastError()); return nullptr; }
    HANDLE map = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    DWORD error = GetLastError();
    CloseHandle(file);
    if (!map) { ydesk::Log(L"YDesk: live feed: cannot map (%lu)", error); return nullptr; }
    g_ydLive = static_cast<YDeskLiveHead const*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0));
    if (!g_ydLive) ydesk::Log(L"YDesk: live feed: cannot view (%lu)", GetLastError());
    else ydesk::Log(L"YDesk: live feed mapped (magic %08X, seq %ld)", g_ydLive->magic, g_ydLive->seq);
    return g_ydLive;
}
// While Win+N is open: each whole new picture (seq even and changed) is copied into a bitmap and becomes the still the glass refracts,
// so the glass shows what is behind it now. Until the first one arrives the still loaded at the opening stands.
static thread_local LONG g_ydLiveSeen = 0, g_ydLiveLast = -1;
static thread_local ULONGLONG g_ydLiveFrom = 0, g_ydLiveFirst = 0;
static thread_local double g_ydLiveCost = 0, g_ydLiveWorst = 0;
// The producer can replace the mapped pixels during upload. Write only to the spare
// bitmap, then swap it into the displayed frame after the sequence is checked.
static thread_local winrt::com_ptr<ID2D1Bitmap1> g_ydSpareBitmap;
static thread_local ID2D1DeviceContext* g_ydBitmapContext = nullptr;
static HRESULT YDeskStageLiveBitmap(ID2D1DeviceContext* dc, D2D1_SIZE_U size, const void* pixels, UINT32 pitch) {
    if (dc != g_ydBitmapContext) {
        g_ydSpareBitmap = nullptr;
        g_ydBitmapContext = dc;
    }
    if (g_ydSpareBitmap) {
        auto old = g_ydSpareBitmap->GetPixelSize();
        if (old.width == size.width && old.height == size.height &&
            SUCCEEDED(g_ydSpareBitmap->CopyFromMemory(nullptr, pixels, pitch))) return S_OK;
        g_ydSpareBitmap = nullptr;
    }
    auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    return dc->CreateBitmap(size, pixels, pitch, &props, g_ydSpareBitmap.put());
}
static void YDeskLiveApply(YDeskLiveHead const* live, LONG seq) {
    auto& s = State();
    const int width = live->w, height = live->h, x = live->x, y = live->y;
    const UINT32 pitch = live->stride;
    MemoryBarrier();
    if (!s.gpu || !s.wallpaper || !s.shown || width < 16 || height < 16 ||
        width > 1024 || height > 2160 || pitch != 1024 * 4 || live->seq != seq) return;
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    bool first = !s.wallpaper->Bitmap();
    // Light or dark, how much the glass dims: read from what is under the panel now, as every YDesk surface does, every ~0.3 s
    // (the picture's pixels become what ReadBackdrop and the colour reading analyse, then the look is solved again).
    static thread_local ULONGLONG lastLook = 0;
    if (first || GetTickCount64() - lastLook >= 300) {
        lastLook = GetTickCount64();
        std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
        for (int row = 0; row < height; ++row)
            memcpy(pixels.data() + static_cast<size_t>(row) * width * 4, reinterpret_cast<uint8_t const*>(live + 1) + static_cast<size_t>(row) * pitch, static_cast<size_t>(width) * 4);
        MemoryBarrier();
        if (live->seq == seq) {
            ydesk::g_snapPixels = std::move(pixels);
            ydesk::g_snapHead.x = x;
            ydesk::g_snapHead.y = y;
            ydesk::g_snapHead.w = width;
            ydesk::g_snapHead.h = height;
            if (!first) Relook();
        }
    }
    HRESULT made = YDeskStageLiveBitmap(s.gpu->Dc(), {static_cast<UINT32>(width), static_cast<UINT32>(height)}, live + 1, pitch);
    if (g_ydLiveSeen == 0) {
        auto const* px = reinterpret_cast<uint8_t const*>(live + 1) + static_cast<size_t>(height / 2) * pitch + static_cast<size_t>(std::max(0, width - 30)) * 4;
        ydesk::Log(L"YDesk: live backdrop: picture %ld seq %ld %dx%d at %d,%d, bitmap %08X, pixel BGR %u,%u,%u", g_ydLiveSeen, seq, live->w, live->h, live->x, live->y, made, px[0], px[1], px[2]);
    }
    if (FAILED(made)) return;
    MemoryBarrier();
    if (live->seq != seq) return;  // (written over while copied: the next one)
    auto bitmap = std::move(g_ydSpareBitmap);
    if (g_ydLiveSeen) g_ydSpareBitmap.copy_from(s.wallpaper->Bitmap());
    s.wallpaper->UseStill(bitmap, POINT{x, y});
    if (first) Relook();
    QueryPerformanceCounter(&b);
    double ms = 1000.0 * (b.QuadPart - a.QuadPart) / f.QuadPart;
    g_ydLiveCost += ms;
    g_ydLiveWorst = std::max(g_ydLiveWorst, ms);
    if (!g_ydLiveSeen++) g_ydLiveFirst = GetTickCount64();
}
static void YDeskLivePoll(ULONGLONG opening) {
    if (g_ydLiveFrom != opening) return;
    if (!t_state || !t_state->shown || t_state->shownAt != opening) {
        g_ydSpareBitmap = nullptr;
        g_ydBitmapContext = nullptr;
        ydesk::Log(L"YDesk: live backdrop: %ld picture(s) in %llu ms of opening, first after %lld ms, %.1f ms each (worst %.1f)", g_ydLiveSeen,
                   GetTickCount64() - g_ydLiveFrom, g_ydLiveFirst ? static_cast<long long>(g_ydLiveFirst - g_ydLiveFrom) : -1LL,
                   g_ydLiveSeen ? g_ydLiveCost / g_ydLiveSeen : 0.0, g_ydLiveWorst);
        return;
    }
    auto* live = YDeskLiveMap();
    if (live && live->magic == 0x564C4459u) {
        LONG seq = live->seq;
        if (!(seq & 1) && seq != g_ydLiveLast && live->reserved[0] == HandleToULong(QuickSettingsWindow()) &&
            static_cast<LONG>(live->tick - static_cast<DWORD>(opening)) >= -50 && live->seq == seq) {
            g_ydLiveLast = seq;
            YDeskLiveApply(live, seq);
        }
    }
    Later([opening] { YDeskLivePoll(opening); });
}
static void YDeskLiveProbeStart() {
    auto opening = State().shownAt;
    if (g_ydLiveFrom == opening) return;
    g_ydSpareBitmap = nullptr;
    g_ydBitmapContext = nullptr;
    g_ydLiveSeen = 0;
    g_ydLiveLast = -1;
    g_ydLiveFirst = 0;
    g_ydLiveCost = g_ydLiveWorst = 0;
    g_ydLiveFrom = opening;
    Later([opening] { YDeskLivePoll(opening); });
}
