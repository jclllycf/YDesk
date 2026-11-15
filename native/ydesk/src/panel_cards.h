// Finds Windows' cards in a captured frame of a panel window (native_panel_skin.h). Pure, so it is
// tested on its own (tests/panel_cards_test.cpp).
#pragma once

#include <windows.h>

#include <algorithm>
#include <vector>

namespace ydesk {

// Windows' cards in one captured frame of a panel's window (BGRA, premultiplied; window px):
// runs of rows in which at least 2/5 of the pixels are not fully transparent (a gap of more than
// 3 clear rows ends a card), each with the left and right edge of its middle half (away from the
// rounded corners). Runs under 24 rows are not cards.
inline std::vector<RECT> FindCards(BYTE const* bgra, UINT pitch, int w, int h, BYTE minAlpha = 2) {
    std::vector<RECT> cards;
    if (!bgra || w <= 0 || h <= 0) return cards;
    int need = std::max(8, w * 2 / 5), top = -1, last = -1;
    auto close = [&] {
        if (top < 0) return;
        int bottom = last + 1;
        if (bottom - top >= 24) {
            int left = w, right = 0, y0 = top + (bottom - top) / 4, y1 = bottom - (bottom - top) / 4;
            for (int y = y0; y < y1; y += 2) {
                BYTE const* row = bgra + static_cast<size_t>(y) * pitch;
                int l = 0, r = w - 1;
                while (l < w && row[l * 4 + 3] < minAlpha) l++;
                while (r > l && row[r * 4 + 3] < minAlpha) r--;
                if (l < r) {
                    left = std::min(left, l);
                    right = std::max(right, r + 1);
                }
            }
            if (right > left) cards.push_back({left, top, right, bottom});
        }
        top = -1;
    };
    for (int y = 0; y < h; y++) {
        BYTE const* row = bgra + static_cast<size_t>(y) * pitch;
        int n = 0;
        for (int x = 0; x < w; x++) n += row[x * 4 + 3] >= minAlpha;
        if (n >= need) {
            if (top < 0) top = y;
            last = y;
        } else if (top >= 0 && y - last > 3) {
            close();
        }
    }
    close();
    return cards;
}

}  // namespace ydesk
