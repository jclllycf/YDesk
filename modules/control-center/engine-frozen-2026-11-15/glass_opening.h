// A glass surface opening out of the point it belongs to (a menu over its
// anchor, Start over the dock, the Desktop box under its button) with the
// elastic motion: each frame the glass is laid out at its true shape and
// place, so what is behind stays where it is on screen (only the lens moves
// over it), while the words and icons on it scale uniformly (they never
// stretch). Only with the glass field: the classic glass would rebuild its
// maps every frame, so hosts keep their composition scale animation for it.
#pragma once

#include "elastic_motion.h"
#include "frame_clock.h"

#include <d2d1.h>

#include <functional>

namespace ydesk {

struct OpeningFrame {
    float x = 0, y = 0, w = 0, h = 0;  // the glass, window px
    float contentScale = 1;            // uniform, about the anchor
    float opacity = 1;
};

inline ElasticTuning MenuTuning() {
    ElasticTuning t;
    t.openOmega = 24;
    t.openZeta = 0.70f;
    t.closeOmega = 32;
    t.squashGain = 0.006f;
    t.squashMax = 0.03f;
    t.squashOmega = 28;
    t.squashZeta = 0.45f;
    return t;
}
inline ElasticTuning StartTuning() {
    ElasticTuning t;
    t.openOmega = 17;
    t.openZeta = 0.72f;
    t.closeOmega = 26;
    t.squashGain = 0.009f;
    t.squashMax = 0.04f;
    return t;
}

// The shape at this moment: the rest rectangle scaled about `anchor` from
// `from` to 1 with the open progress, squashed and stretched (area kept).
inline OpeningFrame OpeningShape(D2D1_RECT_F rest, D2D1_POINT_2F anchor, float from, ElasticMotion const& m) {
    float p = m.Open(), s = from + (1 - from) * p;
    float sx = s * m.StretchX(), sy = s * m.StretchY();
    OpeningFrame f;
    f.x = anchor.x + (rest.left - anchor.x) * sx;
    f.y = anchor.y + (rest.top - anchor.y) * sy;
    f.w = (rest.right - rest.left) * sx;
    f.h = (rest.bottom - rest.top) * sy;
    f.contentScale = s;
    f.opacity = std::clamp(m.OpenClamped() * 1.6f, 0.0f, 1.0f);
    return f;
}

class GlassOpening {
public:
    using Apply = std::function<void(OpeningFrame const&)>;

    void Open(D2D1_RECT_F rest, D2D1_POINT_2F anchor, float from, ElasticTuning const& tuning, Apply apply) {
        m_rest = rest;
        m_anchor = anchor;
        m_from = from;
        m_apply = std::move(apply);
        m_motion = ElasticMotion(tuning);
        m_motion.Reset(0);
        m_motion.Aim(1);
        m_apply(OpeningShape(m_rest, m_anchor, m_from, m_motion));
        FrameClock::Run(this, [this](float dt) { return Step(dt); });
    }
    // Back into its point (the host hides the window when it is done).
    void Close() {
        if (!m_apply) return;
        m_motion.Aim(0);
        FrameClock::Run(this, [this](float dt) { return Step(dt); });
    }
    // At rest at once (the window was hidden, or it changed size).
    void Stop() {
        FrameClock::Stop(this);
        m_motion.Snap();
    }
    ~GlassOpening() { FrameClock::Stop(this); }

private:
    bool Step(float dt) {
        m_motion.Step(dt);
        m_apply(OpeningShape(m_rest, m_anchor, m_from, m_motion));
        return !m_motion.Settled();
    }

    ElasticMotion m_motion;
    D2D1_RECT_F m_rest{};
    D2D1_POINT_2F m_anchor{};
    float m_from = 0.92f;
    Apply m_apply;
};

}  // namespace ydesk
