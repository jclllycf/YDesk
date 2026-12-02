#include "../src/status_bar_layout.h"
#include "../src/status_performance.h"
#include <cassert>
#include <cmath>
#include <cstdio>

int wmain() {
    using namespace ydesk;
    StatusBarLayout defaults;
    assert(defaults.Items(BarLane::Left).front() == BarWidget::App);
    assert(defaults.Items(BarLane::Right).back() == BarWidget::Clock);
    defaults.Move(BarWidget::Cpu, BarLane::Center, BarWidget::Count);
    defaults.Move(BarWidget::Clock, BarLane::Left, BarWidget::App);
    defaults.Move(BarWidget::Download, BarLane::Center, BarWidget::Cpu);
    StatusBarLayout restored(defaults.Serialize());
    assert(restored.Serialize() == defaults.Serialize());
    assert((restored.Items(BarLane::Center) == std::vector{BarWidget::Download, BarWidget::Cpu}));
    assert(restored.Items(BarLane::Left).front() == BarWidget::Clock);

    StatusBarLayout old(L"menu,missing,menu|upload|upload,clock");
    auto serialized = old.Serialize();
    assert(serialized.starts_with(L"app,taskmgr"));
    assert(StatusBarLayout(L"menu,taskmgr,desktop,app||clock").Serialize().starts_with(L"app,taskmgr,desktop|"));  // (the Y's place)
    assert(old.Items(BarLane::Center) == std::vector{BarWidget::Upload});
    assert(std::find(old.Items(BarLane::Right).begin(), old.Items(BarLane::Right).end(), BarWidget::Memory) != old.Items(BarLane::Right).end());

    // One rhythm: plates `gap` apart in every lane, ink centred in its room, lanes at the edges.
    auto same = [](float a, float b) { return std::fabs(a - b) < 0.01f; };
    std::array<std::vector<BarSlot>, 3> lanes{{{{20, 12}, {24, 9}, {60, 12}},
                                               {},
                                               {{16, 9}, {17, 9}, {18, 9}, {25, 9}, {120, 12}}}};
    auto plan = PlanBar(lanes, 2560, 9, 3, 18, 6);
    assert(plan.scale == 1);
    assert(same(plan.slots[0].front().left, 9) && same(plan.slots[2].back().right, 2560 - 9));
    for (auto const& lane : plan.slots) {
        for (size_t k = 0; k < lane.size(); ++k) {
            assert(lane[k].right > lane[k].left);
            if (k) assert(same(lane[k].left - lane[k - 1].right, 3));
        }
    }
    assert(same(plan.slots[0][1].ink, plan.slots[0][1].left + 9) && same(plan.slots[2][4].ink - plan.slots[2][4].left, 12));
    assert(same(plan.lanes[2].left, plan.slots[2].front().left) && same(plan.lanes[2].right, plan.slots[2].back().right));
    // A centre lane is centred when there is room.
    lanes[1] = {{40, 12}};
    plan = PlanBar(lanes, 2560, 9, 3, 18, 6);
    assert(same((plan.lanes[1].left + plan.lanes[1].right) / 2, 1280));
    // Too narrow: the rooms shrink first, then everything scales and still fits between the insets.
    plan = PlanBar(lanes, 480, 9, 3, 18, 6);
    assert(plan.scale < 1);
    assert(plan.slots[0].front().left >= 9 - 0.01f && plan.slots[2].back().right <= 480 - 9 + 0.01f);
    assert(plan.lanes[0].right + 18 <= plan.lanes[1].left + 0.01f && plan.lanes[1].right + 18 <= plan.lanes[2].left + 0.01f);
    assert(same(plan.slots[0][0].ink - plan.slots[0][0].left, 6 * plan.scale));
    // The date uses the standard gap from the battery. Weekday and time have tighter gaps.
    lanes = {};
    lanes[2] = {{56, 8}, {42, 8}, {27, 8, 2}, {64, 8, 2}};
    for (float width : {2560.0f, 160.0f}) {
        plan = PlanBar(lanes, width, 8, 6, 12, 3.5f);
        auto const& row = plan.slots[2];
        float scale = plan.scale;
        assert(same(row[1].left - row[0].right, 6 * scale));
        assert(same(row[2].left - row[1].right, 2 * scale));
        assert(same(row[3].left - row[2].right, 2 * scale));
        assert(same(row.back().right, width - 8));
        assert(same(plan.lanes[2].right, row.back().right));
    }
    // The battery label sits outside the group. The three glyph centres remain evenly spaced.
    lanes = {};
    for (bool reverse : {false, true}) {
        lanes[2] = {{17, 7}, {18, 7}, {58, 9}};
        if (reverse) std::swap(lanes[2][0], lanes[2][2]);
        float leftCenter = reverse ? 58 - 12.5f : 8.5f;
        float rightCenter = reverse ? 8.5f : 12.5f;
        for (float width : {2560.0f, 95.0f}) {
            plan = PlanBar(lanes, width, 6, 3, 12, 3.5f);
            auto& a = plan.slots[2][0];
            auto& b = plan.slots[2][1];
            auto& c = plan.slots[2][2];
            float left = a.left, right = c.right, scale = plan.scale;
            CenterBarItem(a, b, c, lanes[2][0].ink * scale, 18 * scale, leftCenter * scale, rightCenter * scale);
            assert(same(a.left, left) && same(c.right, right));
            assert(same(b.left - a.right, 3 * scale) && same(c.left - b.right, 3 * scale));
            assert(b.ink >= b.left && b.ink + 18 * scale <= b.right + 0.01f);
            assert(same(b.ink + 9 * scale, (a.ink + c.ink + (leftCenter + rightCenter) * scale) / 2));
        }
    }
    // Quick settings share a plate with their direct neighbours only.
    std::vector<bool> joins{false, true, true, false, true};
    assert((PlateRun(joins, 1) == std::pair<size_t, size_t>{1, 2}) && (PlateRun(joins, 2) == std::pair<size_t, size_t>{1, 2}));
    assert((PlateRun(joins, 0) == std::pair<size_t, size_t>{0, 0}) && (PlateRun(joins, 4) == std::pair<size_t, size_t>{4, 4}));

    assert(RateText(-1) == L"\x2014");
    assert(RateText(0) == L"0 bps");
    assert(RateText(36200) == L"36.2 Kbps");
    assert(RateText(10000000) == L"10.0 Mbps");
    PerformanceSampler sampler;
    sampler.Read(MonitorCpu | MonitorMemory | MonitorNetwork);
    Sleep(200);
    auto sample = sampler.Read(MonitorCpu | MonitorMemory | MonitorNetwork);
    assert(sample.cpu >= 0 && sample.cpu <= 100);
    assert(sample.memory >= 0 && sample.memory <= 100);
    assert(sample.upload >= 0 && sample.download >= 0);
    assert(sampler.Read(0) == StatusPerformance{});
    std::printf("PASS layout round-trip, layout migration, bar rhythm/overflow/plate runs and live data: CPU %d%%, memory %d%%, upload %.0f bps, download %.0f bps\n",
        sample.cpu, sample.memory, sample.upload, sample.download);
}
