#define YDESK_PREVIEW
#include <windows.h>
#include <dwmapi.h>
#include <ocidl.h>
#include <xamlom.h>
#undef GetCurrentTime
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Shapes.h>

#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "../../ydesk/src/pinyin_glass_window.h"
#include "../../ydesk/src/shell_glass_protocol.h"
#include "pinyin_glass_brushes.h"
#include "pinyin_glass_layer.h"

namespace {
namespace protocol = ydesk::shell_glass;
namespace xaml = ydesk::pinyin::xaml;
namespace controls = xaml::Controls;
namespace media = xaml::Media;
constexpr CLSID kTap{0x2effa160,0x8e23,0x4106,{0xab,0x21,0x0a,0x4c,0x4c,0x81,0x50,0x3d}};
constexpr wchar_t kInputGlassOwner[] = L"YDesk.InputGlass.Receiver";
HMODULE tapModule = nullptr;
std::mutex candidateMutex;

void ConfigureLog() {
    static std::once_flag once;
    std::call_once(once, [] {
        wchar_t path[1024]{};
        auto length = GetModuleFileNameW(tapModule, path, ARRAYSIZE(path));
        if (!length || length >= ARRAYSIZE(path)) return;
        if (auto filename = wcsrchr(path, L'\\')) {
            filename[1] = L'\0';
            ydesk::LabLogPath() = std::wstring(path) + L"host-preview.log";
        }
    });
}

HWND CoreWindowHandle() {
    // ICoreWindowInterop (corewindow.h is not shipped with the project's MinGW SDK).
    struct CoreWindowInterop : IUnknown {
        virtual HRESULT STDMETHODCALLTYPE get_WindowHandle(HWND*) = 0;
        virtual HRESULT STDMETHODCALLTYPE put_MessageHandled(BOOL) = 0;
    };
    constexpr GUID id{0x45d64a29, 0xa63e, 0x4cb6, {0xb4,0x98,0x57,0x81,0xd2,0x98,0xcb,0x4f}};
    auto core = winrt::Windows::UI::Core::CoreWindow::GetForCurrentThread();
    winrt::com_ptr<CoreWindowInterop> interop;
    HWND window = nullptr;
    if (core && SUCCEEDED(winrt::get_unknown(core)->QueryInterface(id, interop.put_void())))
        interop->get_WindowHandle(&window);
    if (protocol::PinyinFrame(window, GetCurrentProcessId())) return window;

    // Some views don't expose a CoreWindow through the projection. Match a
    // unique framed CoreWindow on the same XAML thread in that case.
    struct Search { DWORD thread; HWND result = nullptr; bool ambiguous = false; } search{GetCurrentThreadId()};
    auto child = [](HWND hwnd, LPARAM data) -> BOOL {
        auto& search = *reinterpret_cast<Search*>(data);
        if (GetWindowThreadProcessId(hwnd, nullptr) != search.thread ||
            !protocol::PinyinFrame(hwnd, GetCurrentProcessId())) return TRUE;
        if (search.result && search.result != hwnd) { search.ambiguous = true; return FALSE; }
        search.result = hwnd;
        return TRUE;
    };
    auto frame = GetTopWindow(nullptr);
    for (unsigned budget = 500; frame && budget && !search.ambiguous; --budget, frame = GetWindow(frame, GW_HWNDNEXT)) {
        wchar_t cls[40]{};
        if (GetClassNameW(frame, cls, ARRAYSIZE(cls)) && !wcscmp(cls, L"ApplicationFrameWindow"))
            EnumChildWindows(frame, child, reinterpret_cast<LPARAM>(&search));
    }
    if (search.ambiguous) return nullptr;
    return search.result;
}

struct Pair {
    xaml::FrameworkElement outer{nullptr};
    controls::Grid inner{nullptr};
    bool expressive = false;
    bool dictation = false;                      // Win+H's voice typing panel (DictationControlPage)
    std::vector<xaml::FrameworkElement> clear;   // its backgrounds, all cleared together
};

// The backgrounds a pair clears: the candidate panel's two, or all of the voice typing panel's.
std::vector<xaml::FrameworkElement> Targets(Pair const& pair) {
    if (pair.dictation) return pair.clear;
    return {pair.outer, pair.inner};
}

Pair Match(xaml::DependencyObject const& node) {
    auto inner = node.try_as<controls::Grid>();
    if (!inner) return {};
    auto name = inner.Name();
    if (name == L"DictationPanelControlParent") {
        // Win+H: the page holds one panel (FloatyPanel, an acrylic Border) whose controls sit in FloatyLayoutThemeBackground and a veil;
        // the floating tip controls around it carry acrylic of their own. All of those backgrounds go, the glass takes the panel's place.
        auto page = media::VisualTreeHelper::GetParent(inner);
        if (!page || !std::wstring_view(winrt::get_class_name(page)).ends_with(L".DictationControlPage")) return {};
        Pair found;
        std::vector<xaml::DependencyObject> pending{inner};
        for (unsigned budget = 140; budget && !pending.empty(); --budget) {
            auto current = std::move(pending.back());
            pending.pop_back();
            if (auto element = current.try_as<xaml::FrameworkElement>()) {
                if (element.Visibility() != xaml::Visibility::Visible) continue;
                auto brush = ydesk::pinyin::BackgroundPair::BackgroundOf(element);
                if (element.Name() == L"FloatyPanel" && element.try_as<controls::Border>()) found.outer = element;
                if (brush && (brush.try_as<media::AcrylicBrush>() || (element.Name() == L"FloatyLayoutThemeBackground" && brush.try_as<media::SolidColorBrush>())))
                    found.clear.push_back(element);
            }
            for (int i = media::VisualTreeHelper::GetChildrenCount(current); i > 0; --i)
                pending.push_back(media::VisualTreeHelper::GetChild(current, i - 1));
        }
        if (!found.outer || found.clear.empty()) return {};
        found.inner = inner;
        found.dictation = true;
        return found;
    }
    if (name == L"SuggestionUIContainerGrid") {
        auto outer = media::VisualTreeHelper::GetParent(inner).try_as<controls::Grid>();
        if (!outer || outer.Name() != L"SuggestionUIGrid") return {};
        auto page = media::VisualTreeHelper::GetParent(outer);
        if (!page || winrt::get_class_name(page) !=
            L"WindowsInternal.ComposableShell.Experiences.TextInputUndocked.InputApp.ExpressiveSuggestionUIPage") return {};
        return {outer, inner, true};
    }
    if (name != L"CandidateWindowThemeBackgroundFrame") return {};
    auto outer = media::VisualTreeHelper::GetParent(inner).try_as<controls::Border>();
    if (!outer) return {};
    auto panel = media::VisualTreeHelper::GetParent(outer).try_as<xaml::FrameworkElement>();
    if (panel && panel.Visibility() == xaml::Visibility::Visible && panel.Name() == L"TEMPLATE_PART_CandidatePanel" &&
        winrt::get_class_name(panel) == L"WindowsInternal.ComposableShell.Experiences.TextInputUndocked.Controls.ChineseHorizontalCandidatePanel") {
        auto control = media::VisualTreeHelper::GetParent(panel).try_as<xaml::FrameworkElement>();
        if (control && control.Visibility() == xaml::Visibility::Visible && control.Name() == L"CandidateWindowControl")
            return {outer, inner};
    }
    bool candidateControl = false;
    // Chinese horizontal and Japanese vertical lists use different template
    // classes, with the same background pair under the same candidate page.
    for (unsigned depth = 0; panel && depth < 8; ++depth) {
        if (panel.Visibility() != xaml::Visibility::Visible) return {};
        candidateControl |= panel.Name() == L"CandidateWindowControl";
        if (candidateControl && winrt::get_class_name(panel) ==
            L"WindowsInternal.ComposableShell.Experiences.TextInputUndocked.InputApp.CandidateControlPage")
            return {outer, inner};
        panel = media::VisualTreeHelper::GetParent(panel).try_as<xaml::FrameworkElement>();
    }
    return {};
}

Pair Find(xaml::DependencyObject const& node, unsigned& remaining) {
    if (!node || !remaining) return {};
    --remaining;
    if (auto element = node.try_as<xaml::UIElement>(); element && element.Visibility() != xaml::Visibility::Visible)
        return {};
    if (auto pair = Match(node); pair.outer) return pair;
    auto count = media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count && remaining; ++i)
        if (auto pair = Find(media::VisualTreeHelper::GetChild(node, i), remaining); pair.outer) return pair;
    return {};
}

Pair FindInView(xaml::UIElement const& root, unsigned& remaining) {
    if (auto pair = Find(root, remaining); pair.outer) return pair;
    if (auto xamlRoot = root.XamlRoot()) {
        for (auto const& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(xamlRoot)) {
            if (auto pair = Find(popup.Child(), remaining); pair.outer) return pair;
        }
    }
    return {};
}

// Report background-bearing XAML nodes for the other input panels without
// reading editable content, UIA names, or clipboard data.
void InspectInputPanel(xaml::UIElement const& root) {
    // With %TEMP%ydesk-input-dump.on present, every visible element of the view is listed (a panel whose tree is not known yet: the tip
    // beside Win+H); otherwise only the known input pages, as before.
    static bool dumpAll = false;
    static ULONGLONG checkedAt = 0;
    if (GetTickCount64() - checkedAt > 1000) {
        checkedAt = GetTickCount64();
        wchar_t temp[MAX_PATH]{};
        GetTempPathW(MAX_PATH, temp);
        dumpAll = GetFileAttributesW((std::wstring(temp) + L"ydesk-input-dump.on").c_str()) != INVALID_FILE_ATTRIBUTES;
    }
    struct Item { xaml::DependencyObject node; unsigned depth; bool panel; };
    std::vector<Item> pending{{root, 0, false}};
    if (auto xamlRoot = root.XamlRoot()) {
        for (auto const& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(xamlRoot))
            if (auto child = popup.Child()) pending.push_back({child, 0, false});
    }
    std::wstring report;
    for (unsigned budget = 450; budget && !pending.empty(); --budget) {
        auto item = std::move(pending.back());
        pending.pop_back();
        if (auto view = item.node.try_as<xaml::FrameworkElement>()) {
            if (view.Visibility() != xaml::Visibility::Visible) continue;
            auto type = winrt::get_class_name(view);
            auto name = view.Name();
            std::wstring_view className(type);
            bool entry = className.ends_with(L".CandidateControlPage") ||
                         className.ends_with(L".ExpressiveSuggestionUIPage") ||
                         className.ends_with(L".SuggestionUIContainer") ||
                         className.ends_with(L".DictationControlPage");
            item.panel |= entry || dumpAll;
            if (item.panel && view.ActualWidth() > 6 && view.ActualHeight() > 6) {
                media::Brush brush{nullptr};
                if (auto border = view.try_as<controls::Border>()) brush = border.Background();
                else if (auto panel = view.try_as<controls::Panel>()) brush = panel.Background();
                else if (auto control = view.try_as<controls::Control>()) brush = control.Background();
                auto web = view.try_as<controls::WebView>();
                if (entry || brush || web || name == L"CandidateWindowControl" || name == L"TEMPLATE_PART_CandidatePanel") {
                    unsigned alpha = 0;
                    if (auto solid = brush.try_as<media::SolidColorBrush>()) alpha = solid.Color().A;
                    if (web) alpha = web.DefaultBackgroundColor().A;
                    wchar_t line[512];
                    swprintf(line, ARRAYSIZE(line), L"  %u %ls [%ls] %.0fx%.0f %ls alpha=%u\n", item.depth, type.c_str(),
                             name.c_str(), view.ActualWidth(), view.ActualHeight(),
                             brush ? winrt::get_class_name(brush).c_str() : L"", alpha);
                    if (report.size() + wcslen(line) < (dumpAll ? 14000u : 2800u)) report += line;
                }
            }
        }
        for (int i = media::VisualTreeHelper::GetChildrenCount(item.node); i > 0; --i)
            pending.push_back({media::VisualTreeHelper::GetChild(item.node, i - 1), item.depth + 1, item.panel});
    }
    static thread_local std::wstring last;
    if (report.empty() || report == last) return;
    last = std::move(report);
    unsigned index = 0;
    while (index < last.size()) {
        auto end = last.find(L'\n', index);
        if (end == std::wstring::npos) break;
        ydesk::Log(L"Input panel thread %lu %ls", GetCurrentThreadId(), last.substr(index, end - index).c_str());
        index = static_cast<unsigned>(end + 1);
    }
}

bool ScreenVisible(HWND window) {
    DWORD cloak = 0;
    return IsWindowVisible(window) && SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && !cloak;
}

bool Bounds(xaml::FrameworkElement const& element, SIZE size, RECT& result) {
    auto root = element.XamlRoot();
    if (!root || element.Visibility() != xaml::Visibility::Visible ||
        element.ActualWidth() < 8 || element.ActualHeight() < 8) return false;
    auto rect = element.TransformToVisual(nullptr).TransformBounds(
        {0, 0, static_cast<float>(element.ActualWidth()), static_cast<float>(element.ActualHeight())});
    auto scale = root.RasterizationScale();
    if (!std::isfinite(scale) || scale < .75 || scale > 8 ||
        !std::isfinite(rect.X) || !std::isfinite(rect.Y) || !std::isfinite(rect.Width) || !std::isfinite(rect.Height)) return false;
    result = {std::lround(rect.X * scale), std::lround(rect.Y * scale), std::lround((rect.X + rect.Width) * scale),
              std::lround((rect.Y + rect.Height) * scale)};
    return result.left >= 0 && result.top >= 0 && result.right <= size.cx && result.bottom <= size.cy;
}

// The foreground of the first visible text in the panel (its brush only, never the words): dark in Windows' light theme.
bool NativeTextIsDark(xaml::FrameworkElement const& scope) {
    std::vector<xaml::DependencyObject> pending{scope};
    for (unsigned budget = 260; budget && !pending.empty(); --budget) {
        auto node = std::move(pending.back());
        pending.pop_back();
        if (auto text = node.try_as<controls::TextBlock>()) {
            if (text.ActualWidth() > 4 && text.Visibility() == xaml::Visibility::Visible) {
                if (auto brush = text.Foreground().try_as<media::SolidColorBrush>()) {
                    auto c = brush.Color();
                    if (c.A > 40) return (0.2126 * c.R + 0.7152 * c.G + 0.0722 * c.B) < 128;
                }
            }
        }
        for (int i = media::VisualTreeHelper::GetChildrenCount(node); i > 0; --i)
            pending.push_back(media::VisualTreeHelper::GetChild(node, i - 1));
    }
    return true;  // (Windows' default)
}

struct Session {
    HWND candidate{}, receiver{};
    std::atomic<DWORD> thread{};
    DWORD receiverPid{};
    ULONGLONG deadline{};
    std::atomic_bool running{true};
    winrt::com_ptr<IXamlDiagnostics> diagnostics;
    winrt::com_ptr<IVisualTreeService> service;
    std::vector<winrt::weak_ref<xaml::UIElement>> roots;
    winrt::weak_ref<controls::Grid> savedInner;
    winrt::weak_ref<xaml::FrameworkElement> themed;  // the element given the dark theme (white text on the dimmed jelly)
    ydesk::pinyin::BackgroundPair backgrounds;
    std::unique_ptr<ydesk::pinyin::InHostGlass> layer;
    protocol::Layout published;
    RECT screen{};
    ULONGLONG applyingAt = 0;
    ULONGLONG geometryValidAt = 0;
    ULONGLONG nextInspection = 0;
    ULONGLONG retryAt = 0;
    winrt::event_token rendering{};  // the per-frame pass (CompositionTarget::Rendering): the glass follows the bar every frame
    bool renderingOn = false;
    ULONGLONG readyAt = 0;  // when the glass last showed: a moment without it (a new set of native nodes, a resize) keeps the backgrounds cleared
    UINT_PTR failedSequence = 0;
    HRESULT lastError = S_OK;
    HWND styledFrame = nullptr;  // the panel's framed window, while its own border and shadow are off

    // The panel sits in a framed window (ApplicationFrameWindow) whose DWM border and shadow follow the window's small square-ish corner:
    // outside the glass's larger corner they show as a box with shadows. With the glass on, the frame draws neither (put back after).
    void StyleFrame(HWND frame) {
        if (!frame || frame == styledFrame) return;
        UnstyleFrame();
        DWORD none = 0xFFFFFFFE;  // DWMWA_COLOR_NONE
        DWORD policy = 1;         // DWMNCRP_DISABLED: no non-client drawing, so no frame shadow
        HRESULT border = DwmSetWindowAttribute(frame, 34 /*DWMWA_BORDER_COLOR*/, &none, sizeof(none));
        HRESULT shadow = DwmSetWindowAttribute(frame, 2 /*DWMWA_NCRENDERING_POLICY*/, &policy, sizeof(policy));
        ydesk::Log(L"Input glass: frame %p border off %08X, shadow off %08X", frame, static_cast<unsigned>(border), static_cast<unsigned>(shadow));
        styledFrame = frame;
    }
    void UnstyleFrame() {
        if (!styledFrame) return;
        if (IsWindow(styledFrame)) {
            DWORD normal = 0xFFFFFFFF;  // DWMWA_COLOR_DEFAULT
            DWORD policy = 0;           // DWMNCRP_USEWINDOWSTYLE
            DwmSetWindowAttribute(styledFrame, 34, &normal, sizeof(normal));
            DwmSetWindowAttribute(styledFrame, 2, &policy, sizeof(policy));
        }
        styledFrame = nullptr;
    }
    bool renderInside = false;
    bool timerStarted = false;
    std::atomic_bool reportedMissingFrame = false;

    bool ReceiverAlive() const {
        DWORD pid = 0;
        GetWindowThreadProcessId(receiver, &pid);
        return pid == receiverPid && (!deadline || GetTickCount64() < deadline);
    }

    // The candidate text and icons turn white with the dimmed glass, as on every YDesk panel. Windows' own text takes its colour from the
    // theme (the dark theme did not move it), so each text and icon of the panel gets a white local colour, again for the ones the panel
    // makes anew while it is typed into; every one is cleared back to its own style when the glass goes.
    struct Whitened { winrt::weak_ref<xaml::DependencyObject> node; bool icon; media::Animation::Storyboard board{nullptr}; };
    std::vector<Whitened> whitened;
    ULONGLONG nextWhiten = 0;
    media::SolidColorBrush white{nullptr};

    void Whiten(Pair const& pair) {
        auto now = GetTickCount64();
        if (now < nextWhiten || !pair.outer) return;
        nextWhiten = now;  // (every pass: new text must not show in its own dark colour even for a frame)
        auto scope = media::VisualTreeHelper::GetParent(pair.outer).try_as<xaml::FrameworkElement>();
        if (!scope) return;
        WhitenScope(scope, false);
        StyleTip();
    }

    // The tip beside the voice typing bar (and the candidate panel's own): a Microsoft TeachingTip in a popup of its own, outside the bar's
    // window, so the glass cannot be drawn for it; its acrylic becomes the dark translucent panel colour (corners are its own), its words
    // white, its button left as it is (light, with dark words).
    media::Brush tipBrushHolder{nullptr};
    media::Animation::Storyboard tipTail{nullptr};  // the tip's small triangle (TailPolygon) takes the same colour
    winrt::weak_ref<xaml::DependencyObject> tipTailNode;
    ydesk::pinyin::BackgroundPair tipBackgrounds;
    winrt::weak_ref<xaml::FrameworkElement> tipRoot;

    void StyleTip() {
        xaml::FrameworkElement root{nullptr}, container{nullptr};
        for (auto const& weak : roots) {
            auto view = weak.get();
            if (!view) continue;
            auto xamlRoot = view.XamlRoot();
            if (!xamlRoot) continue;
            for (auto const& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(xamlRoot)) {
                auto child = popup.Child();
                if (!child) continue;
                std::vector<xaml::DependencyObject> pending{child};
                for (unsigned budget = 120; budget && !pending.empty() && !root; --budget) {
                    auto node = std::move(pending.back());
                    pending.pop_back();
                    if (auto grid = node.try_as<controls::Grid>(); grid && grid.Name() == L"ContentRootGrid" && grid.Visibility() == xaml::Visibility::Visible) {
                        auto brush = grid.Background();
                        if (brush && (brush.try_as<media::AcrylicBrush>() || brush.try_as<media::SolidColorBrush>())) {
                            root = grid;
                            container = media::VisualTreeHelper::GetParent(grid).try_as<xaml::FrameworkElement>();
                            break;
                        }
                    }
                    for (int i = media::VisualTreeHelper::GetChildrenCount(node); i > 0; --i) pending.push_back(media::VisualTreeHelper::GetChild(node, i - 1));
                }
            }
            if (root) break;
        }
        if (!root) {
            if (tipBackgrounds.Active()) { tipBackgrounds.Stop(); tipRoot = {}; }
        if (tipTail) { try { tipTail.Stop(); } catch (...) {} tipTail = nullptr; tipTailNode = {}; }
            if (tipTail) { try { tipTail.Stop(); } catch (...) {} tipTail = nullptr; tipTailNode = {}; }
            return;
        }
        if (tipBackgrounds.Active() && (tipRoot.get() != root || !tipBackgrounds.Applied({root}))) tipBackgrounds.Stop();
        if (!tipBackgrounds.Active()) {
            if (tipBackgrounds.Start({root}, winrt::Windows::UI::Color{0xB4, 0x7C, 0x7C, 0x7C})) tipRoot = winrt::make_weak(root);
        }
        // The triangle under the tip: a Polygon named TailPolygon, filled white by the template; its Fill is taken over by an animation.
        {
            xaml::DependencyObject tail{nullptr};
            std::vector<xaml::DependencyObject> pending{container ? container : root};
            for (unsigned budget = 80; budget && !pending.empty() && !tail; --budget) {
                auto node = std::move(pending.back());
                pending.pop_back();
                if (auto shape = node.try_as<xaml::Shapes::Polygon>(); shape && shape.Name() == L"TailPolygon") { tail = shape; break; }
                for (int i = media::VisualTreeHelper::GetChildrenCount(node); i > 0; --i) pending.push_back(media::VisualTreeHelper::GetChild(node, i - 1));
            }
            if (tail && (!tipTail || tipTailNode.get() != tail)) {
                try {
                    if (tipTail) tipTail.Stop();
                    media::Animation::ObjectAnimationUsingKeyFrames track;
                    media::Animation::DiscreteObjectKeyFrame key;
                    key.KeyTime(media::Animation::KeyTimeHelper::FromTimeSpan(std::chrono::milliseconds(0)));
                    key.Value(media::SolidColorBrush(winrt::Windows::UI::Color{0xB4, 0x7C, 0x7C, 0x7C}));
                    track.KeyFrames().Append(key);
                    media::Animation::Storyboard::SetTarget(track, tail);
                    media::Animation::Storyboard::SetTargetProperty(track, L"Fill");
                    media::Animation::Storyboard board;
                    board.Children().Append(track);
                    board.Begin();
                    board.SeekAlignedToLastTick(std::chrono::milliseconds(0));
                    tipTail = board;
                    tipTailNode = winrt::make_weak(tail);
                } catch (...) {}
            }
        }
        WhitenScope(container ? container : root, true);
    }

    // White for every text and icon under `scope` (a Button's own words are left, when asked: they sit on a light button).
    void WhitenScope(xaml::FrameworkElement const& scope, bool skipButtons) {
        if (!white) white = media::SolidColorBrush(winrt::Windows::UI::Color{0xF2, 255, 255, 255});
        std::vector<xaml::DependencyObject> pending{scope};
        for (unsigned budget = 360; budget && !pending.empty(); --budget) {
            auto node = std::move(pending.back());
            pending.pop_back();
            if (skipButtons && node.try_as<controls::Button>()) continue;
            if (auto text = node.try_as<controls::TextBlock>()) {
                if (text.Foreground() != white) Colour(node, text.Foreground() != white, false, [&] { text.Foreground(white); return text.Foreground() == white; });
            } else if (auto icon = node.try_as<controls::FontIcon>()) {
                if (icon.Foreground() != white) Colour(node, true, true, [&] { icon.Foreground(white); return icon.Foreground() == white; });
            }
            for (int i = media::VisualTreeHelper::GetChildrenCount(node); i > 0; --i)
                pending.push_back(media::VisualTreeHelper::GetChild(node, i - 1));
        }
        // The panel's own state of an item (the selected candidate) puts its colour back by an animation of its own, begun at any moment: ours is
        // begun again every pass, after it, so the last word before each frame is white.
        for (auto& item : whitened) {
            if (!item.board) continue;
            try { item.board.Begin(); item.board.SeekAlignedToLastTick(std::chrono::milliseconds(0)); } catch (...) {}
        }
    }

    // White for one element: a local value; if the panel's own state animation (the selected candidate's colour) overrides it, an animation of
    // ours on the same property, begun after it, takes over for as long as it runs.
    template <typename Set>
    void Colour(xaml::DependencyObject const& node, bool, bool icon, Set&& set) {
        Whitened* entry = nullptr;
        for (auto& item : whitened)
            if (item.node.get() == node) { entry = &item; break; }
        if (!entry) {
            if (whitened.size() >= 400) return;
            whitened.push_back({winrt::make_weak(node), icon});
            entry = &whitened.back();
        }
        set();
        if (entry->board) return;  // (the animation below is begun again every pass: Whiten)
        try {
            if (entry->board) entry->board.Stop();
            media::Animation::ObjectAnimationUsingKeyFrames track;
            media::Animation::DiscreteObjectKeyFrame key;
            key.KeyTime(media::Animation::KeyTimeHelper::FromTimeSpan(std::chrono::milliseconds(0)));
            key.Value(white);
            track.KeyFrames().Append(key);
            media::Animation::Storyboard::SetTarget(track, node);
            media::Animation::Storyboard::SetTargetProperty(track, L"Foreground");
            media::Animation::Storyboard board;
            board.Children().Append(track);
            board.Begin();
            board.SeekAlignedToLastTick(std::chrono::milliseconds(0));  // (applied in this very frame, not the next)
            entry->board = board;
            { static int count = 0; if (++count <= 60 || count % 50 == 0) { bool ok = false; if (auto t = node.try_as<controls::TextBlock>()) ok = t.Foreground() == white; else if (auto i = node.try_as<controls::FontIcon>()) ok = i.Foreground() == white; ydesk::Log(L"Input glass: override animation #%d, white after seek: %d", count, ok); } }
        } catch (...) {}
    }

    void Unwhiten() {
        for (auto& item : whitened) {
            try {
                if (item.board) item.board.Stop();
            } catch (...) {}
            try {
                if (auto node = item.node.get()) {
                    if (item.icon) node.ClearValue(controls::IconElement::ForegroundProperty());
                    else node.ClearValue(controls::TextBlock::ForegroundProperty());
                }
            } catch (...) {}
        }
        whitened.clear();
        white = nullptr;
        nextWhiten = 0;
    }

    void Restore() {
        UnstyleFrame();
        if (tipBackgrounds.Active()) { tipBackgrounds.Stop(); tipRoot = {}; }
        if (backgrounds.Active() || !whitened.empty()) ydesk::Log(L"Input glass: native look restored");
        if (backgrounds.Active()) RemovePropW(candidate, protocol::kPinyinApplied);
        backgrounds.Stop();
        applyingAt = 0;
        Unwhiten();
    }

    void Clear() {
        if (published.sequence) protocol::Clear(candidate, true);
        published = {};
        Restore();
        savedInner = {};
        geometryValidAt = 0;
        if (layer && layer->Attached()) layer->Detach();
        if (layer) layer->Withdraw();
        readyAt = 0;
    }

    Pair MaterialNodes() {
        if (auto inner = savedInner.get(); inner && inner.XamlRoot()) {
            if (auto pair = Match(inner); pair.outer) return pair;
        }
        unsigned budget = 320;
        for (auto const& weak : roots) {
            if (auto root = weak.get()) {
                if (auto pair = FindInView(root, budget); pair.outer) return pair;
            }
        }
        return {};
    }

    void RenderLease() {
        auto frame = protocol::PinyinFrame(candidate, GetCurrentProcessId());
        RECT client{};
        if (!frame || !ScreenVisible(frame) || !ScreenVisible(candidate) || !protocol::PinyinClientBounds(candidate, client)) {
            Clear();
            return;
        }
        if (GetTickCount64() < retryAt) return;

        auto now = GetTickCount64();
        auto pair = MaterialNodes();
        if (!pair.outer && now >= nextInspection) {
            nextInspection = now + 1000;
            for (auto const& weak : roots) if (auto root = weak.get()) InspectInputPanel(root);
        }
        bool sameNodes = pair.inner && savedInner.get() == pair.inner;
        protocol::Layout layout;
        layout.surface = protocol::Surface::PinyinCandidate;
        layout.size = {client.right - client.left, client.bottom - client.top};
        RECT inside{};
        if (!pair.outer || !Bounds(pair.outer, layout.size, layout.cards[0]) || !Bounds(pair.inner, layout.size, inside) ||
            inside.left < layout.cards[0].left || inside.top < layout.cards[0].top ||
            inside.right > layout.cards[0].right || inside.bottom > layout.cards[0].bottom) {
            // HWND and XAML update separately during a resize. The existing
            // glass is inside the same clipped native view for this brief gap.
            if (renderInside && sameNodes && backgrounds.Active() && geometryValidAt &&
                now - geometryValidAt <= 65) return;
            Clear();
            return;
        }
        layout.count = 1;
        if (!sameNodes || !EqualRect(&screen, &client) || !protocol::SameGeometry(layout, published)) {
            if (!renderInside) Clear();
            else if (!sameNodes) {
                // The panel made its nodes anew (every few keystrokes): the glass moves to them at once, the native backgrounds are cleared on
                // them in the same moment, and nothing of the old look is put back in between (that was the flicker while typing).
                backgrounds.Stop();
                RemovePropW(candidate, protocol::kPinyinApplied);
                applyingAt = 0;
                failedSequence = 0;
            }
            static thread_local UINT_PTR sequence = GetTickCount64();
            layout.sequence = ++sequence;
            if (!protocol::Publish(candidate, layout, true)) {
                Clear();
                return;
            }
            published = layout;
            screen = client;
            savedInner = winrt::make_weak(pair.inner);
            if (!renderInside) return;
        }
        geometryValidAt = now;
        bool ready = false;
        if (renderInside) {
            ConfigureLog();
            if (!layer) layer = std::make_unique<ydesk::pinyin::InHostGlass>();
            RECT outer = layout.cards[0];
            OffsetRect(&outer, client.left, client.top);
            OffsetRect(&inside, client.left, client.top);
            auto parent = pair.expressive ? pair.outer.as<controls::Grid>() : pair.inner;
            // The one YDesk corner (Start, the menus and the status panels are 30 dips): a tall panel takes 30; the candidate bar, 37 dips
            // high, the most a bar can show of it without turning into a pill (16). In between, in proportion to the height.
            float heightDips = static_cast<float>(outer.bottom - outer.top) / static_cast<float>(pair.inner.XamlRoot().RasterizationScale());
            float radius = std::clamp(heightDips * 0.43f, 16.0f, 30.0f);
            bool instant = readyAt && now - readyAt < 400;
            ready = layer->Draw(parent, outer, pair.expressive ? outer : inside,
                                static_cast<float>(pair.inner.XamlRoot().RasterizationScale()), frame, radius, instant);
            if (ready) { Whiten(pair); StyleFrame(frame); }
        } else {
            ready = protocol::Presented(receiver, candidate, published.sequence, true);
        }
        if (ready) readyAt = now;
        else {
            if (readyAt && now - readyAt < 400) return;  // (a moment: the backgrounds stay cleared)
            Restore();
            readyAt = 0;
            return;
        }
        if (failedSequence == published.sequence) return;
        if (!backgrounds.Active()) {
            if (backgrounds.Start(Targets(pair))) applyingAt = now;
            else failedSequence = published.sequence;
        } else {
            if (backgrounds.Applied(Targets(pair))) {
                if (protocol::Value(candidate, protocol::kPinyinApplied) != published.sequence &&
                    protocol::Put(candidate, protocol::kPinyinApplied, published.sequence))
                    ydesk::Log(L"Input glass: backgrounds handed off for %ls",
                               pair.expressive ? L"expressive panel" : L"candidate panel");
            } else if (now - applyingAt >= 70) {
                // Cleared again in place (the panel put a brush back): not restored, so the native look never shows.
                backgrounds.Stop();
                if (backgrounds.Start(Targets(pair))) applyingAt = now;
                else { Restore(); failedSequence = published.sequence; readyAt = 0; }
            }
        }
    }
};

struct ViewSearch {
    std::weak_ptr<Session> session;
    std::vector<winrt::weak_ref<xaml::UIElement>> roots;
    bool tracking = false;
    ULONGLONG nextInspection = 0;
};

std::shared_ptr<ViewSearch> SearchForThread(std::shared_ptr<Session> const& session) {
    static thread_local std::shared_ptr<ViewSearch> current;
    auto owner = current ? current->session.lock() : nullptr;
    if (!owner || !owner->running || owner->receiver != session->receiver) {
        current = std::make_shared<ViewSearch>();
        current->session = session;
    }
    return current;
}

class Tap final : public IObjectWithSite, public IVisualTreeServiceCallback {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id == IID_IUnknown || id == IID_IObjectWithSite) *out = static_cast<IObjectWithSite*>(this);
        else if (id == __uuidof(IVisualTreeServiceCallback)) *out = static_cast<IVisualTreeServiceCallback*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto result = --m_refs;
        if (!result) delete this;
        return result;
    }
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* site) override try {
        if (!site) {
            if (auto session = Current()) session->running = false;
            return S_OK;
        }
        auto next = std::make_shared<Session>();
        winrt::check_hresult(site->QueryInterface(__uuidof(IXamlDiagnostics), next->diagnostics.put_void()));
        winrt::check_hresult(site->QueryInterface(__uuidof(IVisualTreeService), next->service.put_void()));
        BSTR info = nullptr;
        auto result = next->diagnostics->GetInitializationData(&info);
        unsigned long long candidate = 0, receiver = 0, deadline = 0;
        unsigned renderInside = 0;
        auto parsed = SUCCEEDED(result) && info ? swscanf(info, L"%llx %llx %llu %u", &candidate, &receiver, &deadline, &renderInside) : 0;
        bool valid = parsed >= 3 && renderInside <= 1;
        SysFreeString(info);
        auto now = GetTickCount64();
        bool live = !candidate && !deadline && renderInside == 1;
        if (!valid || (!live && (!candidate || deadline <= now || deadline - now > 120000))) return E_INVALIDARG;
        next->candidate = reinterpret_cast<HWND>(static_cast<UINT_PTR>(candidate));
        next->receiver = reinterpret_cast<HWND>(static_cast<UINT_PTR>(receiver));
        next->deadline = deadline;
        next->renderInside = renderInside == 1;
        next->thread = GetWindowThreadProcessId(next->candidate, nullptr);
        GetWindowThreadProcessId(next->receiver, &next->receiverPid);
        wchar_t cls[80]{};
        if ((!live && !protocol::PinyinFrame(next->candidate, GetCurrentProcessId())) || !next->receiverPid ||
            !GetClassNameW(next->receiver, cls, ARRAYSIZE(cls)) || wcscmp(cls, protocol::kPinyinReceiverClass)) return E_ACCESSDENIED;
        // The glass shader is compiled once per process, about a second: done now, off the view threads, so that the first panel made later
        // (Win+H, on its first use) is not left waiting for it.
        static std::once_flag warmed;
        std::call_once(warmed, [] { std::thread([] { try { (void)ydesk::GlassFieldShader(); } catch (...) {} }).detach(); });
        ConfigureLog();
        {
            std::lock_guard lock(m_mutex);
            if (m_session) m_session->running = false;
            m_session = next;
        }
        winrt::com_ptr<Tap> self;
        self.copy_from(this);
        std::thread([next, self] {
            if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
            auto status = next->service->AdviseVisualTreeChange(self.get());
            ydesk::Log(L"Pinyin host: XAML subscription %08X", static_cast<unsigned>(status));
            if (SUCCEEDED(status)) {
                ScheduleViewSearch(next);
                while (next->running && next->ReceiverAlive()) Sleep(100);
                next->running = false;
                next->service->UnadviseVisualTreeChange(self.get());
            }
            CoUninitialize();
        }).detach();
        return S_OK;
    } catch (...) { return winrt::to_hresult(); }

    HRESULT STDMETHODCALLTYPE GetSite(REFIID id, void** out) override {
        auto session = Current();
        return session ? session->diagnostics->QueryInterface(id, out) : E_FAIL;
    }

    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation, VisualElement element, VisualMutationType change) override try {
        if (change == Add) {
            auto& hook = Hook();
            if (!hook.pending && hook.dispatcher && !hook.session.expired()) {
                hook.pending = true;
                hook.dispatcher.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::High, [] {
                    auto& hook = Hook();
                    hook.pending = false;
                    if (auto session = hook.session.lock()) {
                        try { if (session->running && IsWindow(session->candidate)) session->RenderLease(); } catch (...) {}
                    }
                });
            }
        }
        auto session = Current();
        if (!session || !session->running || change != Add) return S_OK;
        DWORD thread = session->thread.load();
        auto ownThread = GetCurrentThreadId();
        if (thread && ownThread != thread) return S_OK;
        if (thread && session->roots.size() >= 5) {
            return S_OK;
        }
        winrt::com_ptr<::IInspectable> value;
        if (FAILED(session->diagnostics->GetIInspectableFromHandle(element.Handle, value.put())) || !value) return S_OK;
        winrt::Windows::Foundation::IInspectable projected{nullptr};
        winrt::copy_from_abi(projected, value.get());
        auto view = projected.try_as<xaml::FrameworkElement>();
        auto xamlRoot = view ? view.XamlRoot() : nullptr;
        auto content = xamlRoot ? xamlRoot.Content() : nullptr;
        if (!content) content = projected.try_as<xaml::UIElement>();
        if (!content) return S_OK;
        if (!thread) {
            ObserveView(session, content);
            return S_OK;
        }
        for (auto const& root : session->roots)
            if (root.get() == content) return S_OK;
        session->roots.push_back(winrt::make_weak(content));
        StartRenderTimer(session);
        return S_OK;
    } catch (...) { return S_OK; }

private:
    static void ScheduleViewSearch(std::shared_ptr<Session> const& session) {
        namespace core = winrt::Windows::UI::Core;
        auto schedule = [&](core::CoreDispatcher const& dispatcher) {
            if (!dispatcher) return;
            dispatcher.RunAsync(core::CoreDispatcherPriority::Low, [session] {
                if (!session->running || !session->ReceiverAlive()) return;
                try {
                    auto window = xaml::Window::Current();
                    auto content = window ? window.Content() : nullptr;
                    if (content) ObserveView(session, content);
                } catch (...) {}
            });
        };
        try {
            winrt::com_ptr<::IInspectable> value;
            if (SUCCEEDED(session->diagnostics->GetDispatcher(value.put())) && value) {
                winrt::Windows::Foundation::IInspectable projected{nullptr};
                winrt::copy_from_abi(projected, value.get());
                schedule(projected.try_as<core::CoreDispatcher>());
            }
        } catch (...) {}
        try {
            for (auto const& view : winrt::Windows::ApplicationModel::Core::CoreApplication::Views())
                schedule(view.Dispatcher());
        } catch (...) {}
    }

    static void ObserveView(std::shared_ptr<Session> const& session, xaml::UIElement const& content) {
        auto search = SearchForThread(session);
        std::erase_if(search->roots, [](auto const& root) { return !root.get(); });
        if (search->roots.size() < 8 && std::none_of(search->roots.begin(), search->roots.end(),
            [&](auto const& root) { return root.get() == content; }))
            search->roots.push_back(winrt::make_weak(content));
        if (search->tracking) return;
        search->tracking = true;
        ydesk::Log(L"Pinyin host: observing a XAML root on thread %lu", GetCurrentThreadId());
        xaml::DispatcherTimer timer;
        timer.Interval(std::chrono::milliseconds(30));
        auto token = std::make_shared<winrt::event_token>();
        *token = timer.Tick([search, token](auto const& sender, auto const&) {
            auto session = search->session.lock();
            bool stop = !session || !session->running || !session->ReceiverAlive();
            try {
                if (!stop) {
                    auto now = GetTickCount64();
                    if (now >= search->nextInspection) {
                        search->nextInspection = now + 1000;
                        auto window = xaml::Window::Current();
                        if (window && window.Visible()) {
                            for (auto const& weak : search->roots) if (auto root = weak.get()) InspectInputPanel(root);
                        }
                    }
                    stop = BindCandidate(session, search->roots);
                }
            } catch (...) {}
            if (!stop) return;
            search->tracking = false;
            if (auto timer = sender.template try_as<xaml::DispatcherTimer>()) {
                timer.Stop();
                timer.Tick(*token);
            }
        });
        timer.Start();
    }

    static bool BindCandidate(std::shared_ptr<Session> const& session,
                              std::vector<winrt::weak_ref<xaml::UIElement>> const& roots) {
        unsigned budget = 480;
        Pair pair;
        for (auto const& weak : roots) {
            if (auto root = weak.get()) pair = FindInView(root, budget);
            if (pair.outer) break;
        }
        if (!pair.outer) return false;
        auto candidate = CoreWindowHandle();
        if (!candidate) {
            if (!session->reportedMissingFrame.exchange(true))
                ydesk::Log(L"Pinyin host: found candidate brushes without a framed CoreWindow yet");
            return false;
        }
        if (!ScreenVisible(candidate)) return false;
        auto thread = GetCurrentThreadId();
        std::lock_guard lock(candidateMutex);
        if (GetWindowThreadProcessId(candidate, nullptr) != thread ||
            IsWindow(reinterpret_cast<HWND>(GetPropW(candidate, kInputGlassOwner)))) return false;
        if (!SetPropW(candidate, kInputGlassOwner, session->receiver)) return false;
        auto active = std::make_shared<Session>();
        active->candidate = candidate;
        active->thread = thread;
        active->receiver = session->receiver;
        active->receiverPid = session->receiverPid;
        active->renderInside = session->renderInside;
        active->roots = roots;
        if (!pair.expressive) {
            protocol::Put(session->receiver, protocol::kPinyinCandidateOwner, reinterpret_cast<UINT_PTR>(candidate));
        }
        ydesk::Log(L"Input glass: identified %ls %p", pair.expressive ? L"expressive panel" : L"candidate panel", candidate);
        StartRenderTimer(active, session);
        return true;
    }

    // The view's thread: a way to run the render pass right after the panel changes its tree (before the next frame is drawn), without
    // touching the tree from inside the change notification itself.
    struct ViewHook { std::weak_ptr<Session> session; winrt::Windows::UI::Core::CoreDispatcher dispatcher{nullptr}; bool pending = false; };
    static ViewHook& Hook() { static thread_local ViewHook hook; return hook; }

    static void StartRenderTimer(std::shared_ptr<Session> const& session,
                                 std::shared_ptr<Session> const& discovery = {}) {
        if (session->timerStarted) return;
        session->timerStarted = true;
        try {
            auto& hook = Hook();
            hook.session = session;
            if (auto window = winrt::Windows::UI::Core::CoreWindow::GetForCurrentThread()) hook.dispatcher = window.Dispatcher();
        } catch (...) {}
        xaml::DispatcherTimer timer;
        timer.Interval(std::chrono::milliseconds(16));
        auto token = std::make_shared<winrt::event_token>();
        *token = timer.Tick([session, discovery, token](auto const& sender, auto const&) {
            bool stopped = !session->running || (discovery && !discovery->running) ||
                !session->ReceiverAlive() || !IsWindow(session->candidate);
            try {
                if (stopped) {
                    session->Clear();
                    session->layer.reset();
                    if (GetPropW(session->candidate, kInputGlassOwner) == session->receiver)
                        RemovePropW(session->candidate, kInputGlassOwner);
                    if (protocol::Value(session->receiver, protocol::kPinyinCandidateOwner) ==
                        reinterpret_cast<UINT_PTR>(session->candidate))
                        RemovePropW(session->receiver, protocol::kPinyinCandidateOwner);
                }
                else session->RenderLease();
            } catch (...) {
                auto status = static_cast<HRESULT>(winrt::to_hresult());
                if (session->renderInside && status != session->lastError) {
                    session->lastError = status;
                    ydesk::Log(L"Pinyin host rendering failed %08X", static_cast<unsigned>(status));
                }
                session->retryAt = GetTickCount64() + 1000;
                try { session->Clear(); } catch (...) {}
            }
            if (stopped) {
                session->timerStarted = false;
                if (session->renderingOn) { try { media::CompositionTarget::Rendering(session->rendering); } catch (...) {} session->renderingOn = false; }
                if (session->running && session->ReceiverAlive()) {
                    session->candidate = nullptr;
                    session->thread = 0;
                }
                if (auto timer = sender.template try_as<xaml::DispatcherTimer>()) {
                    timer.Stop();
                    timer.Tick(*token);
                }
            }
        });
        // Once per frame, after layout and before the frame is drawn: the glass is the bar's size in the same frame (the 16 ms timer ran up to
        // two frames late: each time the bar widened, its white words sat on the bare page for a moment).
        try {
            session->rendering = media::CompositionTarget::Rendering([session](auto const&, auto const&) {
                if (!session->running || !IsWindow(session->candidate)) return;
                try { session->RenderLease(); } catch (...) {}
            });
            session->renderingOn = true;
        } catch (...) {}
        timer.Start();
    }

    std::shared_ptr<Session> Current() {
        std::lock_guard lock(m_mutex);
        return m_session;
    }
    std::atomic<ULONG> m_refs{1};
    std::mutex m_mutex;
    std::shared_ptr<Session> m_session;
};

class Factory final : public IClassFactory {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != IID_IUnknown && id != IID_IClassFactory) return E_NOINTERFACE;
        *out = this;
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** out) override try {
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* tap = new Tap;
        auto result = tap->QueryInterface(id, out);
        tap->Release();
        return result;
    } catch (...) { return winrt::to_hresult(); }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }
};

Factory factory;
}  // namespace

extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllGetClassObject(REFCLSID id, REFIID iface, void** out) {
    wchar_t image[1024]{};
    auto length = GetModuleFileNameW(nullptr, image, ARRAYSIZE(image));
    if (id != kTap || !length || length >= ARRAYSIZE(image) || !protocol::IsTextInputHostPath(image))
        return CLASS_E_CLASSNOTAVAILABLE;
    return factory.QueryInterface(iface, out);
}

extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllCanUnloadNow() { return S_FALSE; }

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) tapModule = instance;
    return TRUE;
}
