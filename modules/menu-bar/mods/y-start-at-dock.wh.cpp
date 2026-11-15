// ==WindhawkMod==
// @id              y-start-at-dock
// @name            Y Start at the Dock
// @description     With the taskbar moved to the top as a menu bar, Start keeps opening from the bottom of the screen, out of the dock
// @version         0.9.0
// @author          Y Windows Desktop Customization
// @include         StartMenuExperienceHost.exe
// @architecture    x86-64
// @compilerOptions -lole32 -loleaut32 -lruntimeobject -lshell32 -luser32 -ladvapi32
// ==/WindhawkMod==

// Original work for the Y Windows Desktop Customization project.
// Prior art studied (public Windows symbol and element names only, no code
// copied): Windhawk "Taskbar on top for Windows 11", which moves Start the
// other way.

// ==WindhawkModReadme==
/*
# Y Start at the Dock

YDesk turns the Windows taskbar into a slim menu bar at the top of the screen
and puts its own dock at the bottom. Windows then lays Start out under the
menu bar. This mod lays Start out at the bottom instead, on the dock: Start's
window spans the work area, which ends at the dock, and Start's frame is
aligned to its bottom, raised by as much as the dock rises above the work
area (YDesk publishes the dock's top edge on its window). Start's own
animations are told the bottom edge, so it slides up out of the dock and back
down into it.

Nothing else changes: the taskbar, tray, Quick Settings and notifications stay
at the top. Disabling the mod gives Start back its own layout.
*/
// ==/WindhawkModReadme==

#include <windhawk_utils.h>

#include <roapi.h>
#include <winstring.h>

#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.h>

#include <algorithm>
#include <atomic>
#include <optional>

using namespace winrt::Windows::UI::Xaml;

namespace {

std::atomic<bool> g_unloading{false};

// ---- Start's animations follow the bottom edge ---------------------------------

// The redesigned Start's entrance and dismiss animations follow this edge.
using GetCurrentTaskbarEdge_t = int(WINAPI*)(void* pThis, int edge);
GetCurrentTaskbarEdge_t GetCurrentTaskbarEdge_Original;
int WINAPI GetCurrentTaskbarEdge_Hook(void* pThis, int edge) {
    int current = GetCurrentTaskbarEdge_Original(pThis, edge);
    return g_unloading ? current : 3;  // DockedAnimationTypes::TaskbarEdge::Bottom
}

// The location Start reads from the taskbar settings (screen edges, ABE_*).
using TaskbarSettings_Location_t = int(WINAPI*)(void* pThis);
TaskbarSettings_Location_t TaskbarSettings_Location_Original;
int WINAPI TaskbarSettings_Location_Hook(void* pThis) {
    int location = TaskbarSettings_Location_Original(pThis);
    return g_unloading ? location : ABE_BOTTOM;
}

bool HookStartMenu(HMODULE module) {
    // clang-format off
    WindhawkUtils::SYMBOL_HOOK hooks[] = {
        {
            {LR"(private: enum winrt::StartMenu::implementation::DockedAnimationTypes::TaskbarEdge __cdecl winrt::StartMenu::implementation::StartBlendedFlexFrame::GetCurrentTaskbarEdge(enum winrt::StartMenu::implementation::DockedAnimationTypes::TaskbarEdge))"},
            &GetCurrentTaskbarEdge_Original,
            GetCurrentTaskbarEdge_Hook,
            true,
        },
    };
    // clang-format on
    return WindhawkUtils::HookSymbols(module, hooks, ARRAYSIZE(hooks));
}

bool HookShellCommon(HMODULE module) {
    // clang-format off
    WindhawkUtils::SYMBOL_HOOK hooks[] = {
        {
            {LR"(public: enum winrt::WindowsUdk::UI::Shell::TaskbarLocation __cdecl winrt::WindowsUdk::UI::Shell::implementation::TaskbarSettings::Location(void))"},
            &TaskbarSettings_Location_Original,
            TaskbarSettings_Location_Hook,
            true,
        },
    };
    // clang-format on
    return WindhawkUtils::HookSymbols(module, hooks, ARRAYSIZE(hooks));
}

std::atomic<bool> g_startMenuHooked{false}, g_shellCommonHooked{false};

// Hooks each module once, whether it is loaded already or arrives later.
bool HookLoaded(HMODULE module) {
    bool hooked = false;
    if (module && module == GetModuleHandle(L"StartMenu.dll") && !g_startMenuHooked.exchange(true)) {
        hooked |= HookStartMenu(module);
    }
    if (module && module == GetModuleHandle(L"windowsudk.shellcommon.dll") && !g_shellCommonHooked.exchange(true)) {
        hooked |= HookShellCommon(module);
    }
    return hooked;
}

decltype(&LoadLibraryExW) LoadLibraryExW_Original;
HMODULE WINAPI LoadLibraryExW_Hook(LPCWSTR name, HANDLE file, DWORD flags) {
    HMODULE module = LoadLibraryExW_Original(name, file, flags);
    if (module && HookLoaded(module)) {
        Wh_ApplyHookOperations();
    }
    return module;
}

// ---- Start's frame sits on the dock (on Start's UI thread) -------------------------

winrt::weak_ref<FrameworkElement> g_frameRoot;
std::optional<Thickness> g_windowsMargin;  // what Windows set, restored on unload
std::optional<VerticalAlignment> g_windowsAlignment;
Thickness g_appliedMargin{};
bool g_applying = false;
int64_t g_alignmentToken = 0, g_marginToken = 0;
winrt::event_token g_visibilityToken{};
winrt::Windows::UI::Core::CoreDispatcher g_dispatcher{nullptr};

bool Same(Thickness const& a, Thickness const& b) {
    return a.Left == b.Left && a.Top == b.Top && a.Right == b.Right && a.Bottom == b.Bottom;
}

FrameworkElement FindNamed(DependencyObject const& parent, std::wstring_view name, int depth = 0) {
    if (depth > 8) {
        return nullptr;
    }
    int count = Media::VisualTreeHelper::GetChildrenCount(parent);
    for (int i = 0; i < count; i++) {
        auto child = Media::VisualTreeHelper::GetChild(parent, i);
        if (auto element = child.try_as<FrameworkElement>(); element && element.Name() == name) {
            return element;
        }
        if (auto found = FindNamed(child, name, depth + 1)) {
            return found;
        }
    }
    return nullptr;
}

HWND StartWindow() {
    HWND hwnd = nullptr;
    while ((hwnd = FindWindowEx(nullptr, hwnd, L"Windows.UI.Core.CoreWindow", nullptr))) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == GetCurrentProcessId()) {
            return hwnd;
        }
    }
    return nullptr;
}

// Where (in Start's units, from the top of its window) the frame's bottom
// belongs: as far above the dock's top edge as Windows keeps Start above the
// taskbar. YDesk publishes the edge (screen px) on its dock window as property
// 0x5944, an integer atom; without YDesk, the end of the work area.
constexpr double kGapAboveDock = 0;  // Start's frame has its own inset (about 14) below the panel
std::optional<double> WantedBottom() {
    HWND start = StartWindow();
    RECT window{};
    if (!start || !GetWindowRect(start, &window)) {
        return std::nullopt;
    }
    LONG edge = window.bottom;
    if (HWND dock = FindWindow(L"YDeskDock", nullptr)) {
        LONG top = static_cast<LONG>(reinterpret_cast<INT_PTR>(GetProp(dock, MAKEINTATOM(0x5944))));
        if (top > window.top && top <= window.bottom + 200) {
            edge = std::min(top, window.bottom);
        }
    }
    return (edge - window.top) * 96.0 / GetDpiForWindow(start) - kGapAboveDock;
}

void Apply();
void Correct();
double BottomMarginFor(FrameworkElement const& frame, double wanted);
std::optional<double> g_anchor;  // where the frame would end with no bottom margin (window DIPs)
DispatcherTimer g_settle{nullptr};

void SafeApply() {
    try {
        Apply();
    } catch (...) {
        Wh_Log(L"Apply failed %08X", winrt::to_hresult());
    }
}

void Track(FrameworkElement const& frame) {
    g_frameRoot = frame;
    auto again = [](DependencyObject const&, DependencyProperty const&) {
        if (!g_applying && !g_unloading) {
            SafeApply();
        }
    };
    g_alignmentToken = frame.RegisterPropertyChangedCallback(FrameworkElement::VerticalAlignmentProperty(), again);
    g_marginToken = frame.RegisterPropertyChangedCallback(FrameworkElement::MarginProperty(), again);
}

// Windows lays the frame out against the top edge (aligned to the top, its gap
// to the taskbar as the top margin); this mirrors that against the dock.
void Apply() {
    auto window = Window::Current();
    if (!window) {
        return;
    }
    auto content = window.Content().try_as<FrameworkElement>();
    if (!content || winrt::get_class_name(content) != L"StartMenu.StartBlendedFlexFrame") {
        return;
    }
    auto frame = g_frameRoot.get();
    if (!frame) {
        frame = FindNamed(content, L"FrameRoot");
        if (!frame) {
            Wh_Log(L"No FrameRoot");
            return;
        }
        Track(frame);
    }
    g_applying = true;
    Thickness margin = frame.Margin();
    if (!g_windowsMargin || !Same(margin, g_appliedMargin)) {
        g_windowsMargin = margin;
    }
    if (frame.VerticalAlignment() != VerticalAlignment::Bottom) {
        g_windowsAlignment = frame.VerticalAlignment();
    }
    Thickness windows = *g_windowsMargin;
    Thickness mine{windows.Left, windows.Bottom, windows.Right, windows.Top};
    if (auto wanted = WantedBottom(); wanted && g_anchor) {
        mine.Bottom = BottomMarginFor(frame, *wanted);
    }
    frame.VerticalAlignment(VerticalAlignment::Bottom);
    frame.Margin(mine);
    g_appliedMargin = mine;
    g_applying = false;
    // Measured, not assumed: once Start has come to rest, see where the frame
    // really ends. Measuring during the entrance animation would see it moving.
    if (!g_anchor) {
        if (!g_settle) {
            g_settle = DispatcherTimer();
            g_settle.Interval(std::chrono::milliseconds(600));
            g_settle.Tick([](auto const&, auto const&) {
                g_settle.Stop();
                try {
                    Correct();
                } catch (...) {
                    Wh_Log(L"Correct failed %08X", winrt::to_hresult());
                }
            });
        }
        g_settle.Stop();
        g_settle.Start();
    }
}

// The frame ends at (anchor - bottom margin); the margin that puts its end at
// `wanted`, kept so the frame stays inside Start's window.
double BottomMarginFor(FrameworkElement const& frame, double wanted) {
    double margin = *g_anchor - wanted;
    double room = *g_anchor - frame.ActualHeight() - frame.Margin().Top;
    return std::clamp(margin, 0.0, std::max(0.0, room));
}

void Correct() {
    auto frame = g_frameRoot.get();
    auto window = Window::Current();
    if (g_unloading || !frame || !window || !frame.IsLoaded() || frame.ActualHeight() <= 0 || window.Visible() == false) {
        return;
    }
    auto content = window.Content().try_as<UIElement>();
    auto wanted = WantedBottom();
    if (!content || !wanted) {
        return;
    }
    auto end = frame.TransformToVisual(content).TransformPoint({0, static_cast<float>(frame.ActualHeight())});
    g_anchor = end.Y + frame.Margin().Bottom;
    g_applying = true;
    Thickness mine = frame.Margin();
    mine.Bottom = BottomMarginFor(frame, *wanted);
    frame.Margin(mine);
    g_appliedMargin = mine;
    g_applying = false;
}

void Restore() {
    if (g_settle) {
        g_settle.Stop();
        g_settle = nullptr;
    }
    if (auto frame = g_frameRoot.get()) {
        if (g_alignmentToken) {
            frame.UnregisterPropertyChangedCallback(FrameworkElement::VerticalAlignmentProperty(), g_alignmentToken);
        }
        if (g_marginToken) {
            frame.UnregisterPropertyChangedCallback(FrameworkElement::MarginProperty(), g_marginToken);
        }
        if (g_windowsAlignment) {
            frame.VerticalAlignment(*g_windowsAlignment);
        }
        if (g_windowsMargin) {
            frame.Margin(*g_windowsMargin);
        }
    }
    g_alignmentToken = g_marginToken = 0;
    g_frameRoot = nullptr;
    if (g_visibilityToken) {
        if (auto window = Window::Current()) {
            window.VisibilityChanged(g_visibilityToken);
        }
        g_visibilityToken = {};
    }
}

void Init() {
    if (g_visibilityToken) {
        return;
    }
    auto window = Window::Current();
    if (!window) {
        return;
    }
    g_dispatcher = window.Dispatcher();
    g_visibilityToken = window.VisibilityChanged([](auto const&, winrt::Windows::UI::Core::VisibilityChangedEventArgs const& args) {
        if (args.Visible() && !g_unloading) {
            SafeApply();
        }
    });
    SafeApply();
}

// Start's XAML comes up on its UI thread with this activation.
using RoGetActivationFactory_t = decltype(&RoGetActivationFactory);
RoGetActivationFactory_t RoGetActivationFactory_Original;
HRESULT WINAPI RoGetActivationFactory_Hook(HSTRING classId, REFIID iid, void** factory) {
    thread_local bool inside = false;
    if (!inside && !g_unloading && wcscmp(WindowsGetStringRawBuffer(classId, nullptr), L"Windows.UI.Xaml.Hosting.XamlIsland") == 0) {
        inside = true;
        try {
            Init();
        } catch (...) {
            Wh_Log(L"Init failed %08X", winrt::to_hresult());
        }
        inside = false;
    }
    return RoGetActivationFactory_Original(classId, iid, factory);
}

}  // namespace

BOOL Wh_ModInit() {
    Wh_Log(L"Init");
    HookLoaded(GetModuleHandle(L"StartMenu.dll"));
    HookLoaded(GetModuleHandle(L"windowsudk.shellcommon.dll"));
    auto kernelBase = GetModuleHandle(L"kernelbase.dll");
    WindhawkUtils::SetFunctionHook(reinterpret_cast<decltype(&LoadLibraryExW)>(GetProcAddress(kernelBase, "LoadLibraryExW")),
                                   LoadLibraryExW_Hook, &LoadLibraryExW_Original);
    HMODULE winrt = GetModuleHandle(L"api-ms-win-core-winrt-l1-1-0.dll");
    WindhawkUtils::SetFunctionHook(reinterpret_cast<RoGetActivationFactory_t>(GetProcAddress(winrt, "RoGetActivationFactory")),
                                   RoGetActivationFactory_Hook, &RoGetActivationFactory_Original);
    return TRUE;
}

void Wh_ModBeforeUninit() {
    Wh_Log(L"Before uninit");
    g_unloading = true;
    // Windows' own layout back, on Start's UI thread, before this code goes away.
    if (g_dispatcher) {
        try {
            g_dispatcher.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal, [] { Restore(); }).get();
        } catch (...) {
        }
        g_dispatcher = nullptr;
    }
}

void Wh_ModUninit() {
    Wh_Log(L"Uninit");
}
