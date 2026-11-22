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
#ifdef YDESK_HARDWARE_CONFIRMATOR_PREVIEW
#include <MinHook.h>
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
    if (auto trial = FindWindowW(ydesk::hardware_osd::kTrialWindow, nullptr)) return trial;
    auto receiver = FindWindowW(protocol::kReceiverClass, nullptr);
    return protocol::Value(receiver, ydesk::hardware_osd::kTrialMode) == 2 ? receiver : nullptr;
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

xaml::Controls::Grid HardwareRootInView(xaml::DependencyObject const& start) {
    namespace osd = ydesk::hardware_osd;
    if (!start) return nullptr;
    std::vector<xaml::DependencyObject> pending{start};
    for (unsigned budget = 320; budget && !pending.empty(); --budget) {
        auto node = std::move(pending.back());
        pending.pop_back();
        if (auto grid = node.try_as<xaml::Controls::Grid>(); osd::HardwareRoot(grid)) return grid;
        for (int i = xaml::Media::VisualTreeHelper::GetChildrenCount(node); i > 0; --i)
            pending.push_back(xaml::Media::VisualTreeHelper::GetChild(node, i - 1));
    }
    return nullptr;
}

#ifdef YDESK_HARDWARE_CONFIRMATOR_PREVIEW
// The public PDB for this exact HardwareConfirmator build identifies the
// two ConfirmatorHostControl methods. The build's IConfirmatorHostControl
// thunks identify the displacement from the implementation to IInspectable.
// This preview leaves the existing shell diagnostics subscription alone.
using NativeLevel = void (STDMETHODCALLTYPE*)(void*, int);
NativeLevel originalVolume = nullptr;
NativeLevel originalBrightness = nullptr;
std::mutex nativePreviewMutex;
std::shared_ptr<std::atomic_bool> nativePreviewRunning;

void ShowNativeLevel(NativeLevel original, void* implementation, int level, wchar_t const* indicator) {
    original(implementation, level);
    try {
        std::shared_ptr<std::atomic_bool> running;
        {
            std::lock_guard lock(nativePreviewMutex);
            running = nativePreviewRunning;
        }
        if (!running || !running->load() || !implementation) return;
        TraceHardware(L"Native entry", indicator);
        auto native = reinterpret_cast<::IInspectable*>(static_cast<unsigned char*>(implementation) + 0x18);
        foundation::IInspectable value{nullptr};
        winrt::copy_from_abi(value, native);
        auto control = value.try_as<xaml::FrameworkElement>();
        if (!control) { TraceHardware(L"No native XAML control for", indicator); return; }
        auto grid = control.FindName(ydesk::hardware_osd::kRoot).try_as<xaml::Controls::Grid>();
        if (!ydesk::hardware_osd::HardwareRoot(grid)) grid = HardwareRootInView(control);
        if (grid) WatchHardwareOsd(grid, running);
        else TraceHardware(L"No native background in", indicator);
    } catch (...) { Trace(L"native hardware callback failed", static_cast<unsigned long>(winrt::to_hresult())); }
}

void STDMETHODCALLTYPE ShowNativeVolume(void* control, int level) {
    ShowNativeLevel(originalVolume, control, level, L"volume");
}

void STDMETHODCALLTYPE ShowNativeBrightness(void* control, int level) {
    ShowNativeLevel(originalBrightness, control, level, L"brightness");
}

void RunNativeHardwarePreview(std::shared_ptr<std::atomic_bool> const& running, bool persistent) {
    namespace osd = ydesk::hardware_osd;
    HWND controller = nullptr;
    for (unsigned waited = 0; running->load() && waited < 40 && !controller; ++waited) {
        controller = persistent ? FindWindowW(protocol::kReceiverClass, nullptr) : FindWindowW(osd::kTrialWindow, nullptr);
        if (!controller) Sleep(100);
    }
    if (!controller || !running->load() || !protocol::Value(controller, osd::kTrialMode)) return;
    DWORD controllerPid = 0;
    GetWindowThreadProcessId(controller, &controllerPid);
    if (!controllerPid) return;
    HMODULE module = GetModuleHandleW(L"Windows.Internal.HardwareConfirmator.dll");
    if (!module) return;
    wchar_t path[MAX_PATH]{}, system[MAX_PATH]{};
    if (!GetSystemDirectoryW(system, ARRAYSIZE(system)) || !GetModuleFileNameW(module, path, ARRAYSIZE(path)) ||
        _wcsicmp(path, (std::wstring(system) + L"\\Windows.Internal.HardwareConfirmator.dll").c_str())) return;
    auto base = reinterpret_cast<unsigned char*>(module);
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew >= 0x1000) return;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    constexpr unsigned char entry[] = {0x48,0x83,0xec,0x28,0x48,0x8d,0x41,0xe8,0x48,0xf7,0xd9,0x48,
                                       0x1b,0xc9,0x48,0x23,0xc8,0xe8,0x16,0,0,0};
    constexpr unsigned char implementation[] = {0x89,0x54,0x24,0x10,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9};
    auto volume = base + 0x3270c;
    auto brightness = base + 0x31c8c;
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt->FileHeader.TimeDateStamp != 0x78346850 || nt->OptionalHeader.SizeOfImage != 0x9a000 ||
        memcmp(base + 0x326e0, entry, sizeof(entry)) || memcmp(base + 0x31c60, entry, sizeof(entry)) ||
        memcmp(volume, implementation, sizeof(implementation)) || memcmp(brightness, implementation, sizeof(implementation))) {
        Trace(L"hardware confirmator build not matched");
        return;
    }

    {
        std::lock_guard lock(nativePreviewMutex);
        if (nativePreviewRunning) return;
        nativePreviewRunning = running;
    }
    auto initialized = MH_Initialize();
    bool ready = (initialized == MH_OK || initialized == MH_ERROR_ALREADY_INITIALIZED) &&
        (originalVolume || MH_CreateHook(volume, reinterpret_cast<void*>(&ShowNativeVolume),
                                         reinterpret_cast<void**>(&originalVolume)) == MH_OK) &&
        (originalBrightness || MH_CreateHook(brightness, reinterpret_cast<void*>(&ShowNativeBrightness),
                                             reinterpret_cast<void**>(&originalBrightness)) == MH_OK) &&
        MH_QueueEnableHook(volume) == MH_OK && MH_QueueEnableHook(brightness) == MH_OK && MH_ApplyQueued() == MH_OK;
    Trace(ready ? L"native hardware preview ready" : L"native hardware preview hook failed");
    auto deadline = GetTickCount64() + 175000;
    while (ready && running->load() && (persistent || GetTickCount64() < deadline)) {
        DWORD pid = 0;
        if (!GetWindowThreadProcessId(controller, &pid) || pid != controllerPid ||
            !protocol::Value(controller, osd::kTrialMode)) break;
        if (persistent && protocol::Value(controller, osd::kTrialSeen) != GetCurrentProcessId())
            protocol::Put(controller, osd::kTrialSeen, GetCurrentProcessId());
        Sleep(50);
    }
    running->store(false);
    if (originalVolume) MH_QueueDisableHook(volume);
    if (originalBrightness) MH_QueueDisableHook(brightness);
    if (originalVolume || originalBrightness) Trace(L"native hardware preview detached", MH_ApplyQueued());
    std::lock_guard lock(nativePreviewMutex);
    nativePreviewRunning.reset();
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
    timer.Interval(std::chrono::milliseconds{110});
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
        auto trial = FindWindowW(ydesk::hardware_osd::kTrialWindow, nullptr);
        auto window = protocol::Value(trial, ydesk::hardware_osd::kTrialMode) ? HardwareIsland() : nullptr;
        if (!window) { observed = nullptr; seen = nullptr; return; }
        if (window == observed || !session->advised.load()) return;
        bool visible = IsWindowVisible(window);
        bool trace = std::exchange(seen, window) != window || wasVisible != visible;
        wasVisible = visible;
        auto now = GetTickCount64();
        if (!trace && now < retryAt) return;
        retryAt = now + (visible ? 110 : 600);
        if (trace) Trace(visible ? L"hardware island shown" : L"hardware island hidden");
        try {
            if (auto grid = QueryHardwareRoot(*session->diagnostics, window, trace)) {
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
                std::thread([next] { RunNativeHardwarePreview(next->running, next->persistentHardware); }).detach();
                return S_OK;
#else
                try { ObserveHardwareIsland(next); }
                catch (...) { Trace(L"hardware island dispatcher unavailable", static_cast<unsigned long>(winrt::to_hresult())); }
#endif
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
                    if (auto root = ydesk::hardware_osd::FindNamedRoot(node))
                        WatchHardwareOsd(root, session->running);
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
    Trace(L"class factory");
    return g_factory.QueryInterface(id, result);
}

// The preview restores the original brushes on receiver shutdown. Leave the
// diagnostic callback resident until the host releases its XAML session.
extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllCanUnloadNow() { return S_FALSE; }
