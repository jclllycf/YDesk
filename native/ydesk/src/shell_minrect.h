#pragma once
#include <windows.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>

namespace ydesk {

enum class ShellMinRectEncoding { Rect32, Points16 };
struct ShellMinRect {
    RECT rect;
    ShellMinRectEncoding encoding;
};

// RegisterShellHookWindow's GETMINRECT transport on the tested Windows 11
// build is HWND followed by four signed SHORT coordinates, despite the SDK's
// SHELLHOOKINFO.rc declaration. The actual R14 incoming bytes decode to
// (1346,-70,1412,2), not the LONG interpretation (-4586174,132484,0,0).
// Detect using desktop bounds, not a Windows version assumption. Read only
// eight bytes for the compact form; never overwrite its following memory.
inline bool ShellMinRectPointNearDesktop(LONG x, LONG y, RECT desktop) {
    constexpr int64_t margin = 512; // Includes hidden taskbars just off screen.
    return x >= int64_t(desktop.left) - margin && x <= int64_t(desktop.right) + margin &&
           y >= int64_t(desktop.top) - margin && y <= int64_t(desktop.bottom) + margin;
}

inline bool ShellMinRectNearDesktop(RECT r, RECT desktop) {
    return r.right >= r.left && r.bottom > r.top &&
           ShellMinRectPointNearDesktop(r.left, r.top, desktop) &&
           ShellMinRectPointNearDesktop(r.right, r.bottom, desktop);
}

inline std::optional<ShellMinRect> ReadShellMinRect(void const* data, RECT desktop) {
    if (!data || desktop.right <= desktop.left || desktop.bottom <= desktop.top) return std::nullopt;
    std::array<SHORT, 4> shortRect{};
    std::array<LONG, 2> origin{};
    std::memcpy(shortRect.data(), data, sizeof(shortRect));
    std::memcpy(origin.data(), data, sizeof(origin));
    // An unfilled compact packet has no tail to inspect. Leave a native
    // rectangle at (0,0) to the shell too, rather than guessing its format.
    if (origin[0] == 0 && origin[1] == 0) return std::nullopt;
    RECT packed{shortRect[0], shortRect[1], shortRect[2], shortRect[3]};
    bool compact = ShellMinRectNearDesktop(packed, desktop);
    bool native = ShellMinRectPointNearDesktop(origin[0], origin[1], desktop);
    // An ambiguous packet is left to Windows; guessing could invert the path.
    if (compact && !native) return ShellMinRect{packed, ShellMinRectEncoding::Points16};
    if (!compact && native) {
        RECT full{};
        SIZE_T copied{};
        if (!ReadProcessMemory(GetCurrentProcess(), data, &full, sizeof(full), &copied) || copied != sizeof(full))
            return std::nullopt;
        if (ShellMinRectNearDesktop(full, desktop)) return ShellMinRect{full, ShellMinRectEncoding::Rect32};
    }
    return std::nullopt;
}

inline bool WriteShellMinRect(void* data, ShellMinRectEncoding encoding, RECT target) {
    if (!data || target.right <= target.left || target.bottom <= target.top) return false;
    if (encoding == ShellMinRectEncoding::Points16) {
        std::array<LONG, 4> coords{target.left, target.top, target.right, target.bottom};
        std::array<SHORT, 4> packed{};
        for (size_t i = 0; i < coords.size(); ++i) {
            if (coords[i] < std::numeric_limits<SHORT>::min() || coords[i] > std::numeric_limits<SHORT>::max()) return false;
            packed[i] = static_cast<SHORT>(coords[i]);
        }
        std::memcpy(data, packed.data(), sizeof(packed));
    } else {
        std::memcpy(data, &target, sizeof(target));
    }
    return true;
}

} // namespace ydesk
