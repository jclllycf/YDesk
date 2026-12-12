// Narrow XAML Diagnostics adapter for the two Windows shell panels. This file
// uses Windows SDK interfaces and only manages the surfaces it identifies.
#include <windows.h>
#include <dwmapi.h>
#include <inspectable.h>
#include <ocidl.h>
#include <xamlom.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Media.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "../../ydesk/src/shell_glass_protocol.h"
#include "hardware_osd_style.h"
#ifdef YDESK_TRAY_VOLUME_BOOTSTRAP
#include "hardware_volume_bootstrap.h"
#endif
#ifdef YDESK_HARDWARE_CONFIRMATOR_PREVIEW
#include <commctrl.h>
#include <MinHook.h>
#include "pinyin_glass_layer.h"
#endif

namespace {

namespace xaml = winrt::Windows::UI::Xaml;
namespace foundation = winrt::Windows::Foundation;
namespace protocol = ydesk::shell_glass;
using protocol::Surface;
constexpr CLSID kTapId{0xe9ae4c3a, 0x6592, 0x48d6, {0x9b,0x84,0xf1,0xc9,0x88,0x17,0xf0,0x50}};
constexpr CLSID kNotificationTapId{0x033e41c5, 0x77ac, 0x41e1, {0x8a,0xbe,0x1a,0x52,0xdc,0x07,0x58,0x31}};
// The installed tray loader still uses the original standalone adapter ID.
constexpr CLSID kTrayTapId{0x9afbf144, 0x3d7f, 0x423d, {0x80,0xd9,0x12,0x52,0x95,0x11,0x67,0x2b}};

void Trace(wchar_t const* event, unsigned long value = 0) noexcept {
    wchar_t path[MAX_PATH]{};
    DWORD length = GetTempPathW(ARRAYSIZE(path), path);
    if (!length || length >= ARRAYSIZE(path) - 48) return;
    swprintf(path + length, ARRAYSIZE(path) - length, L"ydesk-shell-panels-%lu.log", GetCurrentProcessId());
    if (FILE* file = _wfopen(path, L"a")) {
        fwprintf(file, L"%llu t=%lu %ls %lu\n", GetTickCount64(), GetCurrentThreadId(), event, value);
        fclose(file);
    }
}

Surface HostSurface() {
    wchar_t path[MAX_PATH]{};
    DWORD count = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!count || count >= ARRAYSIZE(path)) return {};
    auto* name = wcsrchr(path, L'\\');
    if (!name) return {};
    if (_wcsicmp(name + 1, L"ShellHost.exe") == 0) return Surface::QuickSettings;
    if (_wcsicmp(name + 1, L"ShellExperienceHost.exe") == 0) return Surface::Notifications;
    if (_wcsicmp(name + 1, L"explorer.exe") == 0) return Surface::TrayOverflow;
    return {};
}

bool IsCard(Surface surface, std::wstring_view name) {
    if (surface == Surface::QuickSettings)
        return name == L"ControlCenterRegion" || name == L"MediaTransportControlsRegion" || name == L"FullScreenPageRoot";
    if (surface == Surface::TrayOverflow) return name == L"OverflowFlyoutBackgroundBorder";
    return name == L"NotificationCenterGrid" || name == L"CalendarCenterGrid";
}
bool OnScreen(HWND window) {
    DWORD cloak = 0;
    return IsWindowVisible(window) &&
        (FAILED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof(cloak))) || !cloak);
}
HWND OwnerWindow(Surface surface) {
    if (surface == Surface::TrayOverflow) {
        HWND window = FindWindowW(L"TopLevelWindowForOverflowXamlIsland", nullptr);
        DWORD pid = 0;
        if (window && GetWindowThreadProcessId(window, &pid) && pid == GetCurrentProcessId() && OnScreen(window)) return window;
        return nullptr;
    }
    HWND foreground = GetForegroundWindow();
    DWORD foregroundPid = 0;
    if (foreground && GetWindowThreadProcessId(foreground, &foregroundPid) &&
        foregroundPid == GetCurrentProcessId() && OnScreen(foreground)) {
        wchar_t cls[64]{};
        GetClassNameW(foreground, cls, ARRAYSIZE(cls));
        if (surface == Surface::QuickSettings && !wcscmp(cls, L"ControlCenterWindow")) return foreground;
        if (surface == Surface::Notifications && !wcscmp(cls, L"Windows.UI.Core.CoreWindow")) return foreground;
    }
    struct Search { Surface surface; HWND focused; HWND owner = nullptr; } search{surface, GetForegroundWindow()};
    EnumWindows([](HWND window, LPARAM arg) -> BOOL {
        auto& search = *reinterpret_cast<Search*>(arg);
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        if (pid != GetCurrentProcessId()) return TRUE;
        if (!OnScreen(window)) return TRUE;
        wchar_t cls[64]{};
        GetClassNameW(window, cls, ARRAYSIZE(cls));
        if (search.surface == Surface::QuickSettings) {
            if (wcscmp(cls, L"ControlCenterWindow")) return TRUE;
            search.owner = window;
            return FALSE;
        }
        if (wcscmp(cls, L"Windows.UI.Core.CoreWindow")) return TRUE;
        wchar_t title[64]{};
        GetWindowTextW(window, title, ARRAYSIZE(title));
        if (!wcscmp(title, L"Notification Center") || !wcscmp(title, L"通知中心")) {
            search.owner = window;
            return FALSE;
        }
        if (search.focused == window && !wcscmp(title, L"Windows Shell Experience Host")) search.owner = window;
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.owner;
}

struct Card {
    InstanceHandle handle;
    winrt::weak_ref<xaml::FrameworkElement> element;
    xaml::DependencyProperty property{nullptr};
    foundation::IInspectable previous{nullptr};
    xaml::Media::SolidColorBrush replacement{nullptr};
};

void Restore(Card& card) noexcept {
    if (!card.replacement) return;
    try {
        if (auto element = card.element.get(); element && element.ReadLocalValue(card.property) == card.replacement) {
            if (card.previous == xaml::DependencyProperty::UnsetValue()) element.ClearValue(card.property);
            else element.SetValue(card.property, card.previous);
        }
    } catch (...) {}
    card.replacement = nullptr;
    card.previous = nullptr;
}

struct Panel {
    Surface surface;
    std::shared_ptr<std::atomic_bool> running;
    xaml::DispatcherTimer timer;
    std::vector<Card> cards;
    std::vector<winrt::weak_ref<xaml::UIElement>> roots;
    protocol::Layout published;
    HWND owner = nullptr;
    winrt::event_token tick{};
    bool updating = false;
    bool reportedNoOwner = false, reportedNoGeometry = false;
    ULONGLONG nextDiscovery = 0;

    Panel(Surface type, std::shared_ptr<std::atomic_bool> flag) : surface(type), running(std::move(flag)) {}

    void Track(xaml::FrameworkElement const& element, InstanceHandle handle) {
        for (auto const& card : cards) if (card.element.get() == element) return;
        xaml::DependencyProperty property{nullptr};
        if (element.try_as<xaml::Controls::Grid>()) property = xaml::Controls::Panel::BackgroundProperty();
        else if (element.try_as<xaml::Controls::Border>()) property = xaml::Controls::Border::BackgroundProperty();
        if (!property) return;
        Trace(element.Name().c_str());
        cards.push_back({handle, winrt::make_weak(element), property});
    }

    void ObserveRoot(xaml::FrameworkElement const& element) {
        if (surface != Surface::Notifications) return;
        auto root = element.XamlRoot();
        if (!root) return;
        auto content = root.Content();
        if (!content) return;
        std::erase_if(roots, [](auto const& item) { return !item.get(); });
        for (auto const& item : roots) if (item.get() == content) return;
        if (roots.size() < 8) roots.push_back(winrt::make_weak(content));
    }

    void DiscoverNotificationCards() {
        auto now = GetTickCount64();
        if (surface != Surface::Notifications || now < nextDiscovery) return;
        nextDiscovery = now + 250;
        std::erase_if(roots, [](auto const& item) { return !item.get(); });
        std::vector<xaml::DependencyObject> pending;
        for (auto const& root : roots) if (auto content = root.get()) pending.push_back(content);
        for (unsigned budget = 800; budget && !pending.empty(); --budget) {
            auto element = std::move(pending.back());
            pending.pop_back();
            if (auto framework = element.try_as<xaml::FrameworkElement>(); framework && IsCard(surface, framework.Name()))
                Track(framework, 0);
            for (int index = xaml::Media::VisualTreeHelper::GetChildrenCount(element); index > 0; --index)
                pending.push_back(xaml::Media::VisualTreeHelper::GetChild(element, index - 1));
        }
    }

    void Clear() {
        for (auto& card : cards) Restore(card);
        if (owner && IsWindow(owner)) protocol::Clear(owner, surface != Surface::TrayOverflow);
        owner = nullptr;
        published = {};
    }

    bool Sample(xaml::FrameworkElement const& card, SIZE size, RECT& rect) {
        auto root = card.XamlRoot();
        if (!root || card.Visibility() != xaml::Visibility::Visible || card.ActualWidth() < 8 || card.ActualHeight() < 8) return false;
        auto transform = card.TransformToVisual(nullptr);
        auto bounds = transform.TransformBounds({0, 0, static_cast<float>(card.ActualWidth()), static_cast<float>(card.ActualHeight())});
        auto scale = root.RasterizationScale();
        if (!std::isfinite(bounds.X) || !std::isfinite(bounds.Y) || !std::isfinite(bounds.Width) ||
            !std::isfinite(bounds.Height) || !std::isfinite(scale) || scale < 0.5 || scale > 8) return false;
        RECT sample{std::lround(bounds.X * scale), std::lround(bounds.Y * scale),
                    std::lround((bounds.X + bounds.Width) * scale), std::lround((bounds.Y + bounds.Height) * scale)};
        RECT clip{0, 0, size.cx, size.cy};
        return IntersectRect(&rect, &sample, &clip) && rect.right - rect.left >= 8 && rect.bottom - rect.top >= 8;
    }

    void Update() {
        auto receiver = FindWindowW(protocol::kReceiverClass, nullptr);
        auto window = receiver ? OwnerWindow(surface) : nullptr;
        RECT windowRect{};
        if (!window || !GetWindowRect(window, &windowRect)) {
            if (!reportedNoOwner) Trace(receiver ? L"panel owner unavailable" : L"receiver unavailable");
            reportedNoOwner = true;
            Clear();
            return;
        }
        reportedNoOwner = false;
        if (owner != window) { Clear(); owner = window; Trace(L"owner matched"); }
        if (cards.size() < 2) DiscoverNotificationCards();
        protocol::Layout layout;
        layout.surface = surface;
        layout.size = {windowRect.right - windowRect.left, windowRect.bottom - windowRect.top};
        for (auto& card : cards) {
            auto element = card.element.get();
            if (element && layout.count < layout.cards.size() && Sample(element, layout.size, layout.cards[layout.count]))
                ++layout.count;
            else Restore(card);
        }
        std::erase_if(cards, [](Card const& card) { return !card.element.get(); });
        if (layout.count == 0) {
            if (!reportedNoGeometry) Trace(L"card bounds unavailable");
            reportedNoGeometry = true;
            Clear();
            return;
        }
        reportedNoGeometry = false;
        if (!protocol::SameGeometry(layout, published)) {
            for (auto& card : cards) Restore(card);
            static thread_local UINT_PTR sequence = GetTickCount64();
            layout.sequence = ++sequence;
            if (!protocol::Publish(window, layout, surface != Surface::TrayOverflow)) { Trace(L"layout rejected"); Clear(); return; }
            if (!published.sequence) Trace(L"layout published", static_cast<unsigned long>(layout.count));
            published = layout;
            return;
        }
        bool ready = protocol::Presented(receiver, window, published.sequence, surface != Surface::TrayOverflow);
        size_t next = 0;
        for (auto& card : cards) {
            auto element = card.element.get();
            RECT rect{};
            if (!ready || !element || !Sample(element, layout.size, rect)) { Restore(card); continue; }
            if (next >= published.count || !EqualRect(&rect, &published.cards[next++])) { Restore(card); continue; }
            if (card.replacement || element.GetBindingExpression(card.property)) continue;
            card.previous = element.ReadLocalValue(card.property);
            card.replacement = xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{
                surface == Surface::Notifications ? uint8_t{1} : uint8_t{0}, 0x10, 0x10, 0x10});
            element.SetValue(card.property, card.replacement);
            Trace(L"native background handed off");
        }
    }

    void Start(std::shared_ptr<Panel> const& self) {
        timer.Interval(std::chrono::milliseconds(33));
        tick = timer.Tick([self](auto const&, auto const&) {
            if (self->updating) return;
            self->updating = true;
            struct Finish { bool& updating; ~Finish() { updating = false; } } finish{self->updating};
            if (!self->running->load() || (self->cards.empty() && self->roots.empty())) {
                self->Clear();
                self->timer.Stop();
                self->timer.Tick(self->tick);
                return;
            }
            try { self->Update(); } catch (...) {
                Trace(L"update exception", static_cast<unsigned long>(winrt::to_hresult()));
                self->Clear();
            }
        });
        timer.Start();
    }
};

thread_local std::weak_ptr<Panel> t_panel;

struct Session {
    winrt::com_ptr<IUnknown> site;
    winrt::com_ptr<IXamlDiagnostics> diagnostics;
    winrt::com_ptr<IVisualTreeService3> service;
    std::shared_ptr<std::atomic_bool> running = std::make_shared<std::atomic_bool>(true);
    std::mutex subscription;
    std::atomic_bool advised = false;
    bool hardwareOnly = false;
    bool persistentHardware = false;
};

void TraceHardware(wchar_t const* event, wchar_t const* indicator) {
    wchar_t message[120]{};
    swprintf(message, ARRAYSIZE(message), L"%ls %ls", event, indicator);
    Trace(message);
}

HWND HardwareController() {
    auto trial = FindWindowW(ydesk::hardware_osd::kTrialWindow, nullptr);
    if (protocol::Value(trial, ydesk::hardware_osd::kTrialMode)) return trial;
    auto receiver = FindWindowW(protocol::kHardwareReceiverClass, nullptr);
    return protocol::Value(receiver, ydesk::hardware_osd::kTrialMode) == 3 ? receiver : nullptr;
}

// The tray and OSD use the same Explorer observer. Keep the preview scoped to
// the controller's lifetime and leave the shared root untouched between trials.
void WatchHardwareOsd(xaml::Controls::Grid const& root, std::shared_ptr<std::atomic_bool> const& running) {
    namespace osd = ydesk::hardware_osd;
    static thread_local winrt::weak_ref<xaml::Controls::Grid> priorRoot;
    static thread_local std::weak_ptr<std::atomic_bool> priorSession;
    if (priorRoot.get() == root && priorSession.lock() == running) return;
    auto style = std::make_shared<osd::Style>(osd::Style{.trace = TraceHardware});
    auto token = std::make_shared<winrt::event_token>();
    xaml::DispatcherTimer timer;
    timer.Interval(std::chrono::milliseconds{16});
    *token = timer.Tick([weak = winrt::make_weak(root), running, style, token, lastMode = UINT_PTR{}]
                        (auto const& sender, auto const&) mutable {
        auto grid = weak.get();
        bool done = !grid || !running->load();
        auto timer = sender.template try_as<xaml::DispatcherTimer>();
        try {
            if (!done) {
                auto controller = HardwareController();
                auto mode = protocol::Value(controller, osd::kTrialMode);
                if (mode && !osd::HardwareRoot(grid)) mode = 0;
                if (mode != lastMode) {
                    style->Stop();
                    style->lastIndicator = nullptr;
                    style->failed = false;
                    if (timer) timer.Interval(std::chrono::milliseconds{mode ? 24 : 160});
                    lastMode = mode;
                }
                if (mode) {
                    if (protocol::Value(controller, osd::kTrialSeen) != GetCurrentProcessId())
                        protocol::Put(controller, osd::kTrialSeen, GetCurrentProcessId());
                    style->Tick(grid, mode == 2);
                }
            }
        } catch (...) {
            Trace(L"hardware OSD style failed", static_cast<unsigned long>(winrt::to_hresult()));
            done = true;
        }
        if (!done) return;
        try { style->Stop(); } catch (...) {}
        if (timer) {
            timer.Stop();
            timer.Tick(*token);
        }
    });
    priorRoot = winrt::make_weak(root);
    priorSession = running;
    timer.Start();
    Trace(L"Found hardware OSD root");
}

HWND HardwareIsland() {
    HWND window = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), [](HWND candidate, LPARAM data) -> BOOL {
        wchar_t name[64]{};
        if (!GetClassNameW(candidate, name, ARRAYSIZE(name)) ||
            wcscmp(name, L"XamlExplorerHostIslandWindow") ||
            !FindWindowExW(candidate, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr)) return TRUE;
        *reinterpret_cast<HWND*>(data) = candidate;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&window));
    return window;
}

xaml::Controls::Grid HardwareRootInView(xaml::DependencyObject const& start, bool nativeControl = false) {
    namespace osd = ydesk::hardware_osd;
    if (!start) return nullptr;
    std::vector<xaml::DependencyObject> pending{start};
    for (unsigned budget = 320; budget && !pending.empty(); --budget) {
        auto node = std::move(pending.back());
        pending.pop_back();
        if (auto grid = node.try_as<xaml::Controls::Grid>();
            osd::HardwareRoot(grid) || (nativeControl && grid && grid.Name() == osd::kRoot)) return grid;
        for (int i = xaml::Media::VisualTreeHelper::GetChildrenCount(node); i > 0; --i)
            pending.push_back(xaml::Media::VisualTreeHelper::GetChild(node, i - 1));
    }
    return nullptr;
}

#ifdef YDESK_HARDWARE_CONFIRMATOR_PREVIEW
bool HardwarePlateBounds(xaml::Controls::Grid const& grid, HWND island, RECT& plate, float& scale) {
    auto root = grid.XamlRoot();
    if (!root) return false;
    scale = static_cast<float>(root.RasterizationScale());
    if (!std::isfinite(scale) || scale < 0.75f || scale > 8.0f) return false;
    auto position = grid.TransformToVisual(nullptr).TransformBounds(
        {0, 0, static_cast<float>(grid.ActualWidth()), static_cast<float>(grid.ActualHeight())});
    POINT origin{};
    RECT bounds{};
    if (!ClientToScreen(island, &origin) || !GetWindowRect(island, &bounds)) return false;
    if (!std::isfinite(position.X) || !std::isfinite(position.Y) || !std::isfinite(position.Width) ||
        !std::isfinite(position.Height) || position.Width < 32 || position.Width > 1200 ||
        position.Height < 16 || position.Height > 160 || std::abs(position.X) > 1500 || std::abs(position.Y) > 400) return false;
    plate = {origin.x + static_cast<LONG>(std::lround(position.X * scale)),
             origin.y + static_cast<LONG>(std::lround(position.Y * scale)),
             origin.x + static_cast<LONG>(std::lround((position.X + position.Width) * scale)),
             origin.y + static_cast<LONG>(std::lround((position.Y + position.Height) * scale))};
    RECT overlap{};
    return IntersectRect(&overlap, &bounds, &plate) && EqualRect(&overlap, &plate);
}

class HardwareAnchor {
public:
    ~HardwareAnchor() { Clear(); }

    bool Place(HWND island, RECT& plate, float scale) {
        HWND dock = FindWindowW(L"YDeskDock", nullptr);
        auto monitor = MonitorFromWindow(island, MONITOR_DEFAULTTONEAREST);
        LONG shelf = static_cast<LONG>(reinterpret_cast<INT_PTR>(GetPropW(dock, L"YDesk.NormalWindowBottom")));
        if (!dock || !IsWindowVisible(dock) || !shelf || MonitorFromWindow(dock, MONITOR_DEFAULTTONULL) != monitor) {
            Clear();
            return true;
        }
        RECT window{};
        MONITORINFO info{sizeof(info)};
        if (!GetWindowRect(island, &window) || !GetMonitorInfoW(monitor, &info)) return false;
        LONG dx = info.rcMonitor.left + (info.rcMonitor.right - info.rcMonitor.left) / 2 -
                  (plate.left + (plate.right - plate.left) / 2);
        // NormalWindowBottom includes an eight-DIP gap above the full Dock.
        LONG dy = shelf - static_cast<LONG>(std::lround(8.0f * scale)) - plate.bottom;
        if (plate.top + dy < info.rcMonitor.top || plate.bottom + dy > info.rcMonitor.bottom) return false;
        m_position = {window.left + dx, window.top + dy};
        if (m_island != island) {
            Clear();
            if (!SetWindowSubclass(island, OnPosition, Id(), reinterpret_cast<DWORD_PTR>(this))) return false;
            m_island = island;
        }
        if ((dx || dy) && !SetWindowPos(island, nullptr, m_position.x, m_position.y, 0, 0,
                                        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER)) return false;
        OffsetRect(&plate, dx, dy);
        return true;
    }

    void Clear() {
        if (auto island = std::exchange(m_island, nullptr)) RemoveWindowSubclass(island, OnPosition, Id());
    }

private:
    UINT_PTR Id() const { return reinterpret_cast<UINT_PTR>(this); }
    static LRESULT CALLBACK OnPosition(HWND island, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        auto* self = reinterpret_cast<HardwareAnchor*>(data);
        if (message == WM_NCDESTROY) {
            RemoveWindowSubclass(island, OnPosition, id);
            self->m_island = nullptr;
        }
        auto result = DefSubclassProc(island, message, wp, lp);
        if (message == WM_WINDOWPOSCHANGING) {
            auto* position = reinterpret_cast<WINDOWPOS*>(lp);
            if (!(position->flags & (SWP_NOMOVE | SWP_HIDEWINDOW))) {
                position->x = self->m_position.x;
                position->y = self->m_position.y;
            }
        }
        return result;
    }

    HWND m_island = nullptr;
    POINT m_position{};
};

auto HoldHardwareOpacity(xaml::FrameworkElement const& element) {
    namespace animation = ydesk::pinyin::animation;
    animation::Storyboard storyboard;
    animation::DoubleAnimation hide;
    hide.To(0.0);
    hide.Duration(xaml::Duration{std::chrono::milliseconds{0}, xaml::DurationType::TimeSpan});
    hide.EnableDependentAnimation(true);
    animation::Storyboard::SetTarget(hide, element);
    animation::Storyboard::SetTargetProperty(hide, L"Opacity");
    storyboard.Children().Append(hide);
    storyboard.Begin();
    storyboard.SeekAlignedToLastTick(std::chrono::milliseconds{0});
    return storyboard;
}

bool WatchHardwareJelly(xaml::Controls::Grid const& grid, std::shared_ptr<std::atomic_bool> const& running,
                        wchar_t const* requested = nullptr) {
    namespace osd = ydesk::hardware_osd;
    static thread_local winrt::weak_ref<xaml::Controls::Grid> prior;
    static thread_local std::weak_ptr<std::atomic_bool> owner;
    static thread_local std::function<bool(wchar_t const*)> refresh;
    if (prior.get() == grid && owner.lock() == running && refresh) {
        return !requested || refresh(requested);
    }
    struct Plate {
        ydesk::pinyin::InHostGlass glass{true};
        ydesk::pinyin::BackgroundPair background;
        ydesk::pinyin::animation::Storyboard reveal{nullptr};
        HardwareAnchor anchor;
        ULONGLONG openingUntil = 0, geometrySince = 0;
        RECT localGeometry{};
        wchar_t const* expected = nullptr;
        wchar_t const* reported = nullptr;
        bool fallback = false;
        void Hold(xaml::Controls::Grid const& grid) {
            if (!reveal) reveal = HoldHardwareOpacity(grid);
        }
        void Show() {
            if (reveal) std::exchange(reveal, nullptr).Stop();
        }
        void Begin(xaml::Controls::Grid const& grid, wchar_t const* indicator, ULONGLONG now) {
            if (expected && !wcscmp(expected, indicator)) return;
            expected = indicator;
            openingUntil = now + 650;
            fallback = false;
            geometrySince = 0;
            localGeometry = {};
            Hold(grid);
        }
        bool Settled(HWND window, RECT geometry, ULONGLONG now) {
            RECT outer{};
            if (!GetWindowRect(window, &outer)) return false;
            OffsetRect(&geometry, -outer.left, -outer.top);
            if (!EqualRect(&geometry, &localGeometry)) {
                localGeometry = geometry;
                geometrySince = now;
            }
            return geometrySince && now - geometrySince >= 48;
        }
        void Clear() {
            Show();
            anchor.Clear();
            background.Stop();
            glass.Detach();
            glass.Withdraw();
            reported = nullptr;
        }
    };
    auto plate = std::make_shared<Plate>();
    xaml::DispatcherTimer timer;
    timer.Interval(std::chrono::milliseconds{16});
    auto token = std::make_shared<winrt::event_token>();
    auto update = [weak = winrt::make_weak(grid), plate, running](wchar_t const* requested) {
        auto grid = weak.get();
        auto controller = HardwareController();
        auto mode = protocol::Value(controller, osd::kTrialMode);
        bool stopped = !grid || !running->load() || mode != 3;
        try {
            if (!stopped && ydesk::LauncherGlassAllowed()) {
                auto now = GetTickCount64();
                HWND island = HardwareIsland();
                bool visible = island && IsWindowVisible(island);
                auto indicator = visible ? osd::VisibleIndicator(grid) : nullptr;
                bool darkText = grid.ActualTheme() == xaml::ElementTheme::Light;
                auto fill = darkText ? winrt::Windows::UI::Color{0x60, 0xF2, 0xF2, 0xF5}
                                     : winrt::Windows::UI::Color{0x42, 0x26, 0x26, 0x2A};
                if (requested && (!indicator || wcscmp(indicator, requested) || !plate->reported))
                    plate->Begin(grid, requested, now);
                else if (!requested && !plate->expected && indicator && (!plate->reported || wcscmp(plate->reported, indicator)))
                    plate->Begin(grid, indicator, now);
                if (plate->background.Active() && !plate->background.Applied({grid})) plate->background.Stop();
                if (!plate->background.Active()) {
                    float radius = ydesk::PanelRadius(grid.ActualWidth(), grid.ActualHeight());
                    plate->background.Start({grid}, fill, grid, radius > 0 ? radius : ydesk::kPanelRadius);
                }
                // The native show callback only prepares the tint and reveal.
                // Positioning, capture requests and graphics stay in the timer.
                if (requested) return true;
                RECT rect{};
                float scale = 0.0f;
                bool awaiting = plate->expected && now < plate->openingUntil;
                if (!visible) {
                    if (awaiting) return true;
                    plate->Show();
                    plate->anchor.Clear();
                    if (plate->glass.Attached()) { plate->glass.Detach(); plate->glass.Withdraw(); }
                    plate->background.SetColour(fill);
                    plate->expected = nullptr;
                    plate->reported = nullptr;
                    plate->fallback = false;
                    return true;
                }
                if (!indicator || (plate->expected && wcscmp(plate->expected, indicator))) {
                    if (!awaiting && plate->expected) {
                        plate->expected = nullptr;
                        plate->Show();
                    }
                    return true;
                }
                bool bounds = HardwarePlateBounds(grid, island, rect, scale);
                bool settled = bounds && plate->Settled(island, rect, now);
                bool positioned = bounds && plate->anchor.Place(island, rect, scale);
                if (!positioned || !plate->background.Applied({grid})) {
                    // Preserve the native indicator if Windows changes its template.
                    if (!awaiting) plate->Show();
                    return true;
                }
                if (plate->fallback) return true;
                plate->glass.SetTextDark(darkText);
                if (!plate->glass.Draw(grid, rect, rect, scale, island, nullptr, false, false,
                                       !wcscmp(indicator, L"volume"))) return true;
                bool ready = plate->glass.HasLiveFrame();
                if (awaiting && (!settled || !ready)) return true;
                if (ready) {
                    plate->background.SetColour({});
                } else if (plate->expected) {
                    // A failed capture keeps one translucent material for this opening.
                    plate->glass.Detach();
                    plate->glass.Withdraw();
                    plate->background.SetColour(fill);
                    plate->fallback = true;
                }
                plate->Show();
                if (plate->expected || !plate->reported || wcscmp(plate->reported, indicator)) {
                    TraceHardware(ready ? L"Native jelly applied" : L"Native backdrop unavailable", indicator);
                    if (wcscmp(indicator, L"volume") || !protocol::Value(controller, protocol::kNativeVolumeReady))
                        protocol::Put(controller, osd::kTrialSeen, GetCurrentProcessId());
                    plate->reported = indicator;
                }
                plate->expected = nullptr;
                return true;
            }
        } catch (...) { Trace(L"hardware jelly failed", static_cast<unsigned long>(winrt::to_hresult())); }
        try { plate->Clear(); } catch (...) {}
        return false;
    };
    *token = timer.Tick([update, weak = winrt::make_weak(grid), token](auto const& sender, auto const&) {
        if (update(nullptr)) return;
        if (prior.get() == weak.get()) { prior = {}; owner = {}; refresh = {}; }
        if (auto timer = sender.template try_as<xaml::DispatcherTimer>()) { timer.Stop(); timer.Tick(*token); }
    });
    prior = winrt::make_weak(grid);
    owner = running;
    refresh = update;
    timer.Start();
    return update(requested);
}

// The public PDB for this exact HardwareConfirmator build identifies the
// two ConfirmatorHostControl methods. The build's IConfirmatorHostControl
// thunks identify the displacement from the implementation to IInspectable.
// This preview leaves the existing shell diagnostics subscription alone.
using NativeLevel = void (STDMETHODCALLTYPE*)(void*, int);
NativeLevel originalVolume = nullptr;
NativeLevel originalBrightness = nullptr;
std::mutex nativePreviewMutex;
std::shared_ptr<std::atomic_bool> nativePreviewRunning;
std::atomic<HWND> nativeHardwareViewController = nullptr;
std::atomic_bool nativeVolumeStarting = false;
std::atomic_bool nativeHardwareBuildRejected = false;

std::shared_ptr<std::atomic_bool> CurrentNativeHardware() {
    std::lock_guard lock(nativePreviewMutex);
    return nativePreviewRunning && nativePreviewRunning->load() ? nativePreviewRunning : nullptr;
}

void WatchPersistentHardware(xaml::Controls::Grid const& grid, std::shared_ptr<std::atomic_bool> const& diagnostic) {
    // A diagnostic view may attach while the native callback is holding the
    // same first frame. Share its watcher instead of installing a second one.
    auto native = CurrentNativeHardware();
    WatchHardwareJelly(grid, native ? native : diagnostic);
}

xaml::Controls::Grid FindNativeHardwareGrid(xaml::FrameworkElement const& control) {
    auto grid = control.FindName(ydesk::hardware_osd::kRoot).try_as<xaml::Controls::Grid>();
    // This control comes directly from a checked native hardware callback.
    // Its first template may still lack the ancestors used by tree discovery.
    return grid ? grid : HardwareRootInView(control, true);
}

void HoldUntilHardwareTemplate(xaml::FrameworkElement const& control,
                               std::shared_ptr<std::atomic_bool> const& running, wchar_t const* indicator) {
    // Two level notifications can arrive before the first layout. Keep a
    // single cover for this control, then pass it to the normal grid reveal.
    static thread_local winrt::weak_ref<xaml::FrameworkElement> held;
    if (held.get() == control) return;
    xaml::DispatcherTimer timer;
    timer.Interval(std::chrono::milliseconds{16});
    auto token = std::make_shared<winrt::event_token>();
    auto reveal = HoldHardwareOpacity(control);
    auto weak = winrt::make_weak(control);
    auto deadline = GetTickCount64() + 1200;
    try {
        *token = timer.Tick([weak, running, indicator, deadline, token, reveal](auto const& sender, auto const&) {
            try {
                auto control = weak.get();
                if (control && running->load() &&
                    protocol::Value(HardwareController(), ydesk::hardware_osd::kTrialMode) == 3) {
                    if (auto grid = FindNativeHardwareGrid(control); grid && WatchHardwareJelly(grid, running, indicator))
                        TraceHardware(L"Prepared late template", indicator);
                    else if (GetTickCount64() < deadline) return;
                    else TraceHardware(L"Late template timed out", indicator);
                }
                if (held.get() == control) held = {};
            } catch (...) { Trace(L"hardware late template preparation failed", static_cast<unsigned long>(winrt::to_hresult())); }
            try {
                if (auto timer = sender.template try_as<xaml::DispatcherTimer>()) { timer.Stop(); timer.Tick(*token); }
            } catch (...) { Trace(L"hardware late template timer cleanup failed", static_cast<unsigned long>(winrt::to_hresult())); }
            try { reveal.Stop(); }
            catch (...) { Trace(L"hardware late template reveal cleanup failed", static_cast<unsigned long>(winrt::to_hresult())); }
        });
        timer.Start();
        held = weak;
    } catch (...) {
        reveal.Stop();
        throw;
    }
}

void ShowNativeLevel(NativeLevel original, void* implementation, int level, wchar_t const* indicator) {
    std::shared_ptr<std::atomic_bool> running;
    xaml::FrameworkElement control{nullptr};
    try {
        running = CurrentNativeHardware();
        if (running && implementation) {
            TraceHardware(L"Native entry", indicator);
            auto native = reinterpret_cast<::IInspectable*>(static_cast<unsigned char*>(implementation) + 0x18);
            foundation::IInspectable value{nullptr};
            winrt::copy_from_abi(value, native);
            control = value.try_as<xaml::FrameworkElement>();
            if (control && protocol::Value(HardwareController(), ydesk::hardware_osd::kTrialMode) == 3) {
                auto grid = FindNativeHardwareGrid(control);
                if (!grid) {
                    if (auto templated = control.try_as<xaml::Controls::Control>(); templated && templated.ApplyTemplate())
                        grid = FindNativeHardwareGrid(control);
                }
                if (grid) WatchHardwareJelly(grid, running, indicator);
                else HoldUntilHardwareTemplate(control, running, indicator);
            }
        }
    } catch (...) { Trace(L"hardware material before show failed", static_cast<unsigned long>(winrt::to_hresult())); }
    original(implementation, level);
    try {
        if (!control || !running || !running->load()) return;
        auto grid = FindNativeHardwareGrid(control);
        if (!grid) { TraceHardware(L"No native background in", indicator); return; }
        if (protocol::Value(HardwareController(), ydesk::hardware_osd::kTrialMode) == 3) WatchHardwareJelly(grid, running, indicator);
        else WatchHardwareOsd(grid, running);
    } catch (...) { Trace(L"native hardware callback failed", static_cast<unsigned long>(winrt::to_hresult())); }
}

void STDMETHODCALLTYPE ShowNativeVolume(void* control, int level) {
    ShowNativeLevel(originalVolume, control, level, L"volume");
}

void STDMETHODCALLTYPE ShowNativeBrightness(void* control, int level) {
    ShowNativeLevel(originalBrightness, control, level, L"brightness");
}

void RunNativeHardwarePreview(std::shared_ptr<std::atomic_bool> const& running, bool persistent, bool fromTray = false) {
    namespace osd = ydesk::hardware_osd;
    if (nativeHardwareBuildRejected.load()) return;
    HWND controller = nullptr;
    for (unsigned waited = 0; running->load() && waited < 40; ++waited) {
        auto window = FindWindowW(persistent ? protocol::kHardwareReceiverClass : osd::kTrialWindow, nullptr);
        if (protocol::Value(window, osd::kTrialMode)) { controller = window; break; }
        Sleep(100);
    }
    if (!controller || !running->load() || !protocol::Value(controller, osd::kTrialMode)) return;
    DWORD controllerPid = 0;
    GetWindowThreadProcessId(controller, &controllerPid);
    if (!controllerPid) return;
    if (persistent && !fromTray) nativeHardwareViewController.store(controller);
    {
        std::lock_guard lock(nativePreviewMutex);
        if (nativePreviewRunning) return;
        nativePreviewRunning = running;
    }
    struct ReleaseWorker {
        ~ReleaseWorker() {
            std::lock_guard lock(nativePreviewMutex);
            nativePreviewRunning.reset();
        }
    } releaseWorker;
    HMODULE module = nullptr;
    // Explorer loads the indicator only when it first opens, so the first
    // adjustment after a shell start drew the original panel while the hook
    // waited for it. The live adapter loads it from System32 itself and keeps
    // it loaded: both hooks then exist before the first indicator, and the
    // patched code can never be unloaded under it.
    bool preloaded = false;
    if (persistent && running->load() &&
        !GetModuleHandleW(L"Windows.Internal.HardwareConfirmator.dll")) {
        module = LoadLibraryExW(L"Windows.Internal.HardwareConfirmator.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        preloaded = module != nullptr;
        Trace(preloaded ? L"hardware confirmator preloaded" : L"hardware confirmator preload failed",
              preloaded ? 0 : GetLastError());
    }
    for (unsigned waited = 0; !module && running->load() && waited < 125; ++waited) {
        if (!protocol::Value(controller, osd::kTrialMode)) return;
        module = GetModuleHandleW(L"Windows.Internal.HardwareConfirmator.dll");
        if (module) break;
        Sleep(8);
    }
    if (!module) return;
    wchar_t path[MAX_PATH]{}, system[MAX_PATH]{};
    if (!GetSystemDirectoryW(system, ARRAYSIZE(system)) || !GetModuleFileNameW(module, path, ARRAYSIZE(path)) ||
        _wcsicmp(path, (std::wstring(system) + L"\\Windows.Internal.HardwareConfirmator.dll").c_str())) {
        if (preloaded) FreeLibrary(module);
        return;
    }
    auto base = reinterpret_cast<unsigned char*>(module);
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew >= 0x1000) return;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    constexpr unsigned char entry[] = {0x48,0x83,0xec,0x28,0x48,0x8d,0x41,0xe8,0x48,0xf7,0xd9,0x48,
                                       0x1b,0xc9,0x48,0x23,0xc8,0xe8,0x16,0,0,0};
    constexpr unsigned char implementation[] = {0x89,0x54,0x24,0x10,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9};
    // The two serviced builds share both IConfirmatorHostControl thunks
    // and implementation entry points. Keep the independent byte checks.
    auto stamp = nt->FileHeader.TimeDateStamp;
    bool supported = stamp == 0x78346850 ||  // 10.0.26100.9818
                     stamp == 0xf88bd980;    // 10.0.26100.10248
    auto volume = base + 0x3270c;
    auto brightness = base + 0x31c8c;
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        !supported || nt->OptionalHeader.SizeOfImage != 0x9a000 ||
        memcmp(base + 0x326e0, entry, sizeof(entry)) || memcmp(base + 0x31c60, entry, sizeof(entry)) ||
        memcmp(volume, implementation, sizeof(implementation)) || memcmp(brightness, implementation, sizeof(implementation))) {
        if (!nativeHardwareBuildRejected.exchange(true)) Trace(L"hardware confirmator build not matched", stamp);
        if (preloaded) FreeLibrary(module);
        return;
    }
    if (preloaded) {
        HMODULE pinned = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                           reinterpret_cast<LPCWSTR>(module), &pinned);
    }

    auto initialized = MH_Initialize();
    bool canHook = initialized == MH_OK || initialized == MH_ERROR_ALREADY_INITIALIZED;
    bool volumeReady = canHook &&
        (originalVolume || MH_CreateHook(volume, reinterpret_cast<void*>(&ShowNativeVolume),
                                         reinterpret_cast<void**>(&originalVolume)) == MH_OK) &&
        MH_EnableHook(volume) == MH_OK;
    bool brightnessReady = canHook &&
        (originalBrightness || MH_CreateHook(brightness, reinterpret_cast<void*>(&ShowNativeBrightness),
                                             reinterpret_cast<void**>(&originalBrightness)) == MH_OK) &&
        MH_EnableHook(brightness) == MH_OK;
    Trace(volumeReady ? L"native volume hook ready" : L"native volume hook failed");
    Trace(brightnessReady ? L"native brightness hook ready" : L"native brightness hook failed");
    if (volumeReady || brightnessReady) {
        try { ydesk::pinyin::WarmFieldShader(); }
        catch (...) { Trace(L"hardware shader warmup failed", static_cast<unsigned long>(winrt::to_hresult())); }
        if (persistent && volumeReady) protocol::Put(controller, protocol::kNativeVolumeReady, GetCurrentProcessId());
    }
    auto deadline = GetTickCount64() + 175000;
    while ((volumeReady || brightnessReady) && running->load() && (persistent || GetTickCount64() < deadline)) {
        DWORD pid = 0;
        if (!GetWindowThreadProcessId(controller, &pid) || pid != controllerPid ||
            !protocol::Value(controller, osd::kTrialMode)) break;
        // Startup hook readiness and the diagnostics view are separate.
        if (persistent && volumeReady && brightnessReady &&
            (!fromTray || nativeHardwareViewController.load() == controller) &&
            protocol::Value(controller, osd::kTrialSeen) != GetCurrentProcessId())
            protocol::Put(controller, osd::kTrialSeen, GetCurrentProcessId());
        Sleep(50);
    }
    running->store(false);
    if (volumeReady) MH_QueueDisableHook(volume);
    if (brightnessReady) MH_QueueDisableHook(brightness);
    if (volumeReady || brightnessReady) Trace(L"native hardware preview detached", MH_ApplyQueued());
    DWORD pid = 0;
    if (persistent && GetWindowThreadProcessId(controller, &pid) && pid == controllerPid) {
        RemovePropW(controller, protocol::kNativeVolumeReady);
        RemovePropW(controller, osd::kTrialSeen);
    }
    auto expected = controller;
    nativeHardwareViewController.compare_exchange_strong(expected, nullptr);
}
#endif

xaml::Controls::Grid QueryHardwareRoot(IXamlDiagnostics& diagnostics, HWND window, bool trace) {
    if (auto view = xaml::Window::Current()) {
        if (auto grid = HardwareRootInView(view.Content())) return grid;
    }
    winrt::com_ptr<::IInspectable> layer;
    auto layerResult = diagnostics.GetUiLayer(layer.put());
    if (trace) Trace(L"hardware island diagnostic layer", static_cast<unsigned long>(layerResult));
    if (SUCCEEDED(layerResult) && layer) {
        foundation::IInspectable value{nullptr};
        winrt::copy_from_abi(value, layer.get());
        if (auto node = value.try_as<xaml::UIElement>()) {
            if (auto root = node.XamlRoot()) {
                if (auto grid = HardwareRootInView(root.Content())) return grid;
            }
        }
    }
    RECT client{};
    if (!GetClientRect(window, &client) || IsRectEmpty(&client)) return nullptr;
    unsigned count = 0;
    InstanceHandle* handles = nullptr;
    auto result = diagnostics.HitTest(client, &count, &handles);
    std::unique_ptr<InstanceHandle, decltype(&CoTaskMemFree)> storage(handles, CoTaskMemFree);
    if (trace) Trace(L"hardware island diagnostic hit test", FAILED(result) ? static_cast<unsigned long>(result) : count);
    if (FAILED(result) || !handles) return nullptr;
    for (unsigned i = 0; i < std::min(count, 128u); ++i) {
        winrt::com_ptr<::IInspectable> raw;
        if (FAILED(diagnostics.GetIInspectableFromHandle(handles[i], raw.put())) || !raw) continue;
        foundation::IInspectable value{nullptr};
        winrt::copy_from_abi(value, raw.get());
        if (auto root = ydesk::hardware_osd::FindRoot(value.try_as<xaml::DependencyObject>())) return root;
    }
    return nullptr;
}

void ObserveHardwareIsland(std::shared_ptr<Session> const& session) {
    // SetSite runs on the selected island thread. The diagnostic site's
    // GetDispatcher can return the taskbar's shared dispatcher instead.
    xaml::DispatcherTimer timer;
    timer.Interval(std::chrono::milliseconds{32});
    auto token = std::make_shared<winrt::event_token>();
    *token = timer.Tick([session, token, observed = HWND{}, seen = HWND{}, wasVisible = false, retryAt = ULONGLONG{}]
                        (auto const& sender, auto const&) mutable {
        if (!session->running->load()) {
            if (auto timer = sender.template try_as<xaml::DispatcherTimer>()) {
                timer.Stop();
                timer.Tick(*token);
            }
            return;
        }
        auto trial = HardwareController();
        auto window = protocol::Value(trial, ydesk::hardware_osd::kTrialMode) ? HardwareIsland() : nullptr;
        if (!window) { observed = nullptr; seen = nullptr; return; }
        if (window == observed || !session->advised.load()) return;
        bool visible = IsWindowVisible(window);
        bool trace = std::exchange(seen, window) != window || wasVisible != visible;
        wasVisible = visible;
        auto now = GetTickCount64();
        if (!trace && now < retryAt) return;
        retryAt = now + (visible ? 32 : 600);
        if (trace) Trace(visible ? L"hardware island shown" : L"hardware island hidden");
        try {
            if (auto grid = QueryHardwareRoot(*session->diagnostics, window, trace)) {
#ifdef YDESK_HARDWARE_CONFIRMATOR_PREVIEW
                if (session->persistentHardware) WatchPersistentHardware(grid, session->running);
                else
#endif
                    WatchHardwareOsd(grid, session->running);
                observed = window;
            }
        } catch (...) { if (trace) Trace(L"hardware island query failed", static_cast<unsigned long>(winrt::to_hresult())); }
    });
    timer.Start();
    Trace(L"hardware island observer started");
}

class Tap final : public IObjectWithSite, public IVisualTreeServiceCallback {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (id == IID_IUnknown || id == IID_IObjectWithSite) *result = static_cast<IObjectWithSite*>(this);
        else if (id == __uuidof(IVisualTreeServiceCallback)) *result = static_cast<IVisualTreeServiceCallback*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto count = --m_refs;
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* site) override {
        try {
            std::shared_ptr<Session> next;
            if (site) {
                next = std::make_shared<Session>();
                next->site.copy_from(site);
                winrt::check_hresult(site->QueryInterface(__uuidof(IXamlDiagnostics), next->diagnostics.put_void()));
                winrt::check_hresult(site->QueryInterface(__uuidof(IVisualTreeService3), next->service.put_void()));
                BSTR data = nullptr;
                if (SUCCEEDED(next->diagnostics->GetInitializationData(&data)) && data) {
                    next->persistentHardware = !wcscmp(data, L"YDeskHardwareOsd");
                    next->hardwareOnly = next->persistentHardware || !wcscmp(data, L"YDeskHardwareOsdPreview");
                }
                SysFreeString(data);
            }
            std::shared_ptr<Session> previous;
            {
                std::lock_guard lock(m_sessionLock);
                previous = std::exchange(m_session, next);
            }
            if (previous) previous->running->store(false);
            if (next && next->hardwareOnly && m_surface == Surface::TrayOverflow) {
#ifdef YDESK_HARDWARE_CONFIRMATOR_PREVIEW
                std::thread([next] {
                    try { RunNativeHardwarePreview(next->running, next->persistentHardware); }
                    catch (...) { Trace(L"hardware adapter worker failed", static_cast<unsigned long>(winrt::to_hresult())); }
                }).detach();
                if (!next->persistentHardware) return S_OK;
#endif
                try { ObserveHardwareIsland(next); }
                catch (...) { Trace(L"hardware island dispatcher unavailable", static_cast<unsigned long>(winrt::to_hresult())); }
            }
            winrt::com_ptr<Tap> self;
            self.copy_from(this);
            // The subscription itself can dispatch to XAML's UI threads. Return
            // control to the diagnostic UI before registering the observer.
            std::thread([self, previous, next] {
                auto apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                if (previous) {
                    std::lock_guard lock(previous->subscription);
                    if (previous->advised) previous->service->UnadviseVisualTreeChange(self.get());
                }
                if (next) {
                    std::lock_guard lock(next->subscription);
                    if (next->running->load()) {
                        auto result = next->service->AdviseVisualTreeChange(self.get());
                        next->advised = SUCCEEDED(result);
                        Trace(L"visual tree subscription", static_cast<unsigned long>(result));
                    }
                }
                if (SUCCEEDED(apartment)) CoUninitialize();
            }).detach();
            return S_OK;
        } catch (...) {
            auto hr = winrt::to_hresult();
            Trace(L"site failed", static_cast<unsigned long>(hr));
            return hr;
        }
    }
    HRESULT STDMETHODCALLTYPE GetSite(REFIID id, void** result) override {
        auto session = CurrentSession();
        return session ? session->site->QueryInterface(id, result) : E_FAIL;
    }
    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation, VisualElement info, VisualMutationType mutation) override {
        try {
            auto session = CurrentSession();
            if (!session || !session->running->load()) return S_OK;
            static thread_local bool reportedEvent = false;
            if (!reportedEvent) { Trace(L"visual tree event"); reportedEvent = true; }
            auto panel = t_panel.lock();
            if (panel && panel->running != session->running) panel.reset();
            if (panel && panel->updating) return S_OK;
            if (mutation == Remove) {
                if (panel) {
                    panel->updating = true;
                    std::erase_if(panel->cards, [&](Card& card) {
                    if (card.handle != info.Handle) return false;
                    Restore(card);
                    return true;
                    });
                    panel->updating = false;
                }
                return S_OK;
            }
            if (mutation != Add) return S_OK;
            std::wstring_view type = info.Type ? info.Type : L"";
            bool named = info.Name && IsCard(m_surface, info.Name);
            static thread_local unsigned samples = 0;
            if (samples++ < 12 && info.Type) Trace(info.Type);
            bool grid = type == L"Grid" || type.ends_with(L".Grid");
            bool border = type == L"Border" || type.ends_with(L".Border");
            bool hardware = m_surface == Surface::TrayOverflow &&
                (grid || type.ends_with(L".Slider") || type == L"Slider");
            if (!named && !hardware && ((!grid && !border) || (m_surface == Surface::TrayOverflow && !border)))
                return S_OK;
            winrt::com_ptr<::IInspectable> value;
            auto result = session->diagnostics->GetIInspectableFromHandle(info.Handle, value.put());
            if (FAILED(result) || !value) {
                if (named) Trace(L"named card lookup failed", static_cast<unsigned long>(result));
                return S_OK;
            }
            foundation::IInspectable projected{nullptr};
            winrt::copy_from_abi(projected, value.get());
            if (hardware) {
                if (auto node = projected.try_as<xaml::DependencyObject>()) {
                    // XAML can report the root before its host and slider
                    // templates are loaded. The watcher checks identity again
                    // before it acknowledges or changes any properties.
                    if (auto root = ydesk::hardware_osd::FindNamedRoot(node)) {
#ifdef YDESK_HARDWARE_CONFIRMATOR_PREVIEW
                        if (session->persistentHardware) WatchPersistentHardware(root, session->running);
                        else
#endif
                            WatchHardwareOsd(root, session->running);
                    }
                }
            }
            if (session->hardwareOnly) return S_OK;
            auto element = projected.try_as<xaml::FrameworkElement>();
            if (!element) return S_OK;
            bool isCard = IsCard(m_surface, element.Name());
            if (!isCard && m_surface != Surface::Notifications) return S_OK;
            bool start = !panel;
            if (start) {
                panel = std::make_shared<Panel>(m_surface, session->running);
                t_panel = panel;
            }
            panel->ObserveRoot(element);
            if (isCard) panel->Track(element, info.Handle);
            if (start && (!panel->cards.empty() || !panel->roots.empty())) panel->Start(panel);
        } catch (...) { Trace(L"element exception", static_cast<unsigned long>(winrt::to_hresult())); }
        return S_OK;
    }

private:
    std::shared_ptr<Session> CurrentSession() {
        std::lock_guard lock(m_sessionLock);
        return m_session;
    }
    std::atomic<ULONG> m_refs{1};
    Surface m_surface = HostSurface();
    std::mutex m_sessionLock;
    std::shared_ptr<Session> m_session;
};

class Factory final : public IClassFactory {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (id != IID_IUnknown && id != IID_IClassFactory) return E_NOINTERFACE;
        *result = this;
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** result) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        if (HostSurface() == Surface{}) return E_ACCESSDENIED;
        try {
            auto* tap = new Tap;
            HRESULT hr = tap->QueryInterface(id, result);
            tap->Release();
            return hr;
        } catch (...) { return winrt::to_hresult(); }
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }
};

Factory g_factory;
}  // namespace

extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllGetClassObject(REFCLSID clsid, REFIID id, void** result) {
    auto target = HostSurface();
    bool accepted = clsid == kTapId || (clsid == kNotificationTapId && target == Surface::Notifications) ||
        (clsid == kTrayTapId && target == Surface::TrayOverflow);
    if (target == Surface{} || !accepted)
        return CLASS_E_CLASSNOTAVAILABLE;
#ifdef YDESK_TRAY_VOLUME_BOOTSTRAP
    if (clsid == kTrayTapId) ydesk::hardware_volume::StartFromTray();
#endif
    Trace(L"class factory");
    return g_factory.QueryInterface(id, result);
}

// The preview restores the original brushes on receiver shutdown. Leave the
// diagnostic callback resident until the host releases its XAML session.
extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllCanUnloadNow() { return S_FALSE; }

#ifdef YDESK_HARDWARE_CONFIRMATOR_PREVIEW
extern "C" __declspec(dllexport) BOOL WINAPI YDeskStartNativeVolume() noexcept {
    if (nativeHardwareBuildRejected.load()) return FALSE;
    DWORD shell = 0;
    GetWindowThreadProcessId(GetShellWindow(), &shell);
    auto controller = FindWindowW(protocol::kHardwareReceiverClass, nullptr);
    if (shell != GetCurrentProcessId() || protocol::Value(controller, protocol::kHardwareMode) != 3) return FALSE;
    if (protocol::Value(controller, protocol::kNativeVolumeReady) == shell || nativeVolumeStarting.exchange(true)) return TRUE;
    try {
        HMODULE pinned = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                                reinterpret_cast<LPCWSTR>(&YDeskStartNativeVolume), &pinned)) {
            nativeVolumeStarting.store(false);
            return FALSE;
        }
        std::thread([] {
            try { RunNativeHardwarePreview(std::make_shared<std::atomic_bool>(true), true, true); }
            catch (...) { Trace(L"native volume startup failed", static_cast<unsigned long>(winrt::to_hresult())); }
            nativeVolumeStarting.store(false);
        }).detach();
        return TRUE;
    } catch (...) {
        nativeVolumeStarting.store(false);
        return FALSE;
    }
}
#endif
