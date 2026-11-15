// Per-frame callbacks for surfaces that animate on the CPU outside the main
// loop's own animators (menus, the Desktop box): their glass is laid out
// again every frame (live shape, see elastic_motion.h). The main loop runs
// them once per composition frame (after DwmFlush) while any is registered.
#pragma once

#include <algorithm>
#include <chrono>
#include <functional>
#include <vector>

namespace ydesk {

class FrameClock {
public:
    using Tick = std::function<bool(float dt)>;  // returns false once it needs no more frames

    static void Run(void const* owner, Tick tick) {
        auto now = std::chrono::steady_clock::now();
        for (auto& e : List()) {
            if (e.owner == owner) {
                e.tick = std::move(tick);
                return;
            }
        }
        List().push_back({owner, std::move(tick), now});
    }
    static void Stop(void const* owner) {
        auto& list = List();
        list.erase(std::remove_if(list.begin(), list.end(), [&](Entry const& e) { return e.owner == owner; }), list.end());
    }
    static bool Active() { return !List().empty(); }

    // One frame for everyone registered (a callback may Run or Stop itself or others).
    static void Step() {
        auto now = std::chrono::steady_clock::now();
        std::vector<void const*> owners;
        for (auto const& e : List()) owners.push_back(e.owner);
        for (void const* owner : owners) {
            auto& list = List();
            auto it = std::find_if(list.begin(), list.end(), [&](Entry const& e) { return e.owner == owner; });
            if (it == list.end()) continue;
            float dt = std::clamp(std::chrono::duration<float>(now - it->last).count(), 1.0f / 480.0f, 0.05f);
            it->last = now;
            Tick tick = it->tick;  // (the callback may replace or remove its entry)
            if (!tick(dt)) Stop(owner);
        }
    }

private:
    struct Entry {
        void const* owner;
        Tick tick;
        std::chrono::steady_clock::time_point last;
    };
    static std::vector<Entry>& List() {
        static std::vector<Entry> list;
        return list;
    }
};

}  // namespace ydesk
