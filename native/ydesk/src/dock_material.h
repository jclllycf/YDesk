#pragma once

#include "liquid_glass.h"

namespace ydesk {

// The original jelly shelf, with no exterior dark shadow beneath hover motion.
// Keep this separate from caption material, whose halo supplies text contrast.
inline LiquidStyle DockShelfStyle() {
    LiquidStyle style{};
    style.lens = 1.4f;
    style.shadowOpacity = 0;
    style.shadowOffset = 0;
    return style;
}

}  // namespace ydesk
