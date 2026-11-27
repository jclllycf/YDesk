// An off-screen XAML island verifies that removal of the temporary animation
// returns both original brushes, including a base value changed during the hold.
#include <windows.h>
#include <windows.ui.xaml.hosting.desktopwindowxamlsource.h>
#undef GetCurrentTime
#include <winrt/Windows.UI.Xaml.Hosting.h>

#include <cmath>
#include <cstdio>

#include "../../inject/tools/pinyin_glass_brushes.h"

namespace pinyin = ydesk::pinyin;
namespace hosting = pinyin::xaml::Hosting;

void Pump(unsigned milliseconds) {
    auto end = GetTickCount64() + milliseconds;
    while (GetTickCount64() < end) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

int wmain() try {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto xaml = hosting::WindowsXamlManager::InitializeForCurrentThread();
    auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = instance;
    cls.lpszClassName = L"YDeskPinyinBrushFixture";
    if (!RegisterClassW(&cls)) return 2;
    auto hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, cls.lpszClassName, nullptr,
        WS_POPUP, -32000, -32000, 320, 80, nullptr, nullptr, instance, nullptr);
    if (!hwnd) return 2;

    hosting::DesktopWindowXamlSource source;
    auto site = source.as<IDesktopWindowXamlSourceNative>();
    winrt::check_hresult(site->AttachToWindow(hwnd));
    HWND xamlHwnd = nullptr;
    winrt::check_hresult(site->get_WindowHandle(&xamlHwnd));
    SetWindowPos(xamlHwnd, nullptr, 0, 0, 320, 80, SWP_SHOWWINDOW | SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);

    pinyin::controls::Border outer;
    pinyin::controls::Grid inner;
    pinyin::media::AcrylicBrush acrylic;
    pinyin::media::SolidColorBrush paint(winrt::Windows::UI::Color{0xff, 0x66, 0x44, 0x22});
    pinyin::media::SolidColorBrush updated(winrt::Windows::UI::Color{0xff, 0x11, 0x22, 0x33});
    outer.Background(acrylic);
    outer.CornerRadius({8, 8, 8, 8});
    outer.BorderBrush(paint);
    inner.Background(paint);
    outer.Child(inner);
    source.Content(outer);
    Pump(120);

    pinyin::BackgroundPair pair;
    if (!pair.Start({outer, inner}, {}, outer, 24)) return 3;
    Pump(120);
    if (!pair.Applied({outer, inner}) || outer.CornerRadius().TopLeft != 24 || outer.BorderBrush() == paint) {
        fprintf(stderr, "The background and outline animations were not applied.\n");
        return 4;
    }
    inner.Background(updated);
    Pump(40);
    // XAML may drop the inner animation when its owner updates the base value.
    // The live adapter detects that condition and stops the pair.
    pair.Stop();
    Pump(90);
    if (outer.Background() != acrylic || inner.Background() != updated || outer.CornerRadius().TopLeft != 8 || outer.BorderBrush() != paint) {
        fprintf(stderr, "Original or updated base brush was not restored.\n");
        return 6;
    }
    pinyin::media::LinearGradientBrush unsupported;
    outer.Background(unsupported);
    if (pair.Start({outer, inner}) || outer.Background() != unsupported || inner.Background() != updated) return 7;

    // The shared emoji and clipboard page uses a Grid for each paint layer.
    pinyin::controls::Grid expressive, page;
    expressive.Background(acrylic);
    page.Background(paint);
    expressive.Children().Append(page);
    source.Content(expressive);
    Pump(120);
    if (!pair.Start({expressive, page})) return 8;
    Pump(120);
    if (!pair.Applied({expressive, page})) return 9;
    pair.Stop();
    Pump(90);
    if (expressive.Background() != acrylic || page.Background() != paint) return 10;
    if (!pair.Start({expressive}, {}, expressive, 30) || !pair.Applied({expressive}) ||
        expressive.CornerRadius().TopLeft != 30 || page.Background() != paint) return 11;
    pair.Stop();
    Pump(90);
    if (expressive.Background() != acrylic) return 12;

    // A TeachingTip keeps the same animation while its composition plate becomes ready.
    auto fill = winrt::Windows::UI::Color{0xB0, 0x26, 0x26, 0x2A};
    page.BorderBrush(paint);
    page.Background(nullptr);
    if (!pair.Start({expressive, page}, fill, expressive, 30) || !pair.Applied({expressive, page}) || page.BorderBrush() == paint) return 13;
    pair.SetColour({});
    if (!pair.Applied({expressive, page}) || expressive.Background().as<pinyin::media::SolidColorBrush>().Color().A != 0) return 14;
    pair.Stop();
    if (page.BorderBrush() != paint || page.Background()) return 15;
    if (!pair.Start({expressive, page}, fill, expressive, 30, true) || !pair.Applied({expressive, page}) ||
        expressive.Background().as<pinyin::media::SolidColorBrush>().Color().A != fill.A ||
        page.Background().as<pinyin::media::SolidColorBrush>().Color().A != 0) return 16;
    pair.SetColour({});
    if (!pair.Applied({expressive, page}) || expressive.Background().as<pinyin::media::SolidColorBrush>().Color().A != 0) return 17;
    pinyin::BackgroundPair replacement;
    if (!replacement.Start({expressive, page}, fill, expressive, 30, true)) return 18;
    pair.Stop();
    if (!replacement.Applied({expressive, page}) || expressive.Background().as<pinyin::media::SolidColorBrush>().Color().A != fill.A) return 19;
    replacement.Stop();
    if (expressive.Background() != acrylic || page.Background()) return 20;

    pinyin::CandidateReveal reveal;
    expressive.Opacity(0.75);
    page.Opacity(0.85);
    const auto opening = GetTickCount64();
    reveal.Hold(expressive, opening);
    Pump(40);
    if (expressive.Opacity() != 0.0) return 21;
    reveal.Hold(page, GetTickCount64());
    Pump(40);
    if (expressive.Opacity() != 0.75 || page.Opacity() != 0.0) return 22;
    reveal.Show();
    reveal.Hold(page, GetTickCount64());
    Pump(40);
    if (std::abs(page.Opacity() - 0.85) > 0.001) return 23;
    reveal.Reset();
    reveal.Hold(page, GetTickCount64());
    Pump(410);
    if (std::abs(page.Opacity() - 0.85) > 0.001) return 24;
    reveal.Reset();
    puts("PASS candidate reveal, target replacement, original opacity and bounded wait");

    source.Close();
    DestroyWindow(hwnd);
    xaml.Close();
    puts("PASS paired XAML backgrounds and restoration of original and live base values");
    return 0;
} catch (winrt::hresult_error const& error) {
    fwprintf(stderr, L"XAML brush fixture failed 0x%08X %ls\n",
             static_cast<unsigned>(error.code()), error.message().c_str());
    return 1;
}
