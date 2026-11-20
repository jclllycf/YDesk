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
#include "glass_menu.h"
#include "liquid_glass.h"
#include "native_panel_skin.h"
#include "status_panels.h"
#include "voice_typing.h"
#include "input_switcher.h"
#include "toolkit_glass.h"
#include "status_services.h"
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
    std::function<void(int, bool)> onVolumeChanged;  // percent, muted: after the first reading, every change
    bool m_volumeSeen = false;
    std::function<void()> onSettings;
    std::function<void(std::vector<TrayIcon> const&)> onTrayIcons;
    std::function<bool(TrayIcon const&)> onTrayActivate;
    // Icon pictures remain owned by TrayBridge; consumers use these identities
    // immediately and must copy an HICON if retaining its pixels.
    std::vector<TrayIcon> TrayIcons() const { return m_trayIcons; }

    StatusBar(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance) : m_gpu(gpu) {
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
        LiquidStyle style{};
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
        m_hover = c.CreateSpriteVisual();
        m_hover.Brush(c.CreateColorBrush(Argb(0x26FFFFFF)));
        m_hoverShape = c.CreateRoundedRectangleGeometry();
        m_hover.Clip(c.CreateGeometricClip(m_hoverShape));
        m_hover.Opacity(0);
        m_root.Children().InsertAtTop(m_hover);
        m_content = c.CreateContainerVisual();
        m_root.Children().InsertAtTop(m_content);
        m_menu = std::make_unique<GlassMenu>(gpu, wallpaper, instance);
        m_ghost = std::make_unique<DragGhost>(instance);
        m_mirror = std::make_unique<TrayMenuMirror>();
        m_trayMenu = std::make_unique<GlassMenu>(gpu, wallpaper, instance);  // (an icon's menu over the open grid)
        LoadPins();
        m_desktop = std::make_unique<DesktopStack>(gpu, wallpaper, instance);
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
        if (TrayBridgeEnabled()) m_tray = std::make_unique<TrayBridge>(m_hwnd, kTrayMessage);
        m_services->ForegroundChanged(GetForegroundWindow());
        SetTimer(m_hwnd, kSecondTimer, 1000, nullptr);  // the clock (redraws only when the minute changes) and the IME mode
        SetTimer(m_hwnd, kBatteryTimer, 60000, nullptr);
        if (StatusBarReserves()) {
            m_strip = std::make_unique<StripHelper>();  // (strip_reserver.h: `ydesk.exe --strip`)
            m_appbar = m_strip->Started();
        }
        FollowGlassMode();
        Rebuild();
        Place();
        Log(L"Status bar: shown (%ls)", m_appbar ? L"reserving its strip" : L"floating");
    }

    ~StatusBar() {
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

    // Hidden with the dock while a full-screen app is in front.
    void SetFullscreen(bool fullscreen) {
        if (fullscreen == m_fullscreen) return;
        m_fullscreen = fullscreen;
        m_behind->SetSuspended(fullscreen);
        ShowWindow(m_hwnd, fullscreen ? SW_HIDE : SW_SHOWNOACTIVATE);
        if (!fullscreen) Settle(0);  // the game gave the screen back (its mode, the desktop's frames) a moment later than this notice
    }
    // After a full-screen app or a display change: placed, sampled and drawn again at once and twice more as the desktop
    // comes back (a remnant of the bar's old picture stayed on screen otherwise).
    void Settle(int step) {
        KillTimer(m_hwnd, kSettleTimer);
        if (m_fullscreen) return;
        m_settleStep = step;
        Place();
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        m_behind->Update(m_hwnd, m_window);
        Redraw();
        static constexpr UINT delays[] = {200, 700, 1800};
        if (step < 3) SetTimer(m_hwnd, kSettleTimer, delays[step], nullptr);
    }

private:
public:
    void StepVolume(int steps) { if (m_services) m_services->StepVolume(steps); }
    bool VolumeNow(int& percent, bool& muted) { if (!m_services) return false; auto s = m_services->Snapshot(); percent = s.volume; muted = s.muted; return percent >= 0; }  // the wheel over the dock (main routes it here)
    // `ydesk.exe --show-panel controls|wifi|media|calendar|none` (development checks): opens one of the panels.
    static constexpr UINT kShowPanelMessage = WM_APP + 44;
    static constexpr UINT kStripNoticeMessage = WM_APP + 41;  // (= kAppBarMessage: the strip helper passes Windows' notices on)

private:
    static constexpr UINT kStatusMessage = WM_APP + 40, kAppBarMessage = WM_APP + 41, kRedrawMessage = WM_APP + 42, kFrontMessage = WM_APP + 43;
    static constexpr UINT kTrayMessage = WM_APP + 45;
    static constexpr UINT kToolsMessage = WM_APP + 46;
    POINT m_toolsAnchor{};
    HWND m_toolsTarget{};
    static constexpr UINT_PTR kSecondTimer = 1, kBatteryTimer = 2, kRedrawTimer = 3, kTrayTimer = 4, kSpaceTimer = 5, kSettleTimer = 6;
    bool m_spaceActive = false;
    // Dips: the strip, its capsules, the gaps.
    static constexpr float kBarH = 28, kIslandH = 24, kIslandTop = 2, kSide = 8, kPadX = 11, kGap = 13, kText = 12.5f, kGlyph = 13.5f;

    enum class Kind { Logo, TaskManager, Folder, App, Tray, TrayMore, Media, Input, Network, Volume, Battery, Clock };
    // The left end: Y, Task Manager, the Desktop folder (back as in the old menu bar, user 2026-11-06),
    // the app in front. Everything else is on the right.
    static bool IsLeft(Kind k) { return k == Kind::Logo || k == Kind::TaskManager || k == Kind::Folder || k == Kind::App; }
    struct Item {
        Kind kind;
        int tray = -1;  // Tray: which of m_trayIcons
        wuc::SpriteVisual glyph{nullptr}, label{nullptr};
        float width = 0;
        D2D1_RECT_F box{};  // window px
        bool shown = true;
    };

    float Px(float d) const { return d * m_scale; }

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
        auto surface = m_gpu.SurfaceFromBitmap(bitmap, px);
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
        struct Snapshot {
            std::vector<TrayIcon> icons;
            ~Snapshot() { for (auto& icon : icons) if (icon.icon) DestroyIcon(icon.icon); }
        };
        auto snapshot = std::make_shared<Snapshot>();
        snapshot->icons = m_trayIcons;
        for (auto& icon : snapshot->icons) icon.icon = icon.icon ? CopyIcon(icon.icon) : nullptr;
        std::vector<MenuItem> items;
        int px = static_cast<int>(std::lround(Px(20)));
        for (size_t t = 0; t < snapshot->icons.size(); t++) {
            if (Pinned(snapshot->icons[t])) continue;
            std::wstring tip = TrayName(snapshot->icons[t]);
            for (auto& ch : tip)
                if (ch == L'\r') ch = L' ';
            items.push_back(MenuItem::Icon(IconSurface(snapshot->icons[t].icon, px), tip, static_cast<int>(t) + 1));
        }
        if (items.empty()) return;
        POINT at = i >= 0 ? Below(i) : PanelAnchor();
        m_menu->ShowGrid(std::move(items), 5, at, [this, at, snapshot](int id) {
            if (id >= 1 && id <= static_cast<int>(snapshot->icons.size())) ActivateTrayIcon(snapshot->icons[id - 1], at, false);
        }, keyboard, true);
        m_menu->OnContext([this, at, snapshot](int id) {
            if (id >= 1 && id <= static_cast<int>(snapshot->icons.size())) ShowTrayItemMenu(snapshot->icons[id - 1], CursorOr(at));
        });
        m_menu->OnClosed([this] { m_trayMenu->Close(); m_mirror->Cancel(); });
        m_menu->OnDrag([this, snapshot](int id, int phase, POINT pt) {
            if (id < 1 || id > static_cast<int>(snapshot->icons.size())) return m_ghost->Hide();
            auto const& icon = snapshot->icons[id - 1];
            if (phase == GlassMenu::kDragStart) m_ghost->Show(icon.icon, static_cast<int>(std::lround(Px(24))), pt);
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
        m_mirror->Read(icon, at, [this, icon, at](std::vector<MirroredItem> mirrored) {
            if (m_menu->GridOpen()) m_menu->KeepGridForContext(m_trayMenu->Hwnd(), m_mirror->ProviderPid());
            if (mirrored.empty()) {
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
            bool overGrid = m_menu->GridOpen();
            auto& menu = overGrid ? *m_trayMenu : *m_menu;
            menu.ShowAbove(std::move(items), at, [this, icon, at, pinned, paths](int id) {
                if (id == 1) SetPinned(icon, !pinned);
                else if (id >= 100 && id - 100 < static_cast<int>(paths.size())) m_mirror->Choose(icon, at, paths[id - 100]);
            }, false, true);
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
        DWORD pid = 0;
        GetWindowThreadProcessId(t.hwnd, &pid);
        std::wstring exe;
        if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            wchar_t buf[MAX_PATH]{};
            DWORD n = MAX_PATH;
            if (QueryFullProcessImageNameW(h, 0, buf, &n)) exe.assign(buf, n);
            CloseHandle(h);
        }
        if (auto slash = exe.find_last_of(L"\\/"); slash != std::wstring::npos) exe = exe.substr(slash + 1);
        for (auto& ch : exe) ch = static_cast<wchar_t>(towlower(ch));
        return exe + L":" + std::to_wstring(t.uid);
    }
    bool Pinned(TrayIcon const& t) const { return std::find(m_pins.begin(), m_pins.end(), PinKey(t)) != m_pins.end(); }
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
        auto it = std::find(m_pins.begin(), m_pins.end(), key);
        if (keep && it == m_pins.end()) m_pins.push_back(key);
        if (!keep && it != m_pins.end()) m_pins.erase(it);
        std::wstring all;
        for (auto const& k : m_pins) all += (all.empty() ? L"" : L"|") + k;
        WritePrivateProfileStringW(L"statusbar", L"pins", all.c_str(), SettingsPath().c_str());
        Log(L"Status bar: %ls kept in the bar (%zu kept)", keep ? L"icon" : L"icon no longer", m_pins.size());
        Rebuild();
        Redraw();
    }
    // A drop on the bar (a little slack below it).
    bool OverBar(POINT pt) const {
        return pt.x >= m_window.left && pt.x < m_window.right && pt.y >= m_window.top && pt.y < m_window.bottom + static_cast<LONG>(Px(10));
    }

    static POINT CursorOr(POINT fallback) {
        POINT p{};
        return GetCursorPos(&p) ? POINT{p.x, p.y + 6} : fallback;
    }
    POINT CentreOf(int i) const {
        auto const& b = m_items[i].box;
        return {m_window.left + static_cast<LONG>((b.left + b.right) / 2), m_window.top + static_cast<LONG>((b.top + b.bottom) / 2)};
    }

    wuc::SpriteVisual Text(std::wstring const& text, float size, DWRITE_FONT_WEIGHT weight, wchar_t const* family, float alpha = 0.96f) {
        auto const& c = m_gpu.Compositor();
        auto visual = c.CreateSpriteVisual();
        if (text.empty()) return visual;
        auto t = m_gpu.MakeText(text, Px(size), D2D1::ColorF(1, 1, 1, alpha), weight, family, 0);
        if (t.surface) {
            visual.Brush(c.CreateSurfaceBrush(t.surface));
            visual.Size({t.width, t.height});
            SetTextHalo(visual, 0.42f, Px(4));
        }
        return visual;
    }

    // Segoe Fluent Icons glyphs for each state.
    static wchar_t const* NetworkGlyph(StatusSnapshot const& s) {
        if (s.net == NetKind::None) return L"\xF384";  // offline
        if (s.net == NetKind::Ethernet) return L"\xE839";
        if (s.net == NetKind::Cellular) return L"\xEC3B";
        static wchar_t const* const wifi[] = {L"\xE871", L"\xE872", L"\xE873", L"\xE874", L"\xE701", L"\xE701"};
        if (s.net == NetKind::Wifi) return wifi[std::clamp(s.bars, 0, 5)];
        return L"\xE774";  // globe: not known yet
    }
    static wchar_t const* VolumeGlyph(StatusSnapshot const& s) {
        if (s.volume < 0) return L"\xE7F3";  // no speaker
        if (s.muted || s.volume == 0) return L"\xE74F";
        return s.volume < 34 ? L"\xE993" : s.volume < 67 ? L"\xE994" : L"\xE995";
    }
    static std::wstring BatteryGlyph(StatusSnapshot const& s) {
        int step = std::clamp((s.battery + 5) / 10, 0, 10);
        wchar_t g = s.charging ? (step == 10 ? 0xE83E : static_cast<wchar_t>(0xE85A + step)) : (step == 10 ? 0xE83F : static_cast<wchar_t>(0xE850 + step));
        return std::wstring(1, g);
    }

    // Builds every item's visuals from the latest snapshot.
    void Rebuild() {
        m_content.Children().RemoveAll();
        m_items.clear();
        auto s = m_services->Snapshot();
        auto add = [&](Kind kind, std::wstring const& glyph, std::wstring const& label, bool shown = true, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL) {
            Item item{kind};
            item.shown = shown;
            if (!glyph.empty()) item.glyph = Text(glyph, kGlyph, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
            if (!label.empty()) item.label = Text(label, kText, weight, L"Segoe UI Variable Text");
            float w = 0;
            if (item.glyph) w += item.glyph.Size().x;
            if (item.glyph && item.label) w += Px(5);
            if (item.label) w += item.label.Size().x;
            item.width = w;
            for (auto const& v : {item.glyph, item.label})
                if (v && shown) m_content.Children().InsertAtTop(v);
            m_items.push_back(std::move(item));
        };
        add(Kind::Logo, L"", L"Y", true, DWRITE_FONT_WEIGHT_BOLD);
        add(Kind::TaskManager, L"\xE9D9", L"");
        add(Kind::Folder, L"\xE8B7", L"");
        add(Kind::App, L"", s.app.empty() ? std::wstring(L"Desktop") : s.app, true, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        // Other apps' tray icons (tray_bridge.h), in the order they came; the rest behind "+N".
        m_trayIcons = m_tray ? m_tray->Icons() : std::vector<TrayIcon>{};
        std::erase_if(m_trayIcons, RedundantSystemTrayIcon);
        // Windows' own extras (Explorer's: Safely Remove Hardware, microphone in use...) go last,
        // so the bar shows the apps first and those wait behind "+N".
        DWORD explorer = 0;
        if (HWND real = ExplorerTaskbar()) GetWindowThreadProcessId(real, &explorer);
        std::stable_partition(m_trayIcons.begin(), m_trayIcons.end(), [explorer](TrayIcon const& t) {
            DWORD pid = 0;
            GetWindowThreadProcessId(t.hwnd, &pid);
            return pid != explorer;
        });
        if (onTrayIcons) onTrayIcons(m_trayIcons);
        int px = static_cast<int>(std::lround(Px(16)));
        // Only the icons kept in the bar (in the order they were kept); the rest behind a small ▾,
        // in the tray grid (user 11:15: "状态栏不要显示应用，就做成一个小倒三角").
        std::vector<int> kept;
        for (auto const& key : m_pins)
            for (size_t t = 0; t < m_trayIcons.size(); t++)
                if (PinKey(m_trayIcons[t]) == key && std::find(kept.begin(), kept.end(), static_cast<int>(t)) == kept.end()) kept.push_back(static_cast<int>(t));
        for (int t : kept) {
            Item item{Kind::Tray};
            item.tray = t;
            item.glyph = m_gpu.Compositor().CreateSpriteVisual();
            if (auto surface = IconSurface(m_trayIcons[t].icon, px)) {
                auto brush = m_gpu.Compositor().CreateSurfaceBrush(surface);
                brush.Stretch(wuc::CompositionStretch::Uniform);
                item.glyph.Brush(brush);
            }
            item.glyph.Size({static_cast<float>(px), static_cast<float>(px)});
            item.width = static_cast<float>(px);
            m_content.Children().InsertAtTop(item.glyph);
            m_items.push_back(std::move(item));
        }
        if (m_trayIcons.size() > kept.size()) add(Kind::TrayMore, L"\xEDDC", L"");  // (Segoe Fluent Icons: CaretDownSolid8)
        std::wstring track = s.title;
        if (!s.artist.empty()) track += L" \x00B7 " + s.artist;
        if (track.size() > 34) track = track.substr(0, 33) + L"\x2026";
        add(Kind::Media, s.playing ? L"\xE769" : L"\xE768", track, false);  // (not in the bar: user 12:25 "把这个播放栏去除"; Win+A has the media card)
        add(Kind::Input, L"", s.input, !s.input.empty(), DWRITE_FONT_WEIGHT_SEMI_BOLD);
        add(Kind::Network, NetworkGlyph(s), L"");
        add(Kind::Volume, VolumeGlyph(s), L"");
        add(Kind::Battery, BatteryGlyph(s), s.battery >= 0 ? std::to_wstring(s.battery) + L"%" : L"", s.battery >= 0);
        add(Kind::Clock, L"", s.date + L"   " + s.time, true, DWRITE_FONT_WEIGHT_SEMI_BOLD);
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
                     SWP_NOACTIVATE | (m_fullscreen ? 0 : SWP_SHOWWINDOW));
        m_root.Size({static_cast<float>(want.right - want.left), static_cast<float>(want.bottom - want.top)});
        m_behind->Update(m_hwnd, want);
        Layout();
    }

    // Left island from the left edge, right island from the right; the glass under each.
    void Layout() {
        if (m_window.right <= m_window.left) return;
        float W = static_cast<float>(m_window.right - m_window.left), top = Px(kIslandTop), h = Px(kIslandH);
        constexpr float rightGap = 36;
        auto place = [&](Item& item, float x, float gap) {
            float cy = top + h / 2;
            item.box = {x - Px(gap) / 2, top, x + item.width + Px(gap) / 2, top + h};
            wchar_t const* anchor = item.kind == Kind::Input ? L"YDesk.InputAnchorRight" :
                                    (item.kind == Kind::Volume || item.kind == Kind::Battery) ? L"YDesk.QuickSettingsAnchorRight" :
                                    item.kind == Kind::Clock ? L"YDesk.NotificationsAnchorRight" : nullptr;
            // Popup alignment follows the visible module, not its expanded hit area.
            if (anchor) SetPropW(m_hwnd, anchor, reinterpret_cast<HANDLE>(static_cast<INT_PTR>(m_window.left + static_cast<LONG>(std::lround(x + item.width)))));
            float at = x;
            if (item.glyph) {
                auto sz = item.glyph.Size();
                item.glyph.Offset({std::round(at), std::round(cy - sz.y / 2), 0});
                at += sz.x + Px(5);
            }
            if (item.label) {
                auto sz = item.label.Size();
                item.label.Offset({std::round(at), std::round(cy - sz.y / 2), 0});
            }
        };
        // Left: Y, then the app's name.
        float x = Px(kSide) + Px(kPadX);
        for (auto& item : m_items) {
            if (!IsLeft(item.kind)) continue;
            place(item, x, kGap);
            x += item.width + Px(kGap);
        }
        m_leftBox = {Px(kSide), top, x - Px(kGap) + Px(kPadX), top + h};
        // Right: measured first, then laid out from its left end.
        float width = 0;
        int count = 0;
        for (auto const& item : m_items)
            if (!IsLeft(item.kind) && item.shown) width += item.width, count++;
        width += Px(rightGap) * std::max(0, count - 1) + 2 * Px(kPadX);
        m_rightBox = {W - Px(kSide) - width, top, W - Px(kSide), top + h};
        x = m_rightBox.left + Px(kPadX);
        for (auto& item : m_items) {
            if (IsLeft(item.kind) || !item.shown) continue;
            place(item, x, rightGap);
            x += item.width + Px(rightGap);
        }
        // One rectangle of glass across the whole bar, edge to edge, top to bottom.
        POINT origin{m_window.left, m_window.top};
        float barL = 0, barR = W, barH = Px(kBarH);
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
        UpdateHover();
    }

    void UpdateHover() {
        if (m_hot < 0 || m_hot >= static_cast<int>(m_items.size()) || !m_items[m_hot].shown) {
            m_hover.Opacity(0);
            return;
        }
        auto b = m_items[m_hot].box;
        // Wi-Fi, sound and battery all open Win+A: one plate over the three (user 12:25: "把wifi、
        // 音量、电池三个图标的选中集合到一起").
        auto quick = [](Kind k) { return k == Kind::Network || k == Kind::Volume || k == Kind::Battery; };
        if (quick(m_items[m_hot].kind))
            for (auto const& item : m_items)
                if (item.shown && quick(item.kind)) {
                    b.left = std::min(b.left, item.box.left);
                    b.right = std::max(b.right, item.box.right);
                }
        float inset = Px(2);
        m_hover.Offset({b.left, b.top + inset, 0});
        m_hover.Size({b.right - b.left, b.bottom - b.top - 2 * inset});
        m_hoverShape.Size({b.right - b.left, b.bottom - b.top - 2 * inset});
        m_hoverShape.CornerRadius({Px(9), Px(9)});
        m_hover.Opacity(1);
    }

    int ItemAt(float x, float y) const {
        for (size_t i = 0; i < m_items.size(); i++) {
            auto const& b = m_items[i].box;
            if (m_items[i].shown && x >= b.left && x < b.right && y >= b.top - Px(4) && y < b.bottom + Px(4)) return static_cast<int>(i);
        }
        // (between Wi-Fi, sound and battery: still their one plate)
        int first = -1;
        float left = 0, right = 0;
        for (size_t i = 0; i < m_items.size(); i++) {
            auto k = m_items[i].kind;
            if (!m_items[i].shown || (k != Kind::Network && k != Kind::Volume && k != Kind::Battery)) continue;
            if (first < 0) first = static_cast<int>(i), left = m_items[i].box.left, right = m_items[i].box.right;
            left = std::min(left, m_items[i].box.left);
            right = std::max(right, m_items[i].box.right);
        }
        if (first >= 0 && x >= left && x < right && y >= m_items[first].box.top - Px(4) && y < m_items[first].box.bottom + Px(4)) return first;
        return -1;
    }

    POINT Below(int i) const {
        auto const& b = m_items[i].box;
        // GlassMenu centres the tray/language popup on this point. Using the old
        // left-island gap here shifted it away from the right-side module.
        if (!IsLeft(m_items[i].kind))
            return {m_window.left + static_cast<LONG>(std::lround((b.left + b.right) / 2)),
                    m_window.bottom + static_cast<LONG>(std::lround(Px(8)))};
        return {m_window.left + static_cast<LONG>(b.left + Px(kGap) / 2), m_window.top + static_cast<LONG>(b.bottom + Px(4))};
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
            case Kind::Logo:
            case Kind::App: ShowYDeskMenu(Below(0)); break;
            case Kind::TaskManager: ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL); break;
            // What is really on the desktop: its files and folders (not app shortcuts), in a glass box.
            case Kind::Folder: m_desktop->Toggle(Below(i)); break;
            case Kind::Tray: ActivateTrayIcon(m_trayIcons[m_items[i].tray], CentreOf(i), false); break;
            case Kind::TrayMore:
                if (!m_menu->GridJustClosed()) ShowTrayMenu(i, false);  // (a second click closes it: the outside click did)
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
            case Kind::Clock:
                m_centre->Dismiss();
                m_clipboard->Dismiss();
                m_calendar->Dismiss();
                PressWinChord('N');
                break;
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
        enum { kApps = 1, kDesktop, kTaskManager, kTools, kSettings, kToolkit, kGlass = 10, kQuit = 20 };
        m_toolsTarget = GetForegroundWindow();
        m_toolsAnchor = at;
        int mode = static_cast<int>(CurrentGlassMode());
        std::vector<MenuItem> items;
        items.push_back(MenuItem::Command(Ui().apps, kApps));
        items.push_back(MenuItem::Command(Ui().tabDesktop, kDesktop));
        items.push_back(MenuItem::Command(Ui().taskManager, kTaskManager));
        items.push_back(MenuItem::Command(ToolText(L"Tools", L"工具"), kTools));
        items.push_back(MenuItem::Command(ToolText(L"YDesk Settings", L"YDesk 设置"), kSettings));
        items.push_back(MenuItem::Command(L"YDesk Toolkit", kToolkit));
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
            }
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
        }, true, true);
    }

    // The glass button applies to the bar as to the dock (Dark dims it).
    void FollowGlassMode() {
        int epoch = GlassModeEpoch();
        if (epoch == m_modeEpoch) return;
        m_modeEpoch = epoch;
        float dark = CurrentGlassMode() == GlassMode::Dark ? 1.0f : 0.0f;
        m_barGlass->SetDepth(dark);
    }

    void Redraw() {
        if (m_fullscreen) return;
        PerfScope perf(L"StatusBar: glass redraw");
        FollowGlassMode();
        m_barGlass->Redraw();
    }
    void Queue() {
        if (m_fullscreen) return;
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
                m_services->Handle(part);
                m_centre->OnStatus(part);
                m_calendar->OnStatus(part);
                m_clipboard->OnStatus(part);
                if (part == StatusPart::Volume) {  // a change of the system volume (this wheel, the keys, the panel): the glass indicator
                    int percent = -1; bool muted = false;
                    if (VolumeNow(percent, muted)) { if (m_volumeSeen && onVolumeChanged) onVolumeChanged(percent, muted); m_volumeSeen = true; }
                }
                if (part >= StatusPart::Clock && part <= StatusPart::App) Rebuild();
                return 0;
            }
            case kFrontMessage: m_services->ForegroundChanged(GetForegroundWindow()); return 0;
            case kTrayMessage: SetTimer(m_hwnd, kTrayTimer, 120, nullptr); return 0;  // (a burst of icon changes: drawn once)
            case WM_LBUTTONDBLCLK: {
                int i = ItemAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
                if (i >= 0 && m_items[i].kind == Kind::Tray) ActivateTrayIcon(m_trayIcons[m_items[i].tray], CentreOf(i), true);
                return 0;
            }
            case kShowPanelMessage:
                m_centre->Dismiss();
                m_calendar->Dismiss();
                m_input->Dismiss();  // (development checks: the input list is shown by "7" without Windows held, so it stays until "0")
                if (wp >= 1 && wp <= 3) m_centre->Toggle(PanelAnchor(), static_cast<int>(wp) - 1);
                if (wp == 4) m_calendar->Toggle(PanelAnchor());
                if (wp == 5) OpenClipboard();
                if (wp == 6) OpenVoice();
                if (wp == 8) m_toolkit->OpenCentred();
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
                    m_services->Tick();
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
                    Rebuild();
                    Redraw();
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
                m_pressed = i >= 0 && m_items[i].kind == Kind::Tray ? i : -1;
                GetCursorPos(&m_pressAt);
                return 0;
            }
            case WM_CAPTURECHANGED:
                if (m_draggingIcon && reinterpret_cast<HWND>(lp) != m_hwnd) {
                    m_draggingIcon = false;
                    m_pressed = -1;
                    m_ghost->Hide();
                }
                return 0;
            case WM_MOUSEMOVE: {
                if (m_pressed >= 0 && (wp & MK_LBUTTON)) {
                    // A kept tray icon pulled off the bar: dropped below it, it goes back to the tray grid.
                    POINT at{};
                    GetCursorPos(&at);
                    if (!m_draggingIcon && (std::abs(at.x - m_pressAt.x) > Px(6) || std::abs(at.y - m_pressAt.y) > Px(6))) {
                        m_draggingIcon = true;
                        SetCapture(m_hwnd);
                        m_ghost->Show(m_trayIcons[m_items[m_pressed].tray].icon, static_cast<int>(std::lround(Px(24))), at);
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
                    m_hot = hot;
                    UpdateHover();
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                m_tracking = false;
                m_hot = -1;
                UpdateHover();
                return 0;
            case WM_LBUTTONUP: {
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
                if (hit >= 0 && m_items[hit].kind == Kind::Tray) {  // the app's own menu on glass, and no longer keeping it here
                    ShowTrayItemMenu(m_trayIcons[m_items[hit].tray], Below(hit));
                    return 0;
                }
                POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ClientToScreen(m_hwnd, &at);
                ShowYDeskMenu({at.x, m_window.top + static_cast<LONG>(Px(kIslandTop + kIslandH + 4))});
                return 0;
            }
            case WM_MOUSEWHEEL: {
                // The wheel over the right island sets the volume (2 % a notch).
                POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ScreenToClient(m_hwnd, &at);
                if (at.x >= m_rightBox.left) {
                    m_wheel += GET_WHEEL_DELTA_WPARAM(wp);
                    int steps = m_wheel / WHEEL_DELTA;
                    m_wheel -= steps * WHEEL_DELTA;
                    if (steps) m_services->StepVolume(steps);
                }
                return 0;
            }
            case kAppBarMessage:
                if (wp == ABN_POSCHANGED) Place();
                else if (wp == ABN_FULLSCREENAPP) SetFullscreen(lp != 0);
                return 0;
            case WM_ACTIVATE:
                return 0;
            case WM_DISPLAYCHANGE:
            case WM_SETTINGCHANGE:
                if (msg == WM_SETTINGCHANGE && lp && wcscmp(reinterpret_cast<wchar_t const*>(lp), L"intl") == 0) m_services->Tick();  // date/time format
                if (msg == WM_DISPLAYCHANGE) { Place(); Settle(0); }
                return 0;
            case WM_DPICHANGED: {
                m_scale = HIWORD(wp) / 96.0f;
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
    wuc::SpriteVisual m_hover{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_hoverShape{nullptr};
    std::unique_ptr<BehindWindows> m_behind;
    std::unique_ptr<LiquidGlass> m_barGlass;  // one thin strip across the top
    std::unique_ptr<GlassMenu> m_menu;
    std::unique_ptr<DesktopStack> m_desktop;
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
    std::vector<std::wstring> m_pins;  // the tray icons kept in the bar (PinKey)
    std::unique_ptr<DragGhost> m_ghost;
    std::unique_ptr<TrayMenuMirror> m_mirror;  // the apps' own tray menus on YDesk's glass
    std::unique_ptr<GlassMenu> m_trayMenu;
    int m_pressed = -1;  // a kept tray icon the left button went down on (dragged off the bar: no longer kept)
    POINT m_pressAt{};
    bool m_draggingIcon = false;
    std::vector<KeyboardChoice> m_layouts;
    std::vector<Item> m_items;
    D2D1_RECT_F m_leftBox{}, m_rightBox{};
    RECT m_window{};
    HWINEVENTHOOK m_front = nullptr;
    int m_hot = -1, m_wheel = 0, m_modeEpoch = -1;
    ULONGLONG m_drawnAt = 0, m_activationPressAt = 0;
    int m_settleStep = 0;
    bool m_appbar = false, m_fullscreen = false, m_tracking = false, m_queued = false;
    std::unique_ptr<StripHelper> m_strip;  // (the process holding the top strip under the bar)
    static inline StatusBar* s_bar = nullptr;
};

}  // namespace ydesk
