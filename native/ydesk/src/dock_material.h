#pragma once

#include "launchpad_material.h"
#include "liquid_glass.h"

namespace ydesk {

// The original jelly shelf, with no exterior dark shadow beneath hover motion.
// Keep this separate from caption material, whose halo supplies text contrast.
// [glass] jelly_volume=1 (OFF by default, to try): a thicker-looking jelly: the bend reaches
// deeper, the rim light and the light caught in the bent band are stronger, colours a little
// livelier. All are existing parameters of the field engine (no extra shader work). Its
// effect could not be judged against the animated wallpaper (every frame differs), so it is
// opt-in until it is looked at in the material lab with a still picture.
inline bool JellyVolume() {
    static bool const on = GetPrivateProfileIntW(L"glass", L"jelly_volume", 0, SettingsPath().c_str()) != 0;
    return on;
}

inline LiquidStyle DockShelfStyle() {
    if (VolumetricJelly()) {
        // 果冻玻璃 · 立体 (Settings > Material): the panel glass for the shelf too, still with no shadow beneath it.
        LiquidStyle style = ReadablePanelStyle(LiquidStyle{}.radius);
        style.shadowOpacity = 0;
        style.shadowOffset = 0;
        return style;
    }
    LiquidStyle style{};
    style.lens = 1.4f;
    style.shadowOpacity = 0;
    style.shadowOffset = 0;
    // Tone down only near-white background highlights. Leave the middle
    // tones and the glass's own rim light at their original levels.
    style.highlightKnee = 0.73f;
    style.highlightSlope = 0.32f;
    if (JellyVolume()) {
        style.depth = 13.5f;       // under bezel / 2 (14): the edge still never folds
        style.lightBand = 7;       // the rim light reaches further in
        style.rimGlow = 0.20f;     // light caught in the bent band: reads as thickness on any background
        style.specular = 0.40f;
        style.saturation = 1.22f;
        style.caustic = 1.45f;
    }
    return style;
}

}  // namespace ydesk
