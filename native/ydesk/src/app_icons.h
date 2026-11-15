// Shared icon pipeline for Dock, Start and Apps. Never add a plate to a legacy icon.
#pragma once
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <winrt/base.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include "icon_sources.h"
#include "strings.h"
namespace ydesk {
// An icon's pixels (BGRA, top row first), whatever kind of bitmap it came as.
struct IconPixels {
    int width = 0, height = 0;
    std::vector<uint32_t> bgra;
    uint32_t At(int x, int y) const { return bgra[static_cast<size_t>(y) * width + x]; }
};
inline IconPixels ReadIconPixels(HBITMAP bitmap) {
    IconPixels px;
    BITMAP bm{};
    if (!GetObjectW(bitmap, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) return px;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), bm.bmWidth, -bm.bmHeight, 1, 32, BI_RGB};
    px.bgra.resize(static_cast<size_t>(bm.bmWidth) * bm.bmHeight);
    HDC dc = GetDC(nullptr);
    int rows = GetDIBits(dc, bitmap, 0, bm.bmHeight, px.bgra.data(), &info, DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    if (rows != bm.bmHeight) px.bgra.clear();
    else px.width = bm.bmWidth, px.height = bm.bmHeight;
    return px;
}

// Whether a picture fills its square to the corners (a plate of its own):
// such icons are shown as soft squircles, like the rest.
inline bool IsPlatedIcon(HBITMAP bitmap) {
    auto px = ReadIconPixels(bitmap);
    if (px.bgra.empty() || px.width < 4 || px.height < 4) return false;
    int in = std::max(1, px.width / 32), w = px.width, h = px.height;
    auto opaque = [&](int x, int y) { return (px.At(x, y) >> 24) > 200; };
    return opaque(in, in) && opaque(w - 1 - in, in) && opaque(in, h - 1 - in) && opaque(w - 1 - in, h - 1 - in);
}

// Whether a picture already is a tile: its own rounded square (or a square), opaque
// well into all four corners, which a circle, a bare glyph or a free-form logo is not
// (a squircle of radius 0.235 covers the point 12 % in from both edges; a circle does not).
inline bool IsTileIcon(HBITMAP bitmap) {
    auto px = ReadIconPixels(bitmap);
    if (px.bgra.empty() || px.width < 8 || px.height < 8) return false;
    int w = px.width, h = px.height, ax = w * 12 / 100, ay = h * 12 / 100;
    auto opaque = [&](int x, int y) { return (px.At(x, y) >> 24) > 200; };
    return opaque(ax, ay) && opaque(w - 1 - ax, ay) && opaque(ax, h - 1 - ay) && opaque(w - 1 - ax, h - 1 - ay) && opaque(w / 2, h / 2);
}

// Whether the drawn part of a bare glyph is pale (a white logo): white on a white plate is lost.
inline bool IsPaleGlyph(HBITMAP bitmap) {
    auto px = ReadIconPixels(bitmap);
    if (px.bgra.empty()) return false;
    double sum = 0, weight = 0;
    for (uint32_t p : px.bgra) {
        double a = (p >> 24) / 255.0;
        if (a < 0.25) continue;
        sum += a * (0.2126 * ((p >> 16) & 0xFF) + 0.7152 * ((p >> 8) & 0xFF) + 0.0722 * (p & 0xFF)) / 255.0;
        weight += a;
    }
    return weight > 0 && sum / weight > 0.80;
}

// [dock] unify_icons=1 (default): icons that are not already a tile sit on the same soft
// white squircle plate, so the Dock reads as one set. 0 leaves every icon as its app made it.
inline bool DockUnifyIcons() {
    static bool const on = GetPrivateProfileIntW(L"dock", L"unify_icons", 1, SettingsPath().c_str()) != 0;
    return on;
}

// An app with only small icons comes back at jumbo size as its small icon in
// the middle of a frame: either a white plate (near-white, opaque well inside
// the corners) or a hollow square: a faint edge (a translucent dark shadow,
// then a translucent white line, measured: alpha 0x26 and 0x4D), clear inside
// but for the little icon in the centre.
inline bool IsFramedJumbo(HBITMAP bitmap) {
    auto px = ReadIconPixels(bitmap);
    if (px.bgra.empty() || px.width < 8 || px.height < 8) return false;
    int w = px.width, h = px.height;
    auto alpha = [&](int x, int y) { return px.At(x, y) >> 24; };
    auto white = [&](int x, int y) {
        uint32_t p = px.At(x, y);
        return (p >> 24) > 240 && (p & 0xFF) > 232 && ((p >> 8) & 0xFF) > 232 && ((p >> 16) & 0xFF) > 232;
    };
    int a = w / 8, b = w - 1 - w / 8, c = h / 8, d = h - 1 - h / 8;
    if (white(a, c) && white(b, c) && white(a, d) && white(b, d) && white(w / 2, c) && white(a, h / 2)) return true;
    // A faint (never opaque) edge in the outer 1/32, on the top and the left.
    auto faintEdge = [&](bool vertical) {
        uint32_t most = 0;
        for (int i = 0; i < std::max(4, (vertical ? h : w) / 32); i++) most = std::max(most, vertical ? alpha(w / 2, i) : alpha(i, h / 2));
        return most >= 0x10 && most <= 0xA0;
    };
    bool hollow = alpha(w / 4, h / 4) < 40 && alpha(3 * w / 4, h / 4) < 40 && alpha(w / 4, 3 * h / 4) < 40 && alpha(3 * w / 4, 3 * h / 4) < 40;
    return hollow && faintEdge(true) && faintEdge(false);
}

// The icon as the app has it, without the jumbo frame: its small size.
inline HBITMAP LoadSmallShellIcon(std::wstring const& parsingName) {
    winrt::com_ptr<IShellItemImageFactory> factory;
    if (FAILED(SHCreateItemFromParsingName(parsingName.c_str(), nullptr, IID_PPV_ARGS(factory.put())))) return nullptr;
    HBITMAP bitmap = nullptr;
    if (FAILED(factory->GetImage({48, 48}, SIIGBF_ICONONLY, &bitmap))) return nullptr;
    return bitmap;
}


inline HBITMAP LoadUnifiedShellIcon(std::wstring const& parsingName, int size) {
    auto ext=std::filesystem::path(parsingName).extension().wstring();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](wchar_t c){return static_cast<wchar_t>(towlower(c));});
    if(ext==L".lnk") {
        auto source=ResolveShortcutIcon(parsingName);
        if(auto bitmap=LoadNativeIconArtwork(source.path,source.index))return bitmap;
    } else if(ext==L".url") {
        wchar_t path[32768]{};
        GetPrivateProfileStringW(L"InternetShortcut",L"IconFile",L"",path,ARRAYSIZE(path),parsingName.c_str());
        int index=GetPrivateProfileIntW(L"InternetShortcut",L"IconIndex",0,parsingName.c_str());
        if(auto bitmap=LoadNativeIconArtwork(path,index))return bitmap;
    } else if(ext!=L".png") {
        if(auto bitmap=LoadNativeIconArtwork(parsingName))return bitmap;
    }
    winrt::com_ptr<IShellItemImageFactory> factory;
    if (FAILED(SHCreateItemFromParsingName(parsingName.c_str(), nullptr, IID_PPV_ARGS(factory.put())))) return nullptr;
    HBITMAP bitmap = nullptr;
    if (FAILED(factory->GetImage({size, size}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap)))
        return LoadSmallShellIcon(parsingName);
    if (IsFramedJumbo(bitmap)) {
        if (HBITMAP small = LoadSmallShellIcon(parsingName)) {
            DeleteObject(bitmap);
            bitmap = small;
        }
    }
    return bitmap;
}
} // namespace ydesk
