#pragma once

#include <cmath>

namespace ydesk {

// Launching an app that is not running gets two slow, complete hops. Existing
// window activation, switching, minimization and restore must not start this.
// These are logical pixels; the Dock applies DPI and its compact scale once.
// Callers omit the motion when Windows' reduced-motion preference is enabled.
inline constexpr float DockLaunchBounceDurationSeconds = 1.50f;

// The caller supplies its pre-launch running/pending state and actual launch
// result. A second click during startup must not reset the two-hop sequence.
inline bool ShouldStartDockLaunchBounce(bool launchSucceeded, bool wasRunning,
                                        bool launchPending, bool motionAllowed) {
    return launchSucceeded && !wasRunning && !launchPending && motionAllowed;
}

inline float DockLaunchBounceLift(float seconds) {
    if (!std::isfinite(seconds) || seconds <= 0 || seconds >= DockLaunchBounceDurationSeconds) return 0;
    constexpr float firstDuration = 0.78f;
    constexpr float pi = 3.14159265358979323846f;
    const bool first = seconds < firstDuration;
    const float phase = first ? seconds / firstDuration
                              : (seconds - firstDuration) / (DockLaunchBounceDurationSeconds - firstDuration);
    // Squared sine has zero speed at take-off, landing and the second hop's
    // start, avoiding the hard velocity reversal of the old abs(sin) bounce.
    const float height = first ? 16.0f : 12.5f;
    const float wave = std::sin(pi * phase);
    return height * wave * wave;
}

struct DockMotionRect {
    float left = 0, top = 0, right = 0, bottom = 0;
};

struct DockMotionTransform {
    float screenLeft = 0, screenTop = 0;
    float centerX = 0, centerY = 0;
    float scale = 1, dropY = 0;
};

// A native window must animate to the resting icon, not chase its hover or
// launch animation. centerX/baselineY/iconSize are layout coordinates before
// magnification and bounce; transform supplies the current compact shelf view.
inline DockMotionRect DockRestingIconRect(float centerX, float baselineY, float iconSize,
                                         DockMotionTransform const& transform) {
    const float scale = transform.scale;
    const auto x = [&](float value) {
        return transform.screenLeft + transform.centerX + (value - transform.centerX) * scale;
    };
    const auto y = [&](float value) {
        return transform.screenTop + transform.centerY + (value - transform.centerY) * scale + transform.dropY;
    };
    return {x(centerX - iconSize / 2), y(baselineY - iconSize),
            x(centerX + iconSize / 2), y(baselineY)};
}

}  // namespace ydesk
