// Shared window-property protocol between ydesk-pt-tap.dll (inside WinUI 3 PowerToys / Command Palette
// processes) and PtGlassHost (inside ydesk.exe, rendering YDesk Start-menu LiquidGlass behind each card).
#pragma once

#include <windows.h>
#include <array>
#include <cstdint>

namespace ydesk::pt_glass {

inline constexpr wchar_t kReceiverClass[] = L"YDesk.PtGlass.Receiver";
inline constexpr UINT kUpdateMessage = WM_APP + 77;  // wParam: 1 = updated, 0 = hidden/cleared; lParam: HWND
inline HWND FindReceiver() { return FindWindowExW(HWND_MESSAGE, nullptr, kReceiverClass, nullptr); }

inline constexpr wchar_t kPropSeq[] = L"YDesk.PtGlass.Seq";
inline constexpr wchar_t kPropCount[] = L"YDesk.PtGlass.Count";
inline constexpr wchar_t kPropWinSize[] = L"YDesk.PtGlass.WinSize";

inline constexpr size_t kMaxCards = 4;

struct CardSpec {
    RECT rect{};         // relative to GetWindowRect(hwnd) top-left, in physical pixels
    float radiusDip = 24.0f;
};

struct WindowLayout {
    UINT_PTR seq = 0;
    SIZE winSize{};
    size_t count = 0;
    std::array<CardSpec, kMaxCards> cards{};
};

inline HANDLE PackPair(int32_t a, int32_t b) {
    uint64_t u = (static_cast<uint64_t>(static_cast<uint32_t>(a)) & 0xFFFFFFFFull) |
                 (static_cast<uint64_t>(static_cast<uint32_t>(b)) << 32);
    return reinterpret_cast<HANDLE>(static_cast< uintptr_t >(u));
}

inline void UnpackPair(HANDLE h, int32_t& a, int32_t& b) {
    uint64_t u = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(h));
    a = static_cast<int32_t>(u & 0xFFFFFFFFu);
    b = static_cast<int32_t>((u >> 32) & 0xFFFFFFFFu);
}

inline void Publish(HWND hwnd, WindowLayout const& layout) {
    if (!hwnd || !IsWindow(hwnd)) return;
    static constexpr wchar_t const* kLt[kMaxCards] = {
        L"YDesk.PtGlass.C0.LT", L"YDesk.PtGlass.C1.LT", L"YDesk.PtGlass.C2.LT", L"YDesk.PtGlass.C3.LT"};
    static constexpr wchar_t const* kRb[kMaxCards] = {
        L"YDesk.PtGlass.C0.RB", L"YDesk.PtGlass.C1.RB", L"YDesk.PtGlass.C2.RB", L"YDesk.PtGlass.C3.RB"};
    static constexpr wchar_t const* kRad[kMaxCards] = {
        L"YDesk.PtGlass.C0.Rad", L"YDesk.PtGlass.C1.Rad", L"YDesk.PtGlass.C2.Rad", L"YDesk.PtGlass.C3.Rad"};

    size_t n = layout.count < kMaxCards ? layout.count : kMaxCards;
    for (size_t i = 0; i < n; ++i) {
        SetPropW(hwnd, kLt[i], PackPair(layout.cards[i].rect.left, layout.cards[i].rect.top));
        SetPropW(hwnd, kRb[i], PackPair(layout.cards[i].rect.right, layout.cards[i].rect.bottom));
        int32_t tenths = static_cast<int32_t>(layout.cards[i].radiusDip * 10.0f + 0.5f);
        SetPropW(hwnd, kRad[i], reinterpret_cast<HANDLE>(static_cast<uintptr_t>(tenths)));
    }
    SetPropW(hwnd, kPropWinSize, PackPair(layout.winSize.cx, layout.winSize.cy));
    SetPropW(hwnd, kPropCount, reinterpret_cast<HANDLE>(static_cast<uintptr_t>(n)));
    SetPropW(hwnd, kPropSeq, reinterpret_cast<HANDLE>(layout.seq ? layout.seq : 1));

    if (HWND receiver = FindReceiver()) {
        PostMessageW(receiver, kUpdateMessage, 1, reinterpret_cast<LPARAM>(hwnd));
    }
}

inline void Clear(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;
    RemovePropW(hwnd, kPropSeq);
    RemovePropW(hwnd, kPropCount);
    RemovePropW(hwnd, kPropWinSize);
    if (HWND receiver = FindReceiver()) {
        PostMessageW(receiver, kUpdateMessage, 0, reinterpret_cast<LPARAM>(hwnd));
    }
}

inline WindowLayout Read(HWND hwnd) {
    WindowLayout out{};
    if (!hwnd || !IsWindow(hwnd)) return out;
    out.seq = reinterpret_cast<UINT_PTR>(GetPropW(hwnd, kPropSeq));
    if (!out.seq) return {};
    out.count = reinterpret_cast<size_t>(GetPropW(hwnd, kPropCount));
    if (out.count == 0 || out.count > kMaxCards) return {};
    int32_t w = 0, h = 0;
    UnpackPair(GetPropW(hwnd, kPropWinSize), w, h);
    out.winSize = {w, h};

    static constexpr wchar_t const* kLt[kMaxCards] = {
        L"YDesk.PtGlass.C0.LT", L"YDesk.PtGlass.C1.LT", L"YDesk.PtGlass.C2.LT", L"YDesk.PtGlass.C3.LT"};
    static constexpr wchar_t const* kRb[kMaxCards] = {
        L"YDesk.PtGlass.C0.RB", L"YDesk.PtGlass.C1.RB", L"YDesk.PtGlass.C2.RB", L"YDesk.PtGlass.C3.RB"};
    static constexpr wchar_t const* kRad[kMaxCards] = {
        L"YDesk.PtGlass.C0.Rad", L"YDesk.PtGlass.C1.Rad", L"YDesk.PtGlass.C2.Rad", L"YDesk.PtGlass.C3.Rad"};

    for (size_t i = 0; i < out.count; ++i) {
        int32_t l = 0, t = 0, r = 0, b = 0;
        UnpackPair(GetPropW(hwnd, kLt[i]), l, t);
        UnpackPair(GetPropW(hwnd, kRb[i]), r, b);
        int32_t tenths = static_cast<int32_t>(reinterpret_cast<uintptr_t>(GetPropW(hwnd, kRad[i])));
        out.cards[i].rect = {l, t, r, b};
        out.cards[i].radiusDip = tenths > 0 ? tenths / 10.0f : 24.0f;
    }
    return out;
}

}  // namespace ydesk::pt_glass
