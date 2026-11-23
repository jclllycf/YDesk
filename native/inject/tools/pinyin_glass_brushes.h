#pragma once
#include <vector>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Media.Animation.h>

namespace ydesk::pinyin {
namespace xaml = winrt::Windows::UI::Xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
namespace animation = media::Animation;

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

    bool Start(std::vector<xaml::FrameworkElement> const& targets, winrt::Windows::UI::Color colour = {0, 0, 0, 0}) {
        if (m_storyboard) return true;
        if (targets.empty()) return false;
        for (auto const& target : targets) {
            auto brush = BackgroundOf(target);
            if (!brush || (!brush.try_as<media::AcrylicBrush>() && !brush.try_as<media::SolidColorBrush>())) return false;
        }
        m_clear = media::SolidColorBrush(colour);
        animation::Storyboard storyboard;
        for (auto const& target : targets) {
            Append(storyboard, target);
            // The native panel's own hairline (a light stroke at its small corner radius) would show outside the larger corners of the glass.
            if (target.try_as<controls::Border>() || target.try_as<controls::Grid>()) {
                animation::ObjectAnimationUsingKeyFrames stroke;
                animation::DiscreteObjectKeyFrame none;
                none.KeyTime(animation::KeyTimeHelper::FromTimeSpan(std::chrono::milliseconds(0)));
                none.Value(media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
                stroke.KeyFrames().Append(none);
                animation::Storyboard::SetTarget(stroke, target);
                animation::Storyboard::SetTargetProperty(stroke, L"BorderBrush");
                storyboard.Children().Append(stroke);
            }
        }
        m_storyboard = storyboard;
        storyboard.Begin();
        storyboard.SeekAlignedToLastTick(std::chrono::milliseconds(0));  // (the cleared backgrounds apply in this very frame)
        return true;
    }

    bool Applied(std::vector<xaml::FrameworkElement> const& targets) const {
        if (!m_storyboard) return false;
        for (auto const& target : targets)
            if (BackgroundOf(target) != m_clear) return false;
        return true;
    }

    void Stop() {
        if (!m_storyboard) return;
        m_storyboard.Stop();
        m_storyboard = nullptr;
        m_clear = nullptr;
    }

    bool Active() const { return m_storyboard != nullptr; }

private:
    void Append(animation::Storyboard const& storyboard, xaml::DependencyObject const& element) {
        animation::ObjectAnimationUsingKeyFrames track;
        animation::DiscreteObjectKeyFrame key;
        key.KeyTime(animation::KeyTimeHelper::FromTimeSpan(std::chrono::milliseconds(0)));
        key.Value(m_clear);
        track.KeyFrames().Append(key);
        animation::Storyboard::SetTarget(track, element);
        animation::Storyboard::SetTargetProperty(track, L"Background");
        storyboard.Children().Append(track);
    }

    media::SolidColorBrush m_clear{nullptr};
    animation::Storyboard m_storyboard{nullptr};
};
}  // namespace ydesk::pinyin
