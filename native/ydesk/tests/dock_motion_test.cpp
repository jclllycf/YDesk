// Deterministic geometry/motion fixture: no windows, hooks or desktop changes.
#include "../src/dock_motion.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

namespace {
bool Near(float a, float b, float tolerance = 0.001f) { return std::fabs(a - b) <= tolerance; }
void Same(ydesk::DockMotionRect const& a, ydesk::DockMotionRect const& b) {
    assert(Near(a.left, b.left) && Near(a.top, b.top) && Near(a.right, b.right) && Near(a.bottom, b.bottom));
}
}

int wmain() {
    using namespace ydesk;
    assert(StartMotionPane(true, 0) == 0 && StartMotionPane(true, 1) == 1 &&
           StartMotionPane(true, 2) == 3 && StartMotionPane(true, 3) == 2);
    assert(StartMotionPane(false, 0) == 0 && StartMotionPane(false, 1) == 2 &&
           StartMotionPane(false, 2) == 3 && StartMotionPane(false, 3) == 1);
    for (int step = 0; step < 4; ++step) {
        auto glint = StartPaneGlint(step);
        assert(glint.durationMs == 520 && glint.delayMs == 28 * step);
        assert(Near(glint.inwardScale, 0.78f) && Near(glint.outwardScale, 1.07f));
        assert(Near(glint.KeyFrame(0.0f) * glint.TotalMs(), static_cast<float>(glint.delayMs)));
        assert(glint.KeyFrame(0.0f) < glint.KeyFrame(0.32f));
        assert(glint.KeyFrame(0.32f) < glint.KeyFrame(0.72f));
        assert(glint.KeyFrame(0.72f) < glint.KeyFrame(1.0f) && Near(glint.KeyFrame(1.0f), 1.0f));
    }
    puts("PASS Start uses one pulse profile with mirrored pane order");

    assert(ShouldStartDockLaunchBounce(true, false, false, true)); // first window, including apps already resident
    assert(!ShouldStartDockLaunchBounce(true, true, false, true)); // an existing window, including a minimized one
    assert(!ShouldStartDockLaunchBounce(true, false, true, true)); // repeat click while launch is pending
    assert(!ShouldStartDockLaunchBounce(false, false, false, true)); // failed launch
    assert(!ShouldStartDockLaunchBounce(true, false, false, false)); // reduced motion
    puts("PASS first-window launch gate: existing windows, duplicate startup clicks, failures and reduced motion do not bounce");

    assert(DockLaunchBounceDurationSeconds >= 1.3f && DockLaunchBounceDurationSeconds <= 1.6f);
    assert(DockLaunchBounceLift(-1) == 0 && DockLaunchBounceLift(0) == 0);
    assert(DockLaunchBounceLift(DockLaunchBounceDurationSeconds) == 0 && DockLaunchBounceLift(2) == 0);
    assert(DockLaunchBounceLift(std::numeric_limits<float>::infinity()) == 0);
    assert(DockLaunchBounceLift(std::numeric_limits<float>::quiet_NaN()) == 0);
    float firstPeak = 0, secondPeak = 0;
    float previous = 0;
    bool rising = false;
    int completeHops = 0;
    for (int i = 0; i <= 15000; ++i) {
        const float time = i / 10000.0f;
        const float lift = DockLaunchBounceLift(time);
        assert(std::isfinite(lift) && lift >= 0 && lift <= 18);
        if (time < 0.78f) firstPeak = std::max(firstPeak, lift);
        else secondPeak = std::max(secondPeak, lift);
        // Count rising-to-falling turns, ignoring float plateaus at the peaks.
        if (lift > previous + 0.00001f) rising = true;
        else if (lift < previous - 0.00001f && rising) { ++completeHops; rising = false; }
        previous = lift;
    }
    assert(completeHops == 2);
    assert(Near(firstPeak, 16) && Near(secondPeak, 12.5f));
    assert(secondPeak >= firstPeak * 0.7f && secondPeak <= firstPeak * 0.95f);
    assert(DockLaunchBounceLift(0.025f) < 0.5f); // gentle take-off, not a fast click pulse
    assert(DockLaunchBounceLift(0.2f) > 5 && DockLaunchBounceLift(1.0f) > 5);
    // Near-zero velocity at the initial baseline, landing and final baseline.
    constexpr float step = 0.0001f;
    for (float baseline : {0.0f, 0.78f, DockLaunchBounceDurationSeconds}) {
        assert(DockLaunchBounceLift(baseline) < 0.0001f);
        assert(std::fabs(DockLaunchBounceLift(baseline + step) - DockLaunchBounceLift(baseline)) / step < 1);
        assert(std::fabs(DockLaunchBounceLift(baseline) - DockLaunchBounceLift(baseline - step)) / step < 1);
    }
    puts("PASS launch bounce: two slow full hops, second slightly lower, bounded, smooth zero-speed landings");

    DockMotionTransform identity{100, 200, 400, 300, 1, 0};
    Same(DockRestingIconRect(200, 300, 50, identity), {275, 450, 325, 500});
    DockMotionTransform compact{-1920, -240, 960, 800, 0.625f, 12};
    const auto anchor = DockRestingIconRect(800, 720, 80, compact);
    Same(anchor, {-1085, 472, -1035, 522});
    assert(Near(anchor.right - anchor.left, 50) && Near(anchor.bottom - anchor.top, 50));
    // Hover magnification and bounce may move the rendered image, but are not
    // inputs to the minimize destination. Exercise every animation frame.
    for (float hover : {1.0f, 1.25f, 1.62f}) {
        for (int i = 0; i <= 150; ++i) {
            const float imageSize = 80 * hover;
            const float imageTop = 720 - imageSize - DockLaunchBounceLift(i / 100.0f);
            assert(imageSize >= 80 && imageTop <= 640);
            Same(DockRestingIconRect(800, 720, 80, compact), anchor);
        }
    }
    puts("PASS resting anchors use screen origin and compact transform, independent of hover and bounce");
}
