// YDesk's own panels behind the status bar, in place of Windows' Quick
// Settings and notification centre:
//  - ControlCentre (network, volume, battery, media): Wi-Fi and Bluetooth
//    tiles, volume and brightness sliders, the media card, battery; its
//    pages (Wi-Fi networks, Now Playing) open inside the same glass, which
//    changes height with the elastic motion while the pages cross-fade;
//  - CalendarCentre (the clock): the time, a month calendar, notifications.
// One piece of Readable glass per panel (the glass field), laid out at its
// true shape every frame while it opens or changes page; words and icons
// scale uniformly. Esc goes back a page, then closes; so does a click outside.
#pragma once

#include "adaptive_material.h"
#include "frame_clock.h"
#include "glass_menu.h"
#include "glass_opening.h"
#include "hidden_capture.h"
#include "liquid_glass.h"
#include "status_services.h"
#include "system_controls.h"
#include "text_frost.h"

#include <shellapi.h>
#include <windowsx.h>

#include <cmath>
#include <ctime>
#include <functional>
#include <memory>
#include <vector>

namespace ydesk {

// The panels' words, English or Chinese as YDesk's [ui] language says.
struct PanelStrings {
    wchar_t const *wifi, *bluetooth, *on, *off, *notConnected, *connected, *searching, *wifiOff, *wifiSettings, *nowPlaying, *charging, *battery,
        *notifications, *clearAll, *noNotifications, *allowNotifications, *windowsNotifications, *disconnect, *more, *nothingPlaying, *clipboard,
        *image, *clipboardOff, *clipboardEmpty, *trayApps, *trayAppMenu, *trayPin, *trayUnpin;
};
inline PanelStrings const& Ps() {
    static PanelStrings const en{L"Wi-Fi", L"Bluetooth", L"On", L"Off", L"Not connected", L"Connected", L"Searching\x2026", L"Wi-Fi is off",
                                 L"Wi-Fi settings", L"Now Playing", L"Charging", L"Battery", L"Notifications", L"Clear all", L"No new notifications",
                                 L"Show my notifications here", L"Windows notification centre", L"Disconnect", L"more", L"Nothing playing",
                                 L"Clipboard", L"Image", L"Clipboard history is off (Settings \x203A System \x203A Clipboard)", L"Nothing copied yet", L"Apps in the tray",
                                 L"App menu", L"Keep in the status bar", L"Remove from the status bar"};
    static PanelStrings const zh{L"WLAN", L"蓝牙", L"开", L"关", L"未连接", L"已连接", L"正在搜索\x2026", L"WLAN 已关闭", L"WLAN 设置", L"正在播放",
                                 L"正在充电", L"电池", L"通知", L"全部清除", L"没有新通知", L"在这里显示我的通知", L"Windows 通知中心", L"断开", L"条更多",
                                 L"没有正在播放的内容", L"剪贴板", L"图片", L"剪贴板历史记录已关闭（设置 \x203A 系统 \x203A 剪贴板）", L"还没有复制内容", L"托盘中的应用",
                                 L"应用菜单", L"固定到状态栏", L"从状态栏取消固定"};
    static PanelStrings const* chosen = [] {
        wchar_t language[32]{};
        GetPrivateProfileStringW(L"ui", L"language", L"en-US", language, 32, SettingsPath().c_str());
        return _wcsicmp(language, L"zh-CN") == 0 ? &zh : &en;
    }();
    return *chosen;
}

inline std::wstring Fit(std::wstring const& text, size_t chars) {
    return text.size() <= chars ? text : text.substr(0, chars - 1) + L"\x2026";
}

inline void OpenUri(wchar_t const* uri) {
    AllowSetForegroundWindow(ASFW_ANY);
    ShellExecuteW(nullptr, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL);
}

// ---- the shared panel ---------------------------------------------------------------------------
class StatusPanel {
    friend struct BehindWindowsLifecycleTest;
public:
    virtual ~StatusPanel() {
        FrameClock::Stop(this);
        OutsideClick::Stop(m_hwnd);
        DestroyWindow(m_hwnd);
    }

    bool Visible() const { return m_shown; }

    // Opens with its top-right corner at `anchor` (screen px), on `page`; or closes if open.
    void Toggle(POINT anchor, int page = 0) {
        if (m_shown && page == m_pageIndex) {
            Close();
            return;
        }
        if (m_shown) {
            GoTo(page);
            return;
        }
        Show(anchor, page);
    }

    // Gone at once (another panel takes its place: its backdrop must not see this one).
    void Dismiss() {
        if (!m_shown && !IsWindowVisible(m_hwnd)) return;
        m_shown = false;
        OutsideClick::Stop(m_hwnd);
        FinishHiding();
    }

    void Close() {
        if (!m_shown) return;
        m_shown = false;
        Closing();
        OutsideClick::Stop(m_hwnd);
        HandBack(m_hwnd, m_previous);
        m_open.Aim(0);
        FrameClock::Run(this, [this](float dt) { return Step(dt); });
        SetTimer(m_hwnd, kHideTimer, 260, nullptr);
    }

    // The data behind the current page changed: drawn again in place.
    void Refresh() {
        if (!m_shown || m_dragging >= 0) return;
        if (m_frost) m_frost->Reset();
        m_pages[m_current].Children().RemoveAll();
        float h = Build(m_pageIndex, m_pages[m_current]);
        if (std::fabs(h - m_toH) > 0.5f) {
            m_fromH = CurrentHeight();
            m_toH = h;
            m_page.Reset(0);
            m_page.Aim(1);
            FrameClock::Run(this, [this](float dt) { return Step(dt); });
        } else {
            Apply();
        }
    }

protected:
    StatusPanel(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance, wchar_t const* className, float widthDips,
                bool useSharedPanelStyle = false)
        : m_gpu(gpu), m_widthDips(widthDips), m_wallpaperRef(wallpaper), m_open(StartTuning()) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &StatusPanel::StaticProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = className;
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, className, L"YDesk", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                                 instance, this);
        DWORD corner = 1;
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        m_scale = GetDpiForWindow(m_hwnd) / 96.0f;
        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)));
        m_root = c.CreateContainerVisual();
        m_target.Root(m_root);
        m_behind = std::make_unique<BehindWindows>(gpu);
        // The one panel material of YDesk (Start, Win+N, Win+A, the menus): the panel glass with the jelly's light blur, dimmed by what is
        // behind it (SolveGlass Tinted), the same corners. (It was frosted, blur 3.5, and its own corner radius.)
        LiquidStyle style = PanelStyle(kRadius);
        if (!useSharedPanelStyle) style.blur = 0.6f;
        m_glass = std::make_unique<LiquidGlass>(gpu, wallpaper, m_behind.get(), style, m_scale);
        m_root.Children().InsertAtTop(m_glass->Visual());
        m_content = c.CreateContainerVisual();
        m_contentClip = c.CreateInsetClip();
        m_content.Clip(m_contentClip);
        m_root.Children().InsertAtTop(m_content);
        for (auto& page : m_pages) {
            page = c.CreateContainerVisual();
            m_content.Children().InsertAtTop(page);
        }
        ElasticTuning pageTuning;
        pageTuning.openOmega = 18;
        pageTuning.openZeta = 0.68f;
        pageTuning.squashGain = 0.012f;
        pageTuning.squashMax = 0.05f;
        pageTuning.squashOmega = 22;
        pageTuning.squashZeta = 0.42f;
        m_page = ElasticMotion(pageTuning);
        m_page.Reset(1);
        wallpaper.Listen([this] { Queue(); });
        m_behind->onChange = [this] { Queue(); };
    }

    // Builds `page` into `root` (content coordinates, px) and returns its height in px.
    virtual float Build(int page, wuc::ContainerVisual const& root) = 0;
    virtual void Opened() {}
    virtual bool TakesFocus() const { return true; }
    virtual bool CloseOnOutsideClick() const { return true; }
    virtual void Closing() {}  // it is being closed (Esc, a click elsewhere, the shortcut again)
    virtual void Message(UINT, WPARAM, LPARAM) {}  // WM_APP + 60..69 posted to the panel by a subclass
    virtual void PageShown(int) {}  // a page came up (Show or GoTo): fetch what it needs
    virtual float MaxHeightDips() const { return 600; }

    // Win+Space, Win+H and the Toolkit: the same panel material as every other panel (the constructor's), no longer the transparent
    // body that only frosted the lettering; the frost under the words is kept, as on Start, over the dimmed glass.
    void MakeClear() {
        m_frost = std::make_unique<TextFrost>(m_gpu, m_scale);
    }

    void RebuildConfiguredGlass() {
        auto glass = std::make_unique<LiquidGlass>(m_gpu, m_wallpaperRef, m_behind.get(), PanelStyle(kRadius), m_scale);
        m_root.Children().InsertAtBottom(glass->Visual());
        m_root.Children().Remove(m_glass->Visual());
        m_glass = std::move(glass);
    }
    GlassEngine PanelEngine() const { return m_glass->Engine(); }

    // ---- building blocks (dips in, px out) ----
    float Px(float d) const { return d * m_scale; }
    float W() const { return Px(m_widthDips); }

    wuc::SpriteVisual Plate(wuc::ContainerVisual const& root, float x, float y, float w, float h, float r, unsigned argb) {
        auto const& c = m_gpu.Compositor();
        auto v = c.CreateSpriteVisual();
        v.Brush(c.CreateColorBrush(Argb(argb)));
        auto shape = c.CreateRoundedRectangleGeometry();
        shape.Size({Px(w), Px(h)});
        shape.CornerRadius({Px(r), Px(r)});
        v.Clip(c.CreateGeometricClip(shape));
        v.Offset({Px(x), Px(y), 0});
        v.Size({Px(w), Px(h)});
        root.Children().InsertAtTop(v);
        return v;
    }
    wuc::SpriteVisual Text(wuc::ContainerVisual const& root, std::wstring const& text, float size, float x, float y, float alpha = 0.96f,
                           DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL, wchar_t const* family = L"Segoe UI Variable Text", D2D1_COLOR_F ink = {1, 1, 1, 1}) {
        auto const& c = m_gpu.Compositor();
        auto v = c.CreateSpriteVisual();
        if (text.empty()) return v;
        ink.a = alpha;
        auto t = m_gpu.MakeText(text, Px(size), ink, weight, family, 0);
        if (t.surface) {
            v.Brush(c.CreateSurfaceBrush(t.surface));
            v.Size({t.width, t.height});
            if (ink.r > 0.5f) SetTextHalo(v, m_halo, Px(4));
        }
        v.Offset({std::round(Px(x)), std::round(Px(y)), 0});
        root.Children().InsertAtTop(v);
        if (m_frost && wcscmp(family, L"Segoe Fluent Icons") != 0) m_frost->Under(v);  // (again after Centre moves it)
        return v;
    }
    wuc::SpriteVisual Glyph(wuc::ContainerVisual const& root, wchar_t const* glyph, float size, float x, float y, float alpha = 0.96f, D2D1_COLOR_F ink = {1, 1, 1, 1}) {
        return Text(root, glyph, size, x, y, alpha, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons", ink);
    }
    // Centres a built visual in a box (dips).
    void Centre(wuc::SpriteVisual const& v, float x, float y, float w, float h) {
        auto s = v.Size();
        v.Offset({std::round(Px(x) + (Px(w) - s.x) / 2), std::round(Px(y) + (Px(h) - s.y) / 2), 0});
        if (m_frost) m_frost->Under(v);
    }
    wuc::SpriteVisual Picture(wuc::ContainerVisual const& root, std::vector<uint32_t> const& pixels, int size, float x, float y, float side, float radius) {
        auto const& c = m_gpu.Compositor();
        auto v = c.CreateSpriteVisual();
        auto surface = m_gpu.NewSurface(size, size);
        m_gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
            winrt::com_ptr<ID2D1Bitmap1> bitmap;
            auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            if (SUCCEEDED(dc->CreateBitmap({static_cast<UINT32>(size), static_cast<UINT32>(size)}, pixels.data(), size * 4, &props, bitmap.put())))
                dc->DrawBitmap(bitmap.get());
        });
        auto brush = c.CreateSurfaceBrush(surface);
        brush.Stretch(wuc::CompositionStretch::UniformToFill);
        v.Brush(brush);
        auto shape = c.CreateRoundedRectangleGeometry();
        shape.Size({Px(side), Px(side)});
        shape.CornerRadius({Px(radius), Px(radius)});
        v.Clip(c.CreateGeometricClip(shape));
        v.Offset({Px(x), Px(y), 0});
        v.Size({Px(side), Px(side)});
        root.Children().InsertAtTop(v);
        return v;
    }

    struct Hit {
        D2D1_RECT_F rect;  // content px
        std::function<void()> click;
        std::function<void(float)> slide;  // 0..1, for sliders
        wuc::SpriteVisual fill{nullptr};
        float x0 = 0, width = 0;  // the slider's track (px)
    };
    void OnClick(float x, float y, float w, float h, std::function<void()> click) {
        m_building.push_back({{Px(x), Px(y), Px(x + w), Px(y + h)}, std::move(click)});
    }
    // A slider: a track with a fill from the left; `slide` hears 0..1 while dragged.
    void Slider(wuc::ContainerVisual const& root, float x, float y, float w, float h, float value, wchar_t const* glyph, std::function<void(float)> slide,
                std::function<void()> glyphClick) {
        Plate(root, x, y, w, h, h / 2, 0x26FFFFFF);
        float fillW = std::max(h, w * std::clamp(value, 0.0f, 1.0f));
        auto fill = Plate(root, x, y, fillW, h, h / 2, 0xE0FFFFFF);
        bool dark = value > 0.12f;
        auto g = Glyph(root, glyph, 15, x + 13, y, dark ? 0.85f : 0.95f, dark ? D2D1::ColorF(0.17f, 0.17f, 0.19f, 1) : D2D1::ColorF(1, 1, 1, 1));
        Centre(g, x + 4, y, 34, h);
        Hit hit{{Px(x + 40), Px(y), Px(x + w), Px(y + h)}, nullptr, std::move(slide), fill, Px(x), Px(w)};
        hit.fill = fill;
        m_building.push_back(std::move(hit));
        if (glyphClick) OnClick(x, y, 40, h, std::move(glyphClick));
    }

    // ---- showing, paging, motion ----
    void Show(POINT anchor, int page) {
        KillTimer(m_hwnd, kHideTimer);
        m_hiddenCapture.Resume(m_hwnd, *m_behind);
        m_anchor = anchor;
        m_pageIndex = page;
        m_previous = GetForegroundWindow();
        if (m_previous && (m_previous == m_hwnd)) m_previous = nullptr;
        m_margin = Px(kMargin);
        LONG w = static_cast<LONG>(W()), h = static_cast<LONG>(Px(MaxHeightDips()));
        LONG left = anchor.x - w, top = anchor.y;
        m_window = {left - static_cast<LONG>(m_margin), top - static_cast<LONG>(m_margin), anchor.x + static_cast<LONG>(m_margin), top + h + static_cast<LONG>(m_margin)};
        // The backdrop where it opens: its range, look and the words' halo (read before it shows).
        if (IsWindowVisible(m_hwnd)) ShowWindow(m_hwnd, SW_HIDE);
        DwmFlush();  // (the screen without this or another panel, before it is read)
        auto look = SolveGlass(Glass::Tinted, ReadBackdrop({left, top, anchor.x, top + static_cast<LONG>(Px(260))}));
        m_glass->SetAdaptive(look.lo, look.hi, look.shadow);
        m_glass->SetDepth(look.depth);
        m_halo = look.halo;
        if (m_frost) { m_frost->SetAmount(Px(look.frost)); m_frost->Reset(); }
        int ww = m_window.right - m_window.left, wh = m_window.bottom - m_window.top;
        SetWindowPos(m_hwnd, HWND_TOPMOST, m_window.left, m_window.top, ww, wh, SWP_NOACTIVATE);
        m_root.Size({static_cast<float>(ww), static_cast<float>(wh)});
        m_content.Size({static_cast<float>(ww), static_cast<float>(wh)});
        m_behind->Update(m_hwnd, {left - 8, top - 8, anchor.x + 8, top + h + 8});
        for (auto& p : m_pages) p.Children().RemoveAll();
        m_current = 0;
        m_toH = m_fromH = Build(page, m_pages[m_current]);
        m_pages[0].Opacity(1);
        m_pages[1].Opacity(0);
        m_page.Reset(1);
        m_open.Reset(0);
        m_open.Aim(1);
        m_shown = true;
        Apply();
        ShowWindow(m_hwnd, TakesFocus() ? SW_SHOW : SW_SHOWNOACTIVATE);
        if (TakesFocus()) TakeFocus();
        if (CloseOnOutsideClick()) OutsideClick::Watch(m_hwnd, kCloseMessage);
        Opened();
        PageShown(page);
        FrameClock::Run(this, [this](float dt) { return Step(dt); });
    }

    void GoTo(int page) {
        if (!m_shown || page == m_pageIndex) return;
        float from = CurrentHeight();
        int next = 1 - m_current;
        m_pages[next].Children().RemoveAll();
        m_pageIndex = page;
        m_toH = Build(page, m_pages[next]);
        m_fromH = from;
        m_current = next;
        m_page.Reset(0);
        m_page.Aim(1);
        PageShown(page);
        FrameClock::Run(this, [this](float dt) { return Step(dt); });
    }
    int Page() const { return m_pageIndex; }

    float CurrentHeight() const { return m_fromH + (m_toH - m_fromH) * m_page.Open(); }

    bool Step(float dt) {
        m_open.Step(dt);
        m_page.Step(dt);
        Apply();
        if (!m_shown && m_open.OpenClamped() < 0.02f) {
            FinishHiding();
            return false;
        }
        bool settled = m_open.Settled() && m_page.Settled();
        if (settled) m_pages[1 - m_current].Children().RemoveAll();
        return !settled;
    }

    // The glass at its shape this frame; the pages on it.
    void Apply() {
        float H = CurrentHeight(), w = W();
        float right = m_margin + w, top = m_margin;
        D2D1_RECT_F rest{right - w, top, right, top + H};
        D2D1_POINT_2F anchor{right, top};
        auto f = OpeningShape(rest, anchor, 0.92f, m_open);
        float a = m_page.Squash();
        f.w *= std::exp(-a);
        f.h *= std::exp(a);
        f.x = anchor.x - f.w;
        f.y = anchor.y;
        m_root.Opacity(f.opacity);
        float ww = static_cast<float>(m_window.right - m_window.left);
        m_glass->Layout(f.x, f.y, f.w, f.h, {m_window.left, m_window.top}, ww, 1.0f, m_window.left + f.x, m_window.top + f.y);
        float s = f.contentScale;
        m_content.CenterPoint({anchor.x, anchor.y, 0});
        m_content.Scale({s, s, 1});
        // Clip to the glass (in the content's own, unscaled coordinates).
        float lx = anchor.x + (f.x - anchor.x) / s, ly = anchor.y + (f.y - anchor.y) / s;
        float rx = anchor.x + (f.x + f.w - anchor.x) / s, by = anchor.y + (f.y + f.h - anchor.y) / s;
        auto size = m_content.Size();
        m_contentClip.LeftInset(std::max(0.0f, lx));
        m_contentClip.TopInset(std::max(0.0f, ly));
        m_contentClip.RightInset(std::max(0.0f, size.x - rx));
        m_contentClip.BottomInset(std::max(0.0f, size.y - by));
        float p = std::clamp(m_page.Open(), 0.0f, 1.0f);
        auto& now = m_pages[m_current];
        auto& before = m_pages[1 - m_current];
        now.Offset({rest.left, top + Px(14) * (1 - p), 0});
        now.Opacity(p);
        before.Offset({rest.left, top - Px(10) * p, 0});
        before.Opacity(std::clamp(1 - p * 1.6f, 0.0f, 1.0f));
    }

    void FinishHiding() {
        KillTimer(m_hwnd, kHideTimer);
        FrameClock::Stop(this);
        ShowWindow(m_hwnd, SW_HIDE);
        m_open.Reset(0);
        m_hiddenCapture.Hide(m_hwnd, *m_behind);
    }

    void Queue() {
        if (m_shown && !m_queued) m_queued = PostMessageW(m_hwnd, kRedrawMessage, 0, 0) != FALSE;
    }

    void TakeFocus() {
        if (SetForegroundWindow(m_hwnd)) return;
        HWND foreground = GetForegroundWindow();
        DWORD theirs = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0, ours = GetCurrentThreadId();
        bool attached = theirs && theirs != ours && AttachThreadInput(ours, theirs, TRUE);
        SetForegroundWindow(m_hwnd);
        SetFocus(m_hwnd);
        if (attached) AttachThreadInput(ours, theirs, FALSE);
    }

    // Content px from a window point (the panel is settled when clicked).
    D2D1_POINT_2F ToContent(LPARAM lp) const {
        float right = m_margin + W();
        return {static_cast<float>(GET_X_LPARAM(lp)) - (right - W()), static_cast<float>(GET_Y_LPARAM(lp)) - m_margin};
    }
    int HitAt(D2D1_POINT_2F p) const {
        for (int i = static_cast<int>(m_hits.size()) - 1; i >= 0; i--) {
            auto const& r = m_hits[i].rect;
            if (p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom) return i;
        }
        return -1;
    }
    void Slide(int i, float x) {
        auto& hit = m_hits[i];
        float v = std::clamp((x - hit.x0) / std::max(1.0f, hit.width), 0.0f, 1.0f);
        if (hit.fill) {
            float h = hit.fill.Size().y;
            hit.fill.Size({std::max(h, hit.width * v), h});
            if (auto clip = hit.fill.Clip().try_as<wuc::CompositionGeometricClip>())
                if (auto shape = clip.Geometry().try_as<wuc::CompositionRoundedRectangleGeometry>()) shape.Size({std::max(h, hit.width * v), h});
        }
        if (hit.slide) hit.slide(v);
    }

    LRESULT Proc(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case kCloseMessage: Close(); return 0;
            case kRedrawMessage:
                m_queued = false;
                if (m_shown) m_glass->Redraw();
                return 0;
            case WM_TIMER:
                if (wp == kHideTimer && !m_shown) FinishHiding();
                if (wp == HiddenCapture::kReleaseTimer) m_hiddenCapture.OnTimer(m_hwnd, *m_behind);
                return 0;
            case WM_ACTIVATE:
                if (LOWORD(wp) == WA_INACTIVE && m_shown && m_dragging < 0) Close();
                return 0;
            case WM_KEYDOWN:
                if (wp == VK_ESCAPE) {
                    if (m_pageIndex != 0) GoTo(0);
                    else Close();
                } else Key(wp);
                return 0;
            case WM_LBUTTONDOWN: {
                auto p = ToContent(lp);
                float H = CurrentHeight();
                if (p.x < 0 || p.x > W() || p.y < 0 || p.y > H) {
                    Close();
                    return 0;
                }
                int i = HitAt(p);
                m_pressed = i;
                if (i >= 0 && m_hits[i].slide) {
                    m_dragging = i;
                    SetCapture(m_hwnd);
                    Slide(i, p.x);
                }
                return 0;
            }
            case WM_MOUSEMOVE:
                if (m_dragging >= 0) Slide(m_dragging, ToContent(lp).x);
                return 0;
            case WM_LBUTTONUP: {
                if (m_dragging >= 0) {
                    m_dragging = -1;
                    ReleaseCapture();
                    return 0;
                }
                int i = HitAt(ToContent(lp));
                if (i >= 0 && i == m_pressed && m_hits[i].click) {
                    auto click = m_hits[i].click;  // (it may rebuild the page, and m_hits with it)
                    click();
                }
                m_pressed = -1;
                return 0;
            }
            case WM_MOUSEWHEEL: {
                POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ScreenToClient(m_hwnd, &at);
                Wheel(ToContent(MAKELPARAM(at.x, at.y)), GET_WHEEL_DELTA_WPARAM(wp));
                return 0;
            }
        }
        if (msg >= WM_APP + 60 && msg < WM_APP + 70) { Message(msg, wp, lp); return 0; }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }
    virtual void Wheel(D2D1_POINT_2F, int) {}
    virtual void Key(WPARAM) {}  // a key other than Esc, for panels that are driven from the keyboard

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto self = static_cast<StatusPanel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto self = reinterpret_cast<StatusPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->m_target) return DefWindowProcW(hwnd, msg, wp, lp);
        return Guarded(L"Panel", hwnd, msg, wp, lp, [&] { return self->Proc(msg, wp, lp); });
    }

    // After Build: its hits become the page's.
    void Commit() { m_hits = std::move(m_building), m_building.clear(); }

    static constexpr float kRadius = kPanelRadius, kMargin = 26;
    static constexpr UINT kCloseMessage = WM_APP + 50, kRedrawMessage = WM_APP + 51;
    static constexpr UINT_PTR kHideTimer = 1;

    Gpu const& m_gpu;
    HWND m_hwnd = nullptr;
    float m_scale = 1, m_widthDips, m_margin = 0, m_halo = 0.3f;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr}, m_content{nullptr};
    wuc::InsetClip m_contentClip{nullptr};
    wuc::ContainerVisual m_pages[2]{nullptr, nullptr};
    int m_current = 0, m_pageIndex = 0;
    std::unique_ptr<BehindWindows> m_behind;
    HiddenCapture m_hiddenCapture;
    std::unique_ptr<LiquidGlass> m_glass;
    std::unique_ptr<TextFrost> m_frost;  // only for clear panels (MakeClear)
    WallpaperSource& m_wallpaperRef;
    ElasticMotion m_open, m_page;
    float m_fromH = 0, m_toH = 0;
    POINT m_anchor{};
    RECT m_window{};
    HWND m_previous = nullptr;
    std::vector<Hit> m_hits, m_building;
    int m_pressed = -1, m_dragging = -1;
    bool m_shown = false, m_queued = false;
};

// ---- the control centre -------------------------------------------------------------------------
class ControlCentre final : public StatusPanel {
public:
    enum { kControls = 0, kWifi = 1, kMedia = 2 };

    ControlCentre(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance, StatusServices& services, SystemControls& controls)
        : StatusPanel(gpu, wallpaper, instance, L"YDeskControlCentre", 360), m_services(services), m_controls(controls) {}

    void OnStatus(StatusPart part) {
        if (!Visible()) return;
        if (part == StatusPart::Clock || part == StatusPart::Input || part == StatusPart::App || part == StatusPart::Notifications) return;
        Refresh();
    }

private:
    static constexpr unsigned kAccent = 0xF00A84FF, kTile = 0x24FFFFFF, kCard = 0x1CFFFFFF;

    void Opened() override { m_controls.RefreshBrightness(); }
    void PageShown(int page) override {
        if (page == kWifi) m_controls.ScanWifi();
    }
    float MaxHeightDips() const override { return 560; }

    void Wheel(D2D1_POINT_2F, int delta) override {
        m_wheel += delta;
        int steps = m_wheel / WHEEL_DELTA;
        m_wheel -= steps * WHEEL_DELTA;
        if (steps && Page() == kControls) m_services.StepVolume(steps);
    }

    float Build(int page, wuc::ContainerVisual const& root) override {
        float h = page == kWifi ? BuildWifi(root) : page == kMedia ? BuildMedia(root) : BuildControls(root);
        Commit();
        return Px(h);
    }

    static wchar_t const* Bars(int quality) {
        return quality > 75 ? L"\xE701" : quality > 50 ? L"\xE874" : quality > 25 ? L"\xE873" : L"\xE872";
    }

    float BuildControls(wuc::ContainerVisual const& root) {
        auto s = m_services.Snapshot();
        auto c = m_controls.Snapshot();
        float pad = 14, w = m_widthDips - 2 * pad, y = pad;
        // Wi-Fi and Bluetooth tiles.
        float tw = (w - 10) / 2, th = 64;
        bool wifiOn = c.wifi == 1;
        Plate(root, pad, y, tw, th, 18, wifiOn ? kAccent : kTile);
        Glyph(root, wifiOn ? L"\xE701" : L"\xEB5E", 17, pad + 13, y + 12);
        Text(root, Ps().wifi, 13, pad + 42, y + 11, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        std::wstring sub = !wifiOn ? std::wstring(Ps().off) : s.ssid.empty() ? std::wstring(Ps().notConnected) : Fit(s.ssid, 14);
        Text(root, sub, 11.5f, pad + 42, y + 32, 0.78f);
        Glyph(root, L"\xE76C", 12, pad + tw - 22, y + 25, 0.8f);
        if (c.wifi >= 0) OnClick(pad, y, tw - 34, th, [this, wifiOn] { m_controls.SetWifi(!wifiOn); });
        OnClick(pad + tw - 34, y, 34, th, [this] { GoTo(kWifi); });
        bool btOn = c.bluetooth == 1;
        float bx = pad + tw + 10;
        Plate(root, bx, y, tw, th, 18, btOn ? kAccent : kTile);
        Glyph(root, L"\xE702", 17, bx + 13, y + 12);
        Text(root, Ps().bluetooth, 13, bx + 42, y + 11, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        Text(root, c.bluetooth < 0 ? L"\x2014" : btOn ? Ps().on : Ps().off, 11.5f, bx + 42, y + 32, 0.78f);
        if (c.bluetooth >= 0) OnClick(bx, y, tw, th, [this, btOn] { m_controls.SetBluetooth(!btOn); });
        y += th + 12;
        // Volume and brightness.
        float vol = s.volume < 0 ? 0 : (s.muted ? 0 : s.volume / 100.0f);
        wchar_t const* volumeGlyph = s.volume < 0 ? L"\xE7F3" : s.muted || s.volume == 0 ? L"\xE74F" : s.volume < 34 ? L"\xE993" : s.volume < 67 ? L"\xE994" : L"\xE995";
        Slider(root, pad, y, w, 44, vol, volumeGlyph, [this](float v) { m_services.SetVolume(v); }, [this] { m_services.ToggleMute(); });
        y += 44 + 10;
        if (c.brightness >= 0) {
            Slider(root, pad, y, w, 44, c.brightness / 100.0f, L"\xE706", [this](float v) { m_controls.SetBrightness(static_cast<int>(std::lround(v * 100))); }, nullptr);
            y += 44 + 10;
        }
        // Media.
        if (s.media) {
            y += 2;
            float mh = 76;
            Plate(root, pad, y, w, mh, 20, kCard);
            float ax = pad + 12;
            if (s.art) Picture(root, *s.art, s.artSize, ax, y + 12, 52, 11);
            else {
                Plate(root, ax, y + 12, 52, 52, 11, 0x26FFFFFF);
                Centre(Glyph(root, L"\xE8D6", 20, 0, 0, 0.8f), ax, y + 12, 52, 52);
            }
            Text(root, Fit(s.title, 20), 13.5f, ax + 64, y + 17, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            Text(root, Fit(s.artist, 24), 12, ax + 64, y + 39, 0.72f);
            float bx2 = pad + w - 108;
            wchar_t const* buttons[] = {L"\xE892", s.playing ? L"\xE769" : L"\xE768", L"\xE893"};
            std::function<void()> actions[] = {[this] { m_services.SkipPrevious(); }, [this] { m_services.TogglePlay(); }, [this] { m_services.SkipNext(); }};
            OnClick(pad, y, w - 112, mh, [this] { GoTo(kMedia); });
            for (int i = 0; i < 3; i++) {
                Centre(Glyph(root, buttons[i], i == 1 ? 18.0f : 15.0f, 0, 0), bx2 + i * 34, y + 21, 34, 34);
                OnClick(bx2 + i * 34, y + 18, 34, 40, actions[i]);
            }
            y += mh + 10;
        }
        // Footer: battery, settings.
        y += 4;
        if (s.battery >= 0) {
            int step = std::clamp((s.battery + 5) / 10, 0, 10);
            wchar_t g = s.charging ? (step == 10 ? 0xE83E : static_cast<wchar_t>(0xE85A + step)) : (step == 10 ? 0xE83F : static_cast<wchar_t>(0xE850 + step));
            wchar_t glyph[2]{g, 0};
            Glyph(root, glyph, 15, pad + 4, y + 2, 0.9f);
            std::wstring text = std::to_wstring(s.battery) + L"%";
            if (s.charging) text += std::wstring(L" \x00B7 ") + Ps().charging;
            Text(root, text, 12.5f, pad + 30, y + 1, 0.85f);
            OnClick(pad, y - 4, 160, 28, [] { OpenUri(L"ms-settings:batterysaver"); });
        }
        Glyph(root, L"\xE713", 15, pad + w - 22, y + 2, 0.85f);
        OnClick(pad + w - 34, y - 6, 34, 30, [] { OpenUri(L"ms-settings:"); });
        y += 24 + pad;
        return y;
    }

    float BuildWifi(wuc::ContainerVisual const& root) {
        auto s = m_services.Snapshot();
        auto c = m_controls.Snapshot();
        float pad = 14, w = m_widthDips - 2 * pad, y = pad;
        Glyph(root, L"\xE76B", 13, pad + 2, y + 6, 0.9f);
        OnClick(pad - 4, y - 2, 120, 32, [this] { GoTo(kControls); });
        Text(root, Ps().wifi, 15, pad + 24, y + 2, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        // The switch.
        bool on = c.wifi == 1;
        float sx = pad + w - 46;
        Plate(root, sx, y + 3, 46, 26, 13, on ? kAccent : 0x38FFFFFF);
        Plate(root, on ? sx + 22 : sx + 2, y + 5, 22, 22, 11, 0xF8FFFFFF);
        if (c.wifi >= 0) OnClick(sx - 6, y - 2, 58, 36, [this, on] { m_controls.SetWifi(!on); });
        y += 44;
        if (!on) {
            Text(root, Ps().wifiOff, 13, pad + 4, y + 6, 0.7f);
            y += 34;
        } else if (c.networks.empty()) {
            Text(root, Ps().searching, 13, pad + 4, y + 6, 0.7f);
            y += 34;
        } else {
            for (auto const& n : c.networks) {
                float rh = 42;
                Plate(root, pad, y, w, rh, 14, n.connected ? 0x30FFFFFF : 0x14FFFFFF);
                Glyph(root, Bars(n.quality), 15, pad + 12, y + 12, 0.95f);
                Text(root, Fit(n.ssid, 24), 13, pad + 40, y + 11, 0.96f, n.connected ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL);
                if (n.connected) {
                    Text(root, Ps().disconnect, 11.5f, pad + w - 78, y + 13, 0.75f);
                    OnClick(pad + w - 90, y, 90, rh, [this] { m_controls.Disconnect(); });
                } else {
                    if (n.secured && !n.saved) Glyph(root, L"\xE72E", 12, pad + w - 26, y + 14, 0.7f);
                    WifiNetwork net = n;
                    OnClick(pad, y, w, rh, [this, net] {
                        if (net.saved) m_controls.Connect(net);
                        else OpenUri(L"ms-settings:network-wifi");  // a new network asks for its password there
                    });
                }
                y += rh + 6;
            }
            if (c.scanning) {
                Text(root, Ps().searching, 11.5f, pad + 4, y + 2, 0.6f);
                y += 22;
            }
        }
        y += 4;
        Text(root, Ps().wifiSettings, 12.5f, pad + 4, y, 0.8f);
        OnClick(pad, y - 6, 160, 28, [] { OpenUri(L"ms-settings:network-wifi"); });
        y += 22 + pad;
        return y;
    }

    float BuildMedia(wuc::ContainerVisual const& root) {
        auto s = m_services.Snapshot();
        float pad = 14, y = pad;
        Glyph(root, L"\xE76B", 13, pad + 2, y + 6, 0.9f);
        OnClick(pad - 4, y - 2, 160, 32, [this] { GoTo(kControls); });
        Text(root, Ps().nowPlaying, 15, pad + 24, y + 2, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        y += 46;
        float side = 208, ax = (m_widthDips - side) / 2;
        if (s.media && s.art) Picture(root, *s.art, s.artSize, ax, y, side, 22);
        else {
            Plate(root, ax, y, side, side, 22, 0x22FFFFFF);
            Centre(Glyph(root, L"\xE8D6", 54, 0, 0, 0.7f), ax, y, side, side);
        }
        y += side + 16;
        auto title = Text(root, s.media ? Fit(s.title, 30) : std::wstring(Ps().nothingPlaying), 16, 0, y, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        Centre(title, 0, y, m_widthDips, 24);
        y += 26;
        if (s.media) {
            auto artist = Text(root, Fit(s.artist, 36), 13, 0, y, 0.72f);
            Centre(artist, 0, y, m_widthDips, 20);
        }
        y += 34;
        wchar_t const* buttons[] = {L"\xE892", s.playing ? L"\xE769" : L"\xE768", L"\xE893"};
        std::function<void()> actions[] = {[this] { m_services.SkipPrevious(); }, [this] { m_services.TogglePlay(); }, [this] { m_services.SkipNext(); }};
        float bw = 72, bx = (m_widthDips - 3 * bw) / 2;
        for (int i = 0; i < 3; i++) {
            Centre(Glyph(root, buttons[i], i == 1 ? 30.0f : 22.0f, 0, 0), bx + i * bw, y, bw, 48);
            OnClick(bx + i * bw, y, bw, 48, actions[i]);
        }
        y += 48 + pad + 6;
        return y;
    }

    StatusServices& m_services;
    SystemControls& m_controls;
    int m_wheel = 0;
};

// ---- the calendar and notifications -------------------------------------------------------------
class CalendarCentre final : public StatusPanel {
public:
    CalendarCentre(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance, StatusServices& services, SystemControls& controls)
        : StatusPanel(gpu, wallpaper, instance, L"YDeskCalendar", 340), m_services(services), m_controls(controls) {}

    void OnStatus(StatusPart part) {
        if (Visible() && (part == StatusPart::Clock || part == StatusPart::Notifications)) Refresh();
    }

private:
    void Opened() override {
        m_monthOffset = 0;
        m_controls.RefreshNotices(false);
    }
    float MaxHeightDips() const override { return 720; }

    float Build(int, wuc::ContainerVisual const& root) override {
        auto s = m_services.Snapshot();
        auto c = m_controls.Snapshot();
        float pad = 16, w = m_widthDips - 2 * pad, y = 14;
        SYSTEMTIME now{};
        GetLocalTime(&now);
        Text(root, s.time, 27, pad, y, 0.97f, DWRITE_FONT_WEIGHT_SEMI_LIGHT, L"Segoe UI Variable Display");
        wchar_t longDate[96]{};
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_LONGDATE, &now, nullptr, longDate, 96, nullptr);
        Text(root, longDate, 13, pad, y + 40, 0.8f);
        y += 72;
        // The month shown.
        SYSTEMTIME month = now;
        month.wDay = 1;
        int m = now.wMonth - 1 + m_monthOffset, yr = now.wYear + (m >= 0 ? m / 12 : (m - 11) / 12);
        m = ((m % 12) + 12) % 12;
        month.wYear = static_cast<WORD>(yr);
        month.wMonth = static_cast<WORD>(m + 1);
        wchar_t title[64]{};
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &month, L"MMMM yyyy", title, 64, nullptr);
        Text(root, title, 14, pad, y, 0.96f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        Glyph(root, L"\xE76B", 12, pad + w - 52, y + 4, 0.85f);
        Glyph(root, L"\xE76C", 12, pad + w - 16, y + 4, 0.85f);
        OnClick(pad + w - 64, y - 6, 34, 32, [this] {
            m_monthOffset--;
            Refresh();
        });
        OnClick(pad + w - 28, y - 6, 34, 32, [this] {
            m_monthOffset++;
            Refresh();
        });
        y += 30;
        // Weekdays, from the user's first day of the week.
        wchar_t first[4]{};
        GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, first, 4);
        int firstDay = (_wtoi(first) + 1) % 7;  // 0 Sunday .. 6 Saturday (the locale says 0 = Monday)
        float cw = w / 7;
        for (int i = 0; i < 7; i++) {
            int day = (firstDay + i) % 7;  // 0 Sunday
            wchar_t name[16]{};
            GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SSHORTESTDAYNAME1 + (day + 6) % 7, name, 16);
            Centre(Text(root, name, 11.5f, 0, 0, 0.6f), pad + i * cw, y, cw, 20);
        }
        y += 24;
        // The days.
        std::tm tm{};
        tm.tm_year = yr - 1900;
        tm.tm_mon = m;
        tm.tm_mday = 1;
        tm.tm_hour = 12;
        std::mktime(&tm);
        int lead = (tm.tm_wday - firstDay + 7) % 7;
        static int const lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int days = lengths[m] + (m == 1 && ((yr % 4 == 0 && yr % 100 != 0) || yr % 400 == 0) ? 1 : 0);
        int rows = (lead + days + 6) / 7;
        float ch = 36;
        for (int d = 1; d <= days; d++) {
            int cell = lead + d - 1;
            float cx = pad + (cell % 7) * cw, cy = y + (cell / 7) * ch;
            bool today = m_monthOffset == 0 && d == now.wDay;
            if (today) Plate(root, cx + (cw - 30) / 2, cy + 3, 30, 30, 15, 0xF00A84FF);
            Centre(Text(root, std::to_wstring(d), 13, 0, 0, today ? 1.0f : 0.92f, today ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL), cx, cy, cw, ch);
        }
        y += rows * ch + 14;
        // Notifications.
        Plate(root, pad, y, w, 1, 0, 0x26FFFFFF);
        y += 12;
        Text(root, Ps().notifications, 13.5f, pad, y, 0.96f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (c.notices > 0) {
            auto clear = Text(root, Ps().clearAll, 12, 0, y + 1, 0.78f);
            clear.Offset({std::round(Px(pad + w) - clear.Size().x), std::round(Px(y + 1)), 0});
            OnClick(pad + w - 80, y - 4, 80, 26, [this] { m_controls.ClearNotices(); });
        }
        y += 28;
        if (c.notices < 0) {
            Plate(root, pad, y, w, 44, 14, 0x1CFFFFFF);
            Text(root, Ps().allowNotifications, 12.5f, pad + 14, y + 13, 0.9f);
            OnClick(pad, y, w, 44, [this] { m_controls.RefreshNotices(true); });
            y += 50;
            Text(root, Ps().windowsNotifications, 12, pad + 4, y, 0.7f);
            OnClick(pad, y - 4, w, 26, [] { OpenUri(L"ms-actioncenter:"); });
            y += 24;
        } else if (c.notes.empty()) {
            Text(root, Ps().noNotifications, 12.5f, pad + 2, y, 0.6f);
            y += 26;
        } else {
            size_t shown = std::min<size_t>(c.notes.size(), 4);
            for (size_t i = 0; i < shown; i++) {
                auto const& n = c.notes[i];
                float nh = n.body.empty() ? 52.0f : 70.0f;
                Plate(root, pad, y, w, nh, 16, 0x1CFFFFFF);
                Text(root, Fit(n.app.empty() ? std::wstring(L"App") : n.app, 30), 11, pad + 14, y + 9, 0.62f);
                Text(root, Fit(n.title, 34), 13, pad + 14, y + 26, 0.96f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
                if (!n.body.empty()) Text(root, Fit(n.body, 40), 12, pad + 14, y + 46, 0.78f);
                Glyph(root, L"\xE711", 10, pad + w - 22, y + 10, 0.6f);
                unsigned id = n.id;
                OnClick(pad + w - 34, y, 34, 30, [this, id] { m_controls.Dismiss(id); });
                y += nh + 8;
            }
            if (c.notes.size() > shown) {
                Text(root, L"+" + std::to_wstring(c.notes.size() - shown) + L" " + Ps().more, 12, pad + 4, y, 0.6f);
                y += 22;
            }
        }
        y += pad - 4;
        Commit();
        return Px(y);
    }

    StatusServices& m_services;
    SystemControls& m_controls;
    int m_monthOffset = 0;
};

}  // namespace ydesk

namespace ydesk {

// ---- the clipboard (Win+V) ------------------------------------------------------------------------
class ClipboardCentre final : public StatusPanel {
public:
    ClipboardCentre(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance, SystemControls& controls)
        : StatusPanel(gpu, wallpaper, instance, L"YDeskClipboard", 360), m_controls(controls) {}

    void OnStatus(StatusPart part) {
        if (Visible() && part == StatusPart::Clipboard) Refresh();
    }

private:
    void Opened() override { m_sel = 0; m_controls.RefreshClips(); }
    float MaxHeightDips() const override { return 640; }
    // Win+V from the keyboard: Up/Down move along the history, Enter pastes, Delete removes the item.
    void Key(WPARAM vk) override {
        auto c = m_controls.Snapshot();
        int n = static_cast<int>(c.clipList.size());
        if (n == 0) return;
        m_sel = std::clamp(m_sel, 0, n - 1);
        if (vk == VK_DOWN) m_sel = (m_sel + 1) % n;
        else if (vk == VK_UP) m_sel = (m_sel + n - 1) % n;
        else if (vk == VK_RETURN) { std::wstring id = c.clipList[m_sel].id; Close(); m_controls.PasteClip(id); return; }
        else if (vk == VK_DELETE) { m_controls.DeleteClip(c.clipList[m_sel].id); m_sel = std::max(0, std::min(m_sel, n - 2)); return; }
        else return;
        Refresh();
    }

    float Build(int, wuc::ContainerVisual const& root) override {
        auto c = m_controls.Snapshot();
        float pad = 14, w = m_widthDips - 2 * pad, y = pad;
        Text(root, Ps().clipboard, 15, pad + 2, y + 2, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (c.clips > 0) {
            auto clear = Text(root, Ps().clearAll, 12, 0, y + 4, 0.78f);
            clear.Offset({std::round(Px(pad + w) - clear.Size().x), std::round(Px(y + 4)), 0});
            OnClick(pad + w - 80, y - 2, 80, 30, [this] { m_controls.ClearClips(); });
        }
        y += 38;
        if (c.clips < 0) {
            Text(root, Ps().clipboardOff, 12.5f, pad + 2, y, 0.7f);
            OnClick(pad, y - 6, w, 28, [] { OpenUri(L"ms-settings:clipboard"); });
            y += 26;
        } else if (c.clipList.empty()) {
            Text(root, Ps().clipboardEmpty, 12.5f, pad + 2, y, 0.6f);
            y += 26;
        } else {
            int index = 0;
            for (auto const& clip : c.clipList) {
                float rh = 46;
                Plate(root, pad, y, w, rh, 14, index++ == m_sel ? 0x3CFFFFFF : 0x1CFFFFFF);
                if (clip.image) {
                    Glyph(root, L"\xEB9F", 15, pad + 14, y + 15, 0.85f);
                    Text(root, Ps().image, 13, pad + 40, y + 13, 0.9f);
                } else {
                    Text(root, Fit(clip.text, 40), 13, pad + 14, y + 13, 0.94f);
                }
                Glyph(root, L"\xE711", 10, pad + w - 22, y + 18, 0.6f);
                std::wstring id = clip.id;
                OnClick(pad, y, w - 36, rh, [this, id] {
                    Close();  // the keyboard goes back to where it was, then the item is pasted there
                    m_controls.PasteClip(id);
                });
                OnClick(pad + w - 36, y, 36, rh, [this, id] { m_controls.DeleteClip(id); });
                y += rh + 6;
            }
        }
        y += pad - 2;
        Commit();
        return Px(y);
    }

    SystemControls& m_controls;
    int m_sel = 0;
};

}  // namespace ydesk
