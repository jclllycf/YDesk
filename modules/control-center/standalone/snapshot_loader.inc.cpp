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
    wchar_t temp[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temp)) return nullptr;
    std::wstring path = std::wstring(temp) + L"ydesk-live.raw";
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
static LONG g_ydLiveSeen = 0, g_ydLiveLast = -1;
static bool g_ydLivePolling = false;  // (one poll per opening: ApplyBeacon runs more than once)
static ULONGLONG g_ydLiveFrom = 0;
static void YDeskLivePoll() {
    auto* live = YDeskLiveMap();
    if (!live) return;
    if (!t_state || !t_state->shown) {
        g_ydLivePolling = false;
        ydesk::Log(L"YDesk: live feed: %ld update(s) seen in %llu ms of opening (seq now %ld)", g_ydLiveSeen, GetTickCount64() - g_ydLiveFrom, live->seq);
        return;
    }
    LONG seq = live->seq;
    if (!(seq & 1) && seq != g_ydLiveLast) { if (g_ydLiveLast != -1) g_ydLiveSeen++; g_ydLiveLast = seq; }
    Later(YDeskLivePoll);
}
static void YDeskLiveProbeStart() {
    if (!YDeskLiveMap() || g_ydLivePolling) return;
    g_ydLivePolling = true;
    g_ydLiveSeen = 0;
    g_ydLiveLast = -1;
    g_ydLiveFrom = GetTickCount64();
    Later(YDeskLivePoll);
}
