// YDesk's own status bar (plan 2026-11-06, P2): a real top bar of its own,
// not the Windows taskbar restyled. A strip across the top of the dock's
// screen, registered as an app bar (Windows keeps maximized windows below
// it), holding two small islands of the same clear glass as the dock:
//  - left: the YDesk menu (Apps, Desktop, Task Manager, glass look, quit:
//    back to the plain Windows desktop) and the name of the app in front;
//  - right: what is playing, the input language / IME mode, network,
//    volume (the wheel anywhere on this island sets it), battery and the
//    date and time.
// Network, volume and battery open YDesk's control centre, the media its Now
// Playing page, the clock YDesk's calendar and notifications, the input a
// menu of the input languages (status_panels.h). Everything between the islands
// is empty: the wallpaper shows. [statusbar] enabled=0 turns it off (the
// old menu-bar overlay of the Windows taskbar returns), reserve=0 lets it
// float over windows instead of reserving its strip.
#pragma once

#include "adaptive_material.h"
#include "desktop_stack.h"
#include "elastic_motion.h"
#include "glass_menu.h"
#include "liquid_glass.h"
#include "native_panel_skin.h"
#include "status_panels.h"
#include "voice_typing.h"
#include "input_switcher.h"
#include "toolkit_glass.h"
#include "status_services.h"
#include "status_bar_layout.h"
#include "status_icons.h"
#include "system_controls.h"
#include "tray_bridge.h"
#include "strings.h"
#include "strip_reserver.h"
#include "drag_ghost.h"
#include "tray_menu_mirror.h"
#include "productivity_tools.h"

#include <shellapi.h>
#include <windowsx.h>

#include <functional>
#include <filesystem>
#include <memory>
#include <vector>

namespace ydesk {

inline bool StatusBarEnabled() { return GetPrivateProfileIntW(L"statusbar", L"enabled", 1, SettingsPath().c_str()) != 0; }
// Which panels the bar's buttons open: Windows' own (default; their functions are Windows', their
// look is restyled separately) or YDesk's re-made ones ([statusbar] panels=ydesk).
inline bool YDeskPanels() {
    wchar_t value[16]{};
    GetPrivateProfileStringW(L"statusbar", L"panels", L"windows", value, 16, SettingsPath().c_str());
    return _wcsicmp(value, L"ydesk") == 0;
}

// Win+Space as if pressed (Windows switches the input language of the window in front, with its own
// switcher). Injected: YDesk's hook lets injected keys pass; nothing is held if it is refused.
inline void PressWinSpace() {
    INPUT keys[4]{};
    for (auto& k : keys) k.type = INPUT_KEYBOARD;
    keys[0].ki.wVk = keys[3].ki.wVk = VK_LWIN;
    keys[1].ki.wVk = keys[2].ki.wVk = VK_SPACE;
    keys[2].ki.dwFlags = keys[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, keys, sizeof(INPUT));
}

inline bool StatusBarReserves() { return GetPrivateProfileIntW(L"statusbar", L"reserve", 1, SettingsPath().c_str()) != 0; }

class StatusBar {
public:
    static constexpr wchar_t kClassName[] = L"YDeskStatusBar";
    std::function<void()> onApps;  // the Apps launcher
    std::function<void()> onSettings;
    std::function<void()> onPreparePanel;
    std::function<void(std::vector<TrayIcon> const&)> onTrayIcons;
    std::function<bool(TrayIcon const&)> onTrayActivate;
    // Snapshots share ownership of the tray pictures while consumers use them.
    std::vector<TrayIcon> TrayIcons() const { return m_visualsDirty ? ReadTrayIcons() : m_trayIcons; }

    StatusBar(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance, bool fullscreen = false) : m_gpu(gpu) {
        m_fullscreen = fullscreen;
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &StatusBar::StaticProc;
        wc.style = CS_DBLCLKS;  // (tray icons: apps open on a double click)
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kClassName, L"YDesk Status Bar",
                                 WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
        DWORD corner = 1;
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        m_scale = GetDpiForWindow(m_hwnd) / 96.0f;
        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)));
        m_root = c.CreateContainerVisual();
        m_target.Root(m_root);
        // The dock's clear glass, as one thin strip across the top (user, 2026-11-06: "最上方的状态栏做成
        // 一整条细玻璃", and more refraction). Below the frosted threshold (2.0) now: at 2.5 it took the
        // frosted path, which all but hid its lens; its words keep their halo (Text).
        // YDesk's material (user, 2026-11-29): 清澈 is this strip's own clear jelly, 立体 the panel glass.
        LiquidStyle style = VolumetricJelly() ? ReadablePanelStyle(0.5f) : LiquidStyle{};
        // One plain rectangle from the left edge to the right (user, 2026-11-07 10:20: "直接做成一长条玻璃，
        // 两边不要圆角了，就直接覆盖从左到右所有部分的矩形玻璃"): no rounded ends.
        style.radius = 0.5f;
        style.lens = 1.4f;
        style.shadowBlur = 6;
        style.shadowOffset = 2;
        style.shadowOpacity = 0.10f;
        style.blur = 1.2f;
        m_behind = std::make_unique<BehindWindows>(gpu);
        m_barGlass = std::make_unique<LiquidGlass>(gpu, wallpaper, m_behind.get(), style, m_scale);
        m_root.Children().InsertAtTop(m_barGlass->Visual());
        // macOS 26 (user, 2026-11-29, with reference screenshots: "菜单栏的背景被果断删除掉"): no strip behind the bar; its symbols and
        // words stand on the desktop with their halo. The strip's glass stays made (its layout feeds the tray positions) but is not shown.
        m_barGlass->Visual().IsVisible(false);
        // The same fill as Start's tiles, sized to the status-bar item's bounds.
        m_hover = c.CreateShapeVisual();
        m_hoverShape = c.CreateRoundedRectangleGeometry();
        m_hoverInk = c.CreateSpriteShape(m_hoverShape);
        m_hoverInk.FillBrush(SelectionHighlight(c));
        m_hover.Shapes().Append(m_hoverInk);
        m_hover.Opacity(0);
        {
            auto ease = c.CreateCubicBezierEasingFunction({0.22f, 1.0f}, {0.36f, 1.0f});
            auto fade = c.CreateScalarKeyFrameAnimation();
            fade.InsertExpressionKeyFrame(1.0f, L"this.FinalValue", ease);
            fade.Duration(std::chrono::milliseconds(115));
            fade.Target(L"Opacity");
            auto motion = c.CreateImplicitAnimationCollection();
            motion.Insert(L"Opacity", fade);
            m_hover.ImplicitAnimations(motion);
        }
        m_root.Children().InsertAtTop(m_hover);
        m_content = c.CreateContainerVisual();
        m_root.Children().InsertAtTop(m_content);
        m_dropMarker = c.CreateSpriteVisual();
        m_dropMarker.Brush(c.CreateColorBrush(Argb(0xF7FFFFFF)));
        m_dropShape = c.CreateRoundedRectangleGeometry();
        m_dropMarker.Clip(c.CreateGeometricClip(m_dropShape));
        m_dropMarker.IsVisible(false);
        m_root.Children().InsertAtTop(m_dropMarker);
        m_menu = std::make_unique<GlassMenu>(gpu, wallpaper, instance);
        m_ghost = std::make_unique<DragGhost>(instance);
        m_mirror = std::make_unique<TrayMenuMirror>();
        m_trayMenu = std::make_unique<GlassMenu>(gpu, wallpaper, instance);  // (an icon's menu over the open grid)
        LoadPins();
        m_layoutPath = (std::filesystem::path(SettingsPath()).parent_path() / L"statusbar-layout.ini").wstring();
        wchar_t savedOrder[512]{};
        GetPrivateProfileStringW(L"layout", L"order", L"", savedOrder, ARRAYSIZE(savedOrder), m_layoutPath.c_str());
        m_itemLayout = StatusBarLayout(savedOrder);
        m_layoutLocked = GetPrivateProfileIntW(L"layout", L"locked", 1, m_layoutPath.c_str()) != 0;
        m_enabled = ReadWidgets();
        m_desktop = std::make_unique<DesktopStack>(gpu, wallpaper, instance);
        if (!SafeModeActive()) {
            m_desktop->EnableDesktopDrop();
            auto drop = winrt::make_self<DesktopFileDrop>(m_hwnd,
                [this](POINT at) { return DesktopDropItem(at) >= 0; },
                [this](POINT at, bool over) {
                    m_hot = over ? DesktopDropItem(at) : -1;
                    UpdateHover();
                },
                [this] { PostMessageW(m_hwnd, kDesktopDropMessage, 0, 0); });
            if (SUCCEEDED(RegisterDragDrop(m_hwnd, drop.get()))) m_desktopDrop = std::move(drop);
        }
        wallpaper.Listen([this] { Queue(); });
        m_behind->onChange = [this] { Queue(); };
        s_bar = this;
        m_front = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &StatusBar::Front, 0, 0, WINEVENT_OUTOFCONTEXT);
        m_services = std::make_unique<StatusServices>(m_hwnd, kStatusMessage);
        m_controls = std::make_unique<SystemControls>(m_hwnd, kStatusMessage);
        m_centre = std::make_unique<ControlCentre>(gpu, wallpaper, instance, *m_services, *m_controls);
        m_calendar = std::make_unique<CalendarCentre>(gpu, wallpaper, instance, *m_services, *m_controls);
        m_clipboard = std::make_unique<ClipboardCentre>(gpu, wallpaper, instance, *m_controls);
        m_voice = std::make_unique<VoiceTyping>(gpu, wallpaper, instance);
        m_input = std::make_unique<InputSwitcher>(gpu, wallpaper, instance);
        m_toolkit = std::make_unique<ToolkitGlass>(gpu, wallpaper, instance);
        if (TrayBridgeEnabled()) {
            m_tray = std::make_unique<TrayBridge>(m_hwnd, kTrayMessage);
            if (!m_pins.empty()) SetTimer(m_hwnd, kTrayRestoreTimer, 2200, nullptr);
        }
        m_services->ForegroundChanged(GetForegroundWindow());
        SetTimer(m_hwnd, kSecondTimer, 1000, nullptr);  // the clock (redraws only when the minute changes) and the IME mode
        SetTimer(m_hwnd, kBatteryTimer, 60000, nullptr);
        if (StatusBarReserves()) {
            m_strip = std::make_unique<StripHelper>();  // (strip_reserver.h: `ydesk.exe --strip`)
            m_appbar = m_strip->Started();
        }
        FollowGlassMode();
        Rebuild(Refresh::Force);  // establish popup anchors even when starting under a full-screen app
        m_services->RefreshPerformance(WantedPerformance());
        Place();
        Log(L"Status bar: shown (%ls)", m_appbar ? L"reserving its strip" : L"floating");
    }

    ~StatusBar() {
        if (m_desktopDrop) RevokeDragDrop(m_hwnd);
        if (m_front) UnhookWinEvent(m_front);
        s_bar = nullptr;
        m_tray.reset();
        m_clipboard.reset();
        m_voice.reset();
        m_input.reset();
        m_toolkit.reset();
        m_centre.reset();
        m_calendar.reset();
        m_controls.reset();
        m_services.reset();
        m_strip.reset();
        DestroyWindow(m_hwnd);
    }

    HWND Hwnd() const { return m_hwnd; }
    void RefreshDesktopFiles() { m_desktop->RefreshFiles(); }
    std::function<void()> onDesktopTick;

    void RefreshWidgets() {
        auto enabled = ReadWidgets();
        if (m_enabled == enabled) return;
        m_enabled = enabled;
        m_services->RefreshPerformance(WantedPerformance());
        Rebuild();
    }

    // YDesk's own panels (with [statusbar] panels=ydesk, and `--show-panel`); by default the bar
    // opens Windows' own, and Win+A/N/Space/V are Windows' (win_key_routing.h).
    void OpenControlCentre() {
        m_calendar->Dismiss();
        m_centre->Toggle(PanelAnchor(), ControlCentre::kControls);
    }
    void OpenCalendar() {
        m_centre->Dismiss();
        m_calendar->Toggle(PanelAnchor());
    }
    // Win+B: the tray grid under the ▾; Win+B again closes it (user 11:15). Win+V: the clipboard.
    void OpenTray() {
        if (m_menu->GridOpen()) return m_menu->Close();
        if (m_visualsDirty || BarHidden() || m_trayRefreshPending) Rebuild(Refresh::Force);
        int at = -1;
        for (size_t i = 0; i < m_items.size(); i++)
            if (m_items[i].kind == Kind::TrayMore) at = static_cast<int>(i);
        ShowTrayMenu(at, true);
    }
    void OpenClipboard() {
        if (ProductivityEnabled()) { LaunchProductivityTool(L"advanced-paste"); return; }
        m_centre->Dismiss();
        m_calendar->Dismiss();
        m_clipboard->Toggle(PanelAnchor());
    }
    // Win+Space in YDesk's glass, laid out as Windows' own switcher (input_switcher.h): the list opens under the input
    // indicator with the next input method in hand; each further Space (with Shift: back) moves along it; letting go of
    // Windows chooses it; Esc leaves it as it was.
    void WinSpace(bool back) {
        if (!m_input) return;
        m_centre->Dismiss();
        m_calendar->Dismiss();
        m_clipboard->Dismiss();
        POINT at{m_window.right - static_cast<LONG>(Px(8)), m_window.bottom + static_cast<LONG>(Px(8))};
        if (auto anchor = GetPropW(m_hwnd, L"YDesk.InputAnchorRight")) at.x = static_cast<LONG>(reinterpret_cast<INT_PTR>(anchor));  // (the same place the native one is put)
        m_input->Step(at, back);
        if (m_input->Visible() && !m_spaceActive) { m_spaceActive = true; SetTimer(m_hwnd, kSpaceTimer, 25, nullptr); }
    }
    // Win+H: voice typing in the YDesk glass, under the bar; it does not take the keyboard.
    void OpenVoice() {
        m_centre->Dismiss();
        m_calendar->Dismiss();
        m_clipboard->Dismiss();
        m_voice->Toggle();
    }
    void OpenInputMenu() {
        for (size_t i = 0; i < m_items.size(); i++)
            if (m_items[i].kind == Kind::Input) ShowInputMenu(static_cast<int>(i), true);
    }

    void SetLauncherOpen(bool open) {
        if (open == m_launcherOpen) return;
        m_launcherOpen = open;
        UpdateVisibility();
    }

    // Hidden with the dock while a full-screen app is in front.
    void SetFullscreen(bool fullscreen) {
        if (fullscreen == m_fullscreen) return;
        m_fullscreen = fullscreen;
        UpdateVisibility();
    }
    void UpdateVisibility() {
        bool hidden = BarHidden();
        if (!hidden && (m_visualsDirty || m_trayRefreshPending)) Rebuild(Refresh::Force);
        if (hidden && m_menu->GridOpen()) m_menu->Close();
        m_behind->SetSuspended(hidden);
        ShowWindow(m_hwnd, hidden ? SW_HIDE : SW_SHOWNOACTIVATE);
        if (!hidden) Settle(0);
    }
    // After a full-screen app or a display change: placed, sampled and drawn again at once and twice more as the desktop
    // comes back (a remnant of the bar's old picture stayed on screen otherwise).
    void Settle(int step) {
        KillTimer(m_hwnd, kSettleTimer);
        if (m_fullscreen || m_launcherOpen) return;
        m_settleStep = step;
        Place();
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        if (m_barGlass->Visual().IsVisible()) m_behind->Update(m_hwnd, m_window);
        Redraw();
        static constexpr UINT delays[] = {200, 700, 1800};
        if (step < 3) SetTimer(m_hwnd, kSettleTimer, delays[step], nullptr);
    }

private:
public:
    void StepVolume(int steps) { if (m_services) m_services->StepVolume(steps); }
    // `ydesk.exe --show-panel controls|wifi|media|calendar|none` (development checks): opens one of the panels.
    static constexpr UINT kShowPanelMessage = WM_APP + 44;
    static constexpr UINT kStripNoticeMessage = WM_APP + 41;  // (= kAppBarMessage: the strip helper passes Windows' notices on)

private:
    static constexpr UINT kStatusMessage = WM_APP + 40, kAppBarMessage = WM_APP + 41, kRedrawMessage = WM_APP + 42, kFrontMessage = WM_APP + 43;
    static constexpr UINT kTrayMessage = WM_APP + 45;
    static constexpr UINT kToolsMessage = WM_APP + 46;
    static constexpr UINT kDesktopDropMessage = WM_APP + 47;
    static constexpr UINT kOpenToolkitMessage = WM_APP + 48;
    POINT m_toolsAnchor{};
    HWND m_toolsTarget{};
    static constexpr UINT_PTR kSecondTimer = 1, kBatteryTimer = 2, kRedrawTimer = 3, kTrayTimer = 4, kSpaceTimer = 5, kSettleTimer = 6;
    static constexpr UINT_PTR kTrayRestoreTimer = 7, kOpenTimer = 8;
    bool m_spaceActive = false, m_trayRefreshPending = false;
    // DIP. Each item has the same padding around its visible content and the same gap between plates.
    static constexpr float kBarH = 28, kPlateTop = 3, kPlateH = 22, kSide = 8, kItemPad = 8, kMinPad = 3.5f,
                           kItemGap = 6, kClockGap = 2, kText = 13.0f;
    static constexpr auto kMetricWeight = DWRITE_FONT_WEIGHT_MEDIUM;

    // Additional visuals use the existing tray and clock layout entries.
    enum class Kind {
        App, TaskManager, Folder, Tray, Media, Input, Network, Volume, Battery, Cpu, Memory, Upload, Download, Clock,
        TrayMore, Date, Weekday
    };
    static_assert(static_cast<int>(Kind::TrayMore) == static_cast<int>(BarWidget::Count));
    static BarWidget Widget(Kind kind) {
        if (kind == Kind::TrayMore) return BarWidget::Tray;
        if (kind == Kind::Date || kind == Kind::Weekday) return BarWidget::Clock;
        return static_cast<BarWidget>(kind);
    }
    void PreparePanel(int index) {
        if (index < 0 || !onPreparePanel) return;
        auto kind = m_items[index].kind;
        if (IsQuickSettings(kind) || kind == Kind::Media || kind == Kind::Clock || kind == Kind::Date || kind == Kind::Weekday)
            onPreparePanel();
    }
    static bool IsQuickSettings(Kind kind) { return kind == Kind::Network || kind == Kind::Volume || kind == Kind::Battery; }
    std::wstring m_loggedGaps;
    struct Item {
        Kind kind;
        int tray = -1;  // Tray: which of m_trayIcons
        wuc::SpriteVisual glyph{nullptr}, label{nullptr};
        float spacing = 0;    // between glyph and label, px
        bool labelFirst = false;  // the battery percentage precedes its icon
        D2D1_RECT_F box{};    // its plate, window px
        float hitLeft = 0, hitRight = 0;  // where it takes the pointer: its plate and half the gaps; the outer ends reach the screen edges
        float inkLeft = 0, inkScale = 1;
        bool shown = true;
        BarLane lane = BarLane::Right;
        std::wstring metric;
    };

    float Px(float d) const { return d * m_scale; }

    using WidgetSwitches = std::array<bool, std::size(kBarWidgets)>;
    static WidgetSwitches ReadWidgets() {
        WidgetSwitches enabled{};
        auto path = SettingsPath();
        for (size_t i = 0; i < enabled.size(); ++i)
            enabled[i] = GetPrivateProfileIntW(L"statusbar", kBarWidgets[i].key, kBarWidgets[i].enabled, path.c_str()) != 0;
        return enabled;
    }
    bool Enabled(BarWidget widget) const { return m_enabled[static_cast<size_t>(widget)]; }
    unsigned WantedPerformance() const {
        unsigned wanted = 0;
        if (Enabled(BarWidget::Cpu)) wanted |= MonitorCpu;
        if (Enabled(BarWidget::Memory)) wanted |= MonitorMemory;
        if (Enabled(BarWidget::Upload) || Enabled(BarWidget::Download)) wanted |= MonitorNetwork;
        return wanted;
    }

    // A tray icon (HICON) as a surface, px square (icons without alpha become opaque where drawn).
    wuc::CompositionDrawingSurface IconSurface(HICON icon, int px) const {
        if (!icon || px <= 0) return nullptr;
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), px, -px, 1, 32, BI_RGB};
        void* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bitmap || !bits) {
            DeleteDC(dc);
            return nullptr;
        }
        HGDIOBJ old = SelectObject(dc, bitmap);
        DrawIconEx(dc, 0, 0, icon, px, px, 0, nullptr, DI_NORMAL);
        SelectObject(dc, old);
        DeleteDC(dc);
        auto* p = static_cast<uint32_t*>(bits);
        bool alpha = false;
        for (int i = 0; i < px * px && !alpha; i++) alpha = (p[i] >> 24) != 0;
        if (!alpha)
            for (int i = 0; i < px * px; i++)
                if (p[i] & 0xFFFFFF) p[i] |= 0xFF000000;
        int left = px, right = 0;
        for (int y = 0; y < px; ++y) {
            for (int x = 0; x < px; ++x) {
                if ((p[y * px + x] >> 24) == 0) continue;
                left = std::min(left, x);
                right = std::max(right, x + 1);
            }
        }
        auto surface = m_gpu.SurfaceFromBitmap(bitmap, px);
        if (right > left) Gpu::MarkInk(surface, static_cast<float>(left), 0, static_cast<float>(right - left), static_cast<float>(px));
        DeleteObject(bitmap);
        return surface;
    }

    // An icon's name for the grid: its tip's first line; an app that gives none (some Electron apps:
    // user 12:25 "antigravity或者claude等等没有显示名称") by its program's own description, else its file name.
    static std::wstring TrayName(TrayIcon const& t) {
        std::wstring tip = t.tip.substr(0, t.tip.find_first_of(L"\r\n"));
        while (!tip.empty() && tip.back() == L' ') tip.pop_back();
        if (!tip.empty()) return t.tip;
        DWORD pid = 0;
        GetWindowThreadProcessId(t.hwnd, &pid);
        std::wstring exe;
        if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            wchar_t buf[MAX_PATH]{};
            DWORD n = MAX_PATH;
            if (QueryFullProcessImageNameW(h, 0, buf, &n)) exe.assign(buf, n);
            CloseHandle(h);
        }
        if (exe.empty()) return L"";
        DWORD ignored = 0, size = GetFileVersionInfoSizeW(exe.c_str(), &ignored);
        if (size) {
            std::vector<BYTE> data(size);
            if (GetFileVersionInfoW(exe.c_str(), 0, size, data.data())) {
                struct Lang { WORD language, codepage; }* langs = nullptr;
                UINT bytes = 0;
                if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&langs), &bytes) && bytes >= sizeof(Lang)) {
                    for (wchar_t const* field : {L"FileDescription", L"ProductName"}) {
                        wchar_t key[96];
                        swprintf(key, 96, L"\\StringFileInfo\\%04x%04x\\%ls", langs[0].language, langs[0].codepage, field);
                        wchar_t* value = nullptr;
                        UINT len = 0;
                        if (VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&value), &len) && value && len > 1 && value[0]) return value;
                    }
                }
            }
        }
        auto slash = exe.find_last_of(L"\\/");
        std::wstring file = slash == std::wstring::npos ? exe : exe.substr(slash + 1);
        if (auto dot = file.rfind(L'.'); dot != std::wstring::npos) file.resize(dot);
        return file;
    }

    // The tray icons not kept in the bar, in Windows' tray form: a grid of icons under the bar, each
    // one's name on glass on hover (user 2026-11-07: Win+B "要还原成原来的托盘形式，只是样式改成ydesk").
    // Click: the icon's click. Right click / Shift+F10 / Menu key: its own menu, or keep it in the bar.
    // Dragged onto the bar: kept there.
    void ShowTrayMenu(int i, bool keyboard) {
        auto snapshot = std::make_shared<const std::vector<TrayIcon>>(m_trayIcons);
        std::vector<MenuItem> items;
        int px = static_cast<int>(std::lround(Px(20)));
        for (size_t t = 0; t < snapshot->size(); t++) {
            auto const& icon = (*snapshot)[t];
            if (Pinned(icon)) continue;
            std::wstring tip = TrayName(icon);
            for (auto& ch : tip)
                if (ch == L'\r') ch = L' ';
            items.push_back(MenuItem::Icon(IconSurface(icon.Icon(), px), tip, static_cast<int>(t) + 1));
        }
        if (items.empty()) return;
        POINT at = i >= 0 ? CentreOf(i) : PanelAnchor();
        at.y = m_window.bottom + static_cast<LONG>(std::lround(Px(4)));
        m_menu->ShowGrid(std::move(items), 5, at, [this, at, snapshot](int id) {
            if (id >= 1 && id <= static_cast<int>(snapshot->size())) ActivateTrayIcon((*snapshot)[id - 1], at, false);
        }, keyboard, true);
        m_menu->OnContext([this, snapshot](int id, POINT anchor) {
            if (id >= 1 && id <= static_cast<int>(snapshot->size())) ShowTrayItemMenu((*snapshot)[id - 1], anchor);
        });
        m_menu->OnClosed([this] { SetTrayExpanded(false); m_trayMenu->Close(); m_mirror->Cancel(); });
        SetTrayExpanded(true);
        m_menu->OnDrag([this, snapshot](int id, int phase, POINT pt) {
            if (id < 1 || id > static_cast<int>(snapshot->size())) return m_ghost->Hide();
            auto const& icon = (*snapshot)[id - 1];
            if (phase == GlassMenu::kDragStart) m_ghost->Show(icon.Icon(), static_cast<int>(std::lround(Px(24))), pt);
            else if (phase == GlassMenu::kDragMove) m_ghost->Move(pt);
            else {
                m_ghost->Hide();
                if (phase == GlassMenu::kDragDrop && OverBar(pt)) SetPinned(icon, true);
            }
        });
    }
    // A tray icon's right click, as in Windows' tray but on YDesk's glass: the app's own menu, item for
    // item (tray_menu_mirror.h), then keeping it in the bar or not (user 11:45: "右键应用可以像原生托盘
    // 一样直接在托盘界面显示应用的右键菜单和固定选项，并且都直接ydesk化"). An app that draws its own menu
    // keeps showing it (dragging keeps such an icon in the bar).
    void ActivateTrayIcon(TrayIcon const& icon, POINT at, bool twice) {
        if (!onTrayActivate || !onTrayActivate(icon)) TrayBridge::Click(icon, false, twice, at);
    }
    void ShowTrayItemMenu(TrayIcon icon, POINT at) {
        if (!IsWindow(icon.hwnd)) return;
        m_trayMenu->Close();
        bool overGrid = m_menu->GridOpen();
        DWORD provider = 0; GetWindowThreadProcessId(icon.hwnd, &provider);
        if (overGrid) m_menu->KeepGridForContext(m_trayMenu->Hwnd(), provider);
        m_mirror->Read(icon, at, [this, icon, at, overGrid](TrayMenuMirror::Result result, std::vector<MirroredItem> mirrored, bool contextMessage) {
            if (overGrid && !m_menu->GridOpen()) return;
            if (m_menu->GridOpen()) m_menu->KeepGridForContext(m_trayMenu->Hwnd(), m_mirror->ProviderPid());
            if (result == TrayMenuMirror::Result::Native) {
                // Custom app menus keep their own commands. Their activation
                // and dismissal must not dismiss the parent tray grid.
                m_menu->ResumeContextWatch();
                return;
            }
            std::vector<MenuItem> items;
            std::vector<std::vector<int>> paths;
            auto command = [&](MirroredItem const& m, std::vector<int> path) {
                auto item = MenuItem::Command(m.text, 100 + static_cast<int>(paths.size()), m.checked, m.enabled);
                item.detail = m.shortcut;
                items.push_back(std::move(item));
                paths.push_back(std::move(path));
            };
            std::function<void(std::vector<MirroredItem> const&, std::vector<int>, std::wstring, bool)> append;
            append = [&](std::vector<MirroredItem> const& level, std::vector<int> prefix, std::wstring heading, bool enabled) {
                for (auto const& m : level) {
                    if (m.separator) {
                        if (!items.empty() && items.back().kind != MenuItem::Kind::Separator) items.push_back(MenuItem::Separator());
                        continue;
                    }
                    auto path = prefix; path.push_back(m.index);
                    if (m.children.empty()) {
                        auto leaf = m; leaf.enabled = enabled && m.enabled;
                        command(leaf, std::move(path));
                    } else {
                        auto title = heading.empty() ? m.text : heading + L" › " + m.text;
                        if (!items.empty() && items.back().kind != MenuItem::Kind::Separator) items.push_back(MenuItem::Separator());
                        items.push_back(MenuItem::Header(title));
                        append(m.children, std::move(path), title, enabled && m.enabled);
                    }
                }
            };
            append(mirrored, {}, {}, true);
            if (!items.empty() && items.back().kind != MenuItem::Kind::Separator) items.push_back(MenuItem::Separator());
            bool pinned = Pinned(icon);
            items.push_back(MenuItem::Command(pinned ? Ps().trayUnpin : Ps().trayPin, 1));
            // Over the grid when it is open (the grid stays, as Windows' tray: user 12:25 "右键之后win+b的
            // 托盘图标不要消失，右键菜单就显示在win+b上面"); otherwise on its own.
            auto& menu = overGrid ? *m_trayMenu : *m_menu;
            if (overGrid) m_menu->Refocus();
            menu.ShowAbove(std::move(items), at, [this, icon, at, pinned, paths, contextMessage](int id) {
                if (id == 1) SetPinned(icon, !pinned);
                else if (id >= 100 && id - 100 < static_cast<int>(paths.size())) m_mirror->Choose(icon, at, paths[id - 100], contextMessage);
            }, false, true, true);
            if (overGrid)
                menu.OnClosed([this] {
                    POINT p{};
                    GetCursorPos(&p);
                    if (m_trayMenu->DismissedByOutsideClick() && !m_menu->ContextContains(p)) m_menu->Close(true);
                    else m_menu->ResumeContextWatch();
                });
        });
    }

    // Which tray icons are kept in the bar: settings.ini [statusbar] pins, "key|key|...", in the order
    // kept. A key outlives the app's run: the icon's GUID, else its program's file name and icon id.
    static std::wstring PinKey(TrayIcon const& t) {
        if (t.hasGuid) {
            wchar_t g[64]{};
            StringFromGUID2(t.guid, g, 64);
            return std::wstring(L"g") + g;
        }
        if (t.executable.empty()) return {};
        return t.executable + L":" + std::to_wstring(t.uid);
    }
    auto FindPin(TrayIcon const& t, std::vector<TrayIcon> const& icons) const {
        auto key = PinKey(t);
        auto pin = key.empty() ? m_pins.end() : std::find(m_pins.begin(), m_pins.end(), key);
        if (pin != m_pins.end() || t.executable.empty()) return pin;
        // Older pins used the tray ID, which an app can change after logon.
        // Retain its slot when one unambiguous registration from that app returns.
        auto prefix = t.executable + L":";
        auto sameAppPin = [&](auto const& name) { return name.starts_with(prefix); };
        if (std::count_if(m_pins.begin(), m_pins.end(), sameAppPin) != 1 ||
            std::count_if(icons.begin(), icons.end(), [&](auto const& icon) {
                return icon.executable == t.executable;
            }) != 1) return m_pins.end();
        return std::find_if(m_pins.begin(), m_pins.end(), sameAppPin);
    }
    auto FindPin(TrayIcon const& t) const { return FindPin(t, m_trayIcons); }
    bool Pinned(TrayIcon const& t) const { return FindPin(t) != m_pins.end(); }
    void LoadPins() {
        wchar_t buf[8192]{};
        GetPrivateProfileStringW(L"statusbar", L"pins", L"", buf, 8192, SettingsPath().c_str());
        m_pins.clear();
        std::wstring all = buf;
        for (size_t at = 0; at < all.size();) {
            size_t bar = all.find(L'|', at);
            if (bar == std::wstring::npos) bar = all.size();
            if (bar > at) m_pins.push_back(all.substr(at, bar - at));
            at = bar + 1;
        }
    }
    void SetPinned(TrayIcon const& t, bool keep) {
        auto key = PinKey(t);
        auto it = FindPin(t);
        auto next = m_pins;
        if (keep && it == m_pins.end() && !key.empty()) next.push_back(key);
        if (!keep && it != m_pins.end()) next.erase(next.begin() + (it - m_pins.begin()));
        if (next == m_pins) return;
        std::wstring all;
        for (auto const& k : next) all += (all.empty() ? L"" : L"|") + k;
        if (!WritePrivateProfileStringW(L"statusbar", L"pins", all.c_str(), SettingsPath().c_str())) return;
        m_pins = std::move(next);
        Log(L"Status bar: %ls kept in the bar (%zu kept)", keep ? L"icon" : L"icon no longer", m_pins.size());
        Rebuild();
        Redraw();
    }
    wuc::SpriteVisual TrayChevron() {
        if (!m_trayChevron) {
            auto const& c = m_gpu.Compositor();
            m_trayChevron = Icon({BarIcon::More});
            auto size = m_trayChevron.Size();
            m_trayChevron.CenterPoint({size.x / 2, size.y / 2, 0});
            m_trayChevron.RotationAngleInDegrees(m_menu->GridOpen() ? 180.0f : 0.0f);
            if (!m_trayChevronMotion) {
                auto angle = c.CreateScalarKeyFrameAnimation();
                auto ease = c.CreateCubicBezierEasingFunction({0.22f, 0.0f}, {0.22f, 1.0f});
                angle.InsertExpressionKeyFrame(1.0f, L"this.FinalValue", ease);
                angle.Duration(std::chrono::milliseconds(180));
                angle.Target(L"RotationAngleInDegrees");
                m_trayChevronMotion = c.CreateImplicitAnimationCollection();
                m_trayChevronMotion.Insert(L"RotationAngleInDegrees", angle);
            }
        }
        return m_trayChevron;
    }

    void SetTrayExpanded(bool expanded) {
        if (!m_trayChevron) return;
        if (AnimationsEnabled()) m_trayChevron.ImplicitAnimations(m_trayChevronMotion);
        else {
            m_trayChevron.ImplicitAnimations(nullptr);
            m_trayChevron.StopAnimation(L"RotationAngleInDegrees");
        }
        m_trayChevron.RotationAngleInDegrees(expanded ? 180.0f : 0.0f);
    }

    // A drop on the bar (a little slack below it).
    bool OverBar(POINT pt) const {
        return pt.x >= m_window.left && pt.x < m_window.right && pt.y >= m_window.top && pt.y < m_window.bottom + static_cast<LONG>(Px(10));
    }

    POINT CentreOf(int i) const {
        auto const& b = m_items[i].box;
        return {m_window.left + static_cast<LONG>((b.left + b.right) / 2), m_window.top + static_cast<LONG>((b.top + b.bottom) / 2)};
    }

    void SetText(wuc::SpriteVisual const& visual, std::wstring const& text, float size, DWRITE_FONT_WEIGHT weight, wchar_t const* family, float alpha = 0.96f) {
        auto const& c = m_gpu.Compositor();
        if (text.empty()) return;
        auto t = m_gpu.MakeText(text, Px(size), D2D1::ColorF(1, 1, 1, alpha), weight, family, 0, 0, true);
        if (t.surface) {
            visual.Brush(c.CreateSurfaceBrush(t.surface));
            visual.Size({t.width, t.height});
            SetTextHalo(visual, 0.55f, Px(5));  // (no strip behind: a little more halo)
        }
    }
    static constexpr wchar_t kFace[] = L"Segoe UI Variable Text";
    wuc::SpriteVisual Text(std::wstring const& text, float size, DWRITE_FONT_WEIGHT weight, wchar_t const* family = kFace, float alpha = 0.96f) {
        auto visual = m_gpu.Compositor().CreateSpriteVisual();
        SetText(visual, text, size, weight, family, alpha);
        return visual;
    }
    // One of the bar's drawn icons (status_icons.h), with the words' halo.
    wuc::SpriteVisual Icon(BarIconState const& state) {
        auto const& c = m_gpu.Compositor();
        auto box = BarIconBox(state.icon);
        float inkL = 0, inkR = 0;
        int w = static_cast<int>(std::ceil(Px(box.width))), h = static_cast<int>(std::ceil(Px(box.height)));
        auto surface = m_gpu.NewSurface(w, h);
        m_gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
            BarIconPainter painter(dc, m_scale, Gpu::InkColour(D2D1::ColorF(1, 1, 1, 0.96f)));
            painter.Paint(state);
            inkL = Px(painter.InkLeft());
            inkR = Px(painter.InkRight());
        });
        inkR = std::min(inkR, box.width * m_scale);
        Gpu::MarkInk(surface, inkL, 0, std::max(1.0f, inkR - inkL), box.height * m_scale);
        auto visual = c.CreateSpriteVisual();
        visual.Brush(c.CreateSurfaceBrush(surface));
        visual.Size({static_cast<float>(w), static_cast<float>(h)});
        SetTextHalo(visual, 0.55f, Px(5));  // (no strip behind: a little more halo)
        return visual;
    }
    // The input method as the Mac shows it: its letters cut out of a small rounded white badge.
    wuc::SpriteVisual InputBadge(std::wstring const& text) {
        auto const& c = m_gpu.Compositor();
        winrt::com_ptr<IDWriteTextFormat> format;
        winrt::com_ptr<IDWriteTextLayout> layout;
        if (FAILED(m_gpu.DWrite()->CreateTextFormat(kFace, nullptr, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, Px(10.5f), L"", format.put())) ||
            FAILED(m_gpu.DWrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.get(), 4096, 512, layout.put())))
            return Text(text, kText, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        DWRITE_TEXT_METRICS metrics{};
        layout->GetMetrics(&metrics);
        DWRITE_LINE_METRICS line{};
        UINT32 lines = 0;
        layout->GetLineMetrics(&line, 1, &lines);
        float h = std::round(Px(16)), w = std::max(h, std::round(metrics.width + Px(9))), radius = Px(4.5f);
        auto surface = m_gpu.NewSurface(static_cast<int>(w), static_cast<int>(h));
        m_gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
            winrt::com_ptr<ID2D1SolidColorBrush> fill, clear;
            dc->CreateSolidColorBrush(Gpu::InkColour(D2D1::ColorF(1, 1, 1, 0.94f)), fill.put());
            dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), clear.put());
            // macOS 26's input source: an outlined box with the letter in it, not a filled plate (user, 2026-11-29).
            float stroke = Px(1.1f);
            dc->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(stroke / 2, stroke / 2, w - stroke / 2, h - stroke / 2), radius, radius), fill.get(), stroke);
            dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            // Centred on the letters' own height: the baseline sits half a cap height below the middle.
            float capMiddle = line.baseline - Px(10.5f) * 0.36f;
            dc->DrawTextLayout(D2D1::Point2F(std::round((w - metrics.width) / 2 - metrics.left), std::round(h / 2 - capMiddle)), layout.get(), fill.get());
        });
        auto visual = c.CreateSpriteVisual();
        visual.Brush(c.CreateSurfaceBrush(surface));
        visual.Size({w, h});
        SetTextHalo(visual, 0.55f, Px(5));
        return visual;
    }

    // A metric's changing value; its fixed caption (CPU, RAM) or arrow is the item's glyph.
    static std::wstring MetricLabel(Kind kind, StatusPerformance const& value) {
        auto percent = [](int n) { return n < 0 ? std::wstring(L"\x2014") : std::to_wstring(n) + L"%"; };
        switch (kind) {
            case Kind::Cpu: return percent(value.cpu);
            case Kind::Memory: return percent(value.memory);
            case Kind::Upload: return RateText(value.upload);
            case Kind::Download: return RateText(value.download);
            default: return {};
        }
    }

    // Relayout when a value grows or shrinks so its visible gap stays the same.
    void RefreshMetricLabels() {
        auto value = m_services->Performance();
        bool widthChanged = false;
        for (auto& item : m_items) {
            if (item.metric.empty()) continue;
            auto label = MetricLabel(item.kind, value);
            if (item.metric == label) continue;
            float oldWidth = Seen(item);
            item.metric = std::move(label);
            SetText(item.label, item.metric, kText, kMetricWeight, kFace);
            if (Seen(item) != oldWidth) widthChanged = true;
            else PlaceInk(item);
        }
        if (widthChanged) Layout();
    }

    static BarIconState NetworkIcon(StatusSnapshot const& s) {
        switch (s.net) {
            case NetKind::None: return {BarIcon::Offline};
            case NetKind::Ethernet: return {BarIcon::Ethernet};
            case NetKind::Cellular: return {BarIcon::Cellular, CellularBars(s.bars)};
            case NetKind::Wifi: return {BarIcon::Wifi, WifiArcs(s.bars)};
            default: return {BarIcon::Globe};  // not known yet
        }
    }

    enum class Refresh { All, Tray, Force };
    bool BarHidden() const { return m_fullscreen || m_launcherOpen; }

    std::vector<TrayIcon> ReadTrayIcons() const {
        auto icons = m_tray ? m_tray->Icons(true) : std::vector<TrayIcon>{};
        std::erase_if(icons, RedundantSystemTrayIcon);
        // Windows' own extras (Explorer's: Safely Remove Hardware, microphone in use...) go last,
        // so the bar shows the apps first and those wait behind "+N".
        DWORD explorer = 0;
        if (HWND real = ExplorerTaskbar()) GetWindowThreadProcessId(real, &explorer);
        std::stable_partition(icons.begin(), icons.end(), [explorer](TrayIcon const& t) {
            DWORD pid = 0;
            GetWindowThreadProcessId(t.hwnd, &pid);
            return pid != explorer;
        });
        std::vector<bool> show;
        show.reserve(icons.size());
        for (auto const& icon : icons) show.push_back(!icon.hidden || FindPin(icon, icons) != m_pins.end());
        size_t position = 0;
        std::erase_if(icons, [&](auto const&) { return !show[position++]; });
        return icons;
    }

    // Builds every item's visuals from the latest snapshot.
    void Rebuild(Refresh reason = Refresh::All) {
        if (m_draggingIcon) {
            m_draggingIcon = false;
            m_ghost->Hide();
            if (GetCapture() == m_hwnd) ReleaseCapture();
        }
        if (reason != Refresh::Force && BarHidden()) {
            // Keep the Dock's tray routing live. Do not change the indices of
            // the old visuals until they and their snapshot can change together.
            m_visualsDirty = true;
            if (reason == Refresh::Tray && onTrayIcons) onTrayIcons(ReadTrayIcons());
            return;
        }
        m_trayIcons = ReadTrayIcons();
        if (onTrayIcons) onTrayIcons(m_trayIcons);
        m_visualsDirty = false;
        m_pressed = -1;
        m_hot = -1;
        m_down = -1;
        m_content.Children().RemoveAll();
        m_items.clear();
        auto s = m_services->Snapshot();
        auto on = [&](Kind kind) { return Enabled(Widget(kind)); };
        auto add = [&](Kind kind, wuc::SpriteVisual glyph, wuc::SpriteVisual label, float spacing = 5) -> Item& {
            Item item{kind};
            item.glyph = glyph;
            item.label = label;
            item.spacing = Px(spacing);
            for (auto const& v : {glyph, label})
                if (v) m_content.Children().InsertAtTop(v);
            m_items.push_back(std::move(item));
            return m_items.back();
        };
        wuc::SpriteVisual none{nullptr};
        // The app in front in bold, first, as the Mac names it; it opens YDesk's menu.
        if (on(Kind::App)) add(Kind::App, none, Text(s.app.empty() ? std::wstring(L"Desktop") : s.app, kText, DWRITE_FONT_WEIGHT_BOLD));
        if (on(Kind::TaskManager)) add(Kind::TaskManager, Icon({BarIcon::TaskManager}), none);
        if (on(Kind::Folder)) add(Kind::Folder, Icon({BarIcon::Folder}), none);
        // Other apps' tray icons (tray_bridge.h), in the order they came; the rest behind "+N".
        int px = static_cast<int>(std::lround(Px(16)));
        // Only the icons kept in the bar (in the order they were kept); the rest behind a small ▾,
        // in the tray grid (user 11:15: "状态栏不要显示应用，就做成一个小倒三角").
        std::vector<int> kept;
        for (auto it = m_pins.begin(); it != m_pins.end(); ++it)
            for (size_t t = 0; t < m_trayIcons.size(); t++)
                if (FindPin(m_trayIcons[t]) == it) kept.push_back(static_cast<int>(t));
        if (Enabled(BarWidget::Tray)) for (int t : kept) {
            Item item{Kind::Tray};
            item.tray = t;
            item.glyph = m_gpu.Compositor().CreateSpriteVisual();
            if (auto surface = IconSurface(m_trayIcons[t].Icon(), px)) {
                auto brush = m_gpu.Compositor().CreateSurfaceBrush(surface);
                brush.Stretch(wuc::CompositionStretch::Uniform);
                item.glyph.Brush(brush);
            }
            item.glyph.Size({static_cast<float>(px), static_cast<float>(px)});
            m_content.Children().InsertAtTop(item.glyph);
            m_items.push_back(std::move(item));
        }
        if (on(Kind::TrayMore) && m_trayIcons.size() > kept.size()) add(Kind::TrayMore, TrayChevron(), none);
        if (on(Kind::Media) && s.media) {
            std::wstring track = s.title;
            if (!s.artist.empty()) track += L" \x00B7 " + s.artist;
            if (track.size() > 34) track = track.substr(0, 33) + L"\x2026";
            add(Kind::Media, Icon({s.playing ? BarIcon::Pause : BarIcon::Play}), track.empty() ? none : Text(track, kText, DWRITE_FONT_WEIGHT_MEDIUM));
        }
        if (on(Kind::Input) && !s.input.empty()) add(Kind::Input, InputBadge(s.input), none);
        if (on(Kind::Network)) add(Kind::Network, Icon(NetworkIcon(s)), none);
        if (on(Kind::Volume)) add(Kind::Volume, Icon({BarIcon::Speaker, SpeakerWaves(s.volume, s.muted)}), none);
        if (on(Kind::Battery) && s.battery >= 0)
            add(Kind::Battery, Icon({BarIcon::Battery, s.battery, s.charging}), Text(std::to_wstring(s.battery) + L"%", kText, DWRITE_FONT_WEIGHT_MEDIUM)).labelFirst = true;  // (as the Mac: "59% [battery]")
        auto value = m_services->Performance();
        auto addMetric = [&](Kind kind, wuc::SpriteVisual glyph, float spacing) {
            auto label = MetricLabel(kind, value);
            add(kind, glyph, Text(label, kText, kMetricWeight), spacing).metric = std::move(label);
        };
        auto caption = [&](wchar_t const* text) { return Text(text, kText, kMetricWeight); };
        if (on(Kind::Cpu)) addMetric(Kind::Cpu, caption(L"CPU"), 4);
        if (on(Kind::Memory)) addMetric(Kind::Memory, caption(L"RAM"), 4);
        if (on(Kind::Upload)) addMetric(Kind::Upload, Icon({BarIcon::Up}), 3);
        if (on(Kind::Download)) addMetric(Kind::Download, Icon({BarIcon::Down}), 3);
        if (on(Kind::Clock)) {
            auto addClockPart = [&](Kind kind, std::wstring const& text) {
                if (!text.empty()) add(kind, none, Text(text, kText, DWRITE_FONT_WEIGHT_SEMI_BOLD));
            };
            addClockPart(Kind::Date, s.date);
            addClockPart(Kind::Weekday, s.weekday);
            addClockPart(Kind::Clock, s.time);
        }
        Layout();
    }
    // Its strip is reserved on its own thread (strip_reserver.h): maximized windows stop under the bar.

    // On the dock's screen, across its top (below anything Windows keeps there).
    void Place() {
        HWND dock = FindWindowW(L"YDeskDock", nullptr);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(dock ? MonitorFromWindow(dock, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
        LONG height = static_cast<LONG>(std::lround(Px(kBarH)));
        RECT want{mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.top + height};
        m_window = want;
        SetWindowPos(m_hwnd, HWND_TOPMOST, want.left, want.top, want.right - want.left, want.bottom - want.top,
                     SWP_NOACTIVATE | (m_fullscreen || m_launcherOpen ? 0 : SWP_SHOWWINDOW));
        m_root.Size({static_cast<float>(want.right - want.left), static_cast<float>(want.bottom - want.top)});
        if (!BarHidden() && m_barGlass->Visual().IsVisible()) m_behind->Update(m_hwnd, want);
        Layout();
    }

    // Place the visible content at the slot's ink start, centred vertically.
    void PlaceInk(Item& item) {
        float s = item.inkScale, cy = Px(kBarH) / 2, x = item.inkLeft - Trim(item).first * s;  // (the first pixel seen stands at inkLeft)
        auto put = [&](wuc::SpriteVisual const& v, float at) {
            auto sz = v.Size();
            v.Scale({s, s, 1});
            auto pivot = v.CenterPoint();
            v.Offset({std::round(at - pivot.x * (1 - s)), std::round(cy - sz.y * s / 2 - pivot.y * (1 - s)), 0});
        };
        auto first = item.labelFirst ? item.label : item.glyph, second = item.labelFirst ? item.glyph : item.label;
        if (first) {
            put(first, x);
            x += (first.Size().x + item.spacing) * s;
        }
        if (second) put(second, x);
    }

    // The empty px before and after what is seen in a visual (its surface's "ink"; none marked: none).
    static std::pair<float, float> Blank(wuc::SpriteVisual const& v) {
        if (!v) return {0, 0};
        auto brush = v.Brush().try_as<wuc::CompositionSurfaceBrush>();
        auto surface = brush ? brush.Surface().try_as<wuc::CompositionDrawingSurface>() : nullptr;
        winrt::Windows::Foundation::Numerics::float4 ink{};
        if (!surface || surface.Properties().TryGetVector4(L"ink", ink) != wuc::CompositionGetValueStatus::Succeeded) return {0, 0};
        return {std::max(0.0f, ink.x), std::max(0.0f, v.Size().x - ink.x - ink.z)};
    }
    // The same for an item: before its first visual and after its last.
    static std::pair<float, float> Trim(Item const& item) {
        auto first = item.labelFirst ? item.label : item.glyph, second = item.labelFirst ? item.glyph : item.label;
        if (!first) first = second;
        if (!second) second = first;
        return {Blank(first).first, Blank(second).second};
    }
    static float Seen(Item const& item) {
        auto [before, after] = Trim(item);
        float width = (item.glyph ? item.glyph.Size().x : 0) + (item.label ? item.label.Size().x : 0);
        if (item.glyph && item.label) width += item.spacing;
        return std::max(1.0f, width - before - after);
    }

    void Layout() {
        if (m_window.right <= m_window.left) return;
        float W = static_cast<float>(m_window.right - m_window.left), top = Px(kPlateTop), h = Px(kPlateH);
        std::array<std::vector<Item*>, 3> groups;
        std::array<std::vector<BarSlot>, 3> slots;
        for (size_t n = 0; n < groups.size(); ++n) {
            auto lane = static_cast<BarLane>(n);
            for (auto widget : m_itemLayout.Items(lane))
                for (auto& item : m_items)
                    if (Widget(item.kind) == widget) {
                        BarSlot slot{Seen(item), Px(kItemPad)};
                        if (widget == BarWidget::Clock && !groups[n].empty() && Widget(groups[n].back()->kind) == widget)
                            slot.gapBefore = Px(kClockGap);
                        groups[n].push_back(&item);
                        slots[n].push_back(slot);
                        item.lane = lane;
                    }
        }
        auto plan = PlanBar(slots, W, Px(kSide), Px(kItemGap), Px(12), Px(kMinPad));
        for (auto key : {L"YDesk.InputAnchorRight", L"YDesk.QuickSettingsAnchorRight", L"YDesk.NotificationsAnchorRight"})
            RemovePropW(m_hwnd, key);
        float halfGap = Px(kItemGap) * plan.scale / 2;
        Item *firstItem = nullptr, *lastItem = nullptr;  // the bar's outermost items reach the screen edges
        for (auto const& lane : groups)
            for (auto* item : lane) { if (!firstItem) firstItem = item; lastItem = item; }
        for (size_t n = 0; n < groups.size(); ++n) {
            m_laneBoxes[n] = {plan.lanes[n].left, top, plan.lanes[n].right, top + h};
            auto const& lane = plan.slots[n];
            for (size_t k = 0; k < groups[n].size(); ++k) {
                auto& item = *groups[n][k];
                auto const& at = lane[k];
                item.box = {std::round(at.left), top, std::round(at.right), top + h};
                item.hitLeft = k ? (lane[k - 1].right + at.left) / 2 : at.left - halfGap;
                item.hitRight = k + 1 < lane.size() ? (at.right + lane[k + 1].left) / 2 : at.right + halfGap;
                if (&item == firstItem) item.hitLeft = 0;
                if (&item == lastItem) item.hitRight = W;
                item.inkLeft = at.ink;
                item.inkScale = plan.scale;
                PlaceInk(item);
                wchar_t const* anchor = item.kind == Kind::Input ? L"YDesk.InputAnchorRight" :
                                        IsQuickSettings(item.kind) ? L"YDesk.QuickSettingsAnchorRight" :
                                        item.kind == Kind::Clock ? L"YDesk.NotificationsAnchorRight" : nullptr;
                // Popup alignment follows the visible module (its ink), not its plate or hit area.
                if (anchor) SetPropW(m_hwnd, anchor, reinterpret_cast<HANDLE>(static_cast<INT_PTR>(m_window.left + static_cast<LONG>(std::lround(at.ink + Seen(item) * plan.scale)))));
            }
        }
        m_rightBox = m_laneBoxes[2];
        {   // the gaps between what is seen, when they change
            std::wstring gaps;
            for (size_t n = 0; n < groups.size(); ++n)
                for (size_t k = 1; k < groups[n].size(); ++k)
                    gaps += std::to_wstring(std::lround(plan.slots[n][k].ink - plan.slots[n][k - 1].ink - slots[n][k - 1].ink * plan.scale)) + L" ";
            if (gaps != m_loggedGaps) { m_loggedGaps = gaps; Log(L"Status bar gaps (px): %ls", gaps.c_str()); }
        }
        m_hover.Size({W, Px(kBarH)});
        // The item under the pointer may have moved (a rebuild, a new width): ask again.
        if (m_tracking && !m_draggingLayout) {
            POINT p{};
            if (GetCursorPos(&p) && ScreenToClient(m_hwnd, &p)) m_hot = ItemAt(static_cast<float>(p.x), static_cast<float>(p.y));
        }
        // One rectangle of glass across the whole bar, edge to edge, top to bottom.
        POINT origin{m_window.left, m_window.top};
        float barL = 0, barR = W, barH = Px(kBarH);
        if (m_barGlass->Visual().IsVisible())
            m_barGlass->Layout(barL, 0, barR - barL, barH, origin, W, 1.0f, m_window.left + barL, static_cast<float>(m_window.top));
        // Where each tray icon is, for apps placing their menus (Shell_NotifyIconGetRect).
        if (m_tray) {
            std::vector<std::pair<TrayIcon, RECT>> places;
            RECT fallback{m_window.left + static_cast<LONG>(m_rightBox.left), m_window.top + static_cast<LONG>(m_rightBox.top),
                          m_window.left + static_cast<LONG>(m_rightBox.right), m_window.top + static_cast<LONG>(m_rightBox.bottom)};
            for (auto const& item : m_items) {
                if (item.kind == Kind::TrayMore) fallback = {m_window.left + static_cast<LONG>(item.box.left), m_window.top + static_cast<LONG>(item.box.top),
                                                             m_window.left + static_cast<LONG>(item.box.right), m_window.top + static_cast<LONG>(item.box.bottom)};
                if (item.kind != Kind::Tray) continue;
                places.push_back({m_trayIcons[item.tray], RECT{m_window.left + static_cast<LONG>(item.box.left), m_window.top + static_cast<LONG>(item.box.top),
                                                               m_window.left + static_cast<LONG>(item.box.right), m_window.top + static_cast<LONG>(item.box.bottom)}});
            }
            m_tray->SetPlaces(std::move(places), fallback);
        }
        if (m_draggingLayout) ShowLayoutDrop(m_dragX);
        else UpdateHover();
    }

    // The item whose YDesk menu or Desktop box is open (its plate stays while it is).
    int OpenItem() const {
        if (m_openKind < 0) return -1;
        for (size_t i = 0; i < m_items.size(); i++)
            if (static_cast<int>(m_items[i].kind) == m_openKind) return static_cast<int>(i);
        return -1;
    }
    void MarkOpen(Kind kind) {
        bool open = m_menu->Visible() || m_desktop->Visible();
        m_openKind = open ? static_cast<int>(kind) : -1;
        if (open) SetTimer(m_hwnd, kOpenTimer, 80, nullptr);
        UpdateHover();
    }

    // One plate: under the open item, else the pressed or pointed one; Wi-Fi, sound and battery
    // side by side share one (all three open Win+A: user 12:25 "把wifi、音量、电池三个图标的选中集合到一起").
    void UpdateHover() {
        int open = OpenItem(), at = open >= 0 ? open : (m_down >= 0 ? m_down : m_hot);
        if (m_draggingLayout || at < 0 || at >= static_cast<int>(m_items.size()) || !m_items[at].shown) {
            m_hover.Opacity(0);
            return;
        }
        auto b = m_items[at].box;
        bool clock = Widget(m_items[at].kind) == BarWidget::Clock;
        if (clock || IsQuickSettings(m_items[at].kind)) {
            // Its neighbours in its own lane, in the bar's order.
            std::vector<Item const*> lane;
            for (auto widget : m_itemLayout.Items(m_items[at].lane))
                for (auto const& item : m_items)
                    if (Widget(item.kind) == widget && item.shown) lane.push_back(&item);
            std::vector<bool> joins;
            size_t self = 0;
            for (size_t k = 0; k < lane.size(); ++k) {
                joins.push_back(clock ? Widget(lane[k]->kind) == BarWidget::Clock : IsQuickSettings(lane[k]->kind));
                if (lane[k] == &m_items[at]) self = k;
            }
            auto [first, last] = PlateRun(joins, self);
            b.left = lane[first]->box.left;
            b.right = lane[last]->box.right;
        }
        float x = std::round(b.left), y = std::round(b.top), w = std::round(b.right) - x, h = std::round(b.bottom) - y;
        float radius = std::min(Px(16), h * 0.42f);
        m_hoverShape.Offset({x, y});
        m_hoverShape.Size({w, h});
        m_hoverShape.CornerRadius({radius, radius});
        m_hover.Opacity(1);
    }

    int ItemAt(float x, float y) const {
        if (y < 0 || y >= Px(kBarH) + Px(4)) return -1;
        for (size_t i = 0; i < m_items.size(); i++)
            if (m_items[i].shown && x >= m_items[i].hitLeft && x < m_items[i].hitRight) return static_cast<int>(i);
        return -1;
    }

    int DesktopDropItem(POINT at) const {
        if (m_fullscreen || !IsWindowVisible(m_hwnd) || !ScreenToClient(m_hwnd, &at)) return -1;
        int item = ItemAt(static_cast<float>(at.x), static_cast<float>(at.y));
        return item >= 0 && m_items[item].kind == Kind::Folder ? item : -1;
    }

    POINT Below(int i) const {
        auto const& b = m_items[i].box;
        // GlassMenu centres the tray/language popup on this point. Using the old
        // left-island gap here shifted it away from the right-side module.
        if (m_items[i].lane != BarLane::Left)
            return {m_window.left + static_cast<LONG>(std::lround((b.left + b.right) / 2)),
                    m_window.bottom + static_cast<LONG>(std::lround(Px(8)))};
        return {m_window.left + static_cast<LONG>(std::lround(m_items[i].inkLeft)), m_window.top + static_cast<LONG>(std::lround(Px(kBarH + 2)))};
    }

    struct LayoutDrop { BarLane lane; BarWidget before; float edge; };
    LayoutDrop DropAt(float x) const {
        float width = static_cast<float>(m_window.right - m_window.left);
        size_t lane = x < width / 3 ? 0 : x >= width * 2 / 3 ? 2 : 1;
        for (size_t n = 0; n < m_laneBoxes.size(); ++n)
            if (x >= m_laneBoxes[n].left && x < m_laneBoxes[n].right) { lane = n; break; }
        auto side = static_cast<BarLane>(lane);
        auto const& zone = m_laneBoxes[lane];
        float edge = lane == 0 ? Px(kSide + kItemPad) : lane == 2 ? width - Px(kSide + kItemPad) : width / 2;
        for (auto widget : m_itemLayout.Items(side)) {
            if (widget == m_layoutPress) continue;
            float left = zone.right, right = zone.left;
            for (auto const& item : m_items) {
                if (Widget(item.kind) != widget || item.lane != side) continue;
                left = std::min(left, item.box.left);
                right = std::max(right, item.box.right);
            }
            if (left >= right) continue;
            if (x < (left + right) / 2) return {side, widget, left};
            edge = right;
        }
        return {side, BarWidget::Count, edge};
    }

    void ShowLayoutDrop(float x) {
        m_dragX = x;
        m_hover.Opacity(0);
        auto drop = DropAt(x);
        m_dropMarker.Offset({std::round(drop.edge - Px(1)), Px(5), 0});
        m_dropMarker.Size({Px(2), Px(kBarH - 10)});
        m_dropShape.Size({Px(2), Px(kBarH - 10)});
        m_dropShape.CornerRadius({Px(1), Px(1)});
        m_dropMarker.IsVisible(true);
        for (auto const& item : m_items) {
            float opacity = Widget(item.kind) == m_layoutPress ? 0.45f : 1.0f;
            for (auto const& visual : {item.glyph, item.label}) if (visual) visual.Opacity(opacity);
        }
    }

    void EndLayoutDrag() {
        m_layoutPress = BarWidget::Count;
        if (!std::exchange(m_draggingLayout, false)) return;
        m_hot = -1;
        m_dropMarker.IsVisible(false);
        for (auto const& item : m_items)
            for (auto const& visual : {item.glyph, item.label}) if (visual) visual.Opacity(1);
        if (GetCapture() == m_hwnd) ReleaseCapture();
    }

    void SetLayoutLocked(bool locked) {
        EndLayoutDrag();
        if (WritePrivateProfileStringW(L"layout", L"locked", locked ? L"1" : L"0", m_layoutPath.c_str())) {
            m_layoutLocked = locked;
            Log(L"Status bar layout: %ls", locked ? L"locked" : L"unlocked");
        }
    }

    // A Windows shortcut as if typed: Windows' panels opened this way get the keyboard focus, and close
    // on a click elsewhere as they do from the keyboard.
    static void PressWinChord(WORD key) {
        INPUT keys[4]{};
        for (auto& k : keys) k.type = INPUT_KEYBOARD;
        keys[0].ki.wVk = VK_LWIN;
        keys[1].ki.wVk = key;
        keys[2].ki.wVk = key;
        keys[2].ki.dwFlags = KEYEVENTF_KEYUP;
        keys[3].ki.wVk = VK_LWIN;
        keys[3].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(4, keys, sizeof(INPUT));
    }

    void Activate(int i) {
        auto kind = m_items[i].kind;
        switch (kind) {
            case Kind::App: ShowYDeskMenu(Below(i)); MarkOpen(kind); break;
            case Kind::TaskManager: ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL); break;
            // What is really on the desktop: its files and folders (not app shortcuts), in a glass box.
            case Kind::Folder: m_desktop->Toggle(Below(i)); MarkOpen(kind); break;
            case Kind::Tray: ActivateTrayIcon(m_trayIcons[m_items[i].tray], CentreOf(i), false); break;
            case Kind::TrayMore:
                if (!m_menu->GridJustClosed()) ShowTrayMenu(i, false);  // (a second click closes it: the outside click did)
                MarkOpen(kind);
                break;
            // Mouse and keyboard share Windows' native panels and input profiles.
            case Kind::Input:
                PressWinSpace(); // same native input profiles and switcher as the keyboard
                break;
            case Kind::Media:
            case Kind::Volume:
            case Kind::Network:
            case Kind::Battery:
                m_calendar->Dismiss();
                m_clipboard->Dismiss();
                m_centre->Dismiss();
                if (!NativePanelSkin::DismissedSince(m_activationPressAt)) PressWinChord('A');
                break;
            case Kind::Date:
            case Kind::Weekday:
            case Kind::Clock:
                m_centre->Dismiss();
                m_clipboard->Dismiss();
                m_calendar->Dismiss();
                PressWinChord('N');
                break;
            default: break;  // read-only performance indicators
        }
    }
    // The panels' top-right corner: under the right capsule's right end.
    POINT PanelAnchor() const {
        return {m_window.left + static_cast<LONG>(m_rightBox.right), m_window.top + static_cast<LONG>(m_rightBox.bottom + Px(7))};
    }

    // The input languages, the one in use for the window in front checked; choosing one
    // asks that window to switch (as Win+Space would), without synthetic keys.
    void ShowInputMenu(int i, bool keyboard = false) {
        HWND front = GetForegroundWindow();
        HKL current = GetKeyboardLayout(GetWindowThreadProcessId(front, nullptr));
        m_layouts = KeyboardChoices();
        std::vector<MenuItem> items;
        for (size_t k = 0; k < m_layouts.size(); k++)
            items.push_back(MenuItem::Command(m_layouts[k].name, static_cast<int>(k) + 1, LOWORD(reinterpret_cast<UINT_PTR>(m_layouts[k].layout)) == LOWORD(reinterpret_cast<UINT_PTR>(current))));
        POINT at = Below(i);
        m_menu->ShowAbove(std::move(items), at, [this, front](int id) {
            if (id < 1 || id > static_cast<int>(m_layouts.size())) return;
            if (front) PostMessageW(front, WM_INPUTLANGCHANGEREQUEST, 0, reinterpret_cast<LPARAM>(m_layouts[id - 1].layout));
            m_services->Tick();
        }, keyboard, true);
    }

    // The YDesk menu: YDesk's own places, the glass look, the way back to Windows.
    void ShowYDeskMenu(POINT at) {
        enum { kApps = 1, kDesktop, kTaskManager, kTools, kSettings, kToolkit, kLockLayout, kGlass = 10, kQuit = 20 };
        m_toolsTarget = GetForegroundWindow();
        m_toolsAnchor = at;
        int mode = static_cast<int>(CurrentGlassMode());
        std::vector<MenuItem> items;
        items.push_back(MenuItem::Command(Ui().apps, kApps));
        items.push_back(MenuItem::Command(Ui().tabDesktop, kDesktop));
        items.push_back(MenuItem::Command(Ui().taskManager, kTaskManager));
        items.push_back(MenuItem::Command(ToolText(L"Tools", L"工具"), kTools));
        items.push_back(MenuItem::Command(kSettingsDisplayName, kSettings));
        items.push_back(MenuItem::Command(L"YDesk Toolkit", kToolkit));
        items.push_back(MenuItem::Command(ToolText(L"Lock status bar layout", L"固定状态栏布局"), kLockLayout, m_layoutLocked));
        items.push_back(MenuItem::Separator());
        items.push_back(MenuItem::Header(Ui().glassLook));
        for (int m = 0; m < 3; m++) items.push_back(MenuItem::Command(Ui().glassModes[m], kGlass + m, m == mode));
        items.push_back(MenuItem::Separator());
        items.push_back(MenuItem::Command(Ui().quitYDesk, kQuit));
        m_menu->ShowAbove(std::move(items), at, [this, at](int id) {
            if (id == kApps && onApps) onApps();
            else if (id == kDesktop) m_desktop->Toggle(at);
            else if (id == kTaskManager) ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL);
            else if (id == kTools) PostMessageW(m_hwnd, kToolsMessage, 0, 0);
            else if (id == kToolkit) { AllowSetForegroundWindow(ASFW_ANY); wchar_t exe[MAX_PATH]{}; GetModuleFileNameW(nullptr, exe, MAX_PATH); ShellExecuteW(nullptr, L"open", exe, L"--toolkit", nullptr, SW_SHOWNORMAL); }
            else if (id == kSettings && onSettings) {
                if (IsWindow(m_toolsTarget) && IsWindowVisible(m_toolsTarget)) SetForegroundWindow(m_toolsTarget);
                onSettings();
            }
            else if (id >= kGlass && id < kGlass + 3) {
                SetGlassMode(static_cast<GlassMode>(id - kGlass));
                Log(L"Glass mode set to %d from the status bar", id - kGlass);
                FollowGlassMode();
                Redraw();
            } else if (id == kQuit) {  // back to the plain Windows desktop (native_desktop.h)
                if (HWND dock = FindWindowW(L"YDeskDock", nullptr)) PostMessageW(dock, WM_CLOSE, 0, 0);
            } else if (id == kLockLayout) SetLayoutLocked(!m_layoutLocked);
        }, false, true);
    }

    void ShowToolsMenu(int page) {
        std::vector<MenuItem> items;
        if (page == 0) {
            items.push_back(MenuItem::Header(ToolText(L"Tools", L"工具")));
            auto paste = MenuItem::Command(ToolText(L"Advanced Paste", L"高级粘贴"), 2000);
            paste.detail = ProductivityEnabled() ? L"Win+V" : L"Win+Shift+V";
            items.push_back(std::move(paste));
            auto ocr = MenuItem::Command(ToolText(L"Text Extractor", L"文本提取器"), 2001);
            ocr.detail = L"Win+Shift+T"; items.push_back(std::move(ocr));
            items.push_back(MenuItem::Separator());
            items.push_back(MenuItem::Command(ToolText(L"Text and colour", L"文本与颜色"), 1));
            items.push_back(MenuItem::Command(ToolText(L"Windows and mouse", L"窗口与鼠标"), 2));
            items.push_back(MenuItem::Command(ToolText(L"Files", L"文件工具"), 3));
            items.push_back(MenuItem::Command(ToolText(L"System", L"系统工具"), 4));
            items.push_back(MenuItem::Separator());
            int wheel = BrowserWheelState();
            items.push_back(MenuItem::Command(ToolText(L"Scroll on tab bar to switch tabs", L"在标签栏滚动切换标签页"), 90, wheel == 1, wheel >= 0));
            items.push_back(MenuItem::Command(ToolText(L"All tool settings", L"全部工具设置"), 91));
        } else if (page >= 1 && page <= 4) {
            items.push_back(MenuItem::Command(ToolText(L"Back", L"返回"), 0));
            for (size_t i = 0; i < std::size(kProductivityTools); ++i) {
                auto const& tool = kProductivityTools[i];
                if (tool.group == page) items.push_back(MenuItem::Command(ToolText(tool.en, tool.zh), 100 + static_cast<int>(i)));
            }
        } else if (page >= 100 && page < 100 + static_cast<int>(std::size(kProductivityTools))) {
            auto const& tool = kProductivityTools[page - 100];
            items.push_back(MenuItem::Command(ToolText(L"Back", L"返回"), tool.group));
            items.push_back(MenuItem::Header(ToolText(tool.en, tool.zh)));
            if (tool.event) items.push_back(MenuItem::Command(ToolText(L"Open", L"打开"), 2000 + page - 100));
            else if (tool.group == 3) items.push_back(MenuItem::Header(ToolText(L"Available from File Explorer", L"在文件资源管理器中使用")));
            items.push_back(MenuItem::Command(ToolText(L"Settings and shortcuts", L"设置与快捷键"), 3000 + page - 100));
        } else return;
        m_menu->ShowAbove(std::move(items), m_toolsAnchor, [this](int id) {
            if (id == 90) {
                RequestBrowserWheelEnabled(BrowserWheelState() != 1);
            } else if (id == 91 || id >= 2000) {
                // Return the actual app to the foreground before providers that act
                // on the focused window or Explorer selection are signalled.
                m_menu->Close();
                if (IsWindow(m_toolsTarget) && IsWindowVisible(m_toolsTarget)) SetForegroundWindow(m_toolsTarget);
                if (id == 91) { if (onSettings) onSettings(); }
                else {
                    int index = id >= 3000 ? id - 3000 : id - 2000;
                    if (index >= 0 && index < static_cast<int>(std::size(kProductivityTools)))
                        LaunchProductivityTool(kProductivityTools[index].id, id >= 3000);
                }
            } else PostMessageW(m_hwnd, kToolsMessage, id, 0);
        }, false, true);
    }

    bool FollowGlassMode(bool poll = false) {
        int epoch = GlassModeEpoch();
        bool changed = epoch != m_modeEpoch;
        if (!poll && !changed) return false;
        m_modeEpoch = epoch;
        auto mode = BarGlassMode(CurrentGlassMode());
        float depth = SolveGlass(Glass::Compact, {}, mode, false).depth;
        bool redraw = m_barGlass->SetDepth(depth);
        if (changed || redraw) Log(L"Status bar glass: mode=%d depth=%.2f", static_cast<int>(mode), depth);
        return redraw;
    }

    void Redraw() {
        if (m_fullscreen || m_launcherOpen) return;
        PerfScope perf(L"StatusBar: glass redraw");
        FollowGlassMode();
        if (m_barGlass->Visual().IsVisible()) m_barGlass->Redraw();
    }
    void Queue() {
        if (m_fullscreen || m_launcherOpen) return;
        if (!m_queued) m_queued = PostMessageW(m_hwnd, kRedrawMessage, 0, 0) != FALSE;
    }

    static void CALLBACK Front(HWINEVENTHOOK, DWORD, HWND hwnd, LONG, LONG, DWORD, DWORD) {
        if (s_bar) PostMessageW(s_bar->m_hwnd, kFrontMessage, 0, reinterpret_cast<LPARAM>(hwnd));
    }

    LRESULT Proc(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case kToolsMessage: ShowToolsMenu(static_cast<int>(wp)); return 0;
            case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
            case kStatusMessage: {
                auto part = static_cast<StatusPart>(wp);
                if (part == StatusPart::Performance) {
                    if (BarHidden()) m_visualsDirty = true;
                    else RefreshMetricLabels();
                    return 0;
                }
                m_services->Handle(part);
                m_centre->OnStatus(part);
                m_calendar->OnStatus(part);
                m_clipboard->OnStatus(part);
                if (part >= StatusPart::Clock && part <= StatusPart::App) Rebuild();
                return 0;
            }
            case kFrontMessage: m_services->ForegroundChanged(GetForegroundWindow()); return 0;
            case kTrayMessage:
                if (!m_trayRefreshPending) m_trayRefreshPending = SetTimer(m_hwnd, kTrayTimer, 120, nullptr) != 0;
                return 0;
            case WM_LBUTTONDBLCLK: {
                int i = ItemAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
                if (i >= 0 && m_items[i].kind == Kind::Tray) ActivateTrayIcon(m_trayIcons[m_items[i].tray], CentreOf(i), true);
                return 0;
            }
            case kDesktopDropMessage:
                if (m_desktop->Visible()) m_desktop->RefreshFiles();
                else if (POINT at{}; GetCursorPos(&at)) {
                    if (int item = DesktopDropItem(at); item >= 0) {
                        m_desktop->Toggle(Below(item));
                        MarkOpen(Kind::Folder);
                    }
                }
                return 0;
            case kOpenToolkitMessage:
                try { m_toolkit->OpenCentred(); }
                catch (...) {
                    Log(L"Toolkit glass could not open; opening standalone recovery");
                    wchar_t exe[32768]{};
                    if (GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe))) StartToolProcess(exe, L"--toolkit --toolkit-plain");
                }
                return 0;
            case kShowPanelMessage:
                // Acknowledge routing before DWM or capture of windows behind Toolkit.
                if (wp == 8) return PostMessageW(m_hwnd, kOpenToolkitMessage, 0, 0);
                m_centre->Dismiss();
                m_calendar->Dismiss();
                m_input->Dismiss();  // (development checks: the input list is shown by "7" without Windows held, so it stays until "0")
                if (wp >= 1 && wp <= 3) m_centre->Toggle(PanelAnchor(), static_cast<int>(wp) - 1);
                if (wp == 4) m_calendar->Toggle(PanelAnchor());
                if (wp == 5) OpenClipboard();
                if (wp == 6) OpenVoice();
                if (wp == 7) { POINT at{m_window.right - static_cast<LONG>(Px(8)), m_window.bottom + static_cast<LONG>(Px(8))}; if (auto a = GetPropW(m_hwnd, L"YDesk.InputAnchorRight")) at.x = static_cast<LONG>(reinterpret_cast<INT_PTR>(a)); m_input->Step(at, false); }

                return 0;
            case kRedrawMessage: {
                m_queued = false;
                ULONGLONG now = GetTickCount64();
                if (now - m_drawnAt < 33) {
                    SetTimer(m_hwnd, kRedrawTimer, 33, nullptr);
                    return 0;
                }
                m_drawnAt = now;
                Redraw();
                return 0;
            }
            case WM_TIMER:
                if (wp == kSecondTimer) {
                    if (onDesktopTick) onDesktopTick();
                    m_services->Tick();
                    m_services->RefreshPerformance(m_fullscreen ? 0 : WantedPerformance());
                    if (!m_fullscreen && FollowGlassMode(true)) Queue();
                }
                else if (wp == kBatteryTimer) m_services->PowerChanged();
                else if (wp == kSpaceTimer) {
                    bool win = (GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000);
                    if (!m_input->Visible()) { KillTimer(m_hwnd, kSpaceTimer); m_spaceActive = false; }  // a click elsewhere
                    else if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { KillTimer(m_hwnd, kSpaceTimer); m_spaceActive = false; m_input->Cancel(); }
                    else if (!win) { KillTimer(m_hwnd, kSpaceTimer); m_spaceActive = false; m_input->Choose(); }
                }
                else if (wp == kTrayTimer) {
                    KillTimer(m_hwnd, kTrayTimer);
                    m_trayRefreshPending = false;
                    Rebuild(Refresh::Tray);
                    Redraw();
                } else if (wp == kTrayRestoreTimer) {
                    KillTimer(m_hwnd, kTrayRestoreTimer);
                    auto icons = TrayIcons();
                    std::vector<std::wstring> missingPrograms;
                    bool broadcast = false;
                    for (auto pin = m_pins.begin(); pin != m_pins.end(); ++pin) {
                        if (std::any_of(icons.begin(), icons.end(), [&](auto const& icon) { return FindPin(icon, icons) == pin; })) continue;
                        const auto separator = pin->rfind(L':');
                        if (separator == std::wstring::npos) broadcast = true;  // GUID-only pin
                        else missingPrograms.push_back(pin->substr(0, separator));
                    }
                    if (broadcast || !missingPrograms.empty()) {
                        Log(L"Tray bridge: requesting startup recovery for kept icons");
                        m_tray->RefreshRegistration(std::move(missingPrograms), broadcast);
                    }
                } else if (wp == kOpenTimer) {
                    if (!m_menu->Visible() && !m_desktop->Visible()) {
                        KillTimer(m_hwnd, kOpenTimer);
                        m_openKind = -1;
                        UpdateHover();
                    }
                } else if (wp == kSettleTimer) {
                    Settle(m_settleStep + 1);
                } else if (wp == kRedrawTimer) {
                    KillTimer(m_hwnd, kRedrawTimer);
                    m_drawnAt = GetTickCount64();
                    Redraw();
                }
                return 0;
            case WM_POWERBROADCAST: m_services->PowerChanged(); return TRUE;
            case WM_LBUTTONDOWN: {
                m_activationPressAt = GetTickCount64();
                int i = ItemAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
                PreparePanel(i);
                m_layoutPress = !m_layoutLocked && i >= 0 ? Widget(m_items[i].kind) : BarWidget::Count;
                m_pressed = m_layoutLocked && i >= 0 && m_items[i].kind == Kind::Tray ? i : -1;
                GetCursorPos(&m_pressAt);
                m_down = i;
                UpdateHover();
                return 0;
            }
            case WM_CAPTURECHANGED:
                if (m_draggingLayout && reinterpret_cast<HWND>(lp) != m_hwnd) EndLayoutDrag();
                if (m_draggingIcon && reinterpret_cast<HWND>(lp) != m_hwnd) {
                    m_draggingIcon = false;
                    m_pressed = -1;
                    m_ghost->Hide();
                }
                return 0;
            case WM_CANCELMODE: EndLayoutDrag(); return 0;
            case WM_MOUSEMOVE: {
                if (!m_layoutLocked && m_layoutPress != BarWidget::Count && (wp & MK_LBUTTON)) {
                    POINT at{};
                    GetCursorPos(&at);
                    if (!m_draggingLayout && (std::abs(at.x - m_pressAt.x) > Px(5) || std::abs(at.y - m_pressAt.y) > Px(5))) {
                        m_draggingLayout = true;
                        SetCapture(m_hwnd);
                    }
                    if (m_draggingLayout) {
                        SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                        ShowLayoutDrop(static_cast<float>(GET_X_LPARAM(lp)));
                        return 0;
                    }
                }
                if (m_pressed >= 0 && (wp & MK_LBUTTON)) {
                    // A kept tray icon pulled off the bar: dropped below it, it goes back to the tray grid.
                    POINT at{};
                    GetCursorPos(&at);
                    if (!m_draggingIcon && (std::abs(at.x - m_pressAt.x) > Px(6) || std::abs(at.y - m_pressAt.y) > Px(6))) {
                        m_draggingIcon = true;
                        SetCapture(m_hwnd);
                        m_ghost->Show(m_trayIcons[m_items[m_pressed].tray].Icon(), static_cast<int>(std::lround(Px(24))), at);
                    }
                    if (m_draggingIcon) {
                        m_ghost->Move(at);
                        return 0;
                    }
                }
                if (!m_tracking) {
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, m_hwnd, 0};
                    m_tracking = TrackMouseEvent(&tme) != FALSE;
                }
                int hot = ItemAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
                if (hot != m_hot) {
                    PreparePanel(hot);
                    m_hot = hot;
                    UpdateHover();
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                m_tracking = false;
                m_hot = -1;
                m_down = -1;
                UpdateHover();
                return 0;
            case WM_LBUTTONUP: {
                if (std::exchange(m_down, -1) >= 0) UpdateHover();
                if (m_draggingLayout) {
                    auto moved = m_layoutPress;
                    auto drop = DropAt(static_cast<float>(GET_X_LPARAM(lp)));
                    POINT at{};
                    GetCursorPos(&at);
                    EndLayoutDrag();
                    if (OverBar(at)) {
                        auto layout = m_itemLayout;
                        layout.Move(moved, drop.lane, drop.before);
                        auto order = layout.Serialize();
                        if (order != m_itemLayout.Serialize() &&
                            WritePrivateProfileStringW(L"layout", L"order", order.c_str(), m_layoutPath.c_str())) {
                            m_itemLayout = std::move(layout);
                            Log(L"Status bar layout: %ls", order.c_str());
                        }
                        Layout();
                    }
                    m_activationPressAt = 0;
                    return 0;
                }
                m_layoutPress = BarWidget::Count;
                if (m_draggingIcon) {
                    m_draggingIcon = false;
                    int pressed = m_pressed;
                    m_pressed = -1;
                    ReleaseCapture();
                    m_ghost->Hide();
                    POINT at{};
                    GetCursorPos(&at);
                    if (pressed >= 0 && pressed < static_cast<int>(m_items.size()) && !OverBar(at))
                        SetPinned(m_trayIcons[m_items[pressed].tray], false);
                    return 0;
                }
                m_pressed = -1;
                int i = ItemAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
                if (i >= 0) Activate(i);
                m_activationPressAt = 0;
                return 0;
            }
            case WM_RBUTTONUP: {
                int hit = ItemAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
                if (m_layoutLocked && hit >= 0 && m_items[hit].kind == Kind::Tray) {  // app's menu in normal use
                    ShowTrayItemMenu(m_trayIcons[m_items[hit].tray], Below(hit));
                    return 0;
                }
                POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ClientToScreen(m_hwnd, &at);
                ShowYDeskMenu({at.x, m_window.top + static_cast<LONG>(Px(kBarH + 2))});
                return 0;
            }
            case WM_MOUSEWHEEL: {
                // The wheel over the right island sets the volume (2 % a notch).
                POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ScreenToClient(m_hwnd, &at);
                int hit = ItemAt(static_cast<float>(at.x), static_cast<float>(at.y));
                if (m_layoutLocked && (at.x >= m_rightBox.left || (hit >= 0 && m_items[hit].kind == Kind::Volume))) {
                    m_wheel += GET_WHEEL_DELTA_WPARAM(wp);
                    int steps = m_wheel / WHEEL_DELTA;
                    m_wheel -= steps * WHEEL_DELTA;
                    if (steps) m_services->StepVolume(steps);
                }
                return 0;
            }
            case kAppBarMessage:
                if (wp == ABN_POSCHANGED) Place();
                // The dock drives fullscreen visibility for both bars. App-bar
                // notifications can disagree with that decision during startup.
                return 0;
            case WM_ACTIVATE:
                return 0;
            case WM_DISPLAYCHANGE:
            case WM_SETTINGCHANGE:
                if (msg == WM_SETTINGCHANGE && lp && wcscmp(reinterpret_cast<wchar_t const*>(lp), L"intl") == 0) m_services->Tick(true);
                if (msg == WM_DISPLAYCHANGE) { Place(); Settle(0); }
                return 0;
            case WM_DPICHANGED: {
                m_scale = HIWORD(wp) / 96.0f;
                m_trayChevron = nullptr;
                Rebuild();
                Place();
                return 0;
            }
        }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto self = static_cast<StatusBar*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto self = reinterpret_cast<StatusBar*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->m_target || !self->m_services) return DefWindowProcW(hwnd, msg, wp, lp);
        return Guarded(L"StatusBar", hwnd, msg, wp, lp, [&] { return self->Proc(msg, wp, lp); });
    }

    Gpu const& m_gpu;
    HWND m_hwnd = nullptr;
    float m_scale = 1;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr}, m_content{nullptr};
    wuc::ShapeVisual m_hover{nullptr};  // the selection plate
    wuc::SpriteVisual m_trayChevron{nullptr};
    wuc::ImplicitAnimationCollection m_trayChevronMotion{nullptr};
    wuc::CompositionSpriteShape m_hoverInk{nullptr};
    int m_openKind = -1, m_down = -1;  // the item whose menu is open (a Kind), the item pressed
    wuc::SpriteVisual m_dropMarker{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_hoverShape{nullptr}, m_dropShape{nullptr};
    std::unique_ptr<BehindWindows> m_behind;
    std::unique_ptr<LiquidGlass> m_barGlass;  // one thin strip across the top
    std::unique_ptr<GlassMenu> m_menu;
    std::unique_ptr<DesktopStack> m_desktop;
    winrt::com_ptr<DesktopFileDrop> m_desktopDrop;
    std::unique_ptr<StatusServices> m_services;
    std::unique_ptr<SystemControls> m_controls;
    std::unique_ptr<ControlCentre> m_centre;
    std::unique_ptr<CalendarCentre> m_calendar;
    std::unique_ptr<ClipboardCentre> m_clipboard;
    std::unique_ptr<VoiceTyping> m_voice;
    std::unique_ptr<InputSwitcher> m_input;
    std::unique_ptr<ToolkitGlass> m_toolkit;
    std::unique_ptr<TrayBridge> m_tray;
    std::vector<TrayIcon> m_trayIcons;
    bool m_visualsDirty = false;
    std::vector<std::wstring> m_pins;  // the tray icons kept in the bar (PinKey)
    std::unique_ptr<DragGhost> m_ghost;
    std::unique_ptr<TrayMenuMirror> m_mirror;  // the apps' own tray menus on YDesk's glass
    std::unique_ptr<GlassMenu> m_trayMenu;
    int m_pressed = -1;  // a kept tray icon the left button went down on (dragged off the bar: no longer kept)
    POINT m_pressAt{};
    bool m_draggingIcon = false;
    std::vector<KeyboardChoice> m_layouts;
    std::vector<Item> m_items;
    WidgetSwitches m_enabled{};
    StatusBarLayout m_itemLayout;
    std::wstring m_layoutPath;
    std::array<D2D1_RECT_F, 3> m_laneBoxes{};
    D2D1_RECT_F m_rightBox{};
    BarWidget m_layoutPress = BarWidget::Count;
    float m_dragX = 0;
    bool m_layoutLocked = true, m_draggingLayout = false;
    RECT m_window{};
    HWINEVENTHOOK m_front = nullptr;
    int m_hot = -1, m_wheel = 0, m_modeEpoch = -1;
    ULONGLONG m_drawnAt = 0, m_activationPressAt = 0;
    int m_settleStep = 0;
    bool m_appbar = false, m_fullscreen = false, m_launcherOpen = false, m_tracking = false, m_queued = false;
    std::unique_ptr<StripHelper> m_strip;  // (the process holding the top strip under the bar)
    static inline StatusBar* s_bar = nullptr;
};

}  // namespace ydesk
