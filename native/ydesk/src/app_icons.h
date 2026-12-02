// Shared icon artwork and appearance for the file stacks, Dock, Start and Apps.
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
inline bool IsPlatedIcon(IconPixels const& px) {
    if (px.bgra.empty() || px.width < 4 || px.height < 4) return false;
    int in = std::max(1, px.width / 32), w = px.width, h = px.height;
    auto opaque = [&](int x, int y) { return (px.At(x, y) >> 24) > 200; };
    return opaque(in, in) && opaque(w - 1 - in, in) && opaque(in, h - 1 - in) && opaque(w - 1 - in, h - 1 - in);
}
inline bool IsPlatedIcon(HBITMAP bitmap) { return IsPlatedIcon(ReadIconPixels(bitmap)); }

// A picture that is a plain square (its corners solid, perhaps with a clear margin around it): where that square is.
// It needs no plate, only its corners rounded.
inline bool SquareTile(IconPixels const& px, RECT& at) {
    if (px.bgra.empty() || px.width < 16 || px.height < 16) return false;
    int x0 = px.width, y0 = px.height, x1 = -1, y1 = -1;
    for (int y = 0; y < px.height; ++y) for (int x = 0; x < px.width; ++x) if ((px.At(x, y) >> 24) > 128) {
        x0 = std::min(x0, x); x1 = std::max(x1, x);
        y0 = std::min(y0, y); y1 = std::max(y1, y);
    }
    int w = x1 - x0 + 1, h = y1 - y0 + 1;
    if (w < px.width * 6 / 10 || h < px.height * 6 / 10 || std::abs(w - h) * 100 > std::max(w, h) * 12) return false;
    // Solid along all four sides close to the corners, which a rounded square or a circle is not. One corner may have
    // something drawn over it, so a short stretch of each side counts rather than one point.
    int in = std::max(1, w / 32), solid = 0, looked = 0;
    for (int corner = 0; corner < 4; ++corner) for (int step = 0; step < 4; ++step) {
        int off = in + step * std::max(1, w / 48);
        int ax = corner & 1 ? x1 - off : x0 + off, ay = corner & 2 ? y1 - in : y0 + in;
        int bx = corner & 1 ? x1 - in : x0 + in, by = corner & 2 ? y1 - off : y0 + off;
        solid += (px.At(ax, ay) >> 24) > 200;
        solid += (px.At(bx, by) >> 24) > 200;
        looked += 2;
    }
    if (solid * 10 < looked * 9 || (px.At((x0 + x1) / 2, (y0 + y1) / 2) >> 24) <= 200) return false;
    at = {x0, y0, x1 + 1, y1 + 1};
    return true;
}

// Where the picture itself is, without the clear margin (and the faint shadow) around it: drawn from there, artwork without
// a plate is as large as the plates are. A tiny picture in a large empty square is not blown up beyond 1.8 times.
inline bool ArtBounds(IconPixels const& px, RECT& at) {
    if (px.bgra.empty() || px.width < 16 || px.height < 16) return false;
    int x0 = px.width, y0 = px.height, x1 = -1, y1 = -1;
    for (int y = 0; y < px.height; ++y) for (int x = 0; x < px.width; ++x) if ((px.At(x, y) >> 24) > 112) {
        x0 = std::min(x0, x); x1 = std::max(x1, x);
        y0 = std::min(y0, y); y1 = std::max(y1, y);
    }
    if (x1 < x0) return false;
    // One pixel more on each side: the soft edge of the picture stays.
    x0 = std::max(0, x0 - 1); y0 = std::max(0, y0 - 1);
    x1 = std::min(px.width - 1, x1 + 1); y1 = std::min(px.height - 1, y1 + 1);
    int longest = std::max(x1 - x0, y1 - y0) + 1, whole = std::max(px.width, px.height);
    if (longest * 18 < whole * 10) {
        int grow = (whole * 10 / 18 - longest) / 2;
        x0 = std::max(0, x0 - grow); y0 = std::max(0, y0 - grow);
        x1 = std::min(px.width - 1, x1 + grow); y1 = std::min(px.height - 1, y1 + grow);
    }
    at = {x0, y0, x1 + 1, y1 + 1};
    return true;
}

// Whether a picture already is a tile: its own rounded square (or a square), opaque
// well into all four corners, which a circle, a bare glyph or a free-form logo is not
// (a squircle of radius 0.235 covers the point 12 % in from both edges; a circle does not).
inline bool IsTileIcon(IconPixels const& px) {
    if (px.bgra.empty() || px.width < 8 || px.height < 8) return false;
    int w = px.width, h = px.height, ax = w * 12 / 100, ay = h * 12 / 100;
    auto opaque = [&](int x, int y) { return (px.At(x, y) >> 24) > 200; };
    return opaque(ax, ay) && opaque(w - 1 - ax, ay) && opaque(ax, h - 1 - ay) && opaque(w - 1 - ax, h - 1 - ay) && opaque(w / 2, h / 2);
}
inline bool IsTileIcon(HBITMAP bitmap) { return IsTileIcon(ReadIconPixels(bitmap)); }

// Whether the drawn part of a bare glyph is pale (a white logo): white on a white plate is lost.
inline bool IsPaleGlyph(IconPixels const& px) {
    if (px.bgra.empty()) return false;
    double sum = 0, weight = 0;
    for (uint32_t p : px.bgra) {
        double a = (p >> 24) / 255.0;
        if (a < 0.25) continue;
        // Win32/WIC icons are stored as premultiplied BGRA.
        sum += (0.2126 * ((p >> 16) & 0xFF) + 0.7152 * ((p >> 8) & 0xFF) + 0.0722 * (p & 0xFF)) / 255.0;
        weight += a;
    }
    return weight > 0 && sum / weight > 0.80;
}
inline bool IsPaleGlyph(HBITMAP bitmap) { return IsPaleGlyph(ReadIconPixels(bitmap)); }

enum class IconPlate { None, Light, Dark };

inline IconPlate ChooseIconPlate(IconPixels const& pixels, std::wstring_view choice) {
    if (pixels.bgra.empty() || choice == L"none" || IsTileIcon(pixels)) return IconPlate::None;
    if (choice == L"light") return IconPlate::Light;
    if (choice == L"dark" || IsPaleGlyph(pixels)) return IconPlate::Dark;
    return IconPlate::Light;
}

// The user's own choice for one app (right click > icon plate) counts whatever its picture looks like; "auto" decides by it.
inline IconPlate ChooseIconPlate(IconPixels const& pixels, std::wstring_view choice, std::wstring_view own) {
    if (own == L"none" || pixels.bgra.empty()) return IconPlate::None;
    if (own == L"light") return IconPlate::Light;
    if (own == L"dark") return IconPlate::Dark;
    return ChooseIconPlate(pixels, choice);
}

inline std::wstring IconPlateChoice(bool dock, std::wstring const& path = SettingsPath()) {
    wchar_t choice[24]{};
    bool on = GetPrivateProfileIntW(L"dock", L"unify_icons", 1, path.c_str()) != 0;
    if (!dock) on = GetPrivateProfileIntW(L"apps", L"icon_frames", on ? 1 : 0, path.c_str()) != 0;
    GetPrivateProfileStringW(dock ? L"dock" : L"apps", L"icon_plate", on ? L"auto" : L"none", choice, ARRAYSIZE(choice), path.c_str());
    return choice;
}

inline bool PreferNativeIconArtwork(std::wstring const& path = SettingsPath()) {
    wchar_t source[16]{};
    GetPrivateProfileStringW(L"icons", L"source", L"auto", source, ARRAYSIZE(source), path.c_str());
    return wcscmp(source, L"shell") != 0;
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

// File types and folders commonly point to a size-rich icon group in a DLL.
// Read that resource before asking the image factory, which may frame a small icon.
inline HBITMAP LoadFileIconArtwork(std::wstring const& parsingName) {
    SHFILEINFOW info{};
    if (!SHGetFileInfoW(parsingName.c_str(), 0, &info, sizeof(info), SHGFI_ICONLOCATION)) return nullptr;
    if (!std::filesystem::path(info.szDisplayName).is_absolute()) return nullptr;
    if (CompareStringOrdinal(info.szDisplayName, -1, parsingName.c_str(), -1, TRUE) == CSTR_EQUAL) return nullptr;
    return LoadNativeIconArtwork(info.szDisplayName, info.iIcon);
}

inline HBITMAP LoadShellIconImage(std::wstring const& parsingName, int size) {
    winrt::com_ptr<IShellItemImageFactory> factory;
    if (FAILED(SHCreateItemFromParsingName(parsingName.c_str(), nullptr, IID_PPV_ARGS(factory.put())))) return nullptr;
    HBITMAP bitmap = nullptr;
    if (SUCCEEDED(factory->GetImage({size, size}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap))) {
        if (!IsFramedJumbo(bitmap)) return bitmap;
        DeleteObject(bitmap);
    }
    return LoadSmallShellIcon(parsingName);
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
    return LoadShellIconImage(parsingName, size);
}
} // namespace ydesk
