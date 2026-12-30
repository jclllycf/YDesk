// YDesk's menus (the dock's right-click menu, Win+X) on the dock's own liquid
// glass: what is behind shows through, bent at the edges, under a light or
// dark veil (by the Windows theme) that keeps the text readable; the dock's
// corner radius; a faint grey rounded plate under the item in hand, as in
// the menu bar's menus. Keyboard (arrows, Enter, Esc) and mouse; closes on a
// click elsewhere.
// One window, reused: it opens above a point (the dock icon it belongs to).
#pragma once

#include "behind_windows.h"
#include "glass.h"
#include "adaptive_material.h"
#include "scene_backdrop.h"
#include "glass_opening.h"
#include "glass_tip.h"
#include "hidden_capture.h"
#include "launchpad_material.h"
#include "liquid_glass.h"
#include "log.h"
#include "menu_context.h"
#include "text_frost.h"

#include <imm.h>
#include <windowsx.h>

#include <algorithm>
#include <cwctype>
#include <functional>
#include <string>
#include <vector>

namespace ydesk {

struct MenuItem {
    enum class Kind { Command, Header, Separator };
    Kind kind = Kind::Command;
    std::wstring text, detail;  // detail: right-aligned, quieter (a window count, a shortcut)
    int id = 0;
    bool checked = false, enabled = true;
    // Access key (Windows' own letter, as in its Win+X menu): pressing it chooses the item; on a
    // header it opens that header's section, whose items answer their own letters until Esc.
    wchar_t key = 0;
    MenuItem Key(wchar_t letter) const {
        MenuItem m = *this;
        m.key = letter;
        return m;
    }

    static MenuItem Command(std::wstring text, int id, bool checked = false, bool enabled = true) {
        MenuItem m;
        m.text = std::move(text);
        m.id = id;
        m.checked = checked;
        m.enabled = enabled;
        return m;
    }
    static MenuItem Header(std::wstring text) {
        MenuItem m;
        m.kind = Kind::Header;
        m.text = std::move(text);
        return m;
    }
    static MenuItem Separator() {
        MenuItem m;
        m.kind = Kind::Separator;
        return m;
    }
    // A cell of a grid (ShowGrid): a picture, its name as the tooltip.
    wuc::CompositionDrawingSurface icon{nullptr};
    static MenuItem Icon(wuc::CompositionDrawingSurface icon, std::wstring tip, int id) {
        MenuItem m = Command(std::move(tip), id);
        m.icon = std::move(icon);
        return m;
    }
};

// A menu or panel closing while it still has the keyboard gives it back to the
// window that was in front before it opened; otherwise Windows would pick
// the next window down, which may be any app.
inline void HandBack(HWND self, HWND previous) {
    if (GetForegroundWindow() != self || !previous || previous == self || !IsWindow(previous) || !IsWindowVisible(previous) || IsIconic(previous)) return;
    SetForegroundWindow(previous);
}

class GlassMenu {
public:
    static constexpr wchar_t kClassName[] = L"YDeskMenu";

    // `material`: the Dock's (its menus, Win+X) or the Apps folders' (menu bar).
    GlassMenu(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance, Material material = Material::Dock, bool wallpaperOnly = false,
              HWND owner = nullptr)
        : m_gpu(gpu), m_material(material), m_wallpaper(wallpaper), m_instance(instance) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &GlassMenu::StaticProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClassName, L"YDesk Menu", WS_POPUP, 0, 0, 1,
                                 1, owner, nullptr, instance, this);
        DWORD corner = 1;  // DWMWCP_DONOTROUND: the glass draws its own shape
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        m_scale = GetDpiForWindow(m_hwnd) / 96.0f;
        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)));
        m_root = c.CreateContainerVisual();
        m_target.Root(m_root);
        LiquidStyle style = PanelStyle(kRadius);
        if (!wallpaperOnly) m_behind = std::make_unique<BehindWindows>(gpu);
        m_glass = std::make_unique<LiquidGlass>(gpu, wallpaper, m_behind.get(), style, m_scale);
        m_root.Children().InsertAtTop(m_glass->Visual());
        m_body = c.CreateContainerVisual();
        m_root.Children().InsertAtTop(m_body);
        m_veil = c.CreateSpriteVisual();
        m_veilBrush = c.CreateColorBrush(Argb(0));
        m_veilShape = c.CreateRoundedRectangleGeometry();
        m_veil.Clip(c.CreateGeometricClip(m_veilShape));
        m_body.Children().InsertAtTop(m_veil);
        if (material == Material::Folder && !m_glass->OwnsRim()) {  // (the glass field draws its own edge)
            m_rim.Make(c, Px(1.2f));
            m_body.Children().InsertAtTop(m_rim.visual);
        }
        // The frost under each line of text, beneath the gliding plate so the
        // plate stays crisp.
        m_frost = std::make_unique<TextFrost>(gpu, m_scale);
        m_viewport = c.CreateContainerVisual();
        m_viewportClip = c.CreateInsetClip(Px(kMargin), Px(kMargin), Px(kMargin), Px(kMargin));
        m_viewport.Clip(m_viewportClip);
        m_body.Children().InsertAtTop(m_viewport);
        m_scrollContent = c.CreateContainerVisual();
        m_viewport.Children().InsertAtTop(m_scrollContent);
        m_frostLayer = c.CreateContainerVisual();
        m_scrollContent.Children().InsertAtTop(m_frostLayer);
        m_pill = c.CreateShapeVisual();
        m_pillShape = c.CreateRoundedRectangleGeometry();
        m_pillInk = c.CreateSpriteShape(m_pillShape);
        m_pill.Shapes().Append(m_pillInk);
        m_pillInk.FillBrush(SelectionHighlight(c));
        m_pill.Opacity(0);
        m_scrollContent.Children().InsertAtTop(m_pill);
        // List feedback stays on the row under the pointer. The grid keeps its
        // short glide between app icons.
        auto ease = c.CreateCubicBezierEasingFunction({0.22f, 1.0f}, {0.36f, 1.0f});
        m_pillMotion = c.CreateImplicitAnimationCollection();
        auto glide = c.CreateVector3KeyFrameAnimation();
        glide.InsertExpressionKeyFrame(1.0f, L"this.FinalValue", ease);
        glide.Duration(std::chrono::milliseconds(170));
        glide.Target(L"Offset");
        m_pillMotion.Insert(L"Offset", glide);
        auto fade = c.CreateScalarKeyFrameAnimation();
        fade.InsertExpressionKeyFrame(1.0f, L"this.FinalValue", ease);
        fade.Duration(std::chrono::milliseconds(115));
        fade.Target(L"Opacity");
        m_pillFade = c.CreateImplicitAnimationCollection();
        m_pillFade.Insert(L"Opacity", fade);
        m_pillMotion.Insert(L"Opacity", fade);
        m_rows = c.CreateContainerVisual();
        m_scrollContent.Children().InsertAtTop(m_rows);
        wallpaper.Listen([this] { Queue(); });
        if (m_behind) m_behind->onChange = [this] { Queue(); };
    }

    ~GlassMenu() { FrameClock::Stop(this); OutsideClick::Stop(m_hwnd); DestroyWindow(m_hwnd); }

    HWND Hwnd() const { return m_hwnd; }
    bool Visible() const { return m_shown; }
    void DispatchAccessKey(unsigned key) {
        if (m_shown && m_accessKeys && GetForegroundWindow() == m_hwnd)
            SendMessageW(m_hwnd, WM_KEYDOWN, key, 1);
    }
    bool WallpaperOnly() const { return !m_behind; }
    // The tray grid open now, or closed just now (a click on what opened it closes it first: it
    // must not open again at once, user 11:15: "点一下b出现，点第二下消失").
    bool GridOpen() const { return m_shown && m_columns > 0; }
    bool GridJustClosed() const { return m_closedGrid && GetTickCount64() - m_closedAt < 400; }

    // After ShowGrid: an icon dragged out of the grid (phase kDragStart, kDragMove, kDragDrop, kDragCancel;
    // the pointer on the screen). The grid closes on the drop.
    static constexpr int kDragStart = 0, kDragMove = 1, kDragDrop = 2, kDragCancel = 3;

    // Held: a menu of its own is open over it (a tray icon's menu over the grid); it does not close
    // when that menu takes the keyboard. Refocus: back to it once that menu is gone.
    void Hold(bool held) { m_held = held; }
    void KeepGridForContext(HWND child, DWORD provider) {
        if (!GridOpen()) return;
        m_contextChild = child; m_contextProvider = provider; m_held = true;
        OutsideClick::Watch(m_hwnd, kCloseMessage);
    }
    bool ContextContains(POINT at) const { return MenuContextContains(m_hwnd, m_contextChild, m_contextProvider, at); }
    bool DismissedByOutsideClick() const { return m_closedByMouse; }
    void ResumeContextWatch() { if (GridOpen()) OutsideClick::Watch(m_hwnd, kCloseMessage); }
    void Refocus() {
        if (!m_shown) return;
        TakeFocus();
        OutsideClick::Watch(m_hwnd, kCloseMessage);
    }
    // After ShowAbove: called once it closes (chosen, Esc, a click elsewhere).
    void OnClosed(std::function<void()> onClosed) { m_onClosed = std::move(onClosed); }
    void OnDrag(std::function<void(int, int, POINT)> onDrag) { m_onDrag = std::move(onDrag); }

    void ShowDockMenu(std::vector<MenuItem> items, POINT anchor, std::function<void(int)> onCommand) {
        ShowAbove(std::move(items), anchor, std::move(onCommand), false, false, false, true);
    }

    // Opens with its bottom edge centred over the anchor (screen px).
    // Below anchors the top edge. Select-first is for keyboard pickers.
    void ShowAbove(std::vector<MenuItem> items, POINT anchor, std::function<void(int)> onCommand, bool selectFirst,
                   bool below = false, bool trayContext = false, bool dockAttached = false) {
        if (GridOpen()) Close();
        CancelHide();
        m_columns = m_nextColumns;
        m_nextColumns = 0;
        HideTip();
        m_items = std::move(items);
        bool accessKeys = std::ranges::any_of(m_items, [](auto const& item) { return item.key != 0; });
        if (accessKeys != m_accessKeys) {
            // A command menu has no text field. Keep its letters out of IME composition.
            ImmAssociateContextEx(m_hwnd, nullptr, accessKeys ? 0 : IACE_DEFAULT);
            m_accessKeys = accessKeys;
        }
        m_onCommand = std::move(onCommand);
        m_onContext = nullptr;
        m_onDrag = nullptr;
        m_downHere = false;
        m_held = false;
        m_trayContext = trayContext;
        m_contextChild = nullptr; m_contextProvider = 0; m_closedByMouse = false;
        m_onClosed = nullptr;
        m_section = -1;
        m_light = LightTheme();
        MONITORINFO mi{sizeof(mi)};
        if (!GetMonitorInfoW(MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST), &mi)) {
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
            mi.rcMonitor = mi.rcWork;
        }
        RECT const& work = mi.rcWork;
        float margin = Px(kMargin);
        LONG inset = static_cast<LONG>(std::ceil(margin)) + 2;
        // The tray sits under the bar. Its top edge needs less shadow room
        // so the popup window can leave the bar available for a second click.
        // Every menu opened below the bar (not only the tray grid): the bar reserves the top of the work area, so a full
        // shadow margin above the menu pushed it ~44 px below the bar (user, 2026-11-29: "怎么突然离status bar这么远").
        bool attachedGrid = below;
        m_topMargin = attachedGrid ? Px(4) : margin;
        LONG topInset = attachedGrid ? static_cast<LONG>(std::ceil(m_topMargin)) : inset;
        // Let the Dock menu use the reserved strip. Limit its transparent
        // bottom margin so that the popup window cannot intercept Dock clicks.
        float bottomMargin = dockAttached ? Px(4) : margin;
        LONG bottomInset = dockAttached ? static_cast<LONG>(std::ceil(bottomMargin)) : inset;
        LONG bottom = dockAttached ? std::min(mi.rcMonitor.bottom, anchor.y + bottomInset) : work.bottom;
        m_maxW = std::max(1L, work.right - work.left - 2 * inset);
        m_maxH = std::max(1L, bottom - work.top - topInset - bottomInset);
        m_scroll = 0;
        m_scrollContent.Offset({0, 0, 0});
        Build();
        LONG left = std::clamp<LONG>(anchor.x - static_cast<LONG>(m_w / 2), work.left + inset,
                                    std::max(work.left + inset, work.right - inset - static_cast<LONG>(m_w)));
        LONG top = std::clamp<LONG>(below ? anchor.y : anchor.y - static_cast<LONG>(m_h), work.top + topInset,
                                   std::max(work.top + topInset, bottom - bottomInset - static_cast<LONG>(m_h)));
        m_window = {left - static_cast<LONG>(margin), top - static_cast<LONG>(m_topMargin), left + static_cast<LONG>(m_w + margin),
                    top + static_cast<LONG>(m_h + bottomMargin)};
        int ww = m_window.right - m_window.left, wh = m_window.bottom - m_window.top;
        // What is behind where the menu will be decides its veil and its
        // text shadow (adaptive material, regular glass), read once as it opens.
        if (IsWindowVisible(m_hwnd)) ShowWindow(m_hwnd, SW_HIDE);
        RECT screen{left, top, left + static_cast<LONG>(m_w), top + static_cast<LONG>(m_h)};
        m_look = SolveGlass(Glass::Regular, m_behind ? ReadBackdrop(screen) : m_backdropProbe.Read(m_gpu, m_wallpaper, nullptr, screen));
        auto const& look = m_look;
        SetVeil(m_veilBrush, look.veil, false);
        // Wallpaper-only menus retain the original light material. Like Win+X,
        // protect the lettering with localized frost and a soft dark halo.
        if (WallpaperOnly()) { m_veilBrush.Color(Argb(0x20FFFFFF)); m_look.halo = 0.7f; m_look.frost = 1.5f; }
        m_glass->SetAdaptive(look.lo, look.hi, look.shadow);
        m_glass->SetDepth(look.depth);
        m_frost->SetAmount(Px(look.frost));
        if (std::fabs(look.halo - m_halo) > 0.02f) {
            m_halo = look.halo;
            Build();  // the same size; only the text's halo changes
        }
        SetWindowPos(m_hwnd, HWND_TOPMOST, m_window.left, m_window.top, ww, wh, SWP_NOACTIVATE);
        m_root.Size({static_cast<float>(ww), static_cast<float>(wh)});
        m_viewportClip.TopInset(m_topMargin);
        m_viewportClip.BottomInset(bottomMargin);
        m_viewport.Size({m_w + 2 * margin, m_h + m_topMargin + bottomMargin});
        if (m_behind) m_behind->Update(m_hwnd, {left - 8, top - 8, left + static_cast<LONG>(m_w) + 8, top + static_cast<LONG>(m_h) + 8});
        m_glass->Layout(margin, m_topMargin, m_w, m_h, {m_window.left, m_window.top}, static_cast<float>(ww), 1.0f, static_cast<float>(left),
                        static_cast<float>(top));
        m_glass->Redraw();
        m_hover = -1;
        m_pillShown = false;
        m_pill.ImplicitAnimations(nullptr);
        m_pill.Opacity(0);
        m_pill.ImplicitAnimations(m_columns > 0 ? m_pillMotion : m_pillFade);
        // The pointer may already be where the menu opens: nothing is in hand
        // until it moves (a stray click must not pick the item under it).
        HWND owner = GetWindow(m_hwnd, GW_OWNER);
        m_previous = owner ? owner : GetForegroundWindow();
        GetCursorPos(&m_pointerAt);
        m_pointerMoved = false;
        m_mouseFocus = false;
        if (selectFirst) {
            Step(1);
            UpdatePill();
        }
        ShowWindow(m_hwnd, SW_SHOW);
        m_shown = true;
        TakeFocus();
        OutsideClick::Watch(m_hwnd, kCloseMessage);
        Animate(margin + m_w / 2, below ? m_topMargin : m_topMargin + m_h);
    }

    // Windows' tray overflow, on this glass (user, 2026-11-07: Win+B "要还原成原来的托盘形式，只是样式改成
    // ydesk"): the items (MenuItem::Icon) as a grid of icons, up to `columns` a row, each one's name as
    // its tooltip. Arrows move in the grid, Enter is the icon's click; the rest as ShowAbove.
    void ShowGrid(std::vector<MenuItem> items, int columns, POINT anchor, std::function<void(int)> onCommand, bool keyboard, bool below = false) {
        m_nextColumns = std::max(1, columns);
        ShowAbove(std::move(items), anchor, std::move(onCommand), keyboard, below);
    }

    // After ShowAbove: what a right click, Shift+F10 or the Menu key does on an item (as on a
    // Windows tray icon: its own menu). Without it they choose the item.
    void OnContext(std::function<void(int, POINT)> onContext) { m_onContext = std::move(onContext); }

    void Close(bool outsideClick = false) {
        if (!m_shown) return;
        m_closedByMouse = outsideClick;
        m_shown = false;
        m_closedGrid = m_columns > 0;
        m_closedAt = GetTickCount64();
        if (m_dragging) {
            m_dragging = false;
            ReleaseCapture();
        }
        m_pressed = -1;
        if (m_tracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_CANCEL | TME_LEAVE, m_hwnd, 0};
            TrackMouseEvent(&track);
            m_tracking = false;
        }
        HideTip();
        OutsideClick::Stop(m_hwnd);
        HandBack(m_hwnd, m_previous);
        // Fades and settles back into the point it came from, then hides.
        AnimateOut();
        m_hideDue = GetTickCount64() + kHideMs;
        if (!SetTimer(m_hwnd, kHideTimer, kHideMs, nullptr))
            FrameClock::Run(this, [this](float) { return !FinishHide(); });
        m_held = false;
        if (auto onClosed = std::move(m_onClosed)) {
            m_onClosed = nullptr;
            onClosed();
        }
    }

private:
    friend struct BehindWindowsLifecycleTest;
    static constexpr float kRadius = 30, kMargin = 28, kPadX = 8, kPadY = 10, kRowH = 30, kHeaderH = 26, kSeparatorH = 11, kTextX = 34,
                           kMinW = 210, kMaxW = 400, kText = 13.5f;
    static constexpr UINT kRedrawMessage = WM_APP + 1, kCloseMessage = WM_APP + 2;
    static constexpr UINT_PTR kHideTimer = 2;
    static constexpr UINT kHideMs = 170, kCaptureHoldMs = 3500;

    void CancelHide() {
        if (m_hideDue) {
            m_hideDue = 0;
            KillTimer(m_hwnd, kHideTimer);
            FrameClock::Stop(this);
        }
        if (m_behind) m_hiddenCapture.Resume(m_hwnd, *m_behind);
    }

    bool FinishHide() {
        // A queued timer can outlive a rapid close / reopen / close.
        if (!m_hideDue) return true;
        if (GetTickCount64() < m_hideDue) return false;
        m_hideDue = 0;
        KillTimer(m_hwnd, kHideTimer);
        if (!m_shown) {
            m_opening.Stop();
            ShowWindow(m_hwnd, SW_HIDE);
            // The live lens needs its frames through the entire exit animation.
            // Preserve the original reuse interval, measured from Close().
            if (m_behind && !m_shown) {
                auto elapsed = GetTickCount64() - m_closedAt;
                m_hiddenCapture.Hide(m_hwnd, *m_behind, elapsed < kCaptureHoldMs ? kCaptureHoldMs - static_cast<UINT>(elapsed) : 0);
            }
        }
        return true;
    }

    static constexpr float kCell = 40, kIcon = 20;  // the grid's cells and icons (Windows' overflow: about the same)

    struct Row {
        float y = 0, h = 0;
        float x = -1, w = 0;  // a grid cell (x >= 0): its left and width (in the glass)
        wuc::SpriteVisual text{nullptr}, detail{nullptr}, check{nullptr}, line{nullptr};
    };

    float Px(float d) const { return d * m_scale; }

    // Follows the Windows app theme (light: dark text on light frosted glass).
    static bool LightTheme() {
        DWORD light = 1, size = sizeof(light);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD,
                     nullptr, &light, &size);
        return light != 0;
    }

    bool Selectable(int i) const {
        return i >= 0 && i < static_cast<int>(m_items.size()) && m_items[i].kind == MenuItem::Kind::Command && m_items[i].enabled;
    }

    wuc::SpriteVisual TextVisual(std::wstring const& text, float size, D2D1_COLOR_F color, DWRITE_FONT_WEIGHT weight,
                                 wchar_t const* family = L"Segoe UI Variable Display", float maxWidth = 0) {
        auto const& c = m_gpu.Compositor();
        auto visual = c.CreateSpriteVisual();
        auto t = m_gpu.MakeText(text, Px(size), color, weight, family, m_shadow, maxWidth);
        if (t.surface) {
            visual.Brush(c.CreateSurfaceBrush(t.surface));
            visual.Size({t.width, t.height});
            SetTextHalo(visual, m_halo, Px(6));
            if (wcscmp(family, L"Segoe Fluent Icons") != 0) m_frost->Under(visual, m_frostLayer);  // words, not glyphs
        }
        return visual;
    }

    // Lays the items out and draws their text, in the theme's ink.
    void Build() {
        auto const& c = m_gpu.Compositor();
        m_rows.Children().RemoveAll();
        m_frost->Reset();
        m_layout.clear();
        if (m_columns > 0) return BuildGrid();
        float ink = 0.99f;  // white text everywhere
        D2D1_COLOR_F normal = D2D1::ColorF(ink, ink, ink, WallpaperOnly() ? 0.98f : 0.94f), quiet = D2D1::ColorF(ink, ink, ink, WallpaperOnly() ? 0.84f : 0.48f),
                     off = D2D1::ColorF(ink, ink, ink, 0.32f);
        float width = Px(kMinW), y = Px(kPadY);
        float limit = std::min(m_maxW, Px(kMaxW));
        for (auto const& item : m_items) {
            Row row;
            row.y = y;
            std::wstring label = item.text;
            if (item.key) {
                label += L" (";
                label += item.key;
                label += L')';
            }
            if (!item.detail.empty())
                row.detail = TextVisual(item.detail, 12, quiet, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI Variable Display", limit * .32f);
            float details = row.detail ? row.detail.Size().x + Px(24) : 0;
            float textLimit = std::max(1.0f, limit - Px(kTextX + 18) - details);
            if (item.kind == MenuItem::Kind::Separator) {
                row.h = Px(kSeparatorH);
                row.line = c.CreateSpriteVisual();
                row.line.Brush(c.CreateColorBrush(Argb(m_light ? 0x1F000000 : 0x26FFFFFF)));
            } else if (item.kind == MenuItem::Kind::Header) {
                row.h = Px(kHeaderH);
                row.text = TextVisual(label, 11.5f, quiet, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI Variable Display", textLimit);
            } else {
                row.h = Px(kRowH);
                row.text = TextVisual(label, kText, item.enabled ? normal : off, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI Variable Display", textLimit);

                // Segoe Fluent Icons E73E: a check mark.
                if (item.checked) row.check = TextVisual(L"", 12, normal, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
            }
            float need = Px(kTextX) + (row.text ? row.text.Size().x : 0) + (row.detail ? row.detail.Size().x + Px(24) : 0) + Px(18);
            width = std::max(width, need);
            y += row.h;
            m_layout.push_back(row);
        }
        m_w = std::round(std::min(width, limit));
        m_contentH = std::round(y + Px(kPadY));
        m_h = std::min(m_contentH, m_maxH);
        float margin = Px(kMargin);
        for (auto& row : m_layout) {
            float mid = m_topMargin + row.y + row.h / 2;
            if (row.line) {
                row.line.Size({std::max(0.0f, m_w - 2 * Px(16)), std::max(1.0f, Px(0.8f))});
                row.line.Offset({margin + Px(16), std::round(mid), 0});
                m_rows.Children().InsertAtTop(row.line);
            }
            float textX = margin + (m_items[&row - m_layout.data()].kind == MenuItem::Kind::Header ? Px(16) : Px(kTextX));
            for (auto const& v : {row.text}) {
                if (!v) continue;
                v.Offset({std::round(textX), std::round(mid - v.Size().y / 2), 0});
                m_rows.Children().InsertAtTop(v);
            }
            if (row.detail) {
                row.detail.Offset({std::round(margin + m_w - Px(18) - row.detail.Size().x), std::round(mid - row.detail.Size().y / 2), 0});
                m_rows.Children().InsertAtTop(row.detail);
            }
            if (row.check) {
                row.check.Offset({std::round(margin + Px(14)), std::round(mid - row.check.Size().y / 2), 0});
                m_rows.Children().InsertAtTop(row.check);
            }
        }
        m_veil.Brush(m_veilBrush);
        if (m_rim.visual) m_rim.Place(margin, m_topMargin, m_w, m_h, Px(kRadius));
        float rimIn = 0;
        m_veil.Offset({margin + rimIn, m_topMargin + rimIn, 0});
        m_veil.Size({m_w - 2 * rimIn, m_h - 2 * rimIn});
        m_veilShape.Size({m_w - 2 * rimIn, m_h - 2 * rimIn});
        m_veilShape.CornerRadius({Px(kRadius) - rimIn, Px(kRadius) - rimIn});
    }

    // The grid: cells of kCell dips, `m_columns` a row, the icon centred in each.
    void BuildGrid() {
        auto const& c = m_gpu.Compositor();
        float pad = Px(kPadY), cell = Px(kCell), icon = Px(kIcon), margin = Px(kMargin);
        m_columns = std::min(m_columns, std::max(1, static_cast<int>((m_maxW - 2 * pad) / cell)));
        int n = static_cast<int>(m_items.size()), cols = std::max(1, std::min(m_columns, n));
        int rows = std::max(1, (n + cols - 1) / cols);
        m_w = std::min(m_maxW, std::round(cols * cell + 2 * pad));
        m_contentH = std::round(rows * cell + 2 * pad);
        m_h = std::min(m_contentH, m_maxH);
        for (int i = 0; i < n; i++) {
            Row row;
            row.x = pad + (i % cols) * cell;
            row.y = pad + (i / cols) * cell;
            row.w = row.h = cell;
            if (auto const& surface = m_items[i].icon) {
                auto v = c.CreateSpriteVisual();
                v.Brush(c.CreateSurfaceBrush(surface));
                v.Size({icon, icon});
                v.Offset({std::round(margin + row.x + (cell - icon) / 2), std::round(m_topMargin + row.y + (cell - icon) / 2), 0});
                if (!m_items[i].enabled) v.Opacity(0.4f);
                m_rows.Children().InsertAtTop(v);
                row.text = v;
            }
            m_layout.push_back(row);
        }
        m_veil.Brush(m_veilBrush);
        float radius = std::min(Px(kRadius), m_h / 2);
        if (m_rim.visual) m_rim.Place(margin, m_topMargin, m_w, m_h, radius);
        m_veil.Offset({margin, m_topMargin, 0});
        m_veil.Size({m_w, m_h});
        m_veilShape.Size({m_w, m_h});
        m_veilShape.CornerRadius({radius, radius});
    }

    // The name of the icon in hand, under its cell, on a capsule of the Dock's glass (glass_tip.h),
    // as the dock's names (user 11:15: "鼠标悬浮显示也和其它的一样做成玻璃质感").
    void ShowTip(int i) {
        if (m_columns <= 0 || !Selectable(i) || m_items[i].text.empty()) return HideTip();
        if (!m_tip) m_tip = std::make_unique<GlassTip>(m_gpu, m_wallpaper, m_instance);
        auto const& row = m_layout[i];
        float margin = Px(kMargin);
        std::wstring text = m_items[i].text;
        if (auto nl = text.find(L'\n'); nl != std::wstring::npos) text.resize(nl);  // (the tip's first line, as the dock's names)
        m_tip->Show(text, m_look, {m_window.left + static_cast<LONG>(margin + row.x + row.w / 2), m_window.top + static_cast<LONG>(m_topMargin + row.y - m_scroll + row.h + Px(4))});
    }
    void HideTip() {
        if (m_tip) m_tip->Hide();
    }

    bool ScrollTo(float offset) {
        float next = std::clamp(offset, 0.0f, m_contentH - m_h);
        if (next == m_scroll) return false;
        m_scroll = next;
        m_scrollContent.Offset({0, -m_scroll, 0});
        return true;
    }

    void UpdatePill() {
        if (!Selectable(m_hover)) {
            m_pill.Opacity(0);
            m_pillShown = false;
            HideTip();
            return;
        }
        auto const& row = m_layout[m_hover];
        if (!m_mouseFocus) {
            if (row.y < m_scroll) ScrollTo(row.y - Px(kPadY));
            if (row.y + row.h > m_scroll + m_h) ScrollTo(row.y + row.h + Px(kPadY) - m_h);
        }
        const bool cell = row.x >= 0;
        const float margin = Px(kMargin), inset = Px(kPadX);
        const float width = cell ? row.w - Px(4) : m_w - 2 * inset;
        const float height = row.h - Px(4);
        const float radius = std::min(Px(16), height * 0.42f);
        winrt::Windows::Foundation::Numerics::float3 at{margin + (cell ? row.x + Px(2) : inset), m_topMargin + row.y + Px(2), 0};
        if (cell && !m_pillShown) {
            m_pill.ImplicitAnimations(nullptr);
            m_pill.Offset(at);
            m_pill.ImplicitAnimations(m_pillMotion);
        } else {
            m_pill.Offset(at);
        }
        m_pill.Size({width, height});
        m_pillShape.Size({width, height});
        m_pillShape.CornerRadius({radius, radius});
        m_pillShown = true;
        m_pill.Opacity(1);
        if (cell) ShowTip(m_hover);
    }

    // Opens with a little spring, out of the point it belongs to. With the
    // glass field the glass itself takes its shape each frame (a short
    // jelly, what is behind stays put) and the rows scale as one.
    void Animate(float cx, float bottom) {
        auto const& c = m_gpu.Compositor();
        if (m_glass->LiveShape()) {
            m_root.StopAnimation(L"Scale");
            m_root.StopAnimation(L"Opacity");
            m_root.Scale({1, 1, 1});
            m_openAnchor = {cx, bottom};
            float margin = Px(kMargin);
            m_opening.Open(D2D1::RectF(margin, m_topMargin, margin + m_w, m_topMargin + m_h), {cx, bottom}, 0.9f, MenuTuning(),
                           [this](OpeningFrame const& f) { ApplyOpening(f); });
            return;
        }
        m_root.CenterPoint({cx, bottom, 0});
        auto ease = c.CreateCubicBezierEasingFunction({0.2f, 0.9f}, {0.3f, 1.18f});
        auto scale = c.CreateVector3KeyFrameAnimation();
        scale.InsertKeyFrame(0.0f, {0.9f, 0.9f, 1});
        scale.InsertKeyFrame(1.0f, {1, 1, 1}, ease);
        scale.Duration(std::chrono::milliseconds(220));
        auto fade = c.CreateScalarKeyFrameAnimation();
        fade.InsertKeyFrame(0.0f, 0.0f);
        fade.InsertKeyFrame(1.0f, 1.0f);
        fade.Duration(std::chrono::milliseconds(120));
        m_root.StartAnimation(L"Scale", scale);
        m_root.StartAnimation(L"Opacity", fade);
    }

    // One frame of the opening: the glass at its shape and place, the rest scaled about the anchor.
    void ApplyOpening(OpeningFrame const& f) {
        m_root.Opacity(f.opacity);
        auto anchor = m_openAnchor;
        m_body.CenterPoint({anchor.x, anchor.y, 0});
        m_body.Scale({f.contentScale, f.contentScale, 1});
        float ww = static_cast<float>(m_window.right - m_window.left);
        m_glass->Layout(f.x, f.y, f.w, f.h, {m_window.left, m_window.top}, ww, 1.0f, m_window.left + f.x, m_window.top + f.y);
    }

    void AnimateOut() {
        auto const& c = m_gpu.Compositor();
        if (m_glass->LiveShape()) {
            m_opening.Close();
            return;
        }
        auto ease = c.CreateCubicBezierEasingFunction({0.4f, 0.0f}, {1.0f, 1.0f});
        auto scale = c.CreateVector3KeyFrameAnimation();
        scale.InsertKeyFrame(1.0f, {0.94f, 0.94f, 1}, ease);
        scale.Duration(std::chrono::milliseconds(160));
        auto fade = c.CreateScalarKeyFrameAnimation();
        fade.InsertKeyFrame(1.0f, 0.0f, ease);
        fade.Duration(std::chrono::milliseconds(150));
        m_root.StartAnimation(L"Scale", scale);
        m_root.StartAnimation(L"Opacity", fade);
    }

    int RowAt(float x, float y) const {
        float margin = Px(kMargin);
        if (x < margin || x >= margin + m_w || y < m_topMargin || y >= m_topMargin + m_h) return -1;
        y += m_scroll;
        for (size_t i = 0; i < m_layout.size(); i++) {
            auto const& r = m_layout[i];
            if (y < m_topMargin + r.y || y >= m_topMargin + r.y + r.h) continue;
            if (r.x >= 0 && (x < margin + r.x || x >= margin + r.x + r.w)) continue;  // (a grid cell)
            return static_cast<int>(i);
        }
        return -1;
    }

    void Step(int direction) {
        int n = static_cast<int>(m_items.size());
        if (!n) return;
        int i = m_hover < 0 && direction < 0 ? 0 : m_hover;
        for (int tries = 0; tries < n; tries++) {
            i = (i + direction + n) % n;
            if (Selectable(i)) {
                m_hover = i;
                return;
            }
        }
    }

    void Choose(int i) {
        if (!Selectable(i)) return;
        int id = m_items[i].id;
        auto onCommand = m_onCommand;
        if (!GetWindow(m_hwnd, GW_OWNER)) m_previous = nullptr;
        // Run it while the menu still holds the foreground, so what it opens may
        // come to the front; then close.
        AllowSetForegroundWindow(ASFW_ANY);
        if (onCommand) onCommand(id);
        Close();
    }
    void Context(int i) {
        if (!m_onContext) return Choose(i);
        if (!Selectable(i)) return;
        int id = m_items[i].id;
        auto onContext = m_onContext;
        auto const& row = m_layout[i];
        POINT anchor{m_window.left + static_cast<LONG>(Px(kMargin) + row.x + row.w / 2),
                     m_window.top + static_cast<LONG>(m_topMargin + row.y + row.h - m_scroll)};
        m_previous = nullptr;
        AllowSetForegroundWindow(ASFW_ANY);
        if (m_columns <= 0) Close();  // (the tray grid stays under the icon's menu, as Windows' tray: user 12:25)
        onContext(id, anchor);
    }

    // The header whose section item `i` is in (a keyed header up to the next separator), else -1.
    int SectionOf(int i) const {
        for (int h = i - 1; h >= 0; h--) {
            if (m_items[h].kind == MenuItem::Kind::Separator) return -1;
            if (m_items[h].kind == MenuItem::Kind::Header) return m_items[h].key ? h : -1;
        }
        return -1;
    }
    // Windows' access keys: the letter chooses its item (in the open section, if one is open).
    bool AccessKey(unsigned vk) {
        for (int i = 0; i < static_cast<int>(m_items.size()); i++) {
            auto const& item = m_items[i];
            if (!item.key || static_cast<unsigned>(towupper(item.key)) != vk || SectionOf(i) != m_section) continue;
            if (item.kind == MenuItem::Kind::Header) {
                m_section = i;
                m_mouseFocus = false;
                m_hover = i;
                Step(1);
                UpdatePill();
                return true;
            }
            if (!Selectable(i)) continue;
            Choose(i);
            return true;
        }
        return false;
    }

    // Opened from a key or a click on the dock: take the keyboard (Windows
    // lets the process that had the last input hand focus over).
    void TakeFocus() {
        if (SetForegroundWindow(m_hwnd)) {
            SetFocus(m_hwnd);
            return;
        }
        HWND foreground = GetForegroundWindow();
        DWORD theirs = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0, ours = GetCurrentThreadId();
        bool attached = theirs && theirs != ours && AttachThreadInput(ours, theirs, TRUE);
        SetForegroundWindow(m_hwnd);
        SetFocus(m_hwnd);
        if (attached) AttachThreadInput(ours, theirs, FALSE);
    }

    void Queue() {
        if (m_shown && !m_queued) m_queued = PostMessageW(m_hwnd, kRedrawMessage, 0, 0) != FALSE;
    }

    LRESULT Proc(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case kRedrawMessage:
                m_queued = false;
                if (m_shown) m_glass->Redraw();
                return 0;
            case kCloseMessage:
                if (wp == OutsideClick::kForegroundChanged && GetForegroundWindow() == m_hwnd) return 0;
                if (wp == OutsideClick::kForegroundChanged && m_trayContext) return 0;
                if (!m_held) Close(wp == OutsideClick::kMouseOutside);
                else if (wp == OutsideClick::kMouseOutside) {
                    POINT at{}; GetCursorPos(&at);
                    if (!ContextContains(at)) Close(true);
                }
                return 0;
            case WM_MOUSEMOVE: {
                if (!m_shown) return 0;  // fading out
                POINT at{};
                if (!GetCursorPos(&at)) return 0;
                const LONG threshold = m_pointerMoved ? 1 : 4;
                if (std::abs(at.x - m_pointerAt.x) < threshold && std::abs(at.y - m_pointerAt.y) < threshold) return 0;
                m_pointerAt = at;
                m_pointerMoved = true;
                if (!m_tracking) {
                    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, m_hwnd, 0};
                    m_tracking = TrackMouseEvent(&track) != FALSE;
                }
                if (m_pressed >= 0 && (wp & MK_LBUTTON) && m_onDrag) {
                    // A grid icon pulled out (to the bar, to keep it there): the caller shows it
                    // following the pointer and decides on the drop.
                    if (!m_dragging && (std::abs(at.x - m_pressAt.x) > Px(6) || std::abs(at.y - m_pressAt.y) > Px(6))) {
                        m_dragging = true;
                        SetCapture(m_hwnd);
                        HideTip();
                        m_onDrag(m_items[m_pressed].id, kDragStart, at);
                    }
                    if (m_dragging) {
                        m_onDrag(m_items[m_pressed].id, kDragMove, at);
                        return 0;
                    }
                }
                int i = RowAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
                float x = static_cast<float>(GET_X_LPARAM(lp)), margin = Px(kMargin);
                if (x < margin || x > margin + m_w) i = -1;
                if (!Selectable(i)) i = -1;
                m_mouseFocus = true;
                if (i != m_hover) {
                    m_hover = i;
                    UpdatePill();
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                m_tracking = false;
                if (m_mouseFocus) {
                    m_mouseFocus = false;
                    m_hover = -1;
                    UpdatePill();
                }
                return 0;
            case WM_RBUTTONDOWN:
                m_downHere = true;
                return 0;
            case WM_LBUTTONDOWN:
                m_downHere = true;
                if (m_shown && m_columns > 0 && m_onDrag) {
                    int i = RowAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
                    m_pressed = Selectable(i) ? i : -1;
                    GetCursorPos(&m_pressAt);
                }
                return 0;
            case WM_CAPTURECHANGED:
                if (m_dragging && reinterpret_cast<HWND>(lp) != m_hwnd) {
                    m_dragging = false;
                    int id = m_pressed >= 0 ? m_items[m_pressed].id : 0;
                    m_pressed = -1;
                    POINT at{};
                    GetCursorPos(&at);
                    if (m_onDrag) m_onDrag(id, kDragCancel, at);
                }
                return 0;
            case WM_LBUTTONUP:
            case WM_RBUTTONUP: {
                if (msg == WM_LBUTTONUP && m_dragging) {
                    m_dragging = false;
                    int id = m_items[m_pressed].id;
                    m_pressed = -1;
                    ReleaseCapture();
                    POINT at{};
                    GetCursorPos(&at);
                    auto onDrag = m_onDrag;
                    Close();
                    if (onDrag) onDrag(id, kDragDrop, at);
                    return 0;
                }
                if (msg == WM_LBUTTONUP) m_pressed = -1;
                if (!m_shown) return 0;
                float x = static_cast<float>(GET_X_LPARAM(lp)), y = static_cast<float>(GET_Y_LPARAM(lp)), margin = Px(kMargin);
                bool pressedHere = m_downHere;
                m_downHere = false;
                // (the button that opened the menu, let go; but a whole click on it counts: the ▾ under the
                // grid's clear margin closes it, user 11:15)
                if (!m_pointerMoved && !Selectable(m_hover) && !pressedHere) return 0;
                if (x < margin || x > margin + m_w || y < m_topMargin || y > m_topMargin + m_h) {
                    Close(true);  // the transparent margin around the glass
                    return 0;
                }
                if (msg == WM_RBUTTONUP) Context(RowAt(x, y));
                else Choose(RowAt(x, y));
                return 0;
            }
            case WM_MOUSEWHEEL: {
                if (!m_shown || !ScrollTo(m_scroll - GET_WHEEL_DELTA_WPARAM(wp) / 120.0f * Px(3 * kRowH))) return 0;
                POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ScreenToClient(m_hwnd, &p);
                m_mouseFocus = true;
                m_hover = RowAt(static_cast<float>(p.x), static_cast<float>(p.y));
                UpdatePill();
                return 0;
            }
            case WM_KEYDOWN: {
                if (!m_shown) return 0;
                if (wp == VK_ESCAPE) {
                    if (m_section >= 0) {
                        m_section = m_hover = -1;
                        UpdatePill();
                    } else Close();
                    return 0;
                }
                if (wp == VK_APPS || (wp == VK_F10 && (GetKeyState(VK_SHIFT) & 0x8000))) {
                    Context(m_hover);
                    return 0;
                }
                if (m_accessKeys && ((wp >= '0' && wp <= '9') || (wp >= 'A' && wp <= 'Z'))) {
                    // In particular, holding U must not count as U followed by a second U.
                    if (!(lp & (1L << 30)) && !(GetKeyState(VK_CONTROL) & 0x8000))
                        AccessKey(static_cast<unsigned>(wp));
                    return 0;
                }
                if (m_columns > 0 && (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_UP || wp == VK_DOWN || wp == VK_TAB)) {
                    // In the grid, as in Windows' overflow: across a row, and down/up a column.
                    int n = static_cast<int>(m_items.size()), cols = std::max(1, std::min(m_columns, n));
                    if (!n) return 0;
                    m_mouseFocus = false;
                    int step = wp == VK_LEFT ? -1 : wp == VK_RIGHT || wp == VK_TAB ? 1 : wp == VK_UP ? -cols : cols;
                    int to = m_hover < 0 ? 0 : m_hover + step;
                    if (wp == VK_TAB) to = (to + n) % n;
                    if (to >= 0 && to < n && Selectable(to)) m_hover = to;
                    UpdatePill();
                    return 0;
                }
                if (wp == VK_DOWN || wp == VK_TAB) {
                    m_mouseFocus = false;
                    Step(1);
                    UpdatePill();
                }
                if (wp == VK_UP) {
                    m_mouseFocus = false;
                    Step(-1);
                    UpdatePill();
                }
                if (wp == VK_RETURN || wp == VK_SPACE) Choose(m_hover);
                return 0;
            }
            case WM_ACTIVATE:
                if (LOWORD(wp) == WA_INACTIVE && !m_held && !m_trayContext) Close();
                return 0;
            case WM_TIMER:
                if (wp == kHideTimer) FinishHide();
                if (wp == HiddenCapture::kReleaseTimer && m_behind) m_hiddenCapture.OnTimer(m_hwnd, *m_behind);
                return 0;
        }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto self = static_cast<GlassMenu*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto self = reinterpret_cast<GlassMenu*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->m_target) return DefWindowProcW(hwnd, msg, wp, lp);
        return Guarded(L"Menu", hwnd, msg, wp, lp, [&] { return self->Proc(msg, wp, lp); });
    }

    Gpu const& m_gpu;
    HWND m_hwnd = nullptr;
    float m_scale = 1;
    Material m_material;
    FolderRim m_rim;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr}, m_rows{nullptr}, m_frostLayer{nullptr}, m_viewport{nullptr}, m_scrollContent{nullptr};
    wuc::InsetClip m_viewportClip{nullptr};
    std::unique_ptr<TextFrost> m_frost;
    wuc::SpriteVisual m_veil{nullptr};
    wuc::ShapeVisual m_pill{nullptr};
    wuc::CompositionSpriteShape m_pillInk{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_veilShape{nullptr}, m_pillShape{nullptr};
    wuc::ImplicitAnimationCollection m_pillMotion{nullptr}, m_pillFade{nullptr};
    bool m_pillShown = false;
    std::unique_ptr<BehindWindows> m_behind;
    HiddenCapture m_hiddenCapture;
    ULONGLONG m_hideDue = 0;
    std::unique_ptr<LiquidGlass> m_glass;
    wuc::ContainerVisual m_body{nullptr};  // everything on the glass (scaled as one while it opens)
    GlassOpening m_opening;
    D2D1_POINT_2F m_openAnchor{};
    std::vector<MenuItem> m_items;
    std::vector<Row> m_layout;
    std::function<void(int)> m_onCommand;
    std::function<void(int, POINT)> m_onContext;
    int m_columns = 0, m_nextColumns = 0;  // a grid (ShowGrid) of so many columns, else 0: a list
    std::unique_ptr<GlassTip> m_tip;  // the grid's names on hover
    GlassLook m_look{};  // as it opened (its names on hover in the same glass)
    SceneBackdrop m_backdropProbe;
    bool m_held = false;
    bool m_trayContext = false;  // provider menu teardown can restore another app's foreground
    std::function<void()> m_onClosed;
    std::function<void(int, int, POINT)> m_onDrag;
    int m_pressed = -1;  // the grid cell the left button went down on
    POINT m_pressAt{};
    bool m_dragging = false, m_closedGrid = false, m_downHere = false;
    ULONGLONG m_closedAt = 0;
    WallpaperSource& m_wallpaper;
    HINSTANCE m_instance = nullptr;
    int m_section = -1;  // the keyed header whose items answer their letters (Windows' submenu), or -1
    bool m_accessKeys = false;
    HWND m_previous = nullptr;  // in front before it opened
    HWND m_contextChild = nullptr;
    DWORD m_contextProvider = 0;
    bool m_closedByMouse = false;
    RECT m_window{};
    float m_w = 0, m_h = 0, m_maxW = 0, m_maxH = 0, m_contentH = 0, m_scroll = 0;
    float m_topMargin = 0;
    int m_hover = -1;
    wuc::CompositionColorBrush m_veilBrush{nullptr};
    float m_shadow = 0.22f;  // the text's crisp shadow
    float m_halo = 0.22f;    // the text's soft halo, from the backdrop
    bool m_shown = false, m_light = true, m_queued = false, m_tracking = false, m_pointerMoved = false;
    bool m_mouseFocus = false;
    POINT m_pointerAt{};
};

}  // namespace ydesk
