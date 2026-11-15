// FindCards (src/panel_cards.h) on synthetic frames shaped like Windows' Quick Settings window
// (576x1509 px at 150%: a media card over the main card, rounded 36 px), as the styler leaves
// them: background alpha 3/255, content (text, tiles) opaque, a faint alpha-1 fringe outside.
#include "../src/panel_cards.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
constexpr int W = 576, H = 1509;
struct Frame {
    std::vector<BYTE> px = std::vector<BYTE>(static_cast<size_t>(W) * H * 4, 0);
    void Set(int x, int y, BYTE a) {
        if (x >= 0 && y >= 0 && x < W && y < H) px[(static_cast<size_t>(y) * W + x) * 4 + 3] = std::max(px[(static_cast<size_t>(y) * W + x) * 4 + 3], a);
    }
    void Card(RECT r, int radius, BYTE a) {
        for (int y = r.top; y < r.bottom; y++)
            for (int x = r.left; x < r.right; x++) {
                int cx = std::clamp(x, static_cast<int>(r.left) + radius, static_cast<int>(r.right) - radius - 1);
                int cy = std::clamp(y, static_cast<int>(r.top) + radius, static_cast<int>(r.bottom) - radius - 1);
                if (std::hypot(x - cx, y - cy) <= radius) Set(x, y, a);
            }
    }
};
bool Near(RECT a, RECT b, int tolerance = 1) {
    return std::abs(a.left - b.left) <= tolerance && std::abs(a.top - b.top) <= tolerance && std::abs(a.right - b.right) <= tolerance &&
           std::abs(a.bottom - b.bottom) <= tolerance;
}
}  // namespace

int wmain() {
    RECT media{18, 625, 557, 890}, main{18, 910, 557, 1490};
    {
        Frame f;
        f.Card({media.left - 6, media.top - 6, media.right + 6, media.bottom + 6}, 42, 1);  // a faint fringe: not the card
        f.Card({main.left - 6, main.top - 6, main.right + 6, main.bottom + 6}, 42, 1);
        f.Card(media, 36, 3);
        f.Card(main, 36, 3);
        for (int y = 960; y < 1010; y++)
            for (int x = 50; x < 200; x++) f.Set(x, y, 255);  // a tile
        auto cards = ydesk::FindCards(f.px.data(), W * 4, W, H);
        assert(cards.size() == 2);
        assert(Near(cards[0], media) && Near(cards[1], main));
    }
    {
        // Opaque cards (no styler yet) are found the same way.
        Frame f;
        f.Card(main, 12, 255);
        auto cards = ydesk::FindCards(f.px.data(), W * 4, W, H);
        assert(cards.size() == 1 && Near(cards[0], main));
    }
    {
        // Mid slide-in: the card cut by the window's bottom edge, and a sub-page making it taller.
        Frame f;
        RECT sliding{18, 1300, 557, 1509};
        f.Card({18, 1300, 557, 1600}, 36, 3);
        auto cards = ydesk::FindCards(f.px.data(), W * 4, W, H);
        assert(cards.size() == 1 && Near(cards[0], sliding));
    }
    {
        // Nothing (an empty or closing window), and a small stray (a tooltip) that is no card.
        Frame f;
        assert(ydesk::FindCards(f.px.data(), W * 4, W, H).empty());
        f.Card({200, 100, 300, 120}, 4, 255);
        assert(ydesk::FindCards(f.px.data(), W * 4, W, H).empty());
        assert(ydesk::FindCards(nullptr, 0, 0, 0).empty());
    }
    std::puts("PASS: two styled cards with fringe, opaque card, card cut by the edge, empty and stray");
}
