#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>

namespace ydesk::pinyin {

// A cleared capture surface is nearly uniform black. Sample the panel area
// itself, since valid pixels outside it can hide a failed window capture.
inline bool ExpressiveBackdropHasDetail(uint8_t const* pixels, RECT const& picture, RECT const& panel) {
    auto width = picture.right - picture.left;
    auto height = picture.bottom - picture.top;
    if (!pixels || width <= 0 || height <= 0 || panel.left < picture.left || panel.top < picture.top ||
        panel.right > picture.right || panel.bottom > picture.bottom ||
        panel.left >= panel.right || panel.top >= panel.bottom) return false;
    constexpr int grid = 16;
    int dark = 0;
    for (int y = 0; y < grid; ++y) {
        auto row = panel.top - picture.top + (panel.bottom - panel.top) * (2 * y + 1) / (2 * grid);
        for (int x = 0; x < grid; ++x) {
            auto column = panel.left - picture.left + (panel.right - panel.left) * (2 * x + 1) / (2 * grid);
            auto pixel = pixels + (static_cast<std::size_t>(row) * width + column) * 4;
            if (pixel[0] <= 14 && pixel[1] <= 14 && pixel[2] <= 14) ++dark;
        }
    }
    return dark < grid * grid * 98 / 100;
}

}  // namespace ydesk::pinyin
