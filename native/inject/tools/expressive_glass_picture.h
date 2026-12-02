#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>

namespace ydesk::pinyin {

// A cleared capture surface is nearly uniform black. Sample the panel area
// itself, since valid pixels outside it can hide a failed window capture.
inline bool ExpressiveBackdropHasDetail(uint8_t const* pixels, RECT const& picture, RECT const& panel, std::size_t stride) {
    auto width = picture.right - picture.left;
    auto height = picture.bottom - picture.top;
    if (!pixels || width <= 0 || height <= 0 || stride < static_cast<std::size_t>(width) * 4 ||
        panel.left < picture.left || panel.top < picture.top ||
        panel.right > picture.right || panel.bottom > picture.bottom ||
        panel.left >= panel.right || panel.top >= panel.bottom) return false;
    constexpr int grid = 16;
    constexpr int minimumLight = grid * grid - grid * grid * 98 / 100 + 1;
    int light = 0;
    for (int y = 0; y < grid; ++y) {
        auto row = panel.top - picture.top + (panel.bottom - panel.top) * (2 * y + 1) / (2 * grid);
        for (int x = 0; x < grid; ++x) {
            auto column = panel.left - picture.left + (panel.right - panel.left) * (2 * x + 1) / (2 * grid);
            auto pixel = pixels + static_cast<std::size_t>(row) * stride + static_cast<std::size_t>(column) * 4;
            if ((pixel[0] > 14 || pixel[1] > 14 || pixel[2] > 14) && ++light >= minimumLight) return true;
        }
    }
    return false;
}

inline bool ExpressiveBackdropHasDetail(uint8_t const* pixels, RECT const& picture, RECT const& panel) {
    return ExpressiveBackdropHasDetail(pixels, picture, panel, static_cast<std::size_t>(picture.right - picture.left) * 4);
}

}  // namespace ydesk::pinyin
