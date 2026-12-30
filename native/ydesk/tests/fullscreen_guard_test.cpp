// Synthetic window identities and geometry only. No foreground or input changes.
#include "../src/fullscreen_guard.h"
#include <cassert>
#include <cstdio>

namespace ydesk {
struct FullscreenGuardTest {
    static void Run() {
        RECT screen{0, 0, 2560, 1600};
        auto covers = FullscreenGuard::Covers;
        assert(covers({0, 0, 2562, 1600}, screen, 0x96000000, 0x00240010));
        assert(covers(screen, screen, WS_POPUP, WS_EX_APPWINDOW | WS_EX_TOPMOST));
        assert(covers({-1919, -99, -2, 978}, {-1920, -100, 0, 980}, WS_POPUP, 0));
        assert(!covers({0, 42, 2560, 1509}, screen, WS_POPUP, WS_EX_TOPMOST));
        assert(!covers(screen, screen, WS_OVERLAPPEDWINDOW, WS_EX_APPWINDOW));
        assert(!covers(screen, screen, WS_POPUP, WS_EX_LAYERED | WS_EX_TOPMOST));
        assert(!covers(screen, screen, WS_POPUP, WS_EX_TRANSPARENT));
        assert(!covers(screen, screen, WS_POPUP, WS_EX_NOACTIVATE));
        puts("PASS game bounds, topmost, negative monitor, work area and capture overlays");

        FullscreenGuard guard;
        auto game = reinterpret_cast<HWND>(100);
        auto app = reinterpret_cast<HWND>(200);
        ULONGLONG now = 0xfffffff0ULL;
        assert(!guard.Update(app, 1, 2, false, false, now));
        for (int i = 0; i < 10000; ++i) {
            assert(guard.Update(game, 3, 4, true, false, ++now));
            assert(guard.Update(nullptr, 0, 0, false, true, now += 1000));
            assert(guard.Update(app, 1, 2, false, true, now += 60000));
            assert(!guard.Pending());
            assert(guard.Update(game, 3, 4, false, false, ++now));
            assert(guard.Pending());
            assert(guard.Update(game, 3, 4, true, false, now += 190));
            assert(!guard.Pending());
        }
        assert(guard.Update(app, 1, 2, false, false, ++now));
        assert(guard.Update(app, 1, 2, false, false, now + 199));
        assert(!guard.Update(app, 1, 2, false, false, now + 200));
        assert(!guard.Pending() && !guard.m_window);
        puts("PASS 10000 transient focus changes, mode switches and bounded exit to another app");
    }
};
}

int wmain() {
    ydesk::FullscreenGuardTest::Run();
    return 0;
}
