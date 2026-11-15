// ==WindhawkMod==
// @id              y-quiet-dock
// @name            Y Quiet Dock Motion
// @description     Calm dock-style magnification for the native Windows 11 taskbar with fixed hit targets
// @version         0.1.1
// @author          Y Windows Desktop Customization
// @include         explorer.exe
// @architecture    x86-64
// @compilerOptions -lole32 -loleaut32 -lruntimeobject -luser32
// ==/WindhawkMod==

// Original work for the Y Windows Desktop Customization project.
// Prior art studied (behaviour and public Windows symbol names only, no code
// copied): Windhawk "Taskbar Dock Animation" and "Windows 11 Taskbar Styler".

// ==WindhawkModReadme==
/*
# Y Quiet Dock Motion

Adds restrained, interruptible magnification to the real Windows 11 taskbar.

* Only the icon visual is transformed; the native button keeps its layout slot,
  so clicks, drag, right-click, Jump Lists, previews and tooltips stay native.
* Spring physics on the XAML render loop, which is detached when settled, so
  the mod costs nothing while the pointer is elsewhere.
* Respects the Windows "Animation effects" setting (Reduced motion).
* Disabling the mod restores every touched element.
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- magnification: 145
  $name: Peak magnification (%)
  $description: 100 disables magnification; 130-160 is the calm range
- reach: 110
  $name: Reach (px)
  $description: Distance from the pointer at which icons stop responding
- lift: 5
  $name: Lift (px)
  $description: How far the hovered icon rises
- spread: 55
  $name: Neighbour spread (%)
  $description: How much neighbours drift apart to make room (0 keeps them still)
- stiffness: 420
  $name: Spring stiffness
  $description: Higher is snappier; 300-600 feels natural
- respectReducedMotion: true
  $name: Respect Windows animation setting
- diagnosticsPath: ""
  $name: Diagnostics dump path
  $description: Optional file path; when set, the taskbar tree is written there once
*/
// ==/WindhawkModSettings==

#include <windhawk_utils.h>

#undef GetCurrentTime

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.h>

#include <atomic>
#include <cstdarg>
#include <cmath>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

using namespace winrt::Windows::UI::Xaml;
namespace Media = winrt::Windows::UI::Xaml::Media;
namespace Controls = winrt::Windows::UI::Xaml::Controls;
namespace Input = winrt::Windows::UI::Xaml::Input;

namespace {

struct Settings {
    double magnification = 1.45;
    double reach = 110.0;
    double lift = 5.0;
    double spread = 0.55;
    double stiffness = 420.0;
    bool respectReducedMotion = true;
    std::wstring diagnosticsPath;
};

Settings g_settings;
std::atomic<bool> g_unloading{false};
std::atomic<bool> g_diagnosticsWritten{false};

// One spring-driven value. Critically damped so motion never overshoots into
// a wobble, and every new target simply re-aims the running motion.
struct Spring {
    double value = 0.0;
    double velocity = 0.0;
    double target = 0.0;

    void Step(double dt, double stiffness) {
        double damping = 2.0 * std::sqrt(stiffness);
        double accel = (target - value) * stiffness - velocity * damping;
        velocity += accel * dt;
        value += velocity * dt;
    }

    bool Settled() const {
        return std::fabs(target - value) < 0.0005 &&
               std::fabs(velocity) < 0.0005;
    }

    void Snap() {
        value = target;
        velocity = 0.0;
    }
};

struct IconSlot {
    winrt::weak_ref<FrameworkElement> button;
    winrt::weak_ref<FrameworkElement> icon;
    winrt::weak_ref<FrameworkElement> hitPanel;
    Media::CompositeTransform transform{nullptr};
    Media::Transform originalTransform{nullptr};
    winrt::Windows::Foundation::Point originalOrigin{0, 0};
    bool originalHitTest = true;
    bool panelBackgroundAdded = false;
    double restCenterX = 0.0;
    double width = 0.0;
    double iconHeight = 0.0;
    Spring grow;   // 0..1 share of the configured magnification
    Spring shift;  // horizontal drift in px
};

struct DockState {
    winrt::weak_ref<FrameworkElement> frame;
    DWORD threadId = 0;
    std::vector<IconSlot> slots;
    bool pointerInside = false;
    double pointerX = 0.0;
    ULONGLONG lastScanTick = 0;
    size_t buttonSignature = 0;
};

// Keyed by the TaskbarFrame ABI pointer: one entry per taskbar (monitor).
std::unordered_map<void*, DockState> g_docks;
std::mutex g_docksMutex;

thread_local winrt::event_token t_renderingToken{};
thread_local bool t_renderingAttached = false;
thread_local ULONGLONG t_lastFrameTick = 0;

bool MotionAllowed() {
    if (g_settings.magnification <= 1.001) {
        return false;
    }
    if (g_settings.respectReducedMotion) {
        BOOL animations = TRUE;
        if (SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &animations,
                                 0) &&
            !animations) {
            return false;
        }
    }
    return true;
}

bool IsDockButtonClass(std::wstring_view className) {
    return className == L"Taskbar.TaskListButton" ||
           className == L"Taskbar.ExperienceToggleButton";
}

FrameworkElement FindNamedDescendant(DependencyObject const& root,
                                     std::wstring_view name,
                                     int depth = 0) {
    if (depth > 8) {
        return nullptr;
    }
    int count = Media::VisualTreeHelper::GetChildrenCount(root);
    for (int i = 0; i < count; i++) {
        auto child = Media::VisualTreeHelper::GetChild(root, i);
        if (auto fe = child.try_as<FrameworkElement>()) {
            if (fe.Name() == name) {
                return fe;
            }
        }
        if (auto found = FindNamedDescendant(child, name, depth + 1)) {
            return found;
        }
    }
    return nullptr;
}

void CollectButtons(DependencyObject const& root,
                    std::vector<FrameworkElement>& out,
                    int depth = 0) {
    if (depth > 24) {
        return;
    }
    int count = Media::VisualTreeHelper::GetChildrenCount(root);
    for (int i = 0; i < count; i++) {
        auto child = Media::VisualTreeHelper::GetChild(root, i);
        auto fe = child.try_as<FrameworkElement>();
        if (fe && IsDockButtonClass(winrt::get_class_name(fe))) {
            if (fe.Visibility() == Visibility::Visible &&
                fe.ActualWidth() > 0) {
                out.push_back(fe);
            }
            continue;
        }
        CollectButtons(child, out, depth + 1);
    }
}

// Appends one line to "<diagnosticsPath>.log" (bounded), only when the
// diagnostics setting is set.
void DiagLog(const wchar_t* format, ...) {
    static std::atomic<int> lines{0};
    if (g_settings.diagnosticsPath.empty() || lines++ > 800) {
        return;
    }
    wchar_t buffer[512] = {};
    va_list args;
    va_start(args, format);
    _vsnwprintf(buffer, ARRAYSIZE(buffer) - 1, format, args);
    buffer[ARRAYSIZE(buffer) - 1] = L'\0';
    va_end(args);
    std::wofstream out((g_settings.diagnosticsPath + L".log").c_str(),
                       std::ios::app);
    out << GetTickCount64() << L" t" << GetCurrentThreadId() << L" " << buffer
        << L"\n";
}

void DumpTree(DependencyObject const& node, std::wofstream& out, int depth) {
    if (depth > 30) {
        return;
    }
    auto fe = node.try_as<FrameworkElement>();
    out << std::wstring(depth * 2, L' ') << winrt::get_class_name(node).c_str();
    if (fe) {
        if (!fe.Name().empty()) {
            out << L"#" << fe.Name().c_str();
        }
        out << L"  [" << fe.ActualWidth() << L"x" << fe.ActualHeight() << L"]";
        if (auto panel = fe.try_as<Controls::Panel>()) {
            out << (panel.Background() ? L" bg" : L" nobg");
        } else if (auto border = fe.try_as<Controls::Border>()) {
            out << (border.Background() ? L" bg" : L" nobg");
        }
        if (!fe.IsHitTestVisible()) {
            out << L" nohit";
        }
        if (auto tf = fe.RenderTransform().try_as<Media::CompositeTransform>()) {
            out << L" composite sx=" << tf.ScaleX() << L" tx=" << tf.TranslateX();
        }
        if (fe.Visibility() != Visibility::Visible) {
            out << L" collapsed";
        }
    }
    out << L"\n";
    int count = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count; i++) {
        DumpTree(Media::VisualTreeHelper::GetChild(node, i), out, depth + 1);
    }
}

void WriteDiagnostics(FrameworkElement const& frame) {
    if (g_settings.diagnosticsPath.empty() ||
        g_diagnosticsWritten.exchange(true)) {
        return;
    }
    try {
        std::wofstream out(g_settings.diagnosticsPath.c_str());
        DependencyObject top = frame;
        // Walk up to the island root so the tray and siblings are included.
        while (auto parent = Media::VisualTreeHelper::GetParent(top)) {
            top = parent;
        }
        DumpTree(top, out, 0);
        DiagLog(L"tree written");
    } catch (...) {
        DiagLog(L"tree dump failed");
    }
}

void RestoreSlot(IconSlot& slot) {
    if (auto icon = slot.icon.get()) {
        icon.RenderTransform(slot.originalTransform);
        icon.RenderTransformOrigin(slot.originalOrigin);
        icon.IsHitTestVisible(slot.originalHitTest);
    }
    if (slot.panelBackgroundAdded) {
        if (auto panel = slot.hitPanel.get().try_as<Controls::Panel>()) {
            panel.Background(nullptr);
        }
    }
}

void RestoreDock(DockState& dock) {
    for (auto& slot : dock.slots) {
        try {
            RestoreSlot(slot);
        } catch (...) {
        }
    }
    dock.slots.clear();
}

// Builds the icon list. Rest positions come from the untouched buttons, so
// they stay valid however the icons are currently transformed.
void ScanDock(DockState& dock, FrameworkElement const& frame) {
    std::vector<FrameworkElement> buttons;
    CollectButtons(frame, buttons);

    size_t signature = buttons.size();
    for (auto const& b : buttons) {
        signature = signature * 31 + reinterpret_cast<size_t>(winrt::get_abi(b));
    }

    if (signature != dock.buttonSignature) {
        // Keep the springs of icons that survived so motion stays continuous.
        std::vector<IconSlot> previous = std::move(dock.slots);
        dock.slots.clear();
        for (auto const& button : buttons) {
            auto icon = FindNamedDescendant(button, L"Icon");
            if (!icon) {
                continue;
            }
            IconSlot slot;
            bool reused = false;
            for (auto& old : previous) {
                if (old.icon.get() == icon) {
                    slot = std::move(old);
                    old.icon = nullptr;
                    reused = true;
                    break;
                }
            }
            slot.button = button;
            if (!reused) {
                slot.icon = icon;
                slot.originalTransform = icon.RenderTransform();
                slot.originalOrigin = icon.RenderTransformOrigin();
                slot.originalHitTest = icon.IsHitTestVisible();
                slot.transform = Media::CompositeTransform();
                icon.RenderTransform(slot.transform);
                icon.RenderTransformOrigin({0.5f, 0.9f});
                // The enlarged icon must never steal hover from a neighbour:
                // the native button panel remains the only hit surface.
                icon.IsHitTestVisible(false);
                auto parent = Media::VisualTreeHelper::GetParent(icon);
                if (auto panel = parent.try_as<Controls::Panel>()) {
                    if (!panel.Background()) {
                        panel.Background(Media::SolidColorBrush(
                            winrt::Windows::UI::Colors::Transparent()));
                        slot.panelBackgroundAdded = true;
                    }
                    slot.hitPanel = panel.try_as<FrameworkElement>();
                }
            }
            dock.slots.push_back(std::move(slot));
        }
        for (auto& old : previous) {
            if (old.icon.get()) {
                try {
                    RestoreSlot(old);
                } catch (...) {
                }
            }
        }
        dock.buttonSignature = signature;
        DiagLog(L"scan: %u buttons, %u icon slots", (unsigned)buttons.size(),
                (unsigned)dock.slots.size());
    }

    // Refresh geometry for every slot (cheap; buttons are not transformed).
    for (auto& slot : dock.slots) {
        auto button = slot.button.get();
        auto icon = slot.icon.get();
        if (!button || !icon) {
            continue;
        }
        try {
            auto origin = button.TransformToVisual(frame).TransformPoint(
                {static_cast<float>(button.ActualWidth() / 2), 0});
            slot.restCenterX = origin.X;
            slot.width = button.ActualWidth();
            slot.iconHeight = icon.ActualHeight();
        } catch (...) {
        }
    }

    dock.lastScanTick = GetTickCount64();
}

void UpdateTargets(DockState& dock) {
    bool motion = MotionAllowed() && dock.pointerInside;
    double reach = std::max(20.0, g_settings.reach);

    for (auto& slot : dock.slots) {
        double weight = 0.0;
        if (motion) {
            double u = std::fabs(dock.pointerX - slot.restCenterX) / reach;
            if (u < 1.0) {
                weight = 0.5 * (std::cos(u * 3.14159265358979) + 1.0);
            }
        }
        slot.grow.target = weight;
    }

    // Neighbours drift away from each grown icon by half of its extra width.
    for (size_t i = 0; i < dock.slots.size(); i++) {
        double drift = 0.0;
        if (motion && g_settings.spread > 0) {
            for (size_t j = 0; j < dock.slots.size(); j++) {
                if (i == j) {
                    continue;
                }
                double extra = dock.slots[j].grow.target *
                               (g_settings.magnification - 1.0) *
                               dock.slots[j].iconHeight;
                double side =
                    dock.slots[i].restCenterX > dock.slots[j].restCenterX
                        ? 1.0
                        : -1.0;
                drift += side * extra * 0.5;
            }
            drift *= g_settings.spread;
            double limit = dock.slots[i].width * 0.6;
            drift = std::clamp(drift, -limit, limit);
        }
        dock.slots[i].shift.target = drift;
    }
}

// Advances every dock owned by the calling thread. Returns true while any
// icon is still moving.
bool StepThreadDocks(double dt) {
    bool moving = false;
    DWORD threadId = GetCurrentThreadId();
    std::lock_guard lock(g_docksMutex);
    for (auto& [key, dock] : g_docks) {
        if (dock.threadId != threadId) {
            continue;
        }
        bool reduced = !MotionAllowed();
        for (auto& slot : dock.slots) {
            if (!slot.transform) {
                continue;
            }
            if (reduced) {
                slot.grow.Snap();
                slot.shift.Snap();
            } else {
                // Sub-step so a slow frame never destabilises the spring.
                double remaining = dt;
                while (remaining > 0) {
                    double h = std::min(remaining, 1.0 / 240.0);
                    slot.grow.Step(h, g_settings.stiffness);
                    slot.shift.Step(h, g_settings.stiffness);
                    remaining -= h;
                }
            }
            double scale =
                1.0 + std::max(0.0, slot.grow.value) *
                          (g_settings.magnification - 1.0);
            slot.transform.ScaleX(scale);
            slot.transform.ScaleY(scale);
            slot.transform.TranslateX(slot.shift.value);
            slot.transform.TranslateY(-g_settings.lift *
                                      std::max(0.0, slot.grow.value));
            if (!slot.grow.Settled() || !slot.shift.Settled()) {
                moving = true;
            }
        }
    }
    return moving;
}

thread_local int t_framesThisRun = 0;

void DetachRendering() {
    if (t_renderingAttached) {
        Media::CompositionTarget::Rendering(t_renderingToken);
        t_renderingAttached = false;
        DiagLog(L"render detach after %d frames", t_framesThisRun);
    }
}

void OnRendering(winrt::Windows::Foundation::IInspectable const&,
                 winrt::Windows::Foundation::IInspectable const&) {
    if (g_unloading) {
        DetachRendering();
        return;
    }
    ULONGLONG now = GetTickCount64();
    double dt = t_lastFrameTick ? (now - t_lastFrameTick) / 1000.0 : 1.0 / 60;
    t_lastFrameTick = now;
    dt = std::clamp(dt, 1.0 / 240.0, 0.05);
    t_framesThisRun++;

    if (!StepThreadDocks(dt)) {
        // Fully settled: stop listening so idle cost returns to zero.
        DetachRendering();
    }
}

void EnsureRendering() {
    if (!t_renderingAttached && !g_unloading) {
        t_lastFrameTick = 0;
        t_framesThisRun = 0;
        t_renderingToken = Media::CompositionTarget::Rendering(OnRendering);
        t_renderingAttached = true;
    }
}

void HandlePointer(void* key,
                   FrameworkElement const& frame,
                   Input::PointerRoutedEventArgs const* args) {
    std::lock_guard lock(g_docksMutex);
    auto& dock = g_docks[key];
    if (!dock.frame.get()) {
        dock.frame = frame;
        dock.threadId = GetCurrentThreadId();
        DiagLog(L"new dock %p (%u docks)", key, (unsigned)g_docks.size());
    }

    if (args) {
        bool entering = !dock.pointerInside;
        dock.pointerInside = true;
        dock.pointerX = args->GetCurrentPoint(frame).Position().X;
        if (entering || GetTickCount64() - dock.lastScanTick > 400) {
            ScanDock(dock, frame);
        }
        if (entering) {
            DiagLog(L"enter x=%.1f motion=%d mag=%.2f slots=%u",
                    dock.pointerX, MotionAllowed() ? 1 : 0,
                    g_settings.magnification, (unsigned)dock.slots.size());
        }
        WriteDiagnostics(frame);
    } else {
        dock.pointerInside = false;
        DiagLog(L"exit");
    }
    UpdateTargets(dock);
}

using TaskbarFrame_OnPointer_t = int(WINAPI*)(void* pThis, void* pArgs);
TaskbarFrame_OnPointer_t TaskbarFrame_OnPointerMoved_Original;
TaskbarFrame_OnPointer_t TaskbarFrame_OnPointerExited_Original;

FrameworkElement FrameFromThis(void* pThis) {
    FrameworkElement element{nullptr};
    ((IUnknown*)pThis)
        ->QueryInterface(winrt::guid_of<FrameworkElement>(),
                         winrt::put_abi(element));
    if (element && winrt::get_class_name(element) != L"Taskbar.TaskbarFrame") {
        return nullptr;
    }
    return element;
}

int WINAPI TaskbarFrame_OnPointerMoved_Hook(void* pThis, void* pArgs) {
    if (!g_unloading) {
        try {
            if (auto frame = FrameFromThis(pThis)) {
                Input::PointerRoutedEventArgs args{nullptr};
                ((IUnknown*)pArgs)
                    ->QueryInterface(
                        winrt::guid_of<Input::PointerRoutedEventArgs>(),
                        winrt::put_abi(args));
                if (args) {
                    HandlePointer(winrt::get_abi(frame), frame, &args);
                    EnsureRendering();
                }
            }
        } catch (winrt::hresult_error const& e) {
            Wh_Log(L"Pointer move error %08X", static_cast<unsigned>(e.code()));
            DiagLog(L"pointer move error %08X %s",
                    static_cast<unsigned>(e.code()), e.message().c_str());
        }
    }
    return TaskbarFrame_OnPointerMoved_Original(pThis, pArgs);
}

int WINAPI TaskbarFrame_OnPointerExited_Hook(void* pThis, void* pArgs) {
    if (!g_unloading) {
        try {
            if (auto frame = FrameFromThis(pThis)) {
                HandlePointer(winrt::get_abi(frame), frame, nullptr);
                EnsureRendering();
            }
        } catch (winrt::hresult_error const& e) {
            Wh_Log(L"Pointer exit error %08X", static_cast<unsigned>(e.code()));
        }
    }
    return TaskbarFrame_OnPointerExited_Original(pThis, pArgs);
}

bool HookTaskbarView(HMODULE module) {
    // clang-format off
    WindhawkUtils::SYMBOL_HOOK hooks[] = {
        {
            {LR"(public: virtual int __cdecl winrt::impl::produce<struct winrt::Taskbar::implementation::TaskbarFrame,struct winrt::Windows::UI::Xaml::Controls::IControlOverrides>::OnPointerMoved(void *))"},
            &TaskbarFrame_OnPointerMoved_Original,
            TaskbarFrame_OnPointerMoved_Hook,
        },
        {
            {LR"(public: virtual int __cdecl winrt::impl::produce<struct winrt::Taskbar::implementation::TaskbarFrame,struct winrt::Windows::UI::Xaml::Controls::IControlOverrides>::OnPointerExited(void *))"},
            &TaskbarFrame_OnPointerExited_Original,
            TaskbarFrame_OnPointerExited_Hook,
        },
    };
    // clang-format on
    return WindhawkUtils::HookSymbols(module, hooks, ARRAYSIZE(hooks));
}

HMODULE TaskbarViewModule() {
    HMODULE module = GetModuleHandle(L"Taskbar.View.dll");
    if (!module) {
        module = GetModuleHandle(L"ExplorerExtensions.dll");
    }
    return module;
}

std::atomic<bool> g_taskbarViewHooked{false};
decltype(&LoadLibraryExW) LoadLibraryExW_Original;

HMODULE WINAPI LoadLibraryExW_Hook(LPCWSTR name, HANDLE file, DWORD flags) {
    HMODULE module = LoadLibraryExW_Original(name, file, flags);
    if (module && !g_taskbarViewHooked && module == TaskbarViewModule() &&
        !g_taskbarViewHooked.exchange(true)) {
        Wh_Log(L"Taskbar view loaded late, hooking");
        if (HookTaskbarView(module)) {
            Wh_ApplyHookOperations();
        }
    }
    return module;
}

void LoadSettings() {
    g_settings.magnification =
        std::clamp(Wh_GetIntSetting(L"magnification"), 100, 200) / 100.0;
    g_settings.reach = std::clamp(Wh_GetIntSetting(L"reach"), 20, 400);
    g_settings.lift = std::clamp(Wh_GetIntSetting(L"lift"), 0, 16);
    g_settings.spread = std::clamp(Wh_GetIntSetting(L"spread"), 0, 100) / 100.0;
    int stiffness = Wh_GetIntSetting(L"stiffness");
    g_settings.stiffness = stiffness > 0 ? std::clamp(stiffness, 80, 1500) : 420;
    g_settings.respectReducedMotion =
        Wh_GetIntSetting(L"respectReducedMotion") != 0;
    PCWSTR path = Wh_GetStringSetting(L"diagnosticsPath");
    g_settings.diagnosticsPath = path ? path : L"";
    Wh_FreeStringSetting(path);
}

using RunProc = void (*)(void*);

// Runs proc on the thread that owns hWnd and waits for it to finish.
void RunOnWindowThread(HWND hWnd, RunProc proc, void* param) {
    static const UINT msg =
        RegisterWindowMessage(L"Windhawk_RunOnWindowThread_" WH_MOD_ID);
    struct Call {
        RunProc proc;
        void* param;
    };
    DWORD threadId = GetWindowThreadProcessId(hWnd, nullptr);
    if (!threadId) {
        return;
    }
    if (threadId == GetCurrentThreadId()) {
        proc(param);
        return;
    }
    HHOOK hook = SetWindowsHookEx(
        WH_CALLWNDPROC,
        [](int code, WPARAM wParam, LPARAM lParam) -> LRESULT {
            if (code == HC_ACTION) {
                auto cwp = reinterpret_cast<const CWPSTRUCT*>(lParam);
                if (cwp->message == msg) {
                    auto call = reinterpret_cast<Call*>(cwp->lParam);
                    call->proc(call->param);
                }
            }
            return CallNextHookEx(nullptr, code, wParam, lParam);
        },
        nullptr, threadId);
    if (!hook) {
        return;
    }
    Call call{proc, param};
    SendMessage(hWnd, msg, 0, reinterpret_cast<LPARAM>(&call));
    UnhookWindowsHookEx(hook);
}

// Restores and forgets every dock owned by the calling thread.
void ResetThreadDocks(void*) {
    try {
        DetachRendering();
    } catch (...) {
    }
    DWORD threadId = GetCurrentThreadId();
    std::lock_guard lock(g_docksMutex);
    for (auto it = g_docks.begin(); it != g_docks.end();) {
        if (it->second.threadId == threadId) {
            RestoreDock(it->second);
            it = g_docks.erase(it);
        } else {
            ++it;
        }
    }
}

void ResetAllTaskbars() {
    EnumWindows(
        [](HWND hWnd, LPARAM) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(hWnd, &pid);
            if (pid != GetCurrentProcessId()) {
                return TRUE;
            }
            WCHAR cls[64];
            if (GetClassName(hWnd, cls, ARRAYSIZE(cls)) &&
                (wcscmp(cls, L"Shell_TrayWnd") == 0 ||
                 wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0)) {
                RunOnWindowThread(hWnd, ResetThreadDocks, nullptr);
            }
            return TRUE;
        },
        0);
}

}  // namespace

BOOL Wh_ModInit() {
    Wh_Log(L"Init");
    LoadSettings();

    if (HMODULE module = TaskbarViewModule()) {
        g_taskbarViewHooked = true;
        if (!HookTaskbarView(module)) {
            Wh_Log(L"Symbol hooks failed; staying inactive");
            return FALSE;
        }
    } else {
        auto kernelBase = GetModuleHandle(L"kernelbase.dll");
        auto loadLibraryExW = reinterpret_cast<decltype(&LoadLibraryExW)>(
            GetProcAddress(kernelBase, "LoadLibraryExW"));
        WindhawkUtils::SetFunctionHook(loadLibraryExW, LoadLibraryExW_Hook,
                                       &LoadLibraryExW_Original);
    }
    return TRUE;
}

void Wh_ModBeforeUninit() {
    Wh_Log(L"Before uninit");
    g_unloading = true;
    ResetAllTaskbars();
}

void Wh_ModUninit() {
    Wh_Log(L"Uninit");
}

void Wh_ModSettingsChanged() {
    Wh_Log(L"Settings changed");
    LoadSettings();
    g_diagnosticsWritten = false;
    ResetAllTaskbars();
}
