#pragma once
#include <utility>
#include <vector>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Media.Animation.h>

namespace ydesk::pinyin {
namespace xaml = winrt::Windows::UI::Xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
namespace animation = media::Animation;

// Keep the first candidate frame in step with its glass without replacing
// the native opacity or its binding. The hold ends even if capture fails.
class CandidateReveal {
public:
    void Hold(xaml::FrameworkElement const& target, ULONGLONG now) {
        if (m_presented) return;
        if (!m_until) m_until = now + 360;
        if (now >= m_until) return Show();
        if (m_storyboard && m_target.get() == target) return;
        Stop();
        animation::Storyboard storyboard;
        animation::DoubleAnimation hold;
        hold.From(0.0);
        hold.To(0.0);
        hold.Duration(xaml::Duration{std::chrono::milliseconds(m_until - now), xaml::DurationType::TimeSpan});
        hold.FillBehavior(animation::FillBehavior::Stop);
        hold.EnableDependentAnimation(true);
        animation::Storyboard::SetTarget(hold, target);
        animation::Storyboard::SetTargetProperty(hold, L"Opacity");
        storyboard.Children().Append(hold);
        storyboard.Begin();
        storyboard.SeekAlignedToLastTick(std::chrono::milliseconds(0));
        m_storyboard = storyboard;
        m_target = winrt::make_weak(target);
    }

    void Show() {
        Stop();
        m_presented = true;
    }

    void Reset() {
        Stop();
        m_presented = false;
        m_until = 0;
    }

private:
    void Stop() {
        if (m_storyboard) std::exchange(m_storyboard, nullptr).Stop();
        m_target = {};
    }

    animation::Storyboard m_storyboard{nullptr};
    winrt::weak_ref<xaml::FrameworkElement> m_target;
    ULONGLONG m_until = 0;
    bool m_presented = false;
};

// An animation temporarily supplies the property value. The original local
// value, theme resource and bindings stay in place when the animation stops.
class BackgroundPair {
public:
    // Every target's Background (a Border, a Panel or a Control) is an acrylic or a solid brush; all of them are cleared together.
    static media::Brush BackgroundOf(xaml::DependencyObject const& element) {
        if (auto border = element.try_as<controls::Border>()) return border.Background();
        if (auto panel = element.try_as<controls::Panel>()) return panel.Background();
        if (auto control = element.try_as<controls::Control>()) return control.Background();
        return nullptr;
    }

    bool Start(std::vector<xaml::FrameworkElement> const& targets, winrt::Windows::UI::Color colour = {0, 0, 0, 0},
               xaml::FrameworkElement const& outline = nullptr, double radius = 0, bool colourFirstOnly = false) {
        if (m_storyboard) return true;
        if (targets.empty()) return false;
        for (auto const& target : targets) {
            auto brush = BackgroundOf(target);
            if (brush && !brush.try_as<media::AcrylicBrush>() && !brush.try_as<media::SolidColorBrush>()) return false;
        }
        m_clear = media::SolidColorBrush(colour);
        m_inner = colourFirstOnly ? media::SolidColorBrush(winrt::Windows::UI::Color{}) : nullptr;
        animation::Storyboard storyboard;
        for (size_t i = 0; i < targets.size(); ++i)
            Append(storyboard, targets[i], L"Background", i > 0 && m_inner ? m_inner : m_clear);
        if (outline && (outline.try_as<controls::Border>() || outline.try_as<controls::Grid>())) {
            Append(storyboard, outline, L"CornerRadius", winrt::box_value(xaml::CornerRadius{radius, radius, radius, radius}));
            auto clear = media::SolidColorBrush(winrt::Windows::UI::Color{});
            Append(storyboard, outline, L"BorderBrush", clear);
            for (auto const& target : targets) {
                if (target != outline && (target.try_as<controls::Border>() || target.try_as<controls::Grid>()))
                    Append(storyboard, target, L"BorderBrush", clear);
            }
        }
        storyboard.Begin();
        storyboard.SeekAlignedToLastTick(std::chrono::milliseconds(0));  // (the cleared backgrounds apply in this very frame)
        m_storyboard = storyboard;
        return true;
    }

    bool Applied(std::vector<xaml::FrameworkElement> const& targets) const {
        if (!m_storyboard) return false;
        for (size_t i = 0; i < targets.size(); ++i)
            if (BackgroundOf(targets[i]) != (i > 0 && m_inner ? m_inner : m_clear)) return false;
        return true;
    }

    void Stop() {
        if (!m_storyboard) return;
        m_storyboard.Stop();
        m_storyboard = nullptr;
        m_clear = nullptr;
        m_inner = nullptr;
    }

    bool Active() const { return m_storyboard != nullptr; }

    void SetColour(winrt::Windows::UI::Color colour) {
        if (m_clear && m_clear.Color() != colour) m_clear.Color(colour);
    }

private:
    static void Append(animation::Storyboard const& storyboard, xaml::DependencyObject const& element,
                       wchar_t const* property, winrt::Windows::Foundation::IInspectable const& value) {
        animation::ObjectAnimationUsingKeyFrames track;
        animation::DiscreteObjectKeyFrame key;
        key.KeyTime(animation::KeyTimeHelper::FromTimeSpan(std::chrono::milliseconds(0)));
        key.Value(value);
        track.KeyFrames().Append(key);
        animation::Storyboard::SetTarget(track, element);
        animation::Storyboard::SetTargetProperty(track, property);
        storyboard.Children().Append(track);
    }

    media::SolidColorBrush m_clear{nullptr};
    media::SolidColorBrush m_inner{nullptr};
    animation::Storyboard m_storyboard{nullptr};
};
}  // namespace ydesk::pinyin
