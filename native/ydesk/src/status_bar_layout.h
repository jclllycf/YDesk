#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ydesk {

enum class BarLane { Left, Center, Right };
enum class BarWidget {
    App, TaskManager, Desktop, Tray, Media, Input, Network, Volume, Battery, Cpu, Memory, Upload, Download, Clock, Count
};

struct BarWidgetSpec {
    wchar_t const* id;
    wchar_t const* key;
    wchar_t const* en;
    wchar_t const* zh;
    BarLane lane;
    bool enabled;
};

inline constexpr BarWidgetSpec kBarWidgets[] = {
    {L"statusbar.app",      L"app",      L"Active app",        L"当前应用",       BarLane::Left,  true},
    {L"statusbar.taskmgr",  L"taskmgr",  L"Task Manager",      L"任务管理器",     BarLane::Left,  true},
    {L"statusbar.desktop",  L"desktop",  L"Desktop folder",    L"桌面文件夹",     BarLane::Left,  true},
    {L"statusbar.showtray", L"showtray", L"Tray icons",        L"托盘图标",       BarLane::Right, true},
    {L"statusbar.media",    L"media",    L"Now playing",       L"正在播放",       BarLane::Right, false},
    {L"statusbar.input",    L"input",    L"Input method",      L"输入法",         BarLane::Right, true},
    {L"statusbar.network",  L"network",  L"Network indicator", L"网络状态",       BarLane::Right, true},
    {L"statusbar.volume",   L"volume",   L"Volume",            L"音量",           BarLane::Right, true},
    {L"statusbar.battery",  L"battery",  L"Battery",           L"电池",           BarLane::Right, true},
    {L"statusbar.cpu",      L"cpu",      L"CPU usage",         L"CPU 使用率",     BarLane::Right, true},
    {L"statusbar.memory",   L"memory",   L"Memory usage",      L"内存使用率",     BarLane::Right, true},
    {L"statusbar.upload",   L"upload",   L"Upload speed",      L"实时上传速度",   BarLane::Right, true},
    {L"statusbar.download", L"download", L"Download speed",    L"实时下载速度",   BarLane::Right, true},
    {L"statusbar.clock",    L"clock",    L"Date and time",     L"日期与时间",     BarLane::Right, true},
};
static_assert(std::size(kBarWidgets) == static_cast<size_t>(BarWidget::Count));

// Three ordered lists. Unavailable and hidden widgets keep their saved slot.
class StatusBarLayout {
public:
    explicit StatusBarLayout(std::wstring_view saved = {}) {
        std::array<bool, std::size(kBarWidgets)> used{};
        for (auto& lane : m_lanes) {
            auto end = saved.find(L'|');
            auto names = saved.substr(0, end);
            while (!names.empty()) {
                auto comma = names.find(L',');
                auto name = names.substr(0, comma);
                if (name == L"menu") name = L"app";  // (the Y of earlier layouts: the app in front took its place, 2026-11-30)
                for (size_t i = 0; i < used.size(); ++i) {
                    if (!used[i] && name == kBarWidgets[i].key) {
                        used[i] = true;
                        lane.push_back(static_cast<BarWidget>(i));
                        break;
                    }
                }
                if (comma == names.npos) break;
                names.remove_prefix(comma + 1);
            }
            if (end == saved.npos) break;
            saved.remove_prefix(end + 1);
        }
        for (size_t i = 0; i < used.size(); ++i)
            if (!used[i]) m_lanes[static_cast<size_t>(kBarWidgets[i].lane)].push_back(static_cast<BarWidget>(i));
    }

    std::vector<BarWidget> const& Items(BarLane lane) const { return m_lanes[static_cast<size_t>(lane)]; }

    void Move(BarWidget widget, BarLane lane, BarWidget before) {
        if (widget == before || widget == BarWidget::Count) return;
        for (auto& list : m_lanes) std::erase(list, widget);
        auto& target = m_lanes[static_cast<size_t>(lane)];
        target.insert(std::find(target.begin(), target.end(), before), widget);
    }

    std::wstring Serialize() const {
        std::wstring result;
        for (size_t lane = 0; lane < m_lanes.size(); ++lane) {
            if (lane) result += L'|';
            bool first = true;
            for (auto widget : m_lanes[lane]) {
                if (!first) result += L',';
                result += kBarWidgets[static_cast<size_t>(widget)].key;
                first = false;
            }
        }
        return result;
    }

private:
    std::array<std::vector<BarWidget>, 3> m_lanes;
};

// A slot's visible width, side padding and optional gap before it, in px.
struct BarSlot {
    float ink = 0, pad = 0;
    std::optional<float> gapBefore;
};
// Where a slot went: its plate (the hover/selection shape) and where its ink starts.
struct BarSlotPlace { float left = 0, right = 0, ink = 0; };
struct BarSpan { float left = 0, right = 0; };
struct BarPlan {
    std::array<std::vector<BarSlotPlace>, 3> slots;
    std::array<BarSpan, 3> lanes{};
    float scale = 1;  // ink and room scaled down when even the tight room does not fit
};

// The left and right lanes are inset from the edges and the centre lane moves to avoid
// them. When space runs short, padding shrinks to minPad, then the slots scale down.
inline BarPlan PlanBar(std::array<std::vector<BarSlot>, 3> const& lanes, float width, float inset, float gap, float separation, float minPad) {
    BarPlan plan;
    auto gapBefore = [gap](BarSlot const& slot, size_t index) {
        return index ? slot.gapBefore.value_or(gap) : 0.0f;
    };
    auto measure = [&](float padCap) {
        std::array<float, 3> w{};
        for (size_t n = 0; n < lanes.size(); ++n)
            for (size_t k = 0; k < lanes[n].size(); ++k)
                w[n] += lanes[n][k].ink + 2 * std::min(lanes[n][k].pad, padCap) + gapBefore(lanes[n][k], k);
        return w;
    };
    float available = std::max(1.0f, width - 2 * inset - 2 * separation);
    float padCap = 1e9f;
    auto w = measure(padCap);
    if (w[0] + w[1] + w[2] > available) {
        // Tighten the rooms only as far as needed (down to minPad), so a few px of overflow
        // does not collapse all the spacing at once.
        float ink = 0, gaps = 0, count = 0;
        for (auto const& lane : lanes)
            for (size_t k = 0; k < lane.size(); ++k) {
                ink += lane[k].ink;
                gaps += gapBefore(lane[k], k);
                count += 1;
            }
        padCap = std::max(minPad, (available - ink - gaps) / std::max(1.0f, 2 * count));
        w = measure(padCap);
    }
    plan.scale = std::min(1.0f, available / std::max(1.0f, w[0] + w[1] + w[2]));
    for (auto& lane : w) lane *= plan.scale;
    float minCenter = inset + w[0] + separation;
    float maxCenter = width - inset - w[2] - w[1] - separation;
    std::array<float, 3> left{inset, std::clamp((width - w[1]) / 2, minCenter, std::max(minCenter, maxCenter)), width - inset - w[2]};
    for (size_t n = 0; n < lanes.size(); ++n) {
        float x = left[n];
        for (size_t k = 0; k < lanes[n].size(); ++k) {
            auto const& slot = lanes[n][k];
            x += gapBefore(slot, k) * plan.scale;
            float pad = std::min(slot.pad, padCap) * plan.scale, ink = slot.ink * plan.scale;
            plan.slots[n].push_back({x, x + ink + 2 * pad, x + pad});
            x += ink + 2 * pad;
        }
        plan.lanes[n] = {left[n], left[n] + w[n]};
    }
    return plan;
}

// Centre the middle icon between its neighbours' icon centres, keeping the group width.
inline void CenterBarItem(BarSlotPlace& left, BarSlotPlace& middle, BarSlotPlace& right,
                          float leftInk, float middleInk, float leftIconCenter, float rightIconCenter) {
    float gap = middle.left - left.right;
    float desired = (left.ink + leftIconCenter + right.ink + rightIconCenter - middleInk) / 2;
    float first = left.ink + leftInk + gap;
    float last = right.ink - middleInk - gap;
    if (last < first) return;
    middle.ink = std::clamp(desired, first, last);
    left.right = (left.ink + leftInk + middle.ink - gap) / 2;
    middle.left = left.right + gap;
    middle.right = (middle.ink + middleInk + right.ink - gap) / 2;
    right.left = middle.right + gap;
}

// The run of neighbours that share one plate with slot `at` (Wi-Fi, sound and battery:
// one control centre, one plate), as [first, last]; a slot that does not join is its own run.
inline std::pair<size_t, size_t> PlateRun(std::vector<bool> const& joins, size_t at) {
    size_t first = at, last = at;
    if (at >= joins.size() || !joins[at]) return {first, last};
    while (first > 0 && joins[first - 1]) --first;
    while (last + 1 < joins.size() && joins[last + 1]) ++last;
    return {first, last};
}

}  // namespace ydesk
