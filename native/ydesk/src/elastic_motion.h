// Elastic ("jelly") motion for glass that opens or changes page, after the
// measured iPhone Control Center media panel (research 2026-11-06: width
// .922 / height 1.080 of the settled panel at 28.505 s, area kept within
// 0.6%, settled ~300 ms later). Two springs share one clock:
//  - `open`, the panel's progress (0 gone .. 1 there), slightly underdamped so
//    the geometry overshoots a little and settles;
//  - `squash`, a deformation a with width x exp(-a) and height x exp(+a)
//    (their product is 1: the area stays the same). It is pushed by how fast
//    `open` moves (taller and narrower while it rushes in) and wobbles back
//    through a little wider and shorter to rest.
// Opacity and anything that must not overshoot use OpenClamped(). Retargeting
// keeps value and velocity (no replay from the first frame), and the step
// is bounded so a stalled frame cannot fling the shape. Reduced motion
// (Windows' "Animation effects" off) skips the wobble entirely.
#pragma once

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace ydesk {

inline bool AnimationsEnabled() {
    BOOL on = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return on != FALSE;
}

// x'' + 2 zeta w x' + w^2 (x - target) = 0, integrated in small semi-implicit steps.
struct DampedSpring {
    float value = 0, velocity = 0, target = 0;
    float omega = 20, zeta = 0.8f;  // natural frequency (rad/s), damping ratio
    void Step(float dt) {
        dt = std::clamp(dt, 0.0f, 0.05f);  // a stalled frame counts as 50 ms at most
        while (dt > 0) {
            float h = std::min(dt, 1.0f / 480.0f);
            float accel = -2 * zeta * omega * velocity - omega * omega * (value - target);
            velocity += accel * h;
            value += velocity * h;
            dt -= h;
        }
    }
    bool Settled(float eps = 0.0015f) const { return std::fabs(value - target) < eps && std::fabs(velocity) < eps * 10; }
    void Snap() {
        value = target;
        velocity = 0;
    }
};

struct ElasticTuning {
    float openOmega = 17, openZeta = 0.74f;     // ~2% overshoot of the geometry, settles in ~0.35 s
    float closeOmega = 26, closeZeta = 1.0f;    // closing: quick, no bounce
    float squashOmega = 24, squashZeta = 0.42f; // the wobble: a couple of soft swings
    float squashGain = 0.008f;                  // deformation per unit of open-velocity (1/s)
    float squashMax = 0.045f;                   // |a| at most (0.045: 0.956 x 1.046)
};

class ElasticMotion {
public:
    explicit ElasticMotion(ElasticTuning const& tuning = {}) : m_t(tuning) {
        m_open.omega = m_t.openOmega;
        m_open.zeta = m_t.openZeta;
        m_squash.omega = m_t.squashOmega;
        m_squash.zeta = m_t.squashZeta;
    }

    void SetTuning(ElasticTuning const& tuning) { m_t = tuning; }

    // Towards open (1) or closed (0), from wherever it is now.
    void Aim(float target) {
        m_reduced = !AnimationsEnabled();
        m_open.target = target;
        bool opening = target > m_open.value;
        m_open.omega = opening ? m_t.openOmega : m_t.closeOmega;
        m_open.zeta = opening ? m_t.openZeta : m_t.closeZeta;
        if (m_reduced) {
            m_squash.Snap();
            m_squash.value = m_squash.target = 0;
        }
    }
    // Starts from closed, at rest.
    void Reset(float value = 0) {
        m_open.value = m_open.target = value;
        m_open.velocity = 0;
        m_squash.value = m_squash.target = m_squash.velocity = 0;
    }
    // An extra push of deformation (a page change, a press): `amount` in a units/s.
    void Kick(float amount) {
        if (m_reduced || !AnimationsEnabled()) return;
        m_squash.velocity += amount;
    }

    void Step(float dt) {
        if (m_reduced) {
            // No motion: a short fade only (the host reads OpenClamped for opacity).
            float speed = 1 / 0.12f;
            float d = m_open.target - m_open.value;
            m_open.value += std::clamp(d, -speed * dt, speed * dt);
            m_open.velocity = 0;
            return;
        }
        m_open.Step(dt);
        // Pushed by the opening's speed: taller and narrower while it moves up.
        bool opening = m_open.target >= 0.5f;
        float drive = opening ? std::clamp(m_open.velocity * m_t.squashGain, -m_t.squashMax, m_t.squashMax) : 0.0f;
        m_squash.target = drive;
        m_squash.Step(dt);
        m_squash.value = std::clamp(m_squash.value, -m_t.squashMax, m_t.squashMax);
    }

    bool Settled() const { return m_open.Settled() && m_squash.Settled(0.0008f) && std::fabs(m_squash.value) < 0.0008f; }
    void Snap() {
        m_open.Snap();
        m_squash.value = m_squash.target = m_squash.velocity = 0;
    }

    float Open() const { return m_open.value; }               // may overshoot 1 a little (geometry)
    float OpenClamped() const { return std::clamp(m_open.value, 0.0f, 1.0f); }  // opacity, enumerations
    float Squash() const { return m_squash.value; }
    float Target() const { return m_open.target; }
    // Width and height factors from the deformation (their product is 1).
    float StretchX() const { return std::exp(-m_squash.value); }
    float StretchY() const { return std::exp(m_squash.value); }

private:
    ElasticTuning m_t;
    DampedSpring m_open, m_squash;
    bool m_reduced = false;
};

}  // namespace ydesk
