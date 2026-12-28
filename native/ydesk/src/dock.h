// The YDesk dock: one floating Liquid Glass shelf, arranged like the macOS
// Dock. Windows (Start) and Apps lead it; then the apps kept in the dock, in
// the user's order (drag to rearrange, drag up and off to remove, right-click
// > Keep in Dock); then running apps that are not kept, in the order they
// started; then quick settings and notifications. It is a topmost tool
// window, so Show Desktop (Win+D) leaves it in place; it is click-through
// everywhere except over itself, and slides away while Windows Start or
// Search is open, since they rise from the same place.
#pragma once
#include "app_termination.h"
#include "safe_mode.h"

#include "desktop_stack.h"
#include "dock_pins.h"
#include "liquid_glass.h"
#include "log.h"
#include "tray_bridge.h"
#include "motion.h"
#include "shell_apps.h"
#include "jump_list.h"
#include "shell_notification_probe.h"
#include "recycle_bin_probe.h"
#include "strings.h"
#include "system_icons.h"
#include "taskbar_mirror.h"
#include "text_frost.h"
#include "adaptive_material.h"
#include "glass_menu.h"
#include "session.h"
#include "win_keys.h"
#include "productivity_tools.h"
#include "window_order.h"
#include "window_behavior.h"
#include "dock_motion.h"
#include "dock_material.h"
#include "window_motion_anchor.h"
#include "shell_minrect.h"
#include "window_motion_router.h"
#include "tray_windows.h"
#include "strip_reserver.h"

#include <shellapi.h>
#include <windowsx.h>

#include <atomic>
#include <mutex>
#include <chrono>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <thread>

namespace ydesk {

struct DockMetrics {
    float icon = 50;       // dips
    float gap = 12;
    float pad = 14;
    float height = 72;
    float bottomGap = 18;  // above the work area's bottom edge
    float headroom = 84;   // room for magnified icons and the name label
    float maxScale = 1.62f;
    float reach = 165;     // dips from the pointer where icons stop growing
};

class Dock {
public:
    static constexpr wchar_t kClassName[] = L"YDeskDock";
    static constexpr UINT kSettingsMessage = WM_APP + 91;
    static constexpr UINT kEditAppsMessage = WM_APP + 94, kArrangeTrayMessage = WM_APP + 95, kSyncAppsMessage = WM_APP + 96;  // from the Settings app
    static constexpr UINT kPresetMessage = WM_APP + 97;  // wParam: GlassEngine of the shelf (a look preset)

    Dock(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance) : m_gpu(gpu) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &Dock::StaticProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW |
                                     WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                                 kClassName, L"YDesk Dock", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
        SetLayeredWindowAttributes(m_hwnd, 0, 255, LWA_ALPHA);
        m_trayWindows.SetOwner(m_hwnd);
        DWORD corner = 1;  // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        m_scale = GetDpiForWindow(m_hwnd) / 96.0f;

        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)));
        m_root = c.CreateContainerVisual();
        m_target.Root(m_root);
        m_behind = std::make_unique<BehindWindows>(gpu, false, true);
        auto shelf = DockShelfStyle();
        m_wallpaper = &wallpaper;
        m_glass = std::make_unique<LiquidGlass>(gpu, wallpaper, m_behind.get(), shelf, m_scale, DockGlassEngine());
        FollowGlassMode();
        // The name label is a small piece of the same Dock glass (a capsule).
        LiquidStyle labelStyle = SurfaceStyle(Material::Dock, 200);
        labelStyle.bezel = 22;  // a small capsule: the narrower edge band it always had
        labelStyle.depth = 10;
        // No outer shadow: it was clipped by the label surface's rectangle, which showed as a darker
        // column from the label down to the hovered icon (user's screenshot, 2026-11-15).
        labelStyle.shadowOpacity = 0;
        labelStyle.shadowOffset = 0;
        m_labelGlass = std::make_unique<LiquidGlass>(gpu, wallpaper, m_behind.get(), labelStyle, m_scale);
        m_root.Children().InsertAtTop(m_glass->Visual());
        wallpaper.Listen([this] { QueueGlass(); });
        m_behind->onChange = [this] { QueueGlass(); };
        // The band behind the dock includes room above the shelf for the name
        // label's glass. A window that only reaches into that room (a window
        // resting just above the dock, repainting as it streams or plays) is
        // invisible through the shelf: its repaints redraw nothing until a
        // name label is up.
        m_behind->relevant = [this](RECT const& window) {
            // (The shelf's glass bends inwards only and softens by about a dip,
            // so 2 dips around the shelf is all of it that can show a window.)
            RECT seen = BehindBand(), overlap{};
            if (!m_labelEntry && m_labelOpacity.value < 0.01f) seen.top = static_cast<LONG>(ToScreen(m_pill.x, m_pill.y).y) - static_cast<LONG>(Px(2));
            bool hit = IntersectRect(&overlap, &seen, &window) != FALSE;
            if (PerfOn()) {
                PerfAdd(hit ? L"Dock: behind repaint seen" : L"Dock: behind repaint unseen", 0);
                static ULONGLONG said = 0;
                if (GetTickCount64() - said > 10000) {
                    said = GetTickCount64();
                    Log(L"perf: dock glass band [%ld,%ld %ld,%ld] window [%ld,%ld %ld,%ld] label=%d -> %ls", seen.left, seen.top, seen.right, seen.bottom,
                        window.left, window.top, window.right, window.bottom, m_labelEntry != nullptr, hit ? L"seen" : L"unseen");
                }
            }
            return hit;
        };
        m_menu = std::make_unique<GlassMenu>(gpu, wallpaper, instance);
        m_downloads = std::make_unique<DesktopStack>(gpu, wallpaper, instance);
        m_downloads->UseSource([] { return LoadFolderNewestFirst(FOLDERID_Downloads); }, KnownFolderName(FOLDERID_Downloads));
        // Own Start also owns Win+S/C. Productivity optionally routes Win+V.
        bool ownBar = GetPrivateProfileIntW(L"statusbar", L"enabled", 1, SettingsPath().c_str()) != 0;
        std::vector<unsigned> taken;
        if (ownBar && !TrayCompare()) for (auto key : kStatusBarWinKeys) taken.push_back(key);
        if (ProductivityEnabled()) taken.push_back('V');
        if (ownBar && WinKeyOwn(L"space")) taken.push_back(VK_SPACE);
        m_winKeys = std::make_unique<WinKeyHook>(m_hwnd, kWinXMessage, kWinDownMessage, OwnStartEnabled() ? kStartMessage : 0, taken);
        m_shrinkWhenMaximized = ReadShrinkWhenMaximized();
        m_items = c.CreateContainerVisual();
        m_root.Children().InsertAtTop(m_items);
        m_labelFrost = std::make_unique<TextFrost>(gpu, m_scale);
        BuildLabel();

        m_shellHookMessage = RegisterWindowMessageW(L"SHELLHOOK");
        // GETMINRECT has a short native deadline. Rendering and file saves on
        // this UI thread must never hold up the response. Other Shell events
        // are forwarded here asynchronously by the same lightweight receiver.
        m_motionRouterReady = m_motionRouter.Start(m_hwnd, m_shellHookMessage);
        if (!m_motionRouterReady) RegisterShellHookWindow(m_hwnd);
        Log(L"Dock window motion receiver: %ls", m_motionRouterReady ? L"independent thread" : L"UI fallback");
        s_instance = this;
        DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
        m_eventHooks[0] = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &Dock::OnWindowEvent, 0, 0, flags);
        m_eventHooks[1] = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_REORDER, nullptr, &Dock::OnWindowEvent, 0, 0, flags);
        m_eventHooks[2] = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, &Dock::OnWindowEvent, 0, 0, flags);
        // Minimized folders and documents go to the right end.
        m_eventHooks[3] = SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, nullptr, &Dock::OnWindowEvent, 0, 0, flags);
        m_eventHooks[4] = SetWinEventHook(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED, nullptr, &Dock::OnWindowEvent, 0, 0, flags);
        m_eventHooks[5] = SetWinEventHook(EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH, nullptr, &Dock::OnWindowEvent, 0, 0, flags);
        PlaceWindow();
        LoadPins();
        Rebuild();
        for (auto& item : m_entries) item->presence.Snap();
        ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        m_binProbe.Watch(m_hwnd, kBinChangedMessage);
        Refresh(); // Discover running windows off the UI thread, after the pins are visible.
        SetTimer(m_hwnd, kPollTimer, 33, nullptr);
        SetTimer(m_hwnd, kRefreshTimer, 10000, nullptr);  // safety net; shell events drive refresh
        // The system-wide mouse hook runs on its own thread: every pointer
        // move on the whole desktop waits for the hook's thread, so it must
        // never wait behind glass drawing, captures or DwmFlush on this one.
        // It hit-tests a geometry snapshot this thread publishes (PublishZone).
        PublishZone();
        {
            std::atomic<bool> ready{false};
            m_mouseThread = std::thread([this, instance, &ready] {
                m_mouseThreadId = GetCurrentThreadId();
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
                MSG msg{};
                PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
                HHOOK hook = nullptr;
                auto sync = [&] {
                    if (m_mouseWanted.load()) {
                        if (!hook) hook = SetWindowsHookExW(WH_MOUSE_LL, &Dock::MouseHitTest, instance, 0);
                    } else if (hook && UnhookWindowsHookEx(hook)) {
                        hook = nullptr;
                    }
                    m_mouseHook = hook != nullptr;
                };
                sync();
                ready = true;
                while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                    if (!msg.hwnd && msg.message == kSyncMouseHook) sync();
                    else DispatchMessageW(&msg);
                }
                if (hook) UnhookWindowsHookEx(hook);
                m_mouseHook = false;
            });
            while (!ready) Sleep(1);
        }
        Log(L"Dock: pre-dispatch hit testing %ls", m_mouseHook ? L"ready (own thread)" : L"unavailable (poll fallback)");
        SetTimer(m_hwnd, kFullscreenTimer, 1000, nullptr);
        m_last = Clock::now();
        Tick();
    }

    ~Dock() {
        m_binProbe.StopWatching();
        m_trayWindows.Stop();
        m_motionRouter.Stop();
        m_placement.Remember(GetForegroundWindow());
        m_placement.Save();
        if (m_mouseThread.joinable()) {
            // The hook thread may be inside a window-style change that is sent
            // to this thread: keep servicing sent messages while it ends.
            PostThreadMessageW(m_mouseThreadId, WM_QUIT, 0, 0);
            HANDLE h = m_mouseThread.native_handle();
            while (MsgWaitForMultipleObjects(1, &h, FALSE, INFINITE, QS_SENDMESSAGE) != WAIT_OBJECT_0) {
                MSG ignore{};
                PeekMessageW(&ignore, nullptr, 0, 0, PM_NOREMOVE);  // services sent messages
            }
            m_mouseThread.join();
        }
        for (auto hook : m_eventHooks) {
            if (hook) UnhookWinEvent(hook);
        }
        RemovePropW(m_hwnd, MAKEINTATOM(kDockTopProperty));
        RemovePropW(m_hwnd, L"YDesk.NormalWindowBottom");
        s_instance = nullptr;
        if (m_worker.joinable()) {
            m_workerStop = true;
            SetEvent(m_workerWake);
            m_worker.join();
            CloseHandle(m_workerWake);
        }
        if (m_appBar) {
            APPBARDATA abd{sizeof(abd)};
            abd.hWnd = m_hwnd;
            SHAppBarMessage(ABM_REMOVE, &abd);
        }
        if (!m_motionRouterReady) DeregisterShellHookWindow(m_hwnd);
        DestroyWindow(m_hwnd);
    }

    HWND Hwnd() const { return m_hwnd; }
    bool Animating() const { return m_animating; }
    std::function<void()> onApps;
    std::function<void()> onBeforeActivate;
    std::function<void()> onSettings, onEditApps, onArrangeTray, onSyncApps;
    std::function<void(std::wstring const&)> onSettingsChanged;  // a setting the Settings app saved (WM_COPYDATA, text = its key)
    void UpdateTrayIcons(std::vector<TrayIcon> const& icons) {
        std::vector<tray_windows::NativeIcon> native;
        native.reserve(icons.size());
        for (auto const& icon : icons) native.push_back(tray_windows::Native(icon.hwnd, icon.uid, icon.guid, icon.hasGuid));
        m_trayWindows.UpdateNativeIcons(std::move(native));
    }
    bool RestoreNativeTray(TrayIcon const& icon) {
        return m_trayWindows.RestoreNative(tray_windows::Native(icon.hwnd, icon.uid, icon.guid, icon.hasGuid));
    }
    // A look preset for the shelf, live: the glass engine is rebuilt and put back under the icons.
    // (The name label and the other surfaces keep their own material.) A rebuild that fails
    // leaves the old shelf.
    void ApplyShelfEngine(GlassEngine engine) {
        if (!m_glass || !m_wallpaper || m_glass->Engine() == engine) return;
        try {
            auto fresh = std::make_unique<LiquidGlass>(m_gpu, *m_wallpaper, m_behind.get(), DockShelfStyle(), m_scale, engine);
            // (Studio or Field fell back to Classic by themselves if the GPU could not do them.)
            m_root.Children().Remove(m_glass->Visual());
            m_glass = std::move(fresh);
            m_root.Children().InsertAtBottom(m_glass->Visual());
            m_glassModeEpoch = -1;
            FollowGlassMode();
            Layout();
            QueueGlass();
            WakeAnimation();
            Log(L"Dock: shelf preset applied: %ls", EngineName(m_glass->Engine()));
        } catch (winrt::hresult_error const& e) {
            Log(L"Dock: shelf preset failed %08X; the previous shelf stays", static_cast<unsigned>(e.code()));
        }
    }

    void ReloadPreferences() {
        m_shrinkWhenMaximized = ReadShrinkWhenMaximized();
        m_appBarRect = {};
        PlaceWindow();
        UpdateStage();
        SetTimer(m_hwnd, kSoonRefreshTimer, 150, nullptr);
        WakeAnimation();
    }
    std::function<void()> onAppIconChanged;
    void ReloadAppIcons() {
        for (auto& entry : m_entries) if (!entry->leaving && (entry->app.kind == 0 || entry->app.kind == 6 || entry->app.kind == 8)) LoadIcon(*entry);
        WakeAnimation();
    }
    // YDesk's own Start (when set): the Windows tile and a lone Windows key open it.
    std::function<void(bool fromWindowsKey)> onStart;
    // Windows' own Start came to the front (Ctrl+Esc, or a key Windows saw
    // after all): YDesk's Start takes its place, and Windows Start closes as
    // it loses the front, so only one Start is ever on screen.
    std::function<void()> onWindowsStart;
    std::function<void(unsigned)> onWinKey;  // a Win+key YDesk took (not X): main routes it
    std::function<void(bool)> onHidden;  // the dock hid for a full-screen app (or came back)
    std::function<void()> onWindowArrangementChanged;
    bool HasWindowEvents() const {
        return std::ranges::all_of(m_eventHooks, [](HWINEVENTHOOK hook) { return hook != nullptr; });
    }
    std::function<void(int)> onVolumeStep;  // wheel over the dock: main routes it to the system volume

    // The Apps collection opened or closed: the dock shrinks while it is open.
    void SetLauncherOpen(bool open) {
        m_launcherOpen = open;
        m_glass->SetWallpaperOnly(open);
        m_labelGlass->SetWallpaperOnly(open);
        m_behind->SetSuspended(open || m_hiddenForFullscreen);
        UpdateStage();
        SampleLabelBackdrop();
        if (m_labelEntry && !m_labelCustom) SetLabelText(m_labelEntry->app.name);
        if (!open) QueueBehind();
        QueueGlass();
    }
    void SetStartOpen(bool open) {
        if (open == m_startOpen) return;
        if (open) m_startStage = m_stage == Stage::Hidden ? Stage::Normal : m_stage;
        m_startOpen = open;
        PlayStartGlint(open);
        UpdateStage();
        if (open) Raise();
    }
    bool StartButtonContains(POINT screen) {
        if (!InInteractiveZone(screen)) return false;
        auto at = ToLayout(static_cast<float>(screen.x - m_windowRect.left), static_cast<float>(screen.y - m_windowRect.top));
        auto* entry = EntryAt(at.x);
        return entry && entry->app.kind == 1;
    }

    void Raise() {
        if (!m_launcherOpen)
            SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    // One animation frame; called by the message loop while Animating().
    void Tick() {
        Busy busy(L"Dock animation");
        auto now = Clock::now();
        float dt = std::clamp(std::chrono::duration<float>(now - m_last).count(), 1.0f / 240.0f, 0.05f);
        m_last = now;
        UpdateTargets();
        bool moving = false;
        m_hover.Step(dt, 260);
        moving |= !m_hover.Settled();
        m_compact.Step(dt, 300);
        moving |= !m_compact.Settled();
        for (auto& e : m_entries) {
            e->scale.Step(dt, 420);
            e->presence.Step(dt, 200);
            e->slot.Step(dt, 300);
            e->shiftX.Step(dt, 260);
            e->shiftY.Step(dt, 260);
            if (e->bounceT >= 0) {
                e->bounceT += dt;
                if (e->bounceT >= DockLaunchBounceDurationSeconds) e->bounceT = -1;
            }
            moving |= !e->scale.Settled() || !e->presence.Settled() || !e->slot.Settled() || !e->shiftX.Settled() ||
                      !e->shiftY.Settled() || e->bounceT >= 0;
        }
        m_labelOpacity.Step(dt, 300);
        moving |= !m_labelOpacity.Settled();
        // Drop items that have finished leaving.
        for (auto it = m_entries.begin(); it != m_entries.end();) {
            if ((*it)->leaving && (*it)->presence.value < 0.01f && it->get() != m_drag.entry) {
                if (m_labelEntry == it->get()) m_labelEntry = nullptr;
                m_items.Children().Remove((*it)->visual);
                it = m_entries.erase(it);
            } else {
                ++it;
            }
        }
        Layout();
        // The shelf re-anchors under the pointer, so re-pick the named icon.
        if (m_pointerInside && !m_drag.active) ShowLabelFor(EntryAt(m_pointerX));
        m_animating = moving || m_drag.active;
    }

private:
    struct RunningSnapshot {
        std::vector<AppEntry> apps;
    };
    using Clock = std::chrono::steady_clock;
    static constexpr float kShadowRoom = 44;  // dips below the shelf so its shadow fades out
    static constexpr float kDragRoom = 240;   // dips above, so an icon dragged off stays visible
    static constexpr float kCompactShrink = 0.3f;  // compact dock: 70% size...
    static constexpr float kCompactGap = 4;        // ...resting this many dips above the bottom edge
    static constexpr UINT kRunningMessage = WM_APP + 1;
    static constexpr UINT kAppActionMessage = WM_APP + 32;
    static constexpr UINT kPlateMenuMessage = WM_APP + 33;
    static constexpr UINT kActivationCheckMessage = WM_APP + 34;
    static constexpr UINT kBinChangedMessage = WM_APP + 35;
    HWND m_platePrevious = nullptr;
    AppEntry m_plateApp;
    POINT m_plateAnchor{};
    static constexpr UINT kGlassMessage = WM_APP + 3;
    bool FollowGlassMode(bool poll = false) {
        int epoch = GlassModeEpoch();
        bool changed = epoch != m_glassModeEpoch;
        if (!poll && !changed) return false;
        m_glassModeEpoch = epoch;
        if (m_glass->Engine() == GlassEngine::Classic) return false;  // the opt-in classic material stays clear
        auto mode = BarGlassMode(CurrentGlassMode());
        float depth = SolveGlass(Glass::Compact, {}, mode, false).depth;
        bool redraw = m_glass->SetDepth(depth);
        if (changed || redraw) Log(L"Dock glass: mode=%d depth=%.2f", static_cast<int>(mode), depth);
        return redraw;
    }
    int m_glassModeEpoch = -1;
    static constexpr UINT kBehindMessage = WM_APP + 4;
    static constexpr UINT kPointerDownMessage = WM_APP + 31;  // from the mouse-hook thread: a button went down somewhere
    static constexpr UINT kSyncMouseHook = WM_APP + 36;  // thread message, never sent to a window
    static bool WinKeyOwn(wchar_t const* key) { return GetPrivateProfileIntW(L"winkeys", key, 1, SettingsPath().c_str()) != 0; }
    static constexpr UINT kWinXMessage = WM_APP + 6;  // Win+X, from the keyboard hook
    static constexpr UINT kWinDownMessage = WM_APP + 7;  // a Windows key went down: Start may open
    static constexpr UINT kStartMessage = WM_APP + 8;  // a lone Windows key: YDesk's Start
    static constexpr UINT kWindowsStartMessage = WM_APP + 9;  // Windows' own Start came to the front anyway
    static constexpr UINT_PTR kPollTimer = 1, kRefreshTimer = 2, kFullscreenTimer = 3, kSoonRefreshTimer = 4, kStartThemeTimer = 5, kAfterStartTimer = 6,
                              kWindowsStartTimer = 7, kReplaceStartTimer = 8, kActivationTimer = 9, kJumpTimer = 10;

    struct Entry {
        AppEntry app;
        std::wstring key;
        wuc::ContainerVisual visual{nullptr};
        wuc::SpriteVisual icon{nullptr};
        wuc::SpriteVisual dot{nullptr};
        Spring scale{1, 0, 1}, presence{0, 0, 1};
        Spring slot{1, 0, 1};            // its room on the shelf (0 while dragged off)
        Spring shiftX{}, shiftY{};       // glide from where it was to its new place
        float bounceT = -1;  // seconds into the fresh-launch bounce, -1 when still
        bool leaving = false;
        bool hasIcon = false;
        float x = 0, width = 0;  // current slot, window pixels
    };

    // A press on an icon: a click, or (once it moves) a drag.
    struct Press {
        Entry* entry = nullptr;
        bool pressed = false, active = false, removing = false, wasKept = false;
        float downX = 0, downY = 0, grabX = 0.5f, grabY = 0.5f;
    };

    static std::wstring KeyOf(AppEntry const& a) {
        if (a.kind != 0) return L"sys|" + std::to_wstring(a.kind) + a.appId;
        if (!a.appId.empty()) return L"app|" + Lower(a.appId);
        return L"path|" + Lower(a.launchPath) + L"|" + a.targetPath;
    }

    static AppEntry Tile(int kind, std::wstring name, std::wstring id = {}) {
        AppEntry a;
        a.kind = kind;
        a.name = std::move(name);
        a.appId = std::move(id);
        return a;
    }

    float Px(float dips) const { return dips * m_scale; }

    // ---- apps ---------------------------------------------------------------
    // The kept apps; the first time, exactly the apps pinned to the taskbar:
    // Explorer's own pin list, else the taskbar's buttons, else its pin folder.
    void LoadPins() {
        if (LoadDockPins(m_pins)) return;
        std::vector<AppEntry> seed = LoadTaskbandPins();
        if (seed.empty()) {
            // Pinned apps lead the taskbar and running unpinned ones follow, so
            // everything up to the last button known to be pinned is pinned.
            auto buttons = BuildAppsFromTaskbar(ReadTaskbarButtons());
            size_t pinnedPrefix = 0;
            for (size_t i = 0; i < buttons.size(); i++) {
                if (buttons[i].pinned) pinnedPrefix = i + 1;
            }
            for (size_t i = 0; i < pinnedPrefix; i++) seed.push_back(std::move(buttons[i]));
        }
        if (seed.empty()) seed = LoadTaskbarPins();
        for (auto& p : seed) {
            p.windows.clear();
            p.pinned = true;
        }
        KeepShortcutCopies(seed);
        m_pins = std::move(seed);
        SaveDockPins(m_pins);
        Log(L"Dock: started with the %u apps pinned to the taskbar", static_cast<unsigned>(m_pins.size()));
    }

    // Scans running apps on a worker thread and rebuilds on the UI thread.
    void Refresh() {
        if (!m_worker.joinable()) {
            m_workerWake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            HWND hwnd = m_hwnd;
            m_worker = std::thread([this, hwnd] {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
                while (WaitForSingleObject(m_workerWake, INFINITE) == WAIT_OBJECT_0 && !m_workerStop) {
                    auto snapshot = std::make_unique<RunningSnapshot>();
                    snapshot->apps = ScanRunningApps();
                    if (!m_workerStop && PostMessageW(hwnd, kRunningMessage, 0, reinterpret_cast<LPARAM>(snapshot.get()))) snapshot.release();
                }
                winrt::uninit_apartment();
            });
        }
        SetEvent(m_workerWake);
    }

    void Rebuild() {
        Busy busy(L"Dock rebuild");
        if (m_drag.pressed) {
            m_rebuildPending = true;
            return;
        }
        std::vector<AppEntry> apps;
        apps.push_back(Tile(1, Ui().start));
        apps.push_back(Tile(2, Ui().apps));
        apps.push_back(Tile(3, {}, L"sep-head"));
        // Every running app on exactly one icon: its pin's when it has one (by ID first, then by
        // program, shell_apps.h SameApp / SameProgram), else its own in the running section.
        std::vector<int> owner(m_running.size(), -1);
        for (size_t i = 0; i < m_running.size(); i++)
            for (size_t p = 0; p < m_pins.size() && owner[i] < 0; p++)
                if (SameApp(m_pins[p], m_running[i])) owner[i] = static_cast<int>(p);
        for (size_t i = 0; i < m_running.size(); i++)
            for (size_t p = 0; p < m_pins.size() && owner[i] < 0; p++)
                if (SameProgram(m_pins[p], m_running[i])) owner[i] = static_cast<int>(p);
        std::vector<bool> claimed(m_running.size());
        for (size_t p = 0; p < m_pins.size(); p++) {
            AppEntry app = m_pins[p];
            app.pinned = true;
            app.windows.clear();
            for (size_t i = 0; i < m_running.size(); i++) {
                if (owner[i] != static_cast<int>(p)) continue;
                claimed[i] = true;
                app.windows.insert(app.windows.end(), m_running[i].windows.begin(), m_running[i].windows.end());
            }
            apps.push_back(std::move(app));
        }
        // Running apps that are not kept, in the order they first appeared.
        std::vector<AppEntry> extra;
        for (size_t i = 0; i < m_running.size(); i++) {
            if (!claimed[i]) extra.push_back(m_running[i]);
        }
        std::vector<std::wstring> order;
        for (auto const& key : m_runningOrder) {
            if (std::any_of(extra.begin(), extra.end(), [&](AppEntry const& e) { return KeyOf(e) == key; })) order.push_back(key);
        }
        for (auto const& e : extra) {
            if (std::find(order.begin(), order.end(), KeyOf(e)) == order.end()) order.push_back(KeyOf(e));
        }
        m_runningOrder = order;
        auto rank = [&](AppEntry const& e) { return std::find(order.begin(), order.end(), KeyOf(e)) - order.begin(); };
        std::stable_sort(extra.begin(), extra.end(), [&](AppEntry const& a, AppEntry const& b) { return rank(a) < rank(b); });
        if (!extra.empty()) {
            apps.push_back(Tile(3, {}, L"sep-running"));
            for (auto& e : extra) {
                e.pinned = false;
                apps.push_back(std::move(e));
            }
        }
        // The right end, as on a Mac (user, 2026-11-06): minimized windows as themselves, then the
        // Downloads stack, then the Recycle Bin, always last.
        apps.push_back(Tile(3, {}, L"sep-tail"));
        // Quick settings and notifications close the dock, unless the Windows
        // taskbar is the menu bar at the top, or YDesk's own status bar is on:
        // both already have them (and a Mac's dock does not).
        bool ownBar = GetPrivateProfileIntW(L"statusbar", L"enabled", 1, SettingsPath().c_str()) != 0;
        if (!TaskbarAtTop() && !ownBar) {
            apps.push_back(Tile(4, Ui().quickSettings));
            apps.push_back(Tile(5, Ui().notifications));
        }
        // The file end holds files and folders only (user, 2026-11-06 23:40: "打开的应用就在固定栏显示，
        // 不要显示在其它地方 ... 一些打开的文件和文件夹最小化就可以到最右侧"): a minimized File Explorer
        // window as its folder, a minimized window showing a document as that document. An app's own
        // minimized windows stay with the app (its menu lists them).
        std::vector<AppEntry> minimized;
        for (auto const& a : apps) {
            if (a.kind != 0 || a.pinned) continue; // a pin owns ALL of its windows, including minimized documents
            for (HWND w : a.windows) {
                if (!IsIconic(w)) continue;
                wchar_t id[24]{};
                swprintf(id, 24, L"min%llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(w)));
                auto known = m_fileOf.find(w);
                if (known == m_fileOf.end()) {
                    MinimizedFile file;
                    if (std::wstring folder = ExplorerFolder(w); !folder.empty()) {
                        file.name = ShellDisplayName(folder);
                        file.icon = folder;
                    } else if (auto [name, ext] = DocumentInTitle(w); !name.empty()) {
                        file.name = name;
                        file.icon = ext;  // (a type: ".pdf")
                    } else {
                        wchar_t cls[32]{};
                        GetClassNameW(w, cls, 32);
                        if (!wcscmp(cls, L"CabinetWClass")) {  // a folder Windows could not name
                            wchar_t title[128]{};
                            GetWindowTextW(w, title, 128);
                            file.name = title[0] ? title : a.name;
                            file.icon = a.iconPath;
                        }
                    }
                    known = m_fileOf.emplace(w, std::move(file)).first;
                }
                if (known->second.name.empty()) continue;  // an app's window: it stays with its app
                AppEntry m = Tile(7, known->second.name, id);
                m.windows = {w};
                m.iconPath = known->second.icon;
                m.launchPath = a.launchPath;
                m.targetPath = a.targetPath;
                minimized.push_back(std::move(m));
            }
        }
        std::erase_if(m_fileOf, [](auto const& f) { return !IsWindow(f.first) || !IsIconic(f.first); });
        apps.insert(apps.end(), std::make_move_iterator(minimized.begin()), std::make_move_iterator(minimized.end()));
        static std::wstring const downloadsName = KnownFolderName(FOLDERID_Downloads), downloadsPath = KnownFolderPath(FOLDERID_Downloads),
                                  binName = ShellDisplayName(L"::{645FF040-5081-101B-9F08-00AA002F954E}");
        AppEntry downloads = Tile(6, downloadsName, L"downloads");
        downloads.launchPath = downloads.iconPath = downloadsPath;
        apps.push_back(std::move(downloads));
        AppEntry trash = Tile(8, binName, L"trash");
        trash.iconPath = L"::{645FF040-5081-101B-9F08-00AA002F954E}";
        trash.launchPath = L"shell:RecycleBinFolder";
        apps.push_back(std::move(trash));
        ApplyApps(std::move(apps));
        // The Recycle Bin's icon shows whether it is empty: drawn again when that changes.
        if (m_binDirty) {
            m_binDirty = false;
            for (auto& e : m_entries)
                if (e && !e->leaving && e->app.kind == 8) LoadIcon(*e);
        }
    }

    void FlushRebuild() {
        if (m_rebuildPending && !m_drag.pressed) {
            m_rebuildPending = false;
            Rebuild();
        }
    }

    std::vector<std::pair<Entry*, float>> SlotCenters() const {
        std::vector<std::pair<Entry*, float>> centers;
        for (auto const& e : m_entries) centers.push_back({e.get(), e->x + e->width / 2});
        return centers;
    }

    // After a reorder: everything glides from where it was (not jumps).
    void GlideFrom(std::vector<std::pair<Entry*, float>> const& before, Entry* except = nullptr) {
        Layout();
        for (auto const& [entry, center] : before) {
            if (entry == except) continue;
            auto it = std::find_if(m_entries.begin(), m_entries.end(), [&](auto const& e) { return e.get() == entry; });
            if (it != m_entries.end() && !(*it)->leaving) (*it)->shiftX.value += center - ((*it)->x + (*it)->width / 2);
        }
        WakeAnimation();
    }

    void ApplyApps(std::vector<AppEntry> apps) {
        m_motionTargetsDirty = true;
        auto before = SlotCenters();
        std::vector<std::unique_ptr<Entry>> next;
        for (auto& app : apps) {
            auto key = KeyOf(app);
            auto it = std::find_if(m_entries.begin(), m_entries.end(), [&](auto const& e) { return e && !e->leaving && e->key == key; });
            if (it != m_entries.end()) {
                bool betterIcon = !(*it)->hasIcon || (*it)->app.iconPath != app.iconPath;
                (*it)->app = std::move(app);
                if (betterIcon) LoadIcon(**it);
                next.push_back(std::move(*it));
            } else {
                next.push_back(MakeEntry(std::move(app), key));
            }
        }
        for (auto& e : m_entries) {
            if (e) {
                e->leaving = true;
                e->presence.target = 0;
                next.push_back(std::move(e));
            }
        }
        m_entries = std::move(next);
        for (auto& e : m_entries) {
            if (!e->leaving) e->dot.Opacity(e->app.windows.empty() || e->app.kind != 0 ? 0.0f : 1.0f);
        }
        GlideFrom(before);
        // YDESK_TRACE=1: where each icon sits (screen px), for automated tests.
        if (Trace()) {
            for (auto const& e : m_entries) {
                if (e->leaving) continue;
                auto at = ToScreen(e->x + e->width / 2, m_pill.y + m_pill.height / 2);
                Log(L"dock: %ls|%d|%d|%ls", e->key.c_str(), static_cast<int>(at.x), static_cast<int>(at.y), e->app.pinned ? L"kept" : L"");
            }
        }
    }

    static bool Trace() {
        static bool const on = GetEnvironmentVariableW(L"YDESK_TRACE", nullptr, 0) > 0;
        return on;
    }

    static std::wstring PlateIdentityOf(AppEntry const& app) {
        if (app.kind == 0 && app.appId.empty() && app.launchPath.empty() && app.targetPath.empty()) return {};
        return app.kind == 0 ? AppPlateIdentity(ResolveIconApp(app)) : L"dock:" + std::to_wstring(app.kind);
    }
    void PlateMenu(AppEntry app, POINT anchor, HWND previous) {
        auto identity = PlateIdentityOf(app);
        auto now = OwnIconPlate(identity);
        std::vector<MenuItem> items{MenuItem::Header(app.name)};
        for (int i = 0; i < 4; ++i)
            if (i || app.kind == 0) items.push_back(MenuItem::Command(IconPlateName(i), i + 1, now == kIconPlates[i] || (app.kind != 0 && i == 3 && now == L"auto")));
        anchor.y = ContextAnchor(0).y;
        m_menu->ShowDockMenu(std::move(items), anchor, [this, identity](int command) {
            if (command < 1 || command > 4 || !SetOwnIconPlate(m_hwnd, identity, kIconPlates[command - 1])) return;
            ReloadAppIcons();
            if (onAppIconChanged) onAppIconChanged();
        });
        // The window that had the keyboard before the first menu has it again after the second.
        m_menu->OnClosed([this, previous] { if (!m_menu->DismissedByOutsideClick()) HandBack(m_menu->Hwnd(), previous); });
    }
    // A second menu where the first was, once that one has closed.
    void PlateMenuNext(AppEntry app, POINT anchor, HWND previous) {
        m_platePrevious = previous;
        m_plateApp = std::move(app);
        m_plateAnchor = anchor;
        PostMessageW(m_hwnd, kPlateMenuMessage, 0, 0);
    }

    // Sharp at full magnification: drawn at the largest size it is shown.
    void LoadIcon(Entry& e) {
        auto const& c = m_gpu.Compositor();
        int px = static_cast<int>(std::ceil(Px(m_metrics.icon * m_metrics.maxScale)));
        if (e.app.kind == 1) {
            e.hasIcon = true;  // drawn by its four panes (MakeEntry), which can move
            return;
        }
        if (e.app.kind == 2) {
            auto brush = c.CreateSurfaceBrush(DrawAppsTile(m_gpu, px));
            brush.Stretch(wuc::CompositionStretch::Uniform);
            e.icon.Brush(brush);
            e.hasIcon = true;
            return;
        }
        if (e.app.kind == 4 || e.app.kind == 5) {
            // Segoe Fluent Icons: E9E9 quick settings sliders, E91C notification bubble.
            auto surface = e.app.kind == 4 ? DrawGlyphTile(m_gpu, px, L"", D2D1::ColorF(0.36f, 0.42f, 0.56f), D2D1::ColorF(0.18f, 0.22f, 0.32f))
                                           : DrawGlyphTile(m_gpu, px, L"", D2D1::ColorF(0.95f, 0.45f, 0.42f), D2D1::ColorF(0.80f, 0.24f, 0.30f));
            auto brush = c.CreateSurfaceBrush(surface);
            brush.Stretch(wuc::CompositionStretch::Uniform);
            e.icon.Brush(brush);
            e.hasIcon = true;
            return;
        }
        if (e.app.kind == 3) {
            e.icon.Brush(c.CreateColorBrush(Argb(0x4CFFFFFF)));
            e.hasIcon = true;
            return;
        }
        // A minimized document: the icon Windows gives its type.
        HBITMAP typeIcon = e.app.kind == 7 && e.app.iconPath.starts_with(L".") ? LoadFileTypeIcon(e.app.iconPath, 256) : nullptr;
        if (HBITMAP bitmap = typeIcon ? typeIcon : LoadAppIcon(e.app, 256)) {
            // The Recycle Bin and Downloads stand as they are, unless the user gives them a plate (right click).
            auto plate = e.app.kind == 0 ? ChooseIconPlate(ReadIconPixels(bitmap), IconPlateChoice(true), AnyOwnIconPlates() ? OwnIconPlate(PlateIdentityOf(e.app)) : L"auto") :
                         e.app.kind == 6 || e.app.kind == 8 ? ChooseIconPlate(ReadIconPixels(bitmap), L"none", OwnIconPlate(PlateIdentityOf(e.app))) : IconPlate::None;
            RECT square{};
            bool bare = e.app.kind == 0 && plate == IconPlate::None;
            bool round = bare && SquareTile(ReadIconPixels(bitmap), square);
            bool art = round || (bare && ArtBounds(ReadIconPixels(bitmap), square));
            auto surface = m_gpu.SurfaceFromBitmap(bitmap, px, plate != IconPlate::None, plate == IconPlate::Dark, 0.68f, art ? &square : nullptr, 0.04f, round);
            DeleteObject(bitmap);
            auto brush = c.CreateSurfaceBrush(surface);
            brush.Stretch(wuc::CompositionStretch::Uniform);
            brush.BitmapInterpolationMode(wuc::CompositionBitmapInterpolationMode::Linear);
            e.icon.Brush(brush);
            e.hasIcon = true;
        } else if (!e.hasIcon) {
            e.icon.Brush(c.CreateColorBrush(Argb(0x40FFFFFF)));
        }
    }

    std::unique_ptr<Entry> MakeEntry(AppEntry app, std::wstring key) {
        auto const& c = m_gpu.Compositor();
        auto e = std::make_unique<Entry>();
        e->app = std::move(app);
        e->key = std::move(key);
        e->visual = c.CreateContainerVisual();
        e->icon = c.CreateSpriteVisual();
        LoadIcon(*e);
        e->visual.Children().InsertAtTop(e->icon);
        if (e->app.kind == 1) {
            // The Windows logo as four panes, so each can move on its own.
            int px = static_cast<int>(std::ceil(Px(m_metrics.icon * m_metrics.maxScale)));
            e->icon.Brush(nullptr);
            for (int pane = 0; pane < 4; pane++) {
                auto brush = c.CreateSurfaceBrush(DrawStartPane(m_gpu, px, pane));
                brush.Stretch(wuc::CompositionStretch::Uniform);
                m_startPanes[pane] = c.CreateSpriteVisual();
                m_startPanes[pane].Brush(brush);
                m_startPanes[pane].RelativeSizeAdjustment({1, 1});
                e->icon.Children().InsertAtTop(m_startPanes[pane]);
            }
        }
        e->dot = c.CreateSpriteVisual();
        e->dot.Brush(c.CreateColorBrush(Argb(0xEEFFFFFF)));
        auto dotClip = c.CreateEllipseGeometry();
        dotClip.Center({Px(2.25f), Px(2.25f)});
        dotClip.Radius({Px(2.25f), Px(2.25f)});
        e->dot.Clip(c.CreateGeometricClip(dotClip));
        e->dot.Size({Px(4.5f), Px(4.5f)});
        e->visual.Children().InsertAtTop(e->dot);
        m_items.Children().InsertAtTop(e->visual);
        return e;
    }

    // ---- the name label -----------------------------------------------------
    // A small capsule of the Dock's own glass (lens, rim, light), with white
    // text; the painted capsule is only a fallback when the lens is unavailable.
    void BuildLabel() {
        auto const& c = m_gpu.Compositor();
        m_label = c.CreateContainerVisual();
        m_labelGeometry = c.CreateRoundedRectangleGeometry();
        m_labelShape = c.CreateSpriteShape(m_labelGeometry);
        m_labelBack = c.CreateShapeVisual();
        m_labelBack.Shapes().Append(m_labelShape);
        if (m_labelGlass) m_label.Children().InsertAtTop(m_labelGlass->Visual());
        m_label.Children().InsertAtTop(m_labelBack);
        // A veil over the lens that deepens over light things behind the label.
        m_labelVeil = c.CreateSpriteVisual();
        m_labelVeilShape = c.CreateRoundedRectangleGeometry();
        m_labelVeil.Clip(c.CreateGeometricClip(m_labelVeilShape));
        m_labelVeil.IsVisible(m_labelGlass != nullptr);
        m_label.Children().InsertAtTop(m_labelVeil);
        m_labelBack.IsVisible(!m_labelGlass);
        m_labelText = c.CreateSpriteVisual();
        m_label.Children().InsertAtTop(m_labelText);
        m_label.Opacity(0);
        m_root.Children().InsertAtTop(m_label);
    }

    static wuc::CompositionLinearGradientBrush Vertical(wuc::Compositor const& c, uint32_t top, uint32_t bottom) {
        auto brush = c.CreateLinearGradientBrush();
        brush.StartPoint({0.5f, 0});
        brush.EndPoint({0.5f, 1});
        brush.ColorStops().Append(c.CreateColorGradientStop(0.0f, Argb(top)));
        brush.ColorStops().Append(c.CreateColorGradientStop(1.0f, Argb(bottom)));
        return brush;
    }

    void SetLabelText(std::wstring const& text) {
        DWORD light = 1, size = sizeof(light);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD,
                     nullptr, &light, &size);
        auto const& c = m_gpu.Compositor();
        m_labelShape.FillBrush(light ? Vertical(c, 0x47FFFFFF, 0x24FFFFFF) : Vertical(c, 0xB32C2C32, 0xA6161619));
        m_labelShape.StrokeBrush(light ? Vertical(c, 0xFFFFFFFF, 0x80FFFFFF) : Vertical(c, 0x80FFFFFF, 0x26FFFFFF));
        m_labelShape.StrokeThickness(Px(1));
        float ink = 0.99f;  // white text everywhere
        auto t = m_gpu.MakeText(text, Px(12.5f), D2D1::ColorF(ink, ink, ink, 1.0f), DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI Variable Display", m_labelShadow);
        if (!t.surface) return;
        m_labelText.Brush(m_gpu.Compositor().CreateSurfaceBrush(t.surface));
        SetTextHalo(m_labelText, m_labelHalo, Px(6));
        m_labelText.Size({t.width, t.height});
        m_labelFrost->Under(m_labelText);  // the word's patch of frost (the capsule's rim stays clear)
        float w = t.width + Px(20), h = t.height + Px(8);
        m_labelBack.Size({w, h});
        m_labelGeometry.Offset({Px(0.5f), Px(0.5f)});
        m_labelGeometry.Size({w - Px(1), h - Px(1)});
        m_labelGeometry.CornerRadius({h / 2, h / 2});
        m_labelText.Offset({Px(10), Px(4), 0});
        m_labelVeil.Size({w, h});
        m_labelVeilShape.Size({w, h});
        m_labelVeilShape.CornerRadius({h / 2, h / 2});
        m_label.Size({w, h});
    }

    // The app's name above its icon.
    void ShowLabelFor(Entry* e) {
        if (e == m_labelEntry && !m_labelCustom) return;
        if (e && !m_labelEntry && m_labelOpacity.value < 0.05f) SampleLabelBackdrop();
        m_labelEntry = e;
        m_labelCustom = false;
        m_labelOpacity.target = e ? 1.0f : 0.0f;
        if (e) SetLabelText(e->app.name);
    }

    // How light it is in the band above the icons where names appear, read
    // while no name is showing; the label's veil follows it.
    void SampleLabelBackdrop() {
        auto a = ToScreen(m_pill.x, m_pill.y - Px(80)), b = ToScreen(m_pill.x + m_pill.width, m_pill.y - Px(6));
        // Apps covers desktop windows with wallpaper. Use the same contrast
        // treatment as a white window, instead of sampling an unrelated scene.
        auto backdrop = m_launcherOpen ? Backdrop{1, 1, 0, true} :
            ReadBackdrop({static_cast<LONG>(a.x), static_cast<LONG>(a.y), static_cast<LONG>(b.x), static_cast<LONG>(b.y)});
        auto look = SolveGlass(Glass::Compact, backdrop);
        if (m_launcherOpen) {
            look.depth = 1;
            look.halo = std::max(look.halo, 0.7f);
            look.veil = std::max(look.veil >> 24, 80u) << 24 | kVeilRgb;
        }
        if (!m_labelVeilBrush) {
            m_labelVeilBrush = m_gpu.Compositor().CreateColorBrush(Argb(look.veil));
            m_labelVeil.Brush(m_labelVeilBrush);
        }
        SetVeil(m_labelVeilBrush, look.veil, !m_launcherOpen);
        if (m_labelGlass) {
            m_labelGlass->SetAdaptive(look.lo, look.hi, look.shadow);
            m_labelGlass->SetDepth(look.depth);
            m_labelGlass->Redraw();
        }
        m_labelHalo = look.halo;
        m_labelFrost->SetAmount(Px(look.frost));
    }

    // Other words over the dragged icon ("Remove"); null hides them.
    void SetLabel(wchar_t const* text) {
        m_labelCustom = text != nullptr;
        m_labelEntry = text ? m_drag.entry : nullptr;
        m_labelOpacity.target = text ? 1.0f : 0.0f;
        if (text) SetLabelText(text);
    }

    // ---- layout -------------------------------------------------------------
    // Neither question is put to the shell with SHAppBarMessage: from this process that request goes to the tray
    // bridge's stand-in Shell_TrayWnd, which passes it to Explorer's taskbar and waits up to 4 s for it. While Explorer
    // starts (a material switch, a restart) that wait froze the Dock for the whole 4 s (log 2026-12-01 03:25 and 03:35:
    // "Dock message 0x8001 took 4000 ms", user: "dock栏突然卡住了"). Both answers are read without any message.
    // Auto-hide: the flag Explorer keeps for its taskbar (StuckRects3 Settings, byte 8, bit 0).
    static bool TaskbarAutoHidden() {
        BYTE settings[64]{};
        DWORD size = sizeof(settings);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StuckRects3", L"Settings",
                         RRF_RT_REG_BINARY, nullptr, settings, &size) != ERROR_SUCCESS || size < 9) return false;
        return (settings[8] & 0x01) != 0;
    }

    // The Windows taskbar moved to the top of the screen (a menu bar): where Explorer's own taskbar window is.
    static bool TaskbarAtTop() {
        APPBARDATA abd{sizeof(abd)};
        HWND taskbar = ExplorerTaskbar();
        if (!taskbar || !GetWindowRect(taskbar, &abd.rc)) return false;
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromRect(&abd.rc, MONITOR_DEFAULTTOPRIMARY), &mi);
        return abd.rc.bottom <= (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2 && abd.rc.right - abd.rc.left > abd.rc.bottom - abd.rc.top;
    }

    // With the Windows taskbar auto-hidden or at the top, the dock holds the
    // bottom edge as an app bar: maximised windows stop above it instead of
    // sliding under it.
    void UpdateAppBar(MONITORINFO const& mi) {
        Busy busy(L"dock app bar (SHAppBarMessage)");
        APPBARDATA abd{sizeof(abd)};
        abd.hWnd = m_hwnd;
        bool want = GetPrivateProfileIntW(L"desktop", L"cover", 1, SettingsPath().c_str()) || TaskbarAutoHidden() || TaskbarAtTop();
        float kept = m_shrinkWhenMaximized ? m_metrics.height * (1 - kCompactShrink) + kCompactGap + 6 : m_metrics.height + m_metrics.bottomGap + 8;
        LONG reserve = static_cast<LONG>(std::ceil(Px(kept)));
        // With the tray relay enabled, app-bar calls from this process can be
        // lost. The existing status-strip helper owns both reservations instead.
        m_externalAppBar = GetPrivateProfileIntW(L"statusbar", L"enabled", 1, SettingsPath().c_str()) &&
                           GetPrivateProfileIntW(L"statusbar", L"reserve", 1, SettingsPath().c_str());
        if (m_externalAppBar) {
            SetPropW(m_hwnd, L"YDesk.DockReserveHeight", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(want ? reserve : 0)));
            LONG bottom = static_cast<LONG>(reinterpret_cast<INT_PTR>(GetPropW(m_hwnd, L"YDesk.DockReserveBottom")));
            if (bottom <= mi.rcMonitor.top || bottom > mi.rcMonitor.bottom) bottom = mi.rcMonitor.bottom;
            m_appBarRect = {mi.rcMonitor.left, bottom - reserve, mi.rcMonitor.right, bottom};
            return;
        }
        if (m_maximizedCover) want = false;
        if (want && !m_appBar) {
            abd.uCallbackMessage = m_appBarMessage;
            m_appBar = SHAppBarMessage(ABM_NEW, &abd) != 0;
            m_appBarRect = {};
        } else if (!want && m_appBar) {
            SHAppBarMessage(ABM_REMOVE, &abd);
            m_appBar = false;
        }
        if (!m_appBar) return;
        // Maximized windows stop just above the dock as they will see it: the
        // shrunk dock when it shrinks for them, else the full one.
        abd.uEdge = ABE_BOTTOM;
        abd.rc = {mi.rcMonitor.left, mi.rcMonitor.bottom - reserve, mi.rcMonitor.right, mi.rcMonitor.bottom};
        SHAppBarMessage(ABM_QUERYPOS, &abd);
        abd.rc.top = abd.rc.bottom - reserve;
        if (!EqualRect(&abd.rc, &m_appBarRect)) {
            SHAppBarMessage(ABM_SETPOS, &abd);
            m_appBarRect = abd.rc;
        }
    }

    void PlaceWindow() {
        m_motionTargetsDirty = true;
        HMONITOR monitor = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(monitor, &mi);
        UpdateAppBar(mi);
        LONG bottom = (m_appBar || m_externalAppBar) ? m_appBarRect.bottom : mi.rcWork.bottom;
        // Normal windows must clear the full shelf, even when a maximized
        // window currently makes the Dock compact. Native maximization keeps
        // the existing compact app-bar reservation.
        SetPropW(m_hwnd, L"YDesk.NormalWindowBottom", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(
            bottom - static_cast<LONG>(std::ceil(Px(m_metrics.height + m_metrics.bottomGap + 8))))));
        int height = static_cast<int>(std::ceil(Px(kDragRoom + m_metrics.headroom + m_metrics.height + m_metrics.bottomGap + kShadowRoom)));
        m_windowRect = {mi.rcMonitor.left, bottom - height + static_cast<LONG>(Px(kShadowRoom)), mi.rcMonitor.right,
                        bottom + static_cast<LONG>(Px(kShadowRoom))};
        SetWindowPos(m_hwnd, HWND_TOPMOST, m_windowRect.left, m_windowRect.top, m_windowRect.right - m_windowRect.left,
                     m_windowRect.bottom - m_windowRect.top, SWP_NOACTIVATE | (m_launcherOpen ? SWP_NOZORDER : 0));
        m_root.Size({static_cast<float>(m_windowRect.right - m_windowRect.left), static_cast<float>(m_windowRect.bottom - m_windowRect.top)});
        PublishDockTop();
        PublishZone();
    }

    // Where the dock's top edge is on screen (full size or shrunk, as it is
    // heading), for Windows Start to sit on: the "Y Start at the Dock" mod
    // reads it from this window (property kDockTopProperty, screen px) and is
    // told when it changes (registered message "YDesk.DockMoved").
    static constexpr ATOM kDockTopProperty = 0x5944;  // 'YD', an integer atom: no atom table needed
    void PublishDockTop() {
        float t = std::clamp(m_compact.target, 0.0f, 1.0f);
        float height = Px(m_metrics.height);
        float scale = 1.0f - kCompactShrink * t;
        float drop = t * Px(m_metrics.bottomGap - kCompactGap);
        LONG top = m_windowRect.top + static_cast<LONG>(std::lround(PillTop() + height - height * scale + drop));
        // Native Win+X anchors to the existing Start tile, not the status bar.
        auto start = ToScreen(RestLeft() + Px(m_metrics.pad + m_metrics.icon / 2), PillTop());
        auto anchor = static_cast<LONG>(std::lround(start.x));
        if (anchor != m_publishedStartAnchor && SetPropW(m_hwnd, L"YDesk.StartAnchorX", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(anchor))))
            m_publishedStartAnchor = anchor;
        if (top == m_publishedDockTop || !m_hwnd) return;
        if (!SetPropW(m_hwnd, MAKEINTATOM(kDockTopProperty), reinterpret_cast<HANDLE>(static_cast<INT_PTR>(top)))) return;
        m_publishedDockTop = top;
        static UINT const moved = RegisterWindowMessageW(L"YDesk.DockMoved");
        HWND core = nullptr;
        while ((core = FindWindowExW(nullptr, core, L"Windows.UI.Core.CoreWindow", nullptr))) {
            wchar_t title[16]{};
            GetWindowTextW(core, title, 16);
            if (!wcscmp(title, L"Start") || !wcscmp(title, L"Search")) PostMessageW(core, moved, 0, 0);
        }
    }

    float PillTop() const {
        return static_cast<float>(m_windowRect.bottom - m_windowRect.top) - Px(kShadowRoom + m_metrics.bottomGap + m_metrics.height);
    }

    void UpdateTargets() {
        bool motion = MotionAllowed();
        m_hover.target = m_pointerInside ? 1.0f : 0.0f;
        if (!motion) {
            m_hover.Snap();
            m_compact.Snap();
        }
        float x = RestLeft() + Px(m_metrics.pad);
        for (auto& e : m_entries) {
            if (e->leaving) continue;
            float base = BaseWidth(*e);
            float center = x + base / 2;
            float target = 1.0f;
            if (m_pointerInside && motion && e->app.kind != 3) {
                float u = std::fabs(m_pointerX - center) / Px(m_metrics.reach);
                if (u < 1) target = 1.0f + (m_metrics.maxScale - 1.0f) * 0.5f * (std::cos(u * 3.14159265f) + 1.0f);
            }
            e->scale.target = target;
            if (!motion) { e->scale.Snap(); e->bounceT = -1; }
            x += base + Px(m_metrics.gap);
        }
    }

    // The separator is a hairline; everything else is an icon slot.
    float BaseWidth(Entry const& e) const { return e.app.kind == 3 ? Px(2) : Px(m_metrics.icon); }

    float RestWidth() const {
        float width = Px(2 * m_metrics.pad);
        int count = 0;
        for (auto& e : m_entries) {
            if (e->leaving) continue;
            width += BaseWidth(*e);
            count++;
        }
        return width + std::max(0, count - 1) * Px(m_metrics.gap);
    }
    float RestLeft() const { return (static_cast<float>(m_windowRect.right - m_windowRect.left) - RestWidth()) / 2; }

    void Layout() {
        float windowWidth = static_cast<float>(m_windowRect.right - m_windowRect.left);
        float icon = Px(m_metrics.icon), gap = Px(m_metrics.gap), pad = Px(m_metrics.pad);
        // Current widths of every slot (leaving/arriving/dragged-off ones shrink smoothly).
        float total = 2 * pad;
        float restTotal = 2 * pad;
        std::vector<float> widths;
        for (auto& e : m_entries) {
            float p = std::max(0.0f, e->presence.value) * std::max(0.0f, e->slot.value);
            float base = BaseWidth(*e);
            float w = (base * e->scale.value + gap) * p;
            widths.push_back(w);
            total += w;
            restTotal += (base + gap) * p;
        }
        total -= gap;
        restTotal -= gap;
        float centered = (windowWidth - total) / 2;
        // While hovered, keep the point under the pointer still (macOS-like).
        float anchored = centered;
        if (m_hover.value > 0.001f) {
            float restLeft = (windowWidth - restTotal) / 2;
            float u = m_pointerX - restLeft - pad;
            float mapped = 0;
            size_t i = 0;
            for (auto& e : m_entries) {
                float p = std::max(0.0f, e->presence.value) * std::max(0.0f, e->slot.value);
                float restSlot = (BaseWidth(*e) + gap) * p;
                if (u <= 0) break;
                if (u >= restSlot) {
                    mapped += widths[i];
                    u -= restSlot;
                } else {
                    mapped += restSlot > 0 ? widths[i] * (u / restSlot) : 0;
                    u = 0;
                }
                i++;
            }
            anchored = m_pointerX - pad - mapped;
            anchored = std::clamp(anchored, centered - (total - restTotal) / 2, centered + (total - restTotal) / 2);
        }
        float left = centered + (anchored - centered) * std::clamp(m_hover.value, 0.0f, 1.0f);
        float top = PillTop();
        float height = Px(m_metrics.height);
        m_pill = {left, top, total, height};
        // Compact (Windows Start open, or a full-screen app with the dock
        // kept): the whole dock shrinks down towards the bottom edge.
        float compact = std::clamp(m_compact.value, 0.0f, 1.0f);
        m_viewScale = 1.0f - kCompactShrink * compact;
        m_viewCenter = {windowWidth / 2, top + height};
        m_viewDrop = compact * Px(m_metrics.bottomGap - kCompactGap);
        m_root.CenterPoint({m_viewCenter.x, m_viewCenter.y, 0});
        m_root.Scale({m_viewScale, m_viewScale, 1});
        m_root.Offset({0, m_viewDrop, 0});
        auto onScreen = ToScreen(left, top);
        PublishZone();
        m_glass->Layout(left, top, total, height, {m_windowRect.left, m_windowRect.top}, windowWidth, m_viewScale, onScreen.x, onScreen.y);

        float x = left + pad;
        float baseline = top + height - (height - icon) / 2;  // icon bottoms rest here
        size_t i = 0;
        for (auto& e : m_entries) {
            float p = std::max(0.0f, e->presence.value);
            float ps = p * std::max(0.0f, e->slot.value);
            float size = icon * e->scale.value * std::min(1.0f, p * 1.2f);
            float slot = widths[i];
            float cx = x + (slot - gap * ps) / 2;
            float lift = Px(DockLaunchBounceLift(e->bounceT));
            if (e->app.kind == 3) {
                float h = icon * 0.62f;
                e->icon.Size({Px(1), h});
                e->icon.Offset({std::round(cx), top + (height - h) / 2, 0});
            } else if (m_drag.active && e.get() == m_drag.entry) {
                e->icon.Size({size, size});
                e->icon.Offset({m_dragX - m_drag.grabX * size, std::max(Px(30), m_dragY - m_drag.grabY * size), 0});
            } else {
                e->icon.Size({size, size});
                e->icon.Offset({cx + e->shiftX.value - size / 2, baseline - size - lift + e->shiftY.value, 0});
            }
            e->visual.Opacity(std::clamp(p, 0.0f, 1.0f) * (m_drag.active && m_drag.removing && e.get() == m_drag.entry ? 0.7f : 1.0f));
            e->dot.Offset({cx + e->shiftX.value - Px(2.25f), top + height - Px(7.5f), 0});
            e->x = x - gap * ps / 2;
            e->width = slot;
            x += slot;
            i++;
        }
        if (m_labelEntry) {
            auto size = m_label.Size();
            auto iconOffset = m_labelEntry->icon.Offset();
            float cx = iconOffset.x + m_labelEntry->icon.Size().x / 2;
            m_label.Offset({std::round(cx - size.x / 2), std::round(iconOffset.y - size.y - Px(10)), 0});
            if (m_labelGlass) {
                auto at = m_label.Offset();
                auto screen = ToScreen(at.x, at.y);
                m_labelGlass->Layout(0, 0, size.x, size.y, {m_windowRect.left, m_windowRect.top}, size.x, m_viewScale, screen.x, screen.y);
            }
        }
        m_label.Opacity(std::clamp(m_labelOpacity.value, 0.0f, 1.0f));
        PublishWindowMotionTargets();
    }

    // Layout coordinates (window px, before the compact shrink) to the
    // screen, and window client coordinates back to layout coordinates.
    D2D1_POINT_2F ToScreen(float x, float y) const {
        return {m_windowRect.left + m_viewCenter.x + (x - m_viewCenter.x) * m_viewScale,
                m_windowRect.top + m_viewCenter.y + (y - m_viewCenter.y) * m_viewScale + m_viewDrop};
    }
    D2D1_POINT_2F ToLayout(float x, float y) const {
        return {m_viewCenter.x + (x - m_viewCenter.x) / m_viewScale, m_viewCenter.y + (y - m_viewDrop - m_viewCenter.y) / m_viewScale};
    }
    D2D1_POINT_2F ToLayout(LPARAM lp) const { return ToLayout(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp))); }

    POINT ContextAnchor(float x, float gap = 14.0f) const {
        auto at = ToScreen(x, m_pill.y - Px(gap));
        return {std::lround(at.x), std::lround(at.y)};
    }

    // Where the glass really is on screen (shrunk or not), with a little
    // room for the blur: only windows under it are captured.
    RECT BehindBand() const {
        auto a = ToScreen(m_pill.x, m_pill.y), b = ToScreen(m_pill.x + m_pill.width, m_pill.y + m_pill.height);
        LONG room = static_cast<LONG>(Px(8)), above = static_cast<LONG>(Px(64));  // above: the name label's glass
        return {static_cast<LONG>(a.x) - room, static_cast<LONG>(a.y) - above, static_cast<LONG>(b.x) + room, static_cast<LONG>(b.y) + room};
    }

    // Full size, shrunk to the bottom edge, or away.
    enum class Stage { Normal, Compact, Hidden };

    //  - a full-screen app or video in front (frameless, covers the screen): away,
    //  - a screenshot/recording layer in front (full screen, always on top),
    //    or YDesk's own windows: as it is,
    //  - Windows Start, Search, Alt+Tab, menus and other shell UI: as it is
    //    (back from away, since they cover the full-screen app),
    //  - the Apps collection open, or any maximized window on the dock's
    //    screen, in front or behind others (the user can turn this off): shrunk,
    //  - otherwise: full size.
    Stage StageFor(HWND fg, Stage current) const {
        // An explicit shell surface takes precedence over the asynchronous
        // notification-state sample (which can still describe the game).
        if (m_startOpen) return m_startStage;
        if (m_launcherOpen) return Stage::Compact;
        if (m_maximizedCover) return Stage::Hidden;
        if (m_exclusiveFullscreen) return Stage::Hidden;
        HMONITOR monitor = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTOPRIMARY);
        if (fg && IsWindowVisible(fg)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(fg, &pid);
            if (pid == GetCurrentProcessId()) return current;
            wchar_t cls[64]{};
            GetClassNameW(fg, cls, 64);
            if (IsShellSurface(cls) && current != Stage::Hidden) return current;
            bool desktop = !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW");
            MONITORINFO mi{sizeof(mi)};
            RECT r{};
            if (!desktop && !IsShellSurface(cls) && MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST) == monitor && GetMonitorInfoW(monitor, &mi) &&
                GetWindowRect(fg, &r)) {
                LONG_PTR style = GetWindowLongPtrW(fg, GWL_STYLE), ex = GetWindowLongPtrW(fg, GWL_EXSTYLE);
                bool coversScreen = r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
                if (coversScreen && (style & WS_CAPTION) != WS_CAPTION) return (ex & WS_EX_TOPMOST) ? current : Stage::Hidden;
            }
        }
        RECT dock{m_windowRect.left + static_cast<LONG>(m_pill.x), m_windowRect.top + static_cast<LONG>(m_pill.y),
                  m_windowRect.left + static_cast<LONG>(m_pill.x + m_pill.width), m_windowRect.top + static_cast<LONG>(m_pill.y + m_pill.height)};
        if (m_shrinkWhenMaximized && AnyMaximized(monitor, &dock)) return Stage::Compact;
        return Stage::Normal;
    }

    // Windows' own passing UI: Start, Search, notifications and Quick
    // Settings, Alt+Tab and Task View, tray overflow, menus, the taskbar.
    static bool IsShellSurface(wchar_t const* cls) {
        for (auto name : {L"Windows.UI.Core.CoreWindow", L"XamlExplorerHostIslandWindow", L"MultitaskingViewFrame", L"ForegroundStaging",
                          L"TopLevelWindowForOverflowXamlIsland", L"NotifyIconOverflowWindow", L"TaskListThumbnailWnd", L"#32768",
                          L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
            if (!wcscmp(cls, name)) return true;
        }
        return false;
    }

    void UpdateMaximizeCover(HWND foreground) {
        if (!m_maximizePreferences.Empty() && !foreground) return;
        DWORD pid = 0;
        GetWindowThreadProcessId(foreground, &pid);
        if (pid == GetCurrentProcessId()) return;
        HWND root = foreground ? GetAncestor(foreground, GA_ROOTOWNER) : nullptr;
        bool cover = false;
        if (!m_maximizePreferences.Empty() && root && IsWindowVisible(root) && !IsIconic(root) && IsZoomed(root) &&
            MonitorFromWindow(root, MONITOR_DEFAULTTONULL) == MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTOPRIMARY)) {
            DWORD cloaked = 0;
            DwmGetWindowAttribute(root, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
            if (!cloaked) {
                for (auto const& entry : m_entries) {
                    if (entry->leaving || entry->app.kind != 0 ||
                        std::ranges::find(entry->app.windows, root) == entry->app.windows.end()) continue;
                    cover = m_maximizePreferences.CoversBars(WindowAppKey(entry->app));
                    break;
                }
            }
        }
        if (std::exchange(m_maximizedCover, cover) == cover) return;
        if (cover) SetPropW(m_hwnd, kMaximizeCoverProperty, ULongToHandle(1));
        else RemovePropW(m_hwnd, kMaximizeCoverProperty);
        if (m_externalAppBar) RefreshStripReservation();
        else PlaceWindow();
    }

    void UpdateStage() {
        HWND fg = GetForegroundWindow();
        UpdateMaximizeCover(fg);
        Stage stage = StageFor(fg, m_stage);
        m_stage = stage;
        if (Trace() && (stage != m_tracedStage || fg != m_tracedWindow)) {
            m_tracedStage = stage;
            m_tracedWindow = fg;
            wchar_t cls[64]{};
            GetClassNameW(fg, cls, 64);
            RECT r{};
            GetWindowRect(fg, &r);
            Log(L"stage: %d for %ls [%d,%d %d,%d] zoomed=%d", static_cast<int>(stage), cls, r.left, r.top, r.right, r.bottom, IsZoomed(fg) ? 1 : 0);
        }
        bool hide = stage == Stage::Hidden;
        if (hide != m_hiddenForFullscreen) {
            m_hiddenForFullscreen = hide;
            PublishZone();
            // A hidden Dock has no hit target. Remove it from the global
            // mouse chain, coalescing rapid task switches on the hook thread.
            m_mouseWanted = !hide;
            if (auto tid = m_mouseThreadId.load()) PostThreadMessageW(tid, kSyncMouseHook, 0, 0);
            if (hide) KillTimer(m_hwnd, kJumpTimer);
            else if (!m_drag.pressed) {
                POINT cursor{};
                if (GetCursorPos(&cursor)) SetClickThrough(!InInteractiveZone(cursor));
            }
            m_behind->SetSuspended(hide || m_launcherOpen);
            ShowWindow(m_hwnd, hide ? SW_HIDE : SW_SHOWNOACTIVATE);
            if (!hide) Raise();
            if (!hide) QueueBehind();
            if (!hide) QueueGlass();  // what is behind changed while the dock was away
            if (onHidden) onHidden(hide);
        }
        float target = stage == Stage::Compact ? 1.0f : 0.0f;
        if (m_compact.target == target) return;
        m_compact.target = target;
        m_motionTargetsDirty = true;
        PublishDockTop();
        if (target > 0) ShowLabelFor(nullptr);
        WakeAnimation();
    }

    static bool ReadShrinkWhenMaximized() {
        wchar_t mode[16]{};
        GetPrivateProfileStringW(L"dock", L"maximized", L"shrink", mode, 16, SettingsPath().c_str());
        return _wcsicmp(mode, L"keep") != 0;
    }

    int m_wheel = 0, m_wheelDir = 0, m_wheelOpposite = 0; ULONGLONG m_wheelAt = 0;
    std::wstring m_middleAppKey;
    float m_middleDownX = 0;
    bool m_middleCtrl = false;

    // Middle click closes the app's windows; Ctrl + middle click ends its process (never Explorer, Windows or YDesk: AppTaskTargets).
    void OnMiddleClick(float x, bool ctrl) {
        auto pressed = std::exchange(m_middleAppKey, {});
        ctrl |= std::exchange(m_middleCtrl, false);
        if (pressed.empty() || SafeModeActive()) return;
        Entry* e = EntryAt(x);
        // Hover magnification can move the slots between press and release.
        if (!e || pressed != KeyOf(e->app)) {
            if (std::abs(x - m_middleDownX) >= Px(12)) return;
            auto it = std::ranges::find_if(m_entries, [&](auto const& slot) {
                return !slot->leaving && slot->app.kind == 0 && KeyOf(slot->app) == pressed;
            });
            if (it == m_entries.end()) return;
            e = it->get();
        }
        AppEntry app = e->app;
        std::erase_if(app.windows, [](HWND w) { return !IsWindow(w); });
        if (ctrl) {
            if (GetPrivateProfileIntW(L"dock", L"middlekill", 1, SettingsPath().c_str()) == 0) return;
            const HWND dock = m_hwnd;
            std::thread([app = std::move(app), dock] {
                HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                if (FAILED(initialized)) return;
                auto targets = AppTaskTargets::Capture(app);
                if (targets->Empty()) Log(L"Dock: Ctrl+middle on %ls: no eligible process", app.name.c_str());
                else Log(L"Dock: Ctrl+middle on %ls: %u process(es) could not be ended", app.name.c_str(), targets->End());
                CoUninitialize();
                PostMessageW(dock, kAppActionMessage, 0, 0);
            }).detach();
        } else {
            if (app.windows.empty() || GetPrivateProfileIntW(L"dock", L"middleclose", 1, SettingsPath().c_str()) == 0) return;
            Log(L"Dock: middle click closes %ls", app.name.c_str());
            CloseApp(app);
        }
        SetTimer(m_hwnd, kSoonRefreshTimer, 400, nullptr);
    }

    Entry* EntryAt(float x) {
        for (auto& e : m_entries) {
            if (!e->leaving && e->app.kind != 3 && x >= e->x && x < e->x + e->width) return e.get();
        }
        return nullptr;
    }

    // The area that takes the mouse: the shelf, plus the magnified icons above it.
    bool InInteractiveZone(POINT screen) const {
        if (m_hiddenForFullscreen) return false;
        auto at = ToLayout(static_cast<float>(screen.x - m_windowRect.left), static_cast<float>(screen.y - m_windowRect.top));
        float x = at.x, y = at.y;
        float extra = m_hover.value > 0.01f || m_pointerInside ? Px(m_metrics.icon * (m_metrics.maxScale - 1) + 8) : 0;
        return x >= m_pill.x && x <= m_pill.x + m_pill.width && y >= m_pill.y - extra && y <= m_pill.y + m_pill.height;
    }

    static bool MotionAllowed() {
        BOOL animations = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
        return animations != FALSE;
    }

    void SetClickThrough(bool through, bool fromHook = false) {
        // The UI poll reconciles the actual style. A stream of motion in
        // the same zone needs no cross-thread window lookup.
        if (fromHook && m_clickThrough.load() == static_cast<int>(through)) return;
        LONG_PTR ex = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
        LONG_PTR want = through ? (ex | WS_EX_TRANSPARENT) : (ex & ~WS_EX_TRANSPARENT);
        if (want != ex) {
            SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, want);
            ex = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
        }
        m_clickThrough = (ex & WS_EX_TRANSPARENT) != 0;
    }

    // The interactive zone in screen pixels, as last laid out (UI thread
    // writes, the mouse-hook thread reads).
    struct Zone {
        RECT rect{};
        bool active = false;  // false: hidden for full screen, or a drag is in progress (leave the style alone)
    };
    void PublishZone() {
        Zone z;
        z.active = !m_hiddenForFullscreen && !m_drag.pressed;
        float extra = m_hover.value > 0.01f || m_pointerInside ? Px(m_metrics.icon * (m_metrics.maxScale - 1) + 8) : 0;
        auto a = ToScreen(m_pill.x, m_pill.y - extra), b = ToScreen(m_pill.x + m_pill.width, m_pill.y + m_pill.height);
        z.rect = {static_cast<LONG>(std::floor(a.x)), static_cast<LONG>(std::floor(a.y)), static_cast<LONG>(std::ceil(b.x)), static_cast<LONG>(std::ceil(b.y))};
        std::lock_guard lock(m_zoneMutex);
        m_zone = z;
    }

    // Runs on the mouse-hook thread. Hit-tests before Windows dispatches the
    // click, not up to 60 ms later in OnPoll. Never consumes or replays input.
    static LRESULT CALLBACK MouseHitTest(int code, WPARAM wp, LPARAM lp) {
        Dock* self = s_instance;
        if (code == HC_ACTION && self) {
            bool buttonDown = wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN;
            if (buttonDown)
                PostMessageW(self->m_hwnd, kPointerDownMessage, 0, 0);  // (the jump-list hold timer belongs to the UI thread)
            if (wp == WM_MOUSEMOVE || buttonDown) {
                Zone z;
                {
                    std::lock_guard lock(self->m_zoneMutex);
                    z = self->m_zone;
                }
                if (z.active) {
                    auto const& mouse = *reinterpret_cast<MSLLHOOKSTRUCT const*>(lp);
                    // Only an actual change of state touches the window (a style
                    // change is sent to the UI thread); plain moves return at once.
                    self->SetClickThrough(!PtInRect(&z.rect, mouse.pt), wp == WM_MOUSEMOVE);
                }
            }
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }

    void BeginActivation(AppEntry const& app) {
        StopActivationTimer();
        if (m_trayWindows.Restore(WindowAppKey(app))) {
            SetTimer(m_hwnd, kSoonRefreshTimer, 250, nullptr);
            return;
        }
        PublishWindowMotionTargets();
        auto choice = m_windowCycle.Next(WindowAppKey(app), app.windows, GetForegroundWindow());
        if (!choice.minimize.empty()) {
            for (HWND h : choice.minimize) {
                m_placement.Remember(h);
                PrepareWindowMotion(h);
                ShowWindowAsync(h, SW_MINIMIZE);
            }
            // Let native animation requests finish before doing disk I/O.
            SetTimer(m_hwnd, kPlacementTimer, 500, nullptr);
            m_activationTarget = nullptr;
            SetTimer(m_hwnd, kSoonRefreshTimer, 250, nullptr);
            return;
        }
        m_activationApp = app;
        m_activationOrigin = GetForegroundWindow();
        m_activationTarget = choice.target;
        m_activationAlternates.clear();
        if (choice.target) {
            for (HWND window : app.windows) {
                HWND candidate = ActivationWindow(window);
                if (!candidate || candidate == choice.target || !IsWindowVisible(candidate) || IsCloaked(candidate)) continue;
                WindowIdentity identity = WindowIdentity::Read(candidate);
                if (std::ranges::find(m_activationAlternates, identity) == m_activationAlternates.end())
                    m_activationAlternates.push_back(identity);
            }
        }
        Log(L"Dock activate: %ls (%zu window(s))", app.name.c_str(), app.windows.size());
        auto began = GetTickCount64();
        m_activationUntil = began + (m_activationTarget ? 1600 : 8000);
        m_activationAlternateAt = began + 250;
        m_activationTriedHandoff = false;
        LASTINPUTINFO input{sizeof(input)};
        GetLastInputInfo(&input); m_activationInput = input.dwTime;
        if (m_activationTarget) {
            m_launchPending.erase(KeyOf(app));
            if (IsIconic(m_activationTarget) && IsSettingsWindow(m_activationTarget) && RestoreSettingsWindow(m_activationTarget)) {
                m_activationTarget = nullptr;
                SetTimer(m_hwnd, kSoonRefreshTimer, 250, nullptr);
                return;
            }
            m_placement.Remember(m_activationTarget);
            m_placement.FitExisting(m_activationTarget);
            GetWindowThreadProcessId(m_activationTarget, &m_activationPid);
            if (BringToFront(m_activationTarget, false)) { m_placement.FitExisting(m_activationTarget); Log(L"Dock activate: foreground confirmed"); return; }
        } else {
            m_activationPid = 0;
            if (!LaunchFromDock(app)) { Log(L"Dock launch: request failed"); return; }
            if (auto pending = m_launchPending.find(KeyOf(app)); pending != m_launchPending.end())
                m_activationUntil = pending->second;
            Refresh();
        }
        m_activationPending = SetTimer(m_hwnd, kActivationTimer, 100, nullptr) != 0;
    }

    bool ConfirmActivation(HWND front, wchar_t const* confirmation) {
        if (!m_activationPending || !m_activationTarget ||
            WindowIdentity::Read(m_activationTarget).pid != m_activationPid ||
            !IsActivationForeground(m_activationTarget, front)) return false;
        FinishActivation(confirmation);
        return true;
    }

    void RetryActivation() {
        if (!m_activationPending) return;
        HWND front = GetForegroundWindow();
        if (ConfirmActivation(front, L"foreground confirmed after retry")) return;
        LASTINPUTINFO input{sizeof(input)}; GetLastInputInfo(&input);
        auto now = GetTickCount64();
        if (now >= m_activationUntil ||
            (input.dwTime != m_activationInput && front != m_activationOrigin && front != m_hwnd && front != m_activationTarget)) {
            StopActivation(now >= m_activationUntil ? L"deadline" : L"new user selection");
            return;
        }
        if (!m_activationTarget) {
            for (auto const& running : m_running) if (SameApp(m_activationApp, running) || SameProgram(m_activationApp, running)) {
                m_activationTarget = AppActivationTarget(running);
                if (m_activationTarget) {
                    GetWindowThreadProcessId(m_activationTarget, &m_activationPid);
                    m_launchPending.erase(KeyOf(m_activationApp));
                    m_activationAlternateAt = now + 250;
                }
                break;
            }
            if (!m_activationTarget) { Refresh(); return; }
        }
        DWORD pid = 0; GetWindowThreadProcessId(m_activationTarget, &pid);
        if (pid != m_activationPid || !IsWindow(m_activationTarget)) {
            if (!TryAlternateActivation()) StopActivation(L"target closed");
        } else {
            if (BringToFront(m_activationTarget, false)) {
                FinishActivation();
            } else if (now >= m_activationAlternateAt) {
                if (m_activationTriedHandoff) TryAlternateActivation();
                else TryForegroundHandoff();
            }
        }
    }

    void StopActivationTimer() {
        m_activationPending = false;
        KillTimer(m_hwnd, kActivationTimer);
    }

    void FinishActivation(wchar_t const* confirmation = L"foreground confirmed after retry") {
        StopActivationTimer();
        m_placement.FitExisting(m_activationTarget);
        Log(L"Dock activate: %ls", confirmation);
    }

    void StopActivation(wchar_t const* reason) {
        StopActivationTimer();
        if (GetForegroundWindow() == m_hwnd && IsWindowVisible(m_activationOrigin) && !IsIconic(m_activationOrigin))
            SetForegroundWindow(m_activationOrigin);
        Log(L"Dock activate: stopped retry (%ls)", reason);
    }

    void TryForegroundHandoff() {
        // A click can reach the no-activate Dock without giving it the
        // foreground. Hand it off once without joining another input queue.
        m_activationTriedHandoff = true;
        m_activationAlternateAt = GetTickCount64() + 250;
        if (IsHungAppWindow(m_activationTarget)) return;
        Log(L"Dock activate: foreground handoff for %ls", m_activationApp.name.c_str());
        if (IsWindowVisible(m_hwnd)) SetForegroundWindow(m_hwnd);
        if (BringToFront(m_activationTarget, false)) FinishActivation();
        else SwitchToThisWindow(m_activationTarget, TRUE);
    }

    bool TryAlternateActivation() {
        while (!m_activationAlternates.empty()) {
            auto candidate = m_activationAlternates.front();
            m_activationAlternates.erase(m_activationAlternates.begin());
            if (WindowIdentity::Read(candidate.hwnd) != candidate || !IsWindowVisible(candidate.hwnd) ||
                IsCloaked(candidate.hwnd)) continue;
            m_activationTarget = candidate.hwnd;
            m_activationPid = candidate.pid;
            m_activationAlternateAt = GetTickCount64() + 250;
            m_activationTriedHandoff = false;
            Log(L"Dock activate: trying another window of %ls", m_activationApp.name.c_str());
            if (BringToFront(m_activationTarget, false)) FinishActivation();
            return true;
        }
        return false;
    }

    bool TaskbarAbove() const { return IsAbove(ExplorerTaskbar(), m_hwnd); }

    // Wallpaper and window frames arrive many times a frame; the glass is
    // redrawn once, from the message loop.
    void QueueGlass() {
        if (m_glassQueued || m_hiddenForFullscreen) return;
        m_glassQueued = PostMessageW(m_hwnd, kGlassMessage, 0, 0) != FALSE;
    }

    // Window events arrive whenever this thread waits, even in the middle of
    // a capture call; the windows behind are looked at again from the message
    // loop, once, never from inside the event.
    void QueueBehind() {
        if (m_behindQueued || m_hiddenForFullscreen) return;
        m_behindQueued = PostMessageW(m_hwnd, kBehindMessage, 0, 0) != FALSE;
    }

    void WakeAnimation() {
        if (!m_animating) m_last = Clock::now();
        m_animating = true;
    }

    // ---- live window events: what is in front, and what moved behind -------
    static void CALLBACK OnWindowEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject, LONG idChild, DWORD, DWORD) {
        if (!s_instance) return;
        if (event == EVENT_SYSTEM_DESKTOPSWITCH ||
            (event == EVENT_OBJECT_REORDER && idObject == OBJID_CLIENT && idChild == CHILDID_SELF && hwnd == GetDesktopWindow())) {
            if (s_instance->onWindowArrangementChanged) s_instance->onWindowArrangementChanged();
            return;
        }
        if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF || !hwnd) return;
        // The foreground may have changed before the fallback timer is due.
        // Confirm from the message loop without raising any window in response to the event.
        if ((event == EVENT_SYSTEM_FOREGROUND || event == EVENT_SYSTEM_MINIMIZEEND) &&
            s_instance->m_activationPending && IsActivationForeground(s_instance->m_activationTarget, hwnd))
            PostMessageW(s_instance->m_hwnd, kActivationCheckMessage, 0, 0);
        // A destroyed window may already have lost its root. Its removal can expose any corner.
        bool topLevel = event == EVENT_OBJECT_DESTROY || GetAncestor(hwnd, GA_ROOT) == hwnd;
        if (topLevel && s_instance->onWindowArrangementChanged) s_instance->onWindowArrangementChanged();
        if (event == EVENT_OBJECT_DESTROY || event == EVENT_OBJECT_CLOAKED || event == EVENT_OBJECT_UNCLOAKED) return;
        if (event == EVENT_OBJECT_LOCATIONCHANGE || event == EVENT_SYSTEM_MINIMIZESTART || event == EVENT_SYSTEM_MINIMIZEEND || event == EVENT_SYSTEM_FOREGROUND) {
            s_instance->m_placement.Remember(hwnd);
            SetTimer(s_instance->m_hwnd, kPlacementTimer, 500, nullptr);
        }
        if (event == EVENT_OBJECT_SHOW && s_instance->onWindowsStart && IsStartWindow(hwnd))
            PostMessageW(s_instance->m_hwnd, kWindowsStartMessage, 0, 0);
        if (event == EVENT_SYSTEM_MINIMIZESTART || event == EVENT_SYSTEM_MINIMIZEEND) {
            // A folder or document into the right end, or back out (named again when next minimized:
            // a folder window may have moved on).
            auto* d = s_instance;
            d->m_fileOf.erase(hwnd);
            if (hwnd == d->m_lastForeground) d->UpdateStage();
            SetTimer(d->m_hwnd, kSoonRefreshTimer, event == EVENT_SYSTEM_MINIMIZESTART ? 350 : 120, nullptr);
            return;
        }
        if (event == EVENT_SYSTEM_FOREGROUND) {
            s_instance->m_lastForeground = hwnd;
            const bool nativeStart = IsStartWindow(hwnd);
            if (!s_instance->onStart && nativeStart != s_instance->m_nativeStartOpen) {
                s_instance->m_nativeStartOpen = nativeStart;
                s_instance->PlayStartGlint(nativeStart);
            }
            // Windows Start hands the keyboard to its search box, so what comes
            // to the front may be titled "Search": whether it is Start is
            // decided by Start's own window being on screen.
            if (s_instance->onWindowsStart && nativeStart) PostMessageW(s_instance->m_hwnd, kWindowsStartMessage, 0, 0);
            s_instance->UpdateStage();
        } else if (topLevel) {
            // A window moved, appeared, hid or changed z-order: the glass follows at once.
            s_instance->QueueBehind();
            if (hwnd == s_instance->m_lastForeground) s_instance->UpdateStage();
        }
    }

    // ---- input --------------------------------------------------------------
    void OnPoll() {
        PublishZone();  // (what the mouse-hook thread hit-tests against)
        POINT p{};
        GetCursorPos(&p);
        bool inside = InInteractiveZone(p);
        // Poll briskly only when the pointer is near the dock.
        bool close = !m_hiddenForFullscreen && p.y >= m_windowRect.top + static_cast<LONG>(PillTop() - Px(m_metrics.headroom + 120)) && p.y <= m_windowRect.bottom;
        UINT interval = m_hiddenForFullscreen ? 250 : (close ? 30 : (m_mouseHook ? 250 : 60));
        if (interval != m_pollInterval) {
            m_pollInterval = interval;
            SetTimer(m_hwnd, kPollTimer, interval, nullptr);
        }
        if (!m_drag.pressed) SetClickThrough(!inside);
        // The invisible, auto-hidden Windows taskbar slides up when the pointer
        // reaches the bottom edge; keep the dock above it so it never takes clicks.
        if (close && TaskbarAbove()) Raise();
        HWND foreground = GetForegroundWindow();
        ULONGLONG now = GetTickCount64();
        bool fallback = now - m_lastBackgroundPoll >= 1000;
        if (foreground != m_lastForeground || fallback) {
            m_lastForeground = foreground;
            UpdateStage();
        }
        // Window events handle movement/z-order immediately. Poll only as a
        // safety net; captured repaints already notify QueueGlass themselves.
        if (fallback) {
            m_lastBackgroundPoll = now;
            QueueBehind();
        }
        if (!inside && m_pointerInside && !m_drag.pressed) {
            m_pointerInside = false;
            ShowLabelFor(nullptr);
            WakeAnimation();
        }
    }

    void OnMouseMove(float x, float y) {
        if (!m_pointerInside) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, m_hwnd, 0};
            TrackMouseEvent(&tme);
        }
        m_pointerInside = true;
        m_pointerX = x;
        if (m_drag.pressed && !m_drag.active && m_drag.entry && m_drag.entry->app.kind == 0 &&
            (std::fabs(x - m_drag.downX) > Px(6) || std::fabs(y - m_drag.downY) > Px(6))) {
            BeginDrag();
        }
        if (m_drag.active) {
            m_dragX = x;
            m_dragY = y;
            UpdateDrag();
        } else {
            ShowLabelFor(EntryAt(x));
        }
        WakeAnimation();
    }

    void OnPress(float x, float y) {
        m_drag = {};
        m_drag.entry = EntryAt(x);
        if (!m_drag.entry) return;
        m_drag.pressed = true;
        m_drag.downX = x;
        m_drag.downY = y;
        SetCapture(m_hwnd);
        PublishZone();  // (the mouse hook leaves the style alone while a press is held)
    }

    void OnRelease(float x) {
        Press press = m_drag;
        m_releasing = true;
        if (GetCapture() == m_hwnd) ReleaseCapture();
        m_releasing = false;
        if (press.active) {
            Drop();
        } else {
            m_drag = {};
            // The icons shift under the pointer while magnified: the icon
            // pressed counts unless the pointer slid well away from it.
            if (press.entry && (press.entry == EntryAt(x) || std::fabs(x - press.downX) < Px(12))) OnClick(press.entry);
        }
        FlushRebuild();
        PublishZone();
    }

    void BeginDrag() {
        Entry* e = m_drag.entry;
        m_drag.active = true;
        m_drag.wasKept = e->app.pinned;
        float size = e->icon.Size().x;
        auto at = e->icon.Offset();
        m_drag.grabX = size > 0 ? std::clamp((m_drag.downX - at.x) / size, 0.0f, 1.0f) : 0.5f;
        m_drag.grabY = size > 0 ? std::clamp((m_drag.downY - at.y) / size, 0.0f, 1.0f) : 0.5f;
        m_items.Children().Remove(e->visual);
        m_items.Children().InsertAtTop(e->visual);
        e->dot.Opacity(0);
        ShowLabelFor(nullptr);
    }

    auto Find(Entry const* p) {
        return std::find_if(m_entries.begin(), m_entries.end(), [&](auto const& e) { return e.get() == p; });
    }

    // Moves the dragged entry to just before `anchor`, gliding the others.
    void MoveBefore(Entry* d, Entry* anchor) {
        auto from = Find(d);
        auto to = Find(anchor);
        if (from == m_entries.end() || to == m_entries.end() || std::next(from) == to) return;
        auto before = SlotCenters();
        auto moved = std::move(*from);
        m_entries.erase(from);
        m_entries.insert(Find(anchor), std::move(moved));
        GlideFrom(before, d);
    }

    Entry* Separator(wchar_t const* id) const {
        for (auto const& e : m_entries) {
            if (!e->leaving && e->app.kind == 3 && e->app.appId == id) return e.get();
        }
        return nullptr;
    }

    // Live reordering: kept apps make room where the dragged app would land;
    // a running app dragged among them becomes kept; dragged up and away
    // from the shelf, it will be removed.
    void UpdateDrag() {
        Entry* d = m_drag.entry;
        bool removing = m_dragY < PillTop() - Px(64);
        if (removing != m_drag.removing) {
            m_drag.removing = removing;
            d->slot.target = removing ? 0.0f : 1.0f;
            SetLabel(removing ? Ui().remove : nullptr);
        }
        if (removing) return;
        std::vector<Entry*> kept;
        for (auto& e : m_entries) {
            if (!e->leaving && e->app.kind == 0 && e->app.pinned && e.get() != d) kept.push_back(e.get());
        }
        Entry* head = Separator(L"sep-head");
        float keptRight = kept.empty() ? (head ? head->x + head->width : 0) : kept.back()->x + kept.back()->width;
        bool intoKept = m_drag.wasKept || m_dragX < keptRight + Px(m_metrics.icon) * 0.5f;
        if (!intoKept) {
            // Back among the running apps, right after their separator.
            if (d->app.pinned) {
                d->app.pinned = false;
                if (Entry* running = Separator(L"sep-running")) {
                    auto it = Find(running);
                    if (std::next(it) != m_entries.end()) MoveBefore(d, std::next(it)->get());
                }
            }
            return;
        }
        d->app.pinned = true;
        size_t index = 0;
        for (auto* k : kept) {
            if (m_dragX > k->x + k->width / 2) index++;
        }
        Entry* anchor = nullptr;
        if (index < kept.size()) {
            anchor = kept[index];
        } else {
            // After the last kept app: before whatever follows the kept apps.
            auto it = kept.empty() ? Find(head) : Find(kept.back());
            if (it != m_entries.end()) {
                ++it;
                if (it != m_entries.end() && it->get() == d) ++it;
                if (it != m_entries.end()) anchor = it->get();
            }
        }
        if (anchor && anchor != d) MoveBefore(d, anchor);
    }

    void SaveKeptFromShelf() {
        std::vector<AppEntry> pins;
        for (auto const& e : m_entries) {
            if (e->leaving || e->app.kind != 0 || !e->app.pinned) continue;
            AppEntry p = e->app;
            p.windows.clear();
            pins.push_back(std::move(p));
        }
        m_pins = std::move(pins);
        SaveDockPins(m_pins);
    }

    void Drop() {
        Entry* d = m_drag.entry;
        bool removing = m_drag.removing;
        auto was = d->icon.Offset();
        if (removing) d->app.pinned = false;
        m_drag = {};
        d->slot.target = 1;
        d->dot.Opacity(d->app.windows.empty() ? 0.0f : 1.0f);
        SetLabel(nullptr);
        SaveKeptFromShelf();
        Layout();
        auto now = d->icon.Offset();
        d->shiftX.value += was.x - now.x;
        d->shiftY.value += was.y - now.y;
        m_rebuildPending = false;
        Rebuild();
    }

    void SetKept(AppEntry const& app, bool keep) {
        auto key = KeyOf(app);
        if (keep) {
            if (std::none_of(m_pins.begin(), m_pins.end(), [&](AppEntry const& p) { return KeyOf(p) == key; })) {
                AppEntry p = app;
                p.windows.clear();
                p.pinned = true;
                m_pins.push_back(std::move(p));
            }
        } else {
            m_pins.erase(std::remove_if(m_pins.begin(), m_pins.end(), [&](AppEntry const& p) { return KeyOf(p) == key; }), m_pins.end());
        }
        SaveDockPins(m_pins);
        Rebuild();
    }

    // A Windows shortcut as if typed (Win+A quick settings, Win+N notifications).
    static void SendChord(WORD modifier, WORD key) {
        INPUT keys[4]{};
        for (auto& k : keys) k.type = INPUT_KEYBOARD;
        keys[0].ki.wVk = modifier;
        keys[1].ki.wVk = key;
        keys[2].ki.wVk = key;
        keys[2].ki.dwFlags = KEYEVENTF_KEYUP;
        keys[3].ki.wVk = modifier;
        keys[3].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(4, keys, sizeof(INPUT));
    }

    // The four panes draw toward the middle, then spring back out in order.
    void PlayStartGlint(bool opening) {
        if (!m_startPanes[0]) return;
        auto const& c = m_gpu.Compositor();
        auto parent = m_startPanes[0].Parent();
        if (!parent) return;
        if (!MotionAllowed()) {
            for (auto& pane : m_startPanes) { pane.StopAnimation(L"Scale"); pane.Scale({1, 1, 1}); }
            return;
        }
        auto size = parent.Size();
        auto in = c.CreateCubicBezierEasingFunction({0.4f, 0.0f}, {0.6f, 1.0f});
        auto out = c.CreateCubicBezierEasingFunction({0.2f, 0.9f}, {0.3f, 1.25f});
        auto settle = c.CreateCubicBezierEasingFunction({0.4f, 0.0f}, {0.4f, 1.0f});
        for (int step = 0; step < 4; step++) {
            int pane = StartMotionPane(opening, step);
            auto& v = m_startPanes[pane];
            float px = StartPaneCenter(pane, false) * size.x, py = StartPaneCenter(pane, true) * size.y;
            v.CenterPoint({(px + size.x / 2) / 2, (py + size.y / 2) / 2, 0});
            auto glint = StartPaneGlint(step);
            auto press = c.CreateVector3KeyFrameAnimation();
            // Reversing mid-animation starts from the current pane scale.
            press.InsertExpressionKeyFrame(0.0f, L"this.StartingValue");
            if (glint.delayMs) press.InsertExpressionKeyFrame(glint.KeyFrame(0.0f), L"this.StartingValue");
            press.InsertKeyFrame(glint.KeyFrame(0.32f), {glint.inwardScale, glint.inwardScale, 1}, in);
            press.InsertKeyFrame(glint.KeyFrame(0.72f), {glint.outwardScale, glint.outwardScale, 1}, out);
            press.InsertKeyFrame(1.0f, {1, 1, 1}, settle);
            press.Duration(std::chrono::milliseconds(glint.TotalMs()));
            v.StartAnimation(L"Scale", press);
        }
    }

    // A window's destination is the resting tile, independent of pointer
    // magnification, item-reorder springs and click feedback.
    std::optional<RECT> IconRectFor(HWND window) const {
        if (!window || !IsWindow(window)) return std::nullopt;
        HWND owner = GetAncestor(window, GA_ROOTOWNER);
        Entry const* match = nullptr;
        for (auto const& e : m_entries) {
            if (e->leaving || (e->app.kind != 0 && e->app.kind != 7)) continue;
            if (std::any_of(e->app.windows.begin(), e->app.windows.end(), [&](HWND candidate) {
                    return candidate == window || candidate == owner;
                })) {
                match = e.get();
                if (e->app.kind == 7) break; // A document already has its own resting tile.
            }
        }
        if (!match) return std::nullopt;
        float x = RestLeft() + Px(m_metrics.pad);
        float icon = Px(m_metrics.icon), height = Px(m_metrics.height);
        float compact = std::clamp(m_compact.target, 0.0f, 1.0f);
        DockMotionTransform transform{static_cast<float>(m_windowRect.left), static_cast<float>(m_windowRect.top),
            (m_windowRect.right - m_windowRect.left) / 2.0f, PillTop() + height,
            1 - kCompactShrink * compact, compact * Px(m_metrics.bottomGap - kCompactGap)};
        for (auto const& e : m_entries) {
            if (e->leaving) continue;
            float base = BaseWidth(*e);
            if (e.get() == match) {
                auto r = DockRestingIconRect(x + base / 2, PillTop() + (height + icon) / 2, icon, transform);
                return RECT{static_cast<LONG>(std::lround(r.left)), static_cast<LONG>(std::lround(r.top)),
                    static_cast<LONG>(std::lround(r.right)), static_cast<LONG>(std::lround(r.bottom))};
            }
            x += base + Px(m_metrics.gap);
        }
        return std::nullopt;
    }

    void PrepareWindowMotion(HWND window) const {
        if (auto anchor = IconRectFor(window)) SetDockMinimizeAnchor(window, *anchor);
    }

    void PublishWindowMotionTargets() {
        if (!m_motionRouterReady || !m_motionTargetsDirty) return;
        std::vector<WindowMotionRouter::Target> targets;
        for (auto const& e : m_entries) {
            if (e->leaving || (e->app.kind != 0 && e->app.kind != 7)) continue;
            for (HWND window : e->app.windows) {
                if (!AllowsDockMinimizeTarget(window)) continue;
                if (std::any_of(targets.begin(), targets.end(), [window](auto const& t) { return t.window == window; })) continue;
                DWORD pid = 0;
                if (auto rect = IconRectFor(window); rect && GetWindowThreadProcessId(window, &pid))
                    targets.push_back({window, pid, *rect});
            }
        }
        if (m_motionRouter.Publish(std::move(targets))) m_motionTargetsDirty = false;
    }

    bool LaunchFromDock(AppEntry const& app) {
        if (m_trayWindows.Restore(WindowAppKey(app))) return true;
        auto now = GetTickCount64();
        std::erase_if(m_launchPending, [now](auto const& item) { return item.second <= now; });
        auto key = KeyOf(app);
        bool hasWindow = std::any_of(app.windows.begin(), app.windows.end(), [](HWND h) {
            return IsWindow(h) && (IsWindowVisible(h) || IsIconic(h));
        });
        if (hasWindow) m_launchPending.erase(key);
        // Repeated clicks while the first window is opening
        // continue the existing activation attempt, without relaunch or bounce.
        if (m_launchRequests.contains(key) || m_launchPending.contains(key)) return true;
        if (app.launchPath.empty()) return false;
        auto result = std::make_shared<std::atomic<LaunchResult>>(LaunchResult::Pending);
        const HWND dock = m_hwnd;
        m_launchRequests.emplace(key, result);
        try {
            std::thread([app, hasWindow, result, now, dock] {
                LaunchResult outcome = LaunchResult::Failed;
                HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                if (SUCCEEDED(initialized)) {
                    // A resident process is not necessarily an open app window.
                    if (LaunchApp(app, true)) outcome = hasWindow ? LaunchResult::Opened : LaunchResult::FirstWindowRequest;
                    CoUninitialize();
                }
                Log(L"Dock launch: %ls %ls after %llu ms", app.name.c_str(),
                    outcome == LaunchResult::Failed ? L"failed" : L"submitted", GetTickCount64() - now);
                result->store(outcome);
                PostMessageW(dock, kAppActionMessage, 0, 0);
            }).detach();
        } catch (std::system_error const&) {
            m_launchRequests.erase(key);
            return false;
        }
        if (!hasWindow) m_launchPending[key] = now + 8000;
        return true;
    }

    void FinishAppActions() {
        for (auto it = m_launchRequests.begin(); it != m_launchRequests.end();) {
            auto const& [key, result] = *it;
            auto outcome = result->load();
            if (outcome == LaunchResult::Pending) { ++it; continue; }
            if (outcome == LaunchResult::Failed) {
                m_launchPending.erase(key);
                if (!m_activationTarget && KeyOf(m_activationApp) == key) StopActivationTimer();
            }
            if (ShouldStartDockLaunchBounce(outcome != LaunchResult::Failed, outcome != LaunchResult::FirstWindowRequest,
                                            false, MotionAllowed())) {
                for (auto const& entry : m_entries) {
                    if (!entry->leaving && entry->app.kind == 0 && entry->key == key) {
                        entry->bounceT = 0;
                        WakeAnimation();
                        Log(L"Dock launch bounce: %ls", entry->app.name.c_str());
                        break;
                    }
                }
            }
            it = m_launchRequests.erase(it);
        }
        Refresh();
    }

    // Native Start or Search on screen; hidden/cloaked shells are not active UI.
    static bool WindowsStartShown() {
        for (auto title : {L"Start", L"Search"}) {
            HWND start = FindWindowW(L"Windows.UI.Core.CoreWindow", title);
            if (!start || !IsWindowVisible(start)) continue;
            DWORD cloaked = 0;
            DwmGetWindowAttribute(start, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
            if (!cloaked) return true;
        }
        return false;
    }

    // An unmasked native launcher gives way to YDesk, including Search. It may
    // still be uncloaking as it takes the front, so look for it a few times.
    void ReplaceWindowsStart() {
        if (!WindowsStartShown()) {
            if (--m_windowsStartChecks > 0) SetTimer(m_hwnd, kWindowsStartTimer, 80, nullptr);
            return;
        }
        m_windowsStartChecks = 0;
        // No injected Esc: focus can already have moved to YDesk when it arrives.
        for (auto title : {L"Start", L"Search"}) {
            HWND native = FindWindowW(L"Windows.UI.Core.CoreWindow", title);
            if (native && IsWindowVisible(native)) ShowWindowAsync(native, SW_HIDE);
        }
        Log(L"Native launcher hidden; focusing YDesk Start");
        if (onWindowsStart) onWindowsStart();
    }

    static bool IsStartWindow(HWND hwnd) {
        wchar_t cls[64]{}, title[16]{};
        GetClassNameW(hwnd, cls, 64);
        if (wcscmp(cls, L"Windows.UI.Core.CoreWindow") != 0) return false;
        GetWindowTextW(hwnd, title, 16);
        return !wcscmp(title, L"Start") || !wcscmp(title, L"Search");
    }

    // The Windows key, as if pressed: opens (or closes) Windows Start.
    static void OpenStart() {
        INPUT keys[2]{};
        keys[0].type = keys[1].type = INPUT_KEYBOARD;
        keys[0].ki.wVk = keys[1].ki.wVk = VK_LWIN;
        keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, keys, sizeof(INPUT));
    }

    void OnClick(Entry* e) {
        if (!e || e->app.kind == 3) return;
        if (e->app.kind == 1) {
            if (onStart) onStart(false);
            else OpenStart();
            return;
        }
        if (e->app.kind == 2) {
            if (onApps) onApps();
            return;
        }
        if (e->app.kind == 4 || e->app.kind == 5) {
            SendChord(VK_LWIN, e->app.kind == 4 ? 'A' : 'N');
            return;
        }
        if (e->app.kind == 6) {  // Downloads: its stack above it
            auto at = ToScreen(e->x + e->width / 2, m_pill.y);
            m_downloads->ToggleAbove({static_cast<LONG>(at.x), static_cast<LONG>(at.y - Px(12))});
            return;
        }
        if (e->app.kind == 7) {  // a minimized window: back where it was
            if (onBeforeActivate) onBeforeActivate();
            if (!e->app.windows.empty()) {
                BeginActivation(e->app);
            }
            SetTimer(m_hwnd, kSoonRefreshTimer, 250, nullptr);
            return;
        }
        if (e->app.kind == 8) {  // the Recycle Bin
            if (onBeforeActivate) onBeforeActivate();
            ShellExecuteW(nullptr, L"open", L"shell:RecycleBinFolder", nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }
        if (onBeforeActivate) onBeforeActivate();
        // Start stays above every window and keeps the keyboard while open (a
        // dock click does not take it away): close it first, then show the app
        // once it has gone.
        if (IsStartWindow(GetForegroundWindow())) {
            m_afterStart = e->app;
            m_afterStartPending = true;
            OpenStart();  // the Windows key again: Start closes
            SetTimer(m_hwnd, kAfterStartTimer, 180, nullptr);
        } else {
            BeginActivation(e->app);
        }
        SetTimer(m_hwnd, kSoonRefreshTimer, 400, nullptr);
        WakeAnimation();
    }

    static bool TrayRestoreReachable() {
        if (HWND native = ExplorerTaskbar(); native && IsWindowVisible(native)) return true;
        HWND bar = FindWindowW(L"YDeskStatusBar", nullptr);
        DWORD pid = 0; if (bar) GetWindowThreadProcessId(bar, &pid);
        if (pid != GetCurrentProcessId() || !TrayBridgeEnabled()) return false;
        // Do not hide an unpinned app unless a live tray relay can expose its
        // restore icon. Settings alone do not prove the bridge initialized.
        for (HWND relay = FindWindowExW(nullptr, nullptr, L"Shell_TrayWnd", nullptr); relay;
             relay = FindWindowExW(nullptr, relay, L"Shell_TrayWnd", nullptr)) {
            GetWindowThreadProcessId(relay, &pid);
            if (pid == GetCurrentProcessId()) return true;
        }
        return false;
    }

    void ShowAppContext(Entry const& entry, JumpListSnapshot list) {
        AppEntry app = entry.app;
        POINT anchor = ContextAnchor(entry.x + entry.width / 2);
        enum { kLaunch = 1, kPin, kClose, kEndTask, kMinimizeToTray, kKeepBars, kChooseIcon, kResetArtwork, kPlates, kDestination = 1000 };
        std::vector<MenuItem> items;
        std::vector<JumpDestination> destinations;
        for (auto& group : list.groups) {
            items.push_back(MenuItem::Header(group.title));
            for (auto& entry : group.items) {
                if (entry.separator) items.push_back(MenuItem::Separator());
                else {
                    items.push_back(MenuItem::Command(entry.name, kDestination + static_cast<int>(destinations.size())));
                    destinations.push_back(std::move(entry));
                }
            }
        }
        if (!items.empty()) items.push_back(MenuItem::Separator());
        // Windows' app footer: launch, pin/unpin, then close. Window titles
        // belong to previews, not to the app's normal taskbar context menu.
        items.push_back(MenuItem::Command(app.name, kLaunch));
        items.push_back(MenuItem::Command(app.pinned ? LauncherText().unpin : LauncherText().pin, kPin));
        std::erase_if(app.windows, [](HWND w) { return !IsWindow(w); });
        bool trayReachable = TrayRestoreReachable();
        if (!app.windows.empty()) items.push_back(MenuItem::Command(trayReachable ? ToolText(L"Minimize to tray", L"缩小到托盘") :
            ToolText(L"Minimize to tray (enable system tray)", L"缩小到托盘（需启用托盘）"), kMinimizeToTray, false, trayReachable));
        if (!app.windows.empty()) items.push_back(MenuItem::Command(app.windows.size() > 1 ? Ui().closeAllWindows : Ui().closeWindow, kClose));
        auto targets = AppTaskTargets::Capture(app);
        if (!targets->Empty()) items.push_back(MenuItem::Command(ToolText(L"End task", L"结束任务"), kEndTask));
        auto appKey = WindowAppKey(app);
        bool cover = m_maximizePreferences.CoversBars(appKey);
        items.push_back(MenuItem::Separator());
        items.push_back(MenuItem::Command(ToolText(L"Choose icon…", L"选择图标…"), kChooseIcon));
        if (!AppIconOverride(ResolveIconApp(app)).empty()) items.push_back(MenuItem::Command(ToolText(L"Undo the chosen icon", L"撤销自选图标"), kResetArtwork));
        items.push_back(MenuItem::Command(ToolText(L"Icon plate ›", L"图标底板 ›"), kPlates));
        items.push_back(MenuItem::Command(ToolText(L"Keep Dock and status bar when maximized", L"最大化时保留 Dock 和状态栏"), kKeepBars, !cover));
        Log(L"Dock menu: %ls, %zu group(s), %zu destination(s), read=%llu ms", app.name.c_str(), list.groups.size(), destinations.size(), GetTickCount64()-m_jumpStarted);
        HWND previous = GetForegroundWindow();
        m_menu->ShowDockMenu(std::move(items), anchor, [this, app, anchor, appKey, cover, previous, targets, destinations = std::move(destinations)](int command) {
            if (command == kPlates) return PlateMenuNext(app, anchor, previous);
            if (command == kPin) SetKept(app, !app.pinned);
            else if (command == kClose) CloseApp(app);
            else if (command == kChooseIcon || command == kResetArtwork) {
                if (PickAppIcon(m_hwnd, ResolveIconApp(app), command == kResetArtwork)) {
                    ReloadAppIcons();
                    if (onAppIconChanged) onAppIconChanged();
                }
            }
            else if (command == kKeepBars) {
                if (!m_maximizePreferences.Set(appKey, !cover)) {
                    MessageBoxW(m_hwnd, ToolText(L"Could not save the maximize preference.", L"无法保存最大化显示选项。"),
                                L"YDesk", MB_OK | MB_ICONERROR);
                }
                HandBack(m_menu->Hwnd(), previous);
                UpdateStage();
            }
            else if (command == kMinimizeToTray) {
                if (!TrayRestoreReachable()) {
                    MessageBoxW(m_hwnd, ToolText(L"Enable the system tray in YDesk settings before minimizing an app to it.",
                        L"请先在 YDesk 设置中启用系统托盘，再将应用缩小到托盘。"), L"YDesk", MB_OK | MB_ICONINFORMATION);
                } else if (!m_trayWindows.Hide(WindowAppKey(app), app.name, app.windows,
                        ToolText(L"Restore window", L"恢复窗口"), ToolText(L"Restore all windows", L"恢复全部窗口")))
                    MessageBoxW(m_hwnd, ToolText(L"This app could not be minimized to the tray. Its windows have been kept visible.",
                        L"此应用暂时无法缩小到托盘，窗口已保持可见。"), L"YDesk", MB_OK | MB_ICONINFORMATION);
            }
            else if (command == kEndTask) {
                auto prompt = app.name + L"\n\n" + ToolText(L"End this app and its background processes? Unsaved changes may be lost.", L"结束此应用及其后台进程？未保存的内容可能丢失。");
                if (MessageBoxW(m_hwnd,prompt.c_str(),ToolText(L"End task",L"结束任务"),MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)==IDYES)
                    if (targets->End()) MessageBoxW(m_hwnd,ToolText(L"Some processes could not be ended.",L"部分进程无法结束。"),L"YDesk",MB_OK|MB_ICONERROR);
            }
            else if (command == kLaunch) { if (onBeforeActivate) onBeforeActivate(); LaunchFromDock(app); }
            else if (command >= kDestination && static_cast<size_t>(command-kDestination) < destinations.size()) {
                if (onBeforeActivate) onBeforeActivate();
                if (!InvokeJumpDestination(destinations[command-kDestination], m_hwnd)) Log(L"Dock menu: Shell destination invocation failed");
            }
            SetTimer(m_hwnd, kSoonRefreshTimer, 400, nullptr);
        });
    }

    void FinishAppContext() {
        JumpListSnapshot list;
        if (!m_jumpRequest.Take(list)) {
            if (GetTickCount64()-m_jumpStarted < 2000) return;
            Log(L"Dock menu: Shell query timed out; keeping basic app actions");
        }
        KillTimer(m_hwnd, kJumpTimer);
        // A late Shell reply must not open over the user's next action.
        HWND foreground = GetForegroundWindow();
        if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) || (foreground != m_jumpForeground && foreground != m_hwnd)) return;
        auto entry = std::ranges::find_if(m_entries, [&](auto const& slot) {
            return !slot->leaving && slot->key == m_jumpEntryKey;
        });
        if (entry != m_entries.end() && !m_hiddenForFullscreen) ShowAppContext(**entry, std::move(list));
    }

    // App actions and destinations; taskbar-wide controls live on the empty shelf.
    void OnContextMenu(float x, POINT screen) {
        KillTimer(m_hwnd, kJumpTimer);
        Entry* e = EntryAt(x);
        if (e && e->app.kind == 1) {
            ShowWinXMenu();  // the Windows button's menu: Win+X, above it
            return;
        }
        // Shift+right-click keeps Windows' window-management menu (move, size,
        // minimize, maximize, restore, close), with its own enabled states.
        if (e && e->app.kind == 0 && (GetKeyState(VK_SHIFT) & 0x8000) && !e->app.windows.empty()) {
            HWND window = e->app.windows.front();
            if (HMENU menu = GetSystemMenu(window, FALSE)) {
                SetForegroundWindow(m_hwnd); // opening the menu must not restore a minimized window
                UINT command = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, window, nullptr);
                if (command) PostMessageW(window, WM_SYSCOMMAND, command, 0);
                return;
            }
        }
        AppEntry app = e ? e->app : AppEntry{};
        bool isApp = e && app.kind == 0;
        if (isApp) {
            m_jumpEntryKey = e->key;
            m_menu->Close();
            if (onBeforeActivate) onBeforeActivate();
            m_jumpStarted = GetTickCount64();
            m_jumpForeground = GetForegroundWindow();
            m_jumpRequest.Start(app);
            SetTimer(m_hwnd, kJumpTimer, 15, nullptr);
            return;
        }
        enum { kQuit = 4, kShrinkMaximized, kKeepMaximized };
        std::vector<MenuItem> items;
        // The right end: Downloads, the Recycle Bin, a minimized window.
        enum { kFolderOpen = 200, kBinOpen, kBinEmpty, kWindowRestore, kWindowClose, kEndPlates };
        if (e && (app.kind == 6 || app.kind == 7 || app.kind == 8)) {
            items.push_back(MenuItem::Header(app.name));
            if (app.kind == 6) items.push_back(MenuItem::Command(Ui().openInExplorer, kFolderOpen));
            if (app.kind == 8) {
                items.push_back(MenuItem::Command(Ui().open, kBinOpen));
                items.push_back(MenuItem::Command(Ui().emptyTrash, kBinEmpty, false, m_trashFull));
            }
            if (app.kind != 7) items.push_back(MenuItem::Command(ToolText(L"Icon plate ›", L"图标底板 ›"), kEndPlates));
            if (app.kind == 7) {
                items.push_back(MenuItem::Command(Ui().restoreWindow, kWindowRestore));
                items.push_back(MenuItem::Command(Ui().closeWindow, kWindowClose));
            }
            items.push_back(MenuItem::Separator());
        }
        // Taskbar-wide commands belong to the empty shelf, never an app's jump list.
        if (!e) {
            items.push_back(MenuItem::Command(Ui().taskManager, 20));
            items.push_back(MenuItem::Command(Ui().taskbarSettings, 21));
            items.push_back(MenuItem::Separator());
            items.push_back(MenuItem::Header(Ui().maximizedApps));
            items.push_back(MenuItem::Command(Ui().shrinkDock, kShrinkMaximized, m_shrinkWhenMaximized));
            items.push_back(MenuItem::Command(Ui().keepDockSize, kKeepMaximized, !m_shrinkWhenMaximized));
            items.push_back(MenuItem::Separator());
            items.push_back(MenuItem::Command(Ui().quitYDesk, kQuit));
        }
        if (items.empty()) return;
        POINT anchor{screen.x, ContextAnchor(0).y};
        HWND previous = GetForegroundWindow();
        m_menu->ShowDockMenu(std::move(items), anchor, [this, app, anchor, previous](int cmd) {
            if (cmd == kEndPlates) return PlateMenuNext(app, anchor, previous);
            if (cmd == 20) ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL);
            if (cmd == 21) ShellExecuteW(nullptr, L"open", L"ms-settings:taskbar", nullptr, nullptr, SW_SHOWNORMAL);
            if (cmd == kFolderOpen) ShellExecuteW(nullptr, L"open", app.launchPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            if (cmd == kBinOpen) ShellExecuteW(nullptr, L"open", L"shell:RecycleBinFolder", nullptr, nullptr, SW_SHOWNORMAL);
            if (cmd == kBinEmpty) {
                SHEmptyRecycleBinW(m_hwnd, nullptr, 0);  // Windows asks first, as always.
                m_binProbe.Invalidate();
            }
            if (cmd == kWindowRestore && !app.windows.empty()) {
                BringToFront(app.windows[0]);
            }
            if (cmd == kWindowClose && !app.windows.empty()) PostMessageW(app.windows[0], WM_CLOSE, 0, 0);
            if (cmd == kShrinkMaximized || cmd == kKeepMaximized) {
                m_shrinkWhenMaximized = cmd == kShrinkMaximized;
                WritePrivateProfileStringW(L"dock", L"maximized", m_shrinkWhenMaximized ? L"shrink" : L"keep", SettingsPath().c_str());
                m_appBarRect = {};
                PlaceWindow();  // maximized windows now stop above the dock's new size
                UpdateStage();
            }
            if (cmd == kQuit) PostQuitMessage(0);
            SetTimer(m_hwnd, kSoonRefreshTimer, 600, nullptr);
        });
    }

    // Win+X: Windows' quick link menu, YDesk's own, above the Windows button.
    enum WinXItem { kApps = 1, kMobility, kPowerOptions, kEvents, kSystem, kDevices, kNetwork, kDisks, kComputer, kTerminal, kTerminalAdmin,
                    kTaskManager, kSettings, kExplorer, kSearch, kRun, kDesktop, kSignOut, kSleep, kShutDown, kRestart, kHibernate };
    void ShowWinXMenu() {
        if (m_menu->Visible()) {
            m_menu->Close();
            return;
        }
        auto const& t = Ui().winX;
        // Windows 11's own access keys for each item (twinui.pcshell.dll.mui), so Win+X then a
        // letter does exactly what it does in Windows' menu ("所有原本的功能一个都不能少", 2026-11-06).
        static_assert(sizeof(kWinXRootAccessKeys) == kDesktop + 1);
        std::vector<MenuItem> items;
        auto add = [&](WinXItem id) { items.push_back(MenuItem::Command(t[id - 1], id).Key(kWinXRootAccessKeys[id - 1])); };
        for (WinXItem id : {kApps, kMobility, kPowerOptions, kEvents, kSystem, kDevices, kNetwork, kDisks, kComputer}) add(id);
        items.push_back(MenuItem::Separator());
        for (WinXItem id : {kTerminal, kTerminalAdmin, kTaskManager, kSettings, kExplorer, kSearch, kRun}) add(id);
        items.push_back(MenuItem::Separator());
        // U opens "Shut down or sign out"; then I, S, H, U, R (Esc leaves it), as in Windows.
        items.push_back(MenuItem::Header(Ui().shutDownOrSignOut).Key(L'U'));
        items.push_back(MenuItem::Command(Ui().signOut, kSignOut).Key(L'I'));
        items.push_back(MenuItem::Command(Ui().sleep, kSleep).Key(L'S'));
        if (HibernateShown()) items.push_back(MenuItem::Command(Ui().hibernate, kHibernate).Key(L'H'));
        items.push_back(MenuItem::Command(Ui().shutDown, kShutDown).Key(L'U'));
        items.push_back(MenuItem::Command(Ui().restart, kRestart).Key(L'R'));
        items.push_back(MenuItem::Separator());
        add(kDesktop);
        // Over the Windows button (the first icon), or the dock's middle.
        float x = m_pill.x + m_pill.width / 2;
        for (auto const& e : m_entries) {
            if (e->app.kind == 1 && !e->leaving) {
                x = e->icon.Offset().x + e->icon.Size().x / 2;
                break;
            }
        }
        m_menu->ShowDockMenu(std::move(items), ContextAnchor(x, 8), [this](int id) { RunWinX(id); });
    }

    void SendWinXChord(WORD key) {
        if ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) {
            m_pendingWinXChord = key;
            SetTimer(m_hwnd, kWinXChordTimer, 25, nullptr);
            return;
        }
        KillTimer(m_hwnd, kWinXChordTimer);
        m_pendingWinXChord = 0;
        SendChord(VK_LWIN, key);
    }

    void RunWinX(int id) {
        auto open = [](wchar_t const* what, wchar_t const* args = nullptr, wchar_t const* verb = nullptr) {
            SHELLEXECUTEINFOW info{sizeof(info)};
            info.fMask = SEE_MASK_FLAG_NO_UI;
            info.lpVerb = verb;
            info.lpFile = what;
            info.lpParameters = args;
            info.nShow = SW_SHOWNORMAL;
            bool ok = ShellExecuteExW(&info) != FALSE;
            if (!ok) Log(L"Win+X: could not open %ls (error %lu)", what, GetLastError());
            return ok;
        };
        // Windows Terminal by its alias, else by its app id, else PowerShell.
        auto terminal = [&](wchar_t const* verb) {
            wchar_t alias[MAX_PATH]{};
            if (SearchPathW(nullptr, L"wt.exe", nullptr, MAX_PATH, alias, nullptr) && open(alias, nullptr, verb)) return;
            if (!verb && open(L"shell:AppsFolder\\Microsoft.WindowsTerminal_8wekyb3d8bbwe!App")) return;
            open(L"powershell.exe", nullptr, verb);
        };
        switch (id) {
            case kApps: open(L"ms-settings:appsfeatures"); break;
            case kMobility: open(L"mblctr.exe"); break;
            case kPowerOptions: open(L"ms-settings:powersleep"); break;
            case kEvents: open(L"eventvwr.msc"); break;
            case kSystem: open(L"ms-settings:about"); break;
            case kDevices: open(L"devmgmt.msc"); break;
            case kNetwork: open(L"ms-settings:network"); break;
            case kDisks: open(L"diskmgmt.msc"); break;
            case kComputer: open(L"compmgmt.msc"); break;
            case kTerminal: terminal(nullptr); break;
            case kTerminalAdmin: terminal(L"runas"); break;
            case kTaskManager: open(L"taskmgr.exe"); break;
            case kSettings: open(L"ms-settings:"); break;
            case kExplorer: open(L"explorer.exe"); break;
            case kSearch: if (onWinKey && OwnStartEnabled()) onWinKey('S'); else SendWinXChord('S'); break;
            case kRun: SendWinXChord('R'); break;
            case kDesktop: SendWinXChord('D'); break;
            case kSignOut: RunPowerAction(PowerAction::SignOut); break;
            case kSleep: RunPowerAction(PowerAction::Sleep); break;
            case kShutDown: RunPowerAction(PowerAction::ShutDown); break;
            case kRestart: RunPowerAction(PowerAction::Restart); break;
            case kHibernate: RunPowerAction(PowerAction::Hibernate); break;
        }
    }

    // Exclusive full-screen games and presentation mode (Windows knows these;
    // everything else is decided from the window in front).
    void CheckFullscreen() {
        m_exclusiveFullscreen = m_notificationProbe.Sample();
        UpdateStage();
        m_behind->ParkIfSuspended();
    }

    LRESULT Proc(UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == m_shellHookMessage && m_shellHookMessage) {
            // Where a window minimizes to and restores from: its icon on the dock.
            if ((wp & 0x7FFF) == HSHELL_GETMINRECT && lp) {
                if (m_motionRouterReady) return 0;
                HWND window{};
                std::memcpy(&window, reinterpret_cast<void const*>(lp), sizeof(window));
                if (!AllowsDockMinimizeTarget(window)) return 0;
                auto* coordinates = reinterpret_cast<unsigned char*>(lp) + sizeof(HWND);
                RECT desktop{GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), 0, 0};
                desktop.right = desktop.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
                desktop.bottom = desktop.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
                auto request = ReadShellMinRect(coordinates, desktop);
                auto rect = IconRectFor(window);
                if (request && rect && WriteShellMinRect(coordinates, request->encoding, *rect)) {
                    return TRUE;
                }
                return 0;
            }
            SetTimer(m_hwnd, kSoonRefreshTimer, 150, nullptr);
            return 0;
        }
        if (msg == m_appBarMessage) {
            if (wp == ABN_POSCHANGED) {
                m_appBarRect = {};
                PlaceWindow();
                WakeAnimation();
            }
            return 0;
        }
        switch (msg) {
            case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
            case WM_MOUSEMOVE: {
                auto at = ToLayout(lp);
                OnMouseMove(at.x, at.y);
                return 0;
            }
            case WM_MOUSELEAVE:
                if (!m_drag.pressed) {
                    m_pointerInside = false;
                    ShowLabelFor(nullptr);
                    WakeAnimation();
                }
                return 0;
            case WM_LBUTTONDOWN: {
                KillTimer(m_hwnd, kJumpTimer);
                auto at = ToLayout(lp);
                OnPress(at.x, at.y);
                return 0;
            }
            case WM_LBUTTONUP: OnRelease(ToLayout(lp).x); return 0;
            case WM_MBUTTONDOWN: {
                m_middleDownX = ToLayout(lp).x;
                auto* entry = EntryAt(m_middleDownX);
                m_middleAppKey = entry && entry->app.kind == 0 ? KeyOf(entry->app) : std::wstring{};
                m_middleCtrl = (wp & MK_CONTROL) != 0;
                return 0;
            }
            case WM_MBUTTONUP: OnMiddleClick(ToLayout(lp).x, (wp & MK_CONTROL) != 0); return 0;
            case WM_MOUSEWHEEL: {
                // Taskbar Volume Control, on the Dock: the wheel over it steps the system volume (2 % a notch, like the status bar).
                if (SafeModeActive() || !onVolumeStep || GetPrivateProfileIntW(L"dock", L"volumewheel", 1, SettingsPath().c_str()) == 0) return 0;
                // This user's wheel sends stray opposite notches inside a burst (real log: down, down, up, ...), which
                // cancelled the steps so only the first one counted. Inside a burst (notches < 300 ms apart) the direction
                // only flips after three opposite notches in a row; after a pause any direction is accepted at once.
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                int dir = delta > 0 ? 1 : -1;
                ULONGLONG now = GetTickCount64();
                bool burst = m_wheelDir != 0 && now - m_wheelAt < 300;
                m_wheelAt = now;
                if (burst && dir != m_wheelDir) {
                    if (++m_wheelOpposite < 3) return 0;
                    m_wheel = 0;
                }
                if (!burst || dir == m_wheelDir || m_wheelOpposite >= 3) m_wheelOpposite = 0;
                m_wheelDir = dir;
                m_wheel += delta;
                int steps = m_wheel / WHEEL_DELTA; m_wheel -= steps * WHEEL_DELTA;
                if (steps) onVolumeStep(steps);
                return 0;
            }
            case WM_CAPTURECHANGED:
                // Capture taken away mid-drag (a dialog, Alt+Tab): keep what was done.
                if (!m_releasing && m_drag.pressed) {
                    if (m_drag.active) Drop(); else m_drag = {};
                    FlushRebuild();
                    PublishZone();
                }
                return 0;
            case WM_RBUTTONUP: {
                POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ClientToScreen(m_hwnd, &pt);
                OnContextMenu(ToLayout(lp).x, pt);
                return 0;
            }
            case WM_TIMER:
                if (wp == kWinXChordTimer) { if (m_pendingWinXChord) SendWinXChord(m_pendingWinXChord); return 0; }
                if (wp == kPlacementTimer) { PerfScope perf(L"Dock: placement save"); KillTimer(m_hwnd, kPlacementTimer); m_placement.Remember(GetForegroundWindow()); m_placement.Save(); }
                if (wp == kJumpTimer) FinishAppContext();
                if (wp == kActivationTimer) RetryActivation();
                if (wp == kPollTimer) { PerfScope perf(L"Dock: pointer poll"); OnPoll(); }
                if (wp == kRefreshTimer) { PerfScope perf(L"Dock: refresh (10 s)"); Refresh(); }
                if (wp == kFullscreenTimer) {
                    PerfScope perf(L"Dock: fullscreen check");
                    CheckFullscreen();
                    // Only a cached value is read here. Any disk query runs on a pool worker.
                    int bin = m_binProbe.Sample(GetTickCount64(), !m_hiddenForFullscreen);
                    if (!m_hiddenForFullscreen && bin >= 0 && m_trashFull != (bin == 1)) {
                        m_trashFull = bin == 1;
                        m_binDirty = true;
                        Rebuild();
                    }
                    if (!m_hiddenForFullscreen && FollowGlassMode(true)) QueueGlass();
                }
                if (wp == kSoonRefreshTimer) { KillTimer(m_hwnd, kSoonRefreshTimer); Refresh(); }
                if (wp == kWindowsStartTimer) {
                    KillTimer(m_hwnd, kWindowsStartTimer);
                    ReplaceWindowsStart();
                }
                if (wp == kReplaceStartTimer) {
                    KillTimer(m_hwnd, kReplaceStartTimer);
                    if (onWindowsStart) onWindowsStart();
                }
                if (wp == kAfterStartTimer) {
                    KillTimer(m_hwnd, kAfterStartTimer);
                    if (m_afterStartPending) {
                        m_afterStartPending = false;
                        BeginActivation(m_afterStart);
                    }
                }
                return 0;
            case WM_DISPLAYCHANGE:
            case WM_SETTINGCHANGE:
                PlaceWindow();
                WakeAnimation();
                return 0;
            case kPointerDownMessage:
                KillTimer(m_hwnd, kJumpTimer);
                return 0;
            case kGlassMessage: {
                PerfScope perf(L"Dock: glass redraw message");
                m_glassQueued = false;
                FollowGlassMode(wp != 0);
                if (!m_hiddenForFullscreen) m_glass->Redraw();
                if (!m_hiddenForFullscreen && m_labelGlass && m_labelEntry) m_labelGlass->Redraw();
                return 0;
            }
            case kStartMessage:
                Log(L"Launcher route: Win -> YDesk");
                if (onStart) onStart(true);
                return 0;
            case kWindowsStartMessage:
                m_windowsStartChecks = 4;
                ReplaceWindowsStart();
                return 0;
            case kWinDownMessage:
                return 0;  // (Start has one shade now; nothing to prepare)
            case kWinXMessage:
                if (lp == WinKeyHook::kMenuAccess) m_menu->DispatchAccessKey(static_cast<unsigned>(wp));
                else if (wp == 0 || wp == 'X') ShowWinXMenu();
                else if (onWinKey) onWinKey(static_cast<unsigned>(wp) | (lp ? 0x10000u : 0u));  // 0x10000: Shift was down
                return 0;
            case kBehindMessage: {
                PerfScope perf(L"Dock: find windows behind");
                m_behindQueued = false;
                if (!m_hiddenForFullscreen) m_behind->Update(m_hwnd, BehindBand());
                return 0;
            }
            case kAppActionMessage: FinishAppActions(); return 0;
            case kPlateMenuMessage: PlateMenu(m_plateApp, m_plateAnchor, m_platePrevious); return 0;
            case kActivationCheckMessage:
                ConfirmActivation(GetForegroundWindow(), L"foreground confirmed on event");
                return 0;
            case kBinChangedMessage: {
                PIDLIST_ABSOLUTE* items = nullptr;
                LONG event = 0;
                if (HANDLE lock = SHChangeNotification_Lock(reinterpret_cast<HANDLE>(wp), static_cast<DWORD>(lp), &items, &event)) {
                    SHChangeNotification_Unlock(lock);
                    m_binProbe.Invalidate();
                }
                return 0;
            }
            case kRunningMessage: {
                std::unique_ptr<RunningSnapshot> snapshot(reinterpret_cast<RunningSnapshot*>(lp));
                m_running = std::move(snapshot->apps);
                m_placement.Observe(m_running);
                Rebuild();
                return 0;
            }
            case kSettingsMessage:
                if (onSettings) onSettings();
                return 0;
            case kEditAppsMessage: if (onEditApps) onEditApps(); return 0;
            case kArrangeTrayMessage: if (onArrangeTray) onArrangeTray(); return 0;
            case kSyncAppsMessage: if (onSyncApps) onSyncApps(); return 0;
            case WM_COPYDATA: {
                auto const* data = reinterpret_cast<COPYDATASTRUCT const*>(lp);
                if (data && data->dwData == 0x59534554 /* 'YSET' */ && data->lpData && onSettingsChanged)
                    onSettingsChanged(std::wstring(static_cast<wchar_t const*>(data->lpData), data->cbData / sizeof(wchar_t)));
                return TRUE;
            }
            case kPresetMessage:
                ApplyShelfEngine(static_cast<GlassEngine>(wp));
                return 0;
            case tray_windows::kState:
                m_trayWindows.State(static_cast<UINT>(wp), lp);
                SetTimer(m_hwnd, kSoonRefreshTimer, 150, nullptr);
                if (lp == 2) MessageBoxW(m_hwnd, ToolText(L"This app could not be minimized to the tray. Its windows have been kept visible.",
                    L"此应用暂时无法缩小到托盘，窗口已保持可见。"), L"YDesk", MB_OK | MB_ICONINFORMATION);
                return 0;
            case WM_CLOSE: PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto self = static_cast<Dock*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto self = reinterpret_cast<Dock*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->m_target) return DefWindowProcW(hwnd, msg, wp, lp);
        return Guarded(L"Dock", hwnd, msg, wp, lp, [&] { return self->Proc(msg, wp, lp); });
    }

    static inline Dock* s_instance = nullptr;
    Gpu const& m_gpu;
    WallpaperSource* m_wallpaper = nullptr;
    HWND m_hwnd = nullptr;
    float m_scale = 1;
    DockMetrics m_metrics;
    RECT m_windowRect{};
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr};
    wuc::ContainerVisual m_items{nullptr};
    std::unique_ptr<BehindWindows> m_behind;
    std::unique_ptr<LiquidGlass> m_glass;
    std::unique_ptr<LiquidGlass> m_labelGlass;
    std::vector<AppEntry> m_pins, m_running;
    std::vector<std::wstring> m_runningOrder;
    std::vector<std::unique_ptr<Entry>> m_entries;
    struct { float x = 0, y = 0, width = 0, height = 0; } m_pill;
    Spring m_hover{};
    Spring m_compact{};
    bool m_launcherOpen = false, m_startOpen = false, m_exclusiveFullscreen = false, m_shrinkWhenMaximized = true;
    ShellNotificationProbe m_notificationProbe;
    Stage m_stage = Stage::Normal;
    LONG m_publishedDockTop = LONG_MIN, m_publishedStartAnchor = LONG_MIN;
    wuc::SpriteVisual m_startPanes[4]{nullptr, nullptr, nullptr, nullptr};
    std::unique_ptr<GlassMenu> m_menu;
    std::unique_ptr<WinKeyHook> m_winKeys;
    bool m_nativeStartOpen = false;
    Stage m_tracedStage = Stage::Normal;
    HWND m_tracedWindow = nullptr;
    float m_viewScale = 1, m_viewDrop = 0;
    D2D1_POINT_2F m_viewCenter{};
    Spring m_labelOpacity{};
    wuc::ContainerVisual m_label{nullptr};
    wuc::ShapeVisual m_labelBack{nullptr};
    wuc::SpriteVisual m_labelVeil{nullptr};
    wuc::CompositionColorBrush m_labelVeilBrush{nullptr};
    float m_labelShadow = 0.22f;
    float m_labelHalo = 0.22f;
    int m_windowsStartChecks = 0;  // looks left for Windows Start's window to show
    std::unique_ptr<TextFrost> m_labelFrost;
    wuc::CompositionRoundedRectangleGeometry m_labelVeilShape{nullptr};
    wuc::CompositionSpriteShape m_labelShape{nullptr};
    wuc::SpriteVisual m_labelText{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_labelGeometry{nullptr};
    Entry* m_labelEntry = nullptr;
    bool m_labelCustom = false;
    AppEntry m_afterStart;  // clicked while Start was open: shown once Start has closed
    bool m_afterStartPending = false;
    AppEntry m_activationApp;
    HWND m_activationTarget = nullptr, m_activationOrigin = nullptr;
    DWORD m_activationPid = 0, m_activationInput = 0;
    bool m_activationPending = false, m_activationTriedHandoff = false;
    ULONGLONG m_activationUntil = 0, m_activationAlternateAt = 0;
    std::vector<WindowIdentity> m_activationAlternates;
    std::map<std::wstring, ULONGLONG> m_launchPending;
    enum class LaunchResult { Pending, Failed, Opened, FirstWindowRequest };
    std::map<std::wstring, std::shared_ptr<std::atomic<LaunchResult>>> m_launchRequests;
    std::atomic_bool m_mouseHook{false}, m_mouseWanted{true};
    std::atomic<int> m_clickThrough{-1};
    std::thread m_mouseThread;
    std::atomic<DWORD> m_mouseThreadId{0};
    std::mutex m_zoneMutex;
    Zone m_zone;
    Press m_drag;
    float m_dragX = 0, m_dragY = 0;
    bool m_releasing = false;
    bool m_glassQueued = false;
    bool m_behindQueued = false;
    bool m_rebuildPending = false;
    bool m_pointerInside = false;
    float m_pointerX = 0;
    bool m_animating = true;
    bool m_hiddenForFullscreen = false;
    HWND m_lastForeground = nullptr;
    HWINEVENTHOOK m_eventHooks[6]{};
    DockWindowCycle m_windowCycle;
    WindowPlacementMemory m_placement;
    AppMaximizePreferences m_maximizePreferences;
    bool m_maximizedCover = false;
    static constexpr UINT_PTR kPlacementTimer = 27;
    static constexpr UINT_PTR kWinXChordTimer = 28;
    WORD m_pendingWinXChord = 0;
    // The right end (macOS): the Downloads stack, the Recycle Bin's state, minimized folders and documents.
    std::unique_ptr<DesktopStack> m_downloads;
    struct MinimizedFile {
        std::wstring name, icon;  // empty name: an app's window (it stays with its app)
    };
    std::map<HWND, MinimizedFile> m_fileOf;
    bool m_trashFull = false, m_binDirty = false;
    RecycleBinProbe m_binProbe;
    UINT m_shellHookMessage = 0;
    WindowMotionRouter m_motionRouter;
    TrayWindowManager m_trayWindows;
    bool m_motionRouterReady = false, m_motionTargetsDirty = true;
    JumpListRequest m_jumpRequest;
    std::wstring m_jumpEntryKey;
    HWND m_jumpForeground = nullptr;
    ULONGLONG m_jumpStarted = 0;
    UINT m_pollInterval = 33;
    ULONGLONG m_lastBackgroundPoll = 0;
    UINT m_appBarMessage = RegisterWindowMessageW(L"YDeskAppBar");
    bool m_appBar = false, m_externalAppBar = false;
    Stage m_startStage = Stage::Normal;
    RECT m_appBarRect{};
    std::thread m_worker;
    HANDLE m_workerWake = nullptr;
    std::atomic<bool> m_workerStop{false};
    Clock::time_point m_last{};
};

}  // namespace ydesk
