// Critically damped springs: every YDesk animation re-aims smoothly when its
// target changes mid-flight, and never wobbles.
#pragma once

#include <algorithm>
#include <cmath>

namespace ydesk {

struct Spring {
    float value = 0, velocity = 0, target = 0;
    void Step(float dt, float stiffness) {
        float damping = 2.0f * std::sqrt(stiffness);
        while (dt > 0) {
            float h = std::min(dt, 1.0f / 240.0f);
            velocity += ((target - value) * stiffness - velocity * damping) * h;
            value += velocity * h;
            dt -= h;
        }
    }
    bool Settled() const { return std::fabs(target - value) < 0.001f && std::fabs(velocity) < 0.001f; }
    void Snap() { value = target; velocity = 0; }
};

}  // namespace ydesk
