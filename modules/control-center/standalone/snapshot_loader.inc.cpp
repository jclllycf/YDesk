// Inserted before ApplyBeacon in the generated mod (Build-ControlCenterStandalone.ps1): at each opening of Win+N the newest
// backdrop picture from YDesk becomes the still the glass inside the panel refracts, and what ReadBackdrop analyses.
// asWallpaper false (Quick Settings, which captures the wallpaper and the windows behind live): the live wallpaper is kept; the
// picture only stands in for a window behind whose live capture has no frame yet (instead of an opaque grey pane).
static winrt::com_ptr<ID2D1Bitmap1> g_ydStillKeep;
static void YDeskLoadBackdropSnapshot(bool asWallpaper = true) {
    auto& s = State();
    if (!s.gpu || !s.wallpaper) return;
    std::wstring path = ydesk::YDeskSnapshotPath();
    if (path.empty()) return;
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) { ydesk::Log(L"YDesk: Win+N: no backdrop picture from YDesk (%ls)", path.c_str()); return; }
    ydesk::YDeskSnapshotHead head{};
    if (fread(&head, sizeof(head), 1, f) != 1 || head.magic != 0x4B424459u || head.w < 16 || head.h < 16 || head.w > 8192 || head.h > 8192) { fclose(f); return; }
    std::vector<uint8_t> pixels(static_cast<size_t>(head.w) * head.h * 4);
    size_t got = fread(pixels.data(), 1, pixels.size(), f);
    fclose(f);
    if (got != pixels.size()) return;
    winrt::com_ptr<ID2D1Bitmap1> bitmap;
    auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    if (FAILED(s.gpu->Dc()->CreateBitmap({static_cast<UINT32>(head.w), static_cast<UINT32>(head.h)}, pixels.data(), static_cast<UINT32>(head.w) * 4, &props, bitmap.put()))) {
        ydesk::Log(L"YDesk: Win+N: the backdrop picture could not be made into a bitmap");
        return;
    }
    ydesk::g_snapHead = head;
    ydesk::g_snapPixels = std::move(pixels);
    g_ydStillKeep = bitmap;
    ::g_ydStill = g_ydStillKeep.get();
    ::g_ydStillX = head.x;
    ::g_ydStillY = head.y;
    if (asWallpaper) s.wallpaper->UseStill(bitmap, POINT{head.x, head.y});
    ydesk::Log(L"YDesk: Win+N: backdrop picture %dx%d at %d,%d, %u ms old, material %u", head.w, head.h, head.x, head.y,
               static_cast<unsigned>(GetTickCount() - head.tick), head.material);
}

// The live feed YDesk writes beside the still (native/ydesk/src/backdrop_snapshot.h, LiveHead): mapped once, read on every frame
// while Win+N is open. (Probe: only counts the frames that arrive during an opening and logs them when it closes.)
struct YDeskLiveHead { uint32_t magic; volatile LONG seq; int32_t x, y, w, h; uint32_t tick; uint32_t stride; uint32_t reserved[8]; };
static YDeskLiveHead const* g_ydLive = nullptr;
static YDeskLiveHead const* YDeskLiveMap() {
    if (g_ydLive) return g_ydLive;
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
static LONG g_ydLiveSeen = 0, g_ydLiveLast = -1;
static bool g_ydLivePolling = false;  // (one poll per opening: ApplyBeacon runs more than once)
static ULONGLONG g_ydLiveFrom = 0, g_ydLiveFirst = 0;
static double g_ydLiveCost = 0, g_ydLiveWorst = 0;
static winrt::com_ptr<ID2D1Bitmap1> g_ydLiveBitmap;
static void YDeskLiveApply(YDeskLiveHead const* live, LONG seq) {
    auto& s = State();
    if (!s.gpu || !s.wallpaper || !s.shown || live->w < 16 || live->h < 16 || live->w > 1024 || live->h > 2160) return;
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    // Light or dark, how much the glass dims: read from what is under the panel now, as every YDesk surface does, every ~0.3 s
    // (the picture's pixels become what ReadBackdrop and the colour reading analyse, then the look is solved again).
    static ULONGLONG lastLook = 0;
    if (GetTickCount64() - lastLook >= 300) {
        lastLook = GetTickCount64();
        std::vector<uint8_t> pixels(static_cast<size_t>(live->w) * live->h * 4);
        for (int y = 0; y < live->h; ++y)
            memcpy(pixels.data() + static_cast<size_t>(y) * live->w * 4, reinterpret_cast<uint8_t const*>(live + 1) + static_cast<size_t>(y) * live->stride, static_cast<size_t>(live->w) * 4);
        if (live->seq == seq) {
            ydesk::g_snapPixels = std::move(pixels);
            ydesk::g_snapHead.x = live->x;
            ydesk::g_snapHead.y = live->y;
            ydesk::g_snapHead.w = live->w;
            ydesk::g_snapHead.h = live->h;
            Relook();
        }
    }
    // Quick Settings refracts its own live captures: the picture is only read there.
    if (g_target != Target::ShellExperienceHost) {
        if (!g_ydLiveSeen++) g_ydLiveFirst = GetTickCount64();
        return;
    }
    // (made from the pixels each time, as the still is: a bitmap made empty and filled with CopyFromMemory showed black)
    g_ydLiveBitmap = nullptr;
    auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    HRESULT made = s.gpu->Dc()->CreateBitmap({static_cast<UINT32>(live->w), static_cast<UINT32>(live->h)}, live + 1, live->stride, &props, g_ydLiveBitmap.put());
    if (g_ydLiveSeen == 0) {
        auto const* px = reinterpret_cast<uint8_t const*>(live + 1) + static_cast<size_t>(live->h / 2) * live->stride + static_cast<size_t>(live->w - 30) * 4;
        ydesk::Log(L"YDesk: live backdrop: picture %ld seq %ld %dx%d at %d,%d, bitmap %08X, pixel BGR %u,%u,%u", g_ydLiveSeen, seq, live->w, live->h, live->x, live->y, made, px[0], px[1], px[2]);
    }
    if (FAILED(made)) return;
    if (live->seq != seq) return;  // (written over while copied: the next one)
    s.wallpaper->UseStill(g_ydLiveBitmap, POINT{live->x, live->y});
    QueryPerformanceCounter(&b);
    double ms = 1000.0 * (b.QuadPart - a.QuadPart) / f.QuadPart;
    g_ydLiveCost += ms;
    g_ydLiveWorst = std::max(g_ydLiveWorst, ms);
    if (!g_ydLiveSeen++) g_ydLiveFirst = GetTickCount64();
}
static void YDeskLivePoll() {
    auto* live = YDeskLiveMap();
    if (!live) return;
    if (!t_state || !t_state->shown) {
        g_ydLivePolling = false;
        ydesk::Log(L"YDesk: live backdrop: %ld picture(s) in %llu ms of opening, first after %lld ms, %.1f ms each (worst %.1f)", g_ydLiveSeen,
                   GetTickCount64() - g_ydLiveFrom, g_ydLiveFirst ? static_cast<long long>(g_ydLiveFirst - g_ydLiveFrom) : -1LL,
                   g_ydLiveSeen ? g_ydLiveCost / g_ydLiveSeen : 0.0, g_ydLiveWorst);
        return;
    }
    LONG seq = live->seq;
    if (!(seq & 1) && seq != g_ydLiveLast) {
        bool fresh = g_ydLiveLast != -1 || static_cast<LONG>(GetTickCount() - live->tick) < 200;  // (an old picture from a past opening is not used)
        g_ydLiveLast = seq;
        if (fresh) YDeskLiveApply(live, seq);
    }
    Later(YDeskLivePoll);
}
static void YDeskLiveProbeStart() {
    if (!YDeskLiveMap() || g_ydLivePolling) return;
    g_ydLivePolling = true;
    g_ydLiveSeen = 0;
    g_ydLiveLast = -1;
    g_ydLiveFirst = 0;
    g_ydLiveCost = g_ydLiveWorst = 0;
    g_ydLiveFrom = GetTickCount64();
    Later(YDeskLivePoll);
}
