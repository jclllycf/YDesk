#pragma once

#include <windows.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Media.Animation.h>
#include <algorithm>
#include <string_view>

namespace ydesk::hardware_osd {
namespace xaml = winrt::Windows::UI::Xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
namespace animation = media::Animation;
inline constexpr wchar_t kRoot[] = L"ConfirmatorMainGrid";
inline constexpr wchar_t kTrialWindow[] = L"YDesk.HardwareOsdStyle.Trial";
inline constexpr wchar_t kTrialMode[] = L"YDesk.HardwareOsdStyle.Mode";
inline constexpr wchar_t kTrialSeen[] = L"YDesk.HardwareOsdStyle.Seen";

inline bool HardwareRoot(controls::Grid const& grid) {
    if (!grid || grid.Name() != kRoot) return false;
    bool canvas = false;
    auto parent = media::VisualTreeHelper::GetParent(grid);
    for (unsigned depth = 0; parent && depth < 6; ++depth) {
        if (auto element = parent.try_as<xaml::FrameworkElement>())
            canvas |= element.Name() == L"ConfirmatorFrameCanvas" && !!element.try_as<controls::Canvas>();
        if (canvas && winrt::get_class_name(parent) == L"HWConfirmatorUI.ConfirmatorHostControl") return true;
        parent = media::VisualTreeHelper::GetParent(parent);
    }
    if (!canvas) return false;
    // Some XAML islands expose the host as its base UserControl. A named
    // canvas and both native level sliders still identify the same template.
    bool volume = false, brightness = false;
    for (auto const& child : grid.Children()) {
        auto item = child.try_as<controls::Grid>();
        if (!item) continue;
        if (item.Name() == L"VolumeConfirmator")
            volume = !!item.FindName(L"volumeSlider").try_as<controls::Slider>();
        if (item.Name() == L"BrightnessConfirmator")
            brightness = !!item.FindName(L"brightnessSlider").try_as<controls::Slider>();
    }
    return volume && brightness;
}

inline controls::Grid FindRoot(xaml::DependencyObject node) {
    // Diagnostics can report the slider or its template before it reports
    // the named root. Resolve identity from the actual XAML objects.
    for (unsigned depth = 0; node && depth < 18; ++depth) {
        auto grid = node.try_as<controls::Grid>();
        if (HardwareRoot(grid)) return grid;
        node = media::VisualTreeHelper::GetParent(node);
    }
    return nullptr;
}

inline wchar_t const* VisibleIndicator(controls::Grid const& grid) {
    if (grid.Visibility() != xaml::Visibility::Visible || grid.ActualWidth() < 40 || grid.ActualHeight() < 20)
        return nullptr;
    wchar_t const* active = nullptr;
    for (auto const& child : grid.Children()) {
        auto item = child.try_as<controls::Grid>();
        if (!item || item.Visibility() != xaml::Visibility::Visible || item.Opacity() < 0.01) continue;
        auto name = item.Name();
        if (!std::wstring_view{name}.ends_with(L"Confirmator")) continue;
        if (active || (name != L"VolumeConfirmator" && name != L"BrightnessConfirmator")) return nullptr;
        active = name == L"VolumeConfirmator" ? L"volume" : L"brightness";
    }
    return active;
}

inline media::LinearGradientBrush Gradient(winrt::Windows::UI::Color top, winrt::Windows::UI::Color bottom) {
    media::LinearGradientBrush brush;
    brush.StartPoint({0.5f, 0.0f});
    brush.EndPoint({0.5f, 1.0f});
    for (auto [offset, color] : {std::pair{0.0, top}, std::pair{1.0, bottom}}) {
        media::GradientStop stop;
        stop.Offset(offset);
        stop.Color(color);
        brush.GradientStops().Append(stop);
    }
    return brush;
}

inline media::Brush BodyBrush(media::Brush const& original, bool light) {
    if (auto nativeAcrylic = original.try_as<media::AcrylicBrush>()) {
        // Keep the native backdrop source and system fallback. Each trial
        // gets its own brush so no other control's theme resource is changed.
        media::AcrylicBrush acrylic;
        acrylic.BackgroundSource(nativeAcrylic.BackgroundSource());
        acrylic.FallbackColor(nativeAcrylic.FallbackColor());
        acrylic.AlwaysUseFallback(nativeAcrylic.AlwaysUseFallback());
        acrylic.TintColor(light ? winrt::Windows::UI::Color{255, 236, 242, 255}
                                : winrt::Windows::UI::Color{255, 20, 23, 31});
        acrylic.TintOpacity(light ? 0.13 : 0.24);
        acrylic.TintLuminosityOpacity(light ? 0.22 : 0.31);
        return acrylic;
    }
    return light ? Gradient({0x80,246,249,255}, {0x68,224,230,241})
                 : Gradient({0x92,35,39,49}, {0x7c,17,19,26});
}

inline void Override(animation::Storyboard const& storyboard, controls::Grid const& grid, wchar_t const* property,
              winrt::Windows::Foundation::IInspectable const& value) {
    animation::ObjectAnimationUsingKeyFrames track;
    animation::DiscreteObjectKeyFrame key;
    key.KeyTime(animation::KeyTimeHelper::FromTimeSpan(std::chrono::milliseconds{0}));
    key.Value(value);
    track.KeyFrames().Append(key);
    animation::Storyboard::SetTarget(track, grid);
    animation::Storyboard::SetTargetProperty(track, property);
    storyboard.Children().Append(track);
}

using Trace = void(*)(wchar_t const*, wchar_t const*);
struct Style {
    Trace trace = nullptr;
    animation::Storyboard storyboard{nullptr};
    media::Brush applied{nullptr};
    wchar_t const* lastIndicator = nullptr;
    unsigned verifyTicks = 0;
    bool failed = false;

    void Stop() {
        if (storyboard) storyboard.Stop();
        storyboard = nullptr;
        applied = nullptr;
        verifyTicks = 0;
    }

    void Tick(controls::Grid const& grid, bool apply) {
        auto indicator = VisibleIndicator(grid);
        if (!indicator) {
            Stop();
            lastIndicator = nullptr;
            failed = false;
            return;
        }
        if (indicator != lastIndicator) {
            if (trace) trace(L"Native OSD", indicator);
            lastIndicator = indicator;
        }
        if (!apply) {
            Stop();
            failed = false;
            return;
        }
        if (failed) return;
        if (storyboard) {
            if (++verifyTicks == 3) {
                failed = grid.Background() != applied;
                if (trace) trace(failed ? L"Brush replacement rejected" : L"Native brush applied", indicator);
                if (failed) Stop();
            }
            return;
        }
        HIGHCONTRASTW high{sizeof(high), 0, nullptr};
        auto original = grid.Background();
        if (!original || (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(high), &high, 0) &&
            (high.dwFlags & HCF_HIGHCONTRASTON))) return;
        bool light = grid.ActualTheme() == xaml::ElementTheme::Light;
        DWORD transparency = 1, size = sizeof(transparency);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &transparency, &size);
        if (!transparency) return;
        applied = BodyBrush(original, light);
        auto edge = light ? Gradient({0xb4,255,255,255}, {0x4d,65,77,98})
                          : Gradient({0x92,255,255,255}, {0x22,255,255,255});
        animation::Storyboard next;
        Override(next, grid, L"Background", applied);
        Override(next, grid, L"BorderBrush", edge);
        double radius = std::min(22.0, grid.ActualHeight() / 2.0);
        Override(next, grid, L"CornerRadius", winrt::box_value(xaml::CornerRadius{radius,radius,radius,radius}));
        storyboard = next;
        next.Begin();
    }
};

}  // namespace ydesk::hardware_osd
