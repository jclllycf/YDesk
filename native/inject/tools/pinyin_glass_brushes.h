#pragma once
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
    bool Start(xaml::FrameworkElement const& outer, controls::Grid const& inner) {
        if (m_storyboard) return true;
        if (!OuterBackground(outer).try_as<media::AcrylicBrush>() || !inner.Background().try_as<media::SolidColorBrush>())
            return false;

        m_clear = media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0});
        animation::Storyboard storyboard;
        Append(storyboard, outer);
        Append(storyboard, inner);
        m_storyboard = storyboard;
        storyboard.Begin();
        storyboard.SeekAlignedToLastTick(std::chrono::milliseconds(0));  // (the cleared backgrounds apply in this very frame)
        return true;
    }

    bool Applied(xaml::FrameworkElement const& outer, controls::Grid const& inner) const {
        return m_storyboard && OuterBackground(outer) == m_clear && inner.Background() == m_clear;
    }

    void Stop() {
        if (!m_storyboard) return;
        m_storyboard.Stop();
        m_storyboard = nullptr;
        m_clear = nullptr;
    }

    bool Active() const { return m_storyboard != nullptr; }

private:
    static media::Brush OuterBackground(xaml::FrameworkElement const& element) {
        if (auto border = element.try_as<controls::Border>()) return border.Background();
        if (auto grid = element.try_as<controls::Grid>()) return grid.Background();
        return nullptr;
    }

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
