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
