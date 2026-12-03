#pragma once

#include <windows.h>

#include <array>
#include <cstdint>

namespace ydesk::shell_glass {

enum class Surface : UINT_PTR { QuickSettings = 1, Notifications = 2, TrayOverflow = 3, PinyinCandidate = 4 };
inline constexpr wchar_t kReceiverClass[] = L"YDeskShellGlass";
inline constexpr wchar_t kPinyinReceiverClass[] = L"YDeskPinyinGlassPreview";
inline constexpr wchar_t kHardwareReceiverClass[] = L"YDeskHardwareOsdGlass";
inline constexpr wchar_t kHardwareMode[] = L"YDesk.HardwareOsdStyle.Mode";
inline constexpr wchar_t kHardwareReady[] = L"YDesk.HardwareOsdStyle.Seen";
inline constexpr wchar_t kNativeVolumeReady[] = L"YDesk.HardwareOsdStyle.VolumeHookReady";
inline constexpr wchar_t kPinyinApplied[] = L"YDesk.PinyinGlass.Applied";
inline constexpr wchar_t kPinyinCandidateOwner[] = L"YDesk.PinyinGlass.CandidateOwner";
inline constexpr wchar_t kPinyinExpressiveFrameView[] = L"YDesk.PinyinGlass.ExpressiveFrameView";
inline constexpr wchar_t kPinyinDictationFrameView[] = L"YDesk.PinyinGlass.DictationFrameView";
inline constexpr wchar_t kSurface[] = L"YDesk.ShellGlass.Surface";
inline constexpr wchar_t kSize[] = L"YDesk.ShellGlass.Size";
inline constexpr wchar_t kSequence[] = L"YDesk.ShellGlass.Sequence";
inline constexpr wchar_t kOwner[] = L"YDesk.ShellGlass.Owner";
inline constexpr wchar_t kPresentedAt[] = L"YDesk.ShellGlass.PresentedAt";
inline constexpr wchar_t kPanelSequence[] = L"YDesk.ShellPanels.Sequence";
inline constexpr wchar_t kPanelSurface[] = L"YDesk.ShellPanels.Surface";
inline constexpr wchar_t kPanelSize[] = L"YDesk.ShellPanels.Size";
inline constexpr wchar_t kPanelOwner[] = L"YDesk.ShellPanels.Owner";
inline constexpr wchar_t kPanelPresentedAt[] = L"YDesk.ShellPanels.PresentedAt";
inline constexpr wchar_t const* kCards[] = {
    L"YDesk.ShellGlass.Card0", L"YDesk.ShellGlass.Card1", L"YDesk.ShellGlass.Card2", L"YDesk.ShellGlass.Card3"
};
inline constexpr wchar_t const* kPanelCards[] = {
    L"YDesk.ShellPanels.Card0", L"YDesk.ShellPanels.Card1", L"YDesk.ShellPanels.Card2", L"YDesk.ShellPanels.Card3"
};

struct Layout {
    Surface surface{};
    SIZE size{};
    UINT_PTR sequence = 0;
    std::array<RECT, std::size(kCards)> cards{};
    size_t count = 0;
};

inline bool SameGeometry(Layout const& a, Layout const& b) {
    if (a.surface != b.surface || a.size.cx != b.size.cx || a.size.cy != b.size.cy || a.count != b.count) return false;
    for (size_t i = 0; i < a.count; ++i)
        if (!EqualRect(&a.cards[i], &b.cards[i])) return false;
    return true;
}

inline bool Valid(Layout const& layout) {
    if ((layout.surface != Surface::QuickSettings && layout.surface != Surface::Notifications &&
         layout.surface != Surface::TrayOverflow && layout.surface != Surface::PinyinCandidate) ||
        !layout.sequence || !layout.count || layout.count > layout.cards.size() ||
        layout.size.cx < 32 || layout.size.cy < 32 || layout.size.cx > 0xfffe || layout.size.cy > 0xfffe) return false;
    if (layout.surface == Surface::PinyinCandidate && layout.count != 1) return false;
    for (size_t i = 0; i < layout.count; ++i) {
        auto const& rect = layout.cards[i];
        if (rect.left < 0 || rect.top < 0 || rect.right > layout.size.cx || rect.bottom > layout.size.cy ||
            rect.right - rect.left < 8 || rect.bottom - rect.top < 8) return false;
    }
    return true;
}

inline UINT_PTR Value(HWND window, wchar_t const* name) {
    return reinterpret_cast<UINT_PTR>(GetPropW(window, name));
}
inline bool Put(HWND window, wchar_t const* name, UINT_PTR value) {
    return SetPropW(window, name, reinterpret_cast<HANDLE>(value)) != FALSE;
}
inline void Clear(HWND window, bool panels = false) {
    RemovePropW(window, panels ? kPanelSequence : kSequence);
    RemovePropW(window, panels ? kPanelSurface : kSurface);
    RemovePropW(window, panels ? kPanelSize : kSize);
    for (auto name : (panels ? kPanelCards : kCards)) RemovePropW(window, name);
}
inline bool Publish(HWND window, Layout const& layout, bool panels = false) {
    static_assert(sizeof(UINT_PTR) == sizeof(uint64_t));
    auto sequenceProperty = panels ? kPanelSequence : kSequence;
    RemovePropW(window, sequenceProperty);
    if (!Valid(layout) || !Put(window, panels ? kPanelSurface : kSurface, static_cast<UINT_PTR>(layout.surface)) ||
        !Put(window, panels ? kPanelSize : kSize, layout.size.cx | (static_cast<UINT_PTR>(layout.size.cy) << 16))) return false;
    auto const& keys = panels ? kPanelCards : kCards;
    for (size_t i = 0; i < layout.cards.size(); ++i) {
        if (i >= layout.count) { RemovePropW(window, keys[i]); continue; }
        auto const& r = layout.cards[i];
        auto value = static_cast<UINT_PTR>(r.left) | (static_cast<UINT_PTR>(r.top) << 16) |
                     (static_cast<UINT_PTR>(r.right) << 32) | (static_cast<UINT_PTR>(r.bottom) << 48);
        if (!Put(window, keys[i], value)) return false;
    }
    return Put(window, sequenceProperty, layout.sequence);
}
inline Layout Read(HWND window, bool panels = false) {
    Layout layout;
    auto sequenceProperty = panels ? kPanelSequence : kSequence;
    layout.sequence = Value(window, sequenceProperty);
    if (!layout.sequence) return {};
    layout.surface = static_cast<Surface>(Value(window, panels ? kPanelSurface : kSurface));
    auto size = Value(window, panels ? kPanelSize : kSize);
    layout.size = {static_cast<LONG>(size & 0xffff), static_cast<LONG>((size >> 16) & 0xffff)};
    for (auto name : (panels ? kPanelCards : kCards)) {
        auto value = Value(window, name);
        if (!value) break;
        layout.cards[layout.count++] = {static_cast<LONG>(value & 0xffff), static_cast<LONG>((value >> 16) & 0xffff),
                                        static_cast<LONG>((value >> 32) & 0xffff), static_cast<LONG>((value >> 48) & 0xffff)};
    }
    return Valid(layout) && Value(window, sequenceProperty) == layout.sequence ? layout : Layout{};
}
inline bool Presented(HWND receiver, HWND owner, UINT_PTR sequence, bool panels = false) {
    if (!receiver || !IsWindowVisible(receiver) || Value(receiver, panels ? kPanelOwner : kOwner) != reinterpret_cast<UINT_PTR>(owner) ||
        Value(receiver, panels ? kPanelSequence : kSequence) != sequence) return false;
    auto at = Value(receiver, panels ? kPanelPresentedAt : kPresentedAt);
    return at && GetTickCount64() - at < 300;
}

}  // namespace ydesk::shell_glass
