#pragma once
#include <algorithm>
struct YSearchPosition { bool valid; int x, y; };
// All coordinates are physical screen pixels, including negative monitor origins.
inline YSearchPosition YSearchPlace(int left, int top, int right, int bottom,
                                  int dockTop, int width, int height, int dpi) {
    if (dpi <= 0 || width < 320 * dpi / 96 || height < 240 * dpi / 96 ||
        width > right - left || height > bottom - top || dockTop <= top || dockTop > bottom + 200) return {};
    // The Search window already includes an outer inset. Match Start's own
    // lower inset without resizing its content or breaking IME coordinates.
    return {true, left + (right - left - width) / 2,
            std::clamp(dockTop - height, top, bottom - height)};
}
