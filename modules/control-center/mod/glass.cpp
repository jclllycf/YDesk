// ===== YDesk: liquid glass and motion inside Windows' own Quick Settings =====
// (user, 2026-11-06: "直接使用windhawk的注入能力，我们自己尝试编写一套和ydesk材质效果一样，动效一样的感觉";
// then, with macOS 26's Control Center: "整体的圆润度，柔和感，玻璃效果，立体感…弹簧手感请和现在dock栏生态保持一致。
// 颜色方面我想根据背景自动填色的效果")
//
// macOS 26 has no panel behind its controls: every control is a piece of Liquid Glass of its own
// (Apple, "Meet Liquid Glass" / "Adopting Liquid Glass": controls float in their own layer, rounder,
// concentric shapes; lensing defines them; tint is coloured glass whose tones follow the content
// behind, not a solid fill). So here:
//  - Glass per control: each tile (a split tile is one pill), each slider row, the battery and
//    settings buttons, the media card. YDesk's own LiquidGlass (native/ydesk/src, unchanged), dock
//    style for the tiles, clear module style for the rest; under Windows' controls, in a layer this
//    mod puts first into a Grid of Windows' own (so it scrolls, clips, moves and closes with them).
//    It refracts a live capture of the wallpaper and the windows behind (Windows Graphics Capture,
//    as in YDesk), not Windows' backdrop.
//  - Colour from the background: at each opening the screen behind Quick Settings is sampled; every
//    glass gets a tint of its colour, and the "on" tiles' symbols take a vivid tone of it (Windows'
//    accent colour when the background is grey).
//  - Motion as YDesk's: the opening is YDesk's ElasticMotion (StartTuning, the status panels' jelly,
//    area-preserving squash), stepped every frame; tiles use the dock's critically damped springs
//    (hover k=260, press k=420) and the Start button's release bounce.
// Everything is undone in YDeskUninitializeForCurrentThread (mod disabled, settings changed).

#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Media.h>

#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <thread>
#include <unordered_map>

namespace ydeskcc {

namespace wf = winrt::Windows::Foundation;
namespace wfn = winrt::Windows::Foundation::Numerics;
namespace wux = winrt::Windows::UI::Xaml;
namespace wuc = winrt::Windows::UI::Composition;
using wux::Hosting::ElementCompositionPreview;
using namespace std::chrono_literals;

constexpr float kMarginDips = 34;                      // room beside a glass for its rim light and shadow
constexpr wchar_t kHostName[] = L"YDeskGlassHost";     // the layer this mod puts in a Grid
constexpr ULONGLONG kRedrawMs = 33;                    // at most ~30 glass redraws a second

bool GlassOn() { return Wh_GetIntSetting(L"glass") != 0; }
bool MotionOn() { return Wh_GetIntSetting(L"motion") != 0; }
// The style (user, 2026-11-06 23:40): YDesk's by default, the dock's adaptive glass with white
// symbols ("和dock栏生态一样的明暗自识别效果"); the macOS look kept as a second style ("这个可以作为
// 我们的第二风格来拓展成第二主题").
bool MacLook() {
    PCWSTR value = Wh_GetStringSetting(L"look");
    bool mac = value && !wcscmp(value, L"mac");
    Wh_FreeStringSetting(value);
    return mac;
}

// YDesk's material (Settings > Material, [glass] material; user, 2026-11-29: one material, one look everywhere):
// 果冻玻璃 · 清澈 (default) or 果冻玻璃 · 立体 (jelly_volumetric).
bool VolumetricJellyMaterial() {
    return ydesk::YDeskMaterial() != L"jelly_clear";  // (立体, 磨砂, 光学: the panel glass; the engine and frost follow on their own)
}

// Tile: a toggle's pill. Module: a card or row. Knob: a slider's thumb, clear glass over it.
enum class Kind { Tile, Module, Knob };

// What each colour of the look is for (see MakePalette).
enum Role { kFill, kFillHover, kFillPressed, kOn, kOff, kOffPressed, kHoverOff, kPressedOff, kTrack, kText, kSliderFill, kCard, kRoles };

// One piece of glass under one of Windows' controls.
struct Piece {
    winrt::weak_ref<wux::FrameworkElement> target;
    wuc::ContainerVisual frame{nullptr};
    std::unique_ptr<ydesk::LiquidGlass> glass;
    wuc::SpriteVisual tint{nullptr};
    wuc::SpriteVisual glow{nullptr};  // lit while the pointer is on it
    wuc::SpriteVisual tail{nullptr};  // (knobs: the slider's coloured fill, on into the middle of the knob)
    wuc::CompositionRoundedRectangleGeometry shape{nullptr};
    float x = -1, y = -1, w = 0, h = 0;  // screen px, as last laid out
    RECT windowBounds{};
    bool visible = true;
};

// This mod's layer in one of Windows' Grids, and the pieces of glass in it.
struct Host {
    Kind kind = Kind::Module;
    float radius = 999;  // dips; LiquidGlass draws min(radius, height / 2): capsules and circles
    bool clearCard = false;  // Win+A's main and media cards use the same clear glass.
    winrt::weak_ref<wux::FrameworkElement> panelRef;
    // Windows owns the page. Keeping it alive here postpones DeviceFlows
    // destruction until mod unload (both 02:53 / 03:03 crash stacks: Host::~Host).
    wux::Controls::Grid layer{nullptr};
    wuc::ContainerVisual root{nullptr};
    std::function<std::vector<wux::FrameworkElement>(wux::FrameworkElement const&)> targets;  // what gets glass
    std::vector<std::unique_ptr<Piece>> pieces;
    winrt::event_token layoutToken{};
    // Tiles: the dock's springs on the whole pill, Windows' toggle(s) in it.
    std::vector<std::pair<wux::RoutedEvent, wf::IInspectable>> handlers;
    std::vector<winrt::weak_ref<wux::FrameworkElement>> buttons;  // (tiles: Windows' button(s) in the pill)
    std::vector<winrt::weak_ref<wux::Controls::TextBlock>> labels;  // (tiles: the name under the pill)
    bool hovered = false;                                           // (tiles: the pointer is on it)
    int footerHover = -1;                                           // (the footer: the button under the pointer)
    std::vector<std::tuple<winrt::weak_ref<wux::UIElement>, wux::RoutedEvent, wf::IInspectable>> elementHandlers;  // (on controls inside it)
    winrt::event_token focusIn{}, focusOut{};                         // (tiles: keyboard focus lights the pill)
    bool dumped = false;                                            // (diagnostics: its tree logged once)
    // Tiles, the Start menu's hover (start_panel.h): a light plate behind the tile and its name,
    // the symbol grown (its neighbours in the row a little).
    winrt::weak_ref<wux::FrameworkElement> item;  // the GridViewItem: the pill and its name
    wuc::SpriteVisual plate{nullptr};
    wuc::CompositionRoundedRectangleGeometry plateShape{nullptr};
    float grow = 1;                               // the symbols' scale it was last sent to
};

struct ThreadState {
    std::unique_ptr<ydesk::Gpu> gpu;
    std::unique_ptr<ydesk::WallpaperSource> wallpaper;
    std::unique_ptr<ydesk::BehindWindows> behind;
    std::vector<std::unique_ptr<Host>> hosts;
    std::vector<winrt::weak_ref<wux::FrameworkElement>> cards;  // what opens (the main card, the media card)
    std::vector<std::pair<winrt::weak_ref<wux::FrameworkElement>, float>> handoffOpacity;
    std::vector<HWINEVENTHOOK> hooks;
    std::vector<std::pair<winrt::weak_ref<wux::Controls::ScrollViewer>, winrt::event_token>> scrollers;
    wuc::CompositionColorBrush tintBrush{nullptr};
    wuc::CompositionColorBrush glowBrush{nullptr};
    wuc::CompositionColorBrush fillBrush{nullptr};  // the sliders' fill colour (kSliderFill), for the knobs' tails
    wuc::CompositionBrush plateBrush{nullptr};  // the hover plate (Start's)
    winrt::Windows::UI::Color accent{255, 10, 132, 255};
    // YDesk's style: "on" tiles and the sliders' fill in the wallpaper's own colour (user,
    // 2026-11-07: "已经开启的和下面两条保持和桌面壁纸背景的主题色保持一致").
    winrt::Windows::UI::Color theme{255, 10, 132, 255};
    Host* hoverHost = nullptr;                                 // the tile under the pointer
    bool themePending = false;                                 // (the wallpaper's colour still to be taken)
    bool noCapture = false;                                    // (the sandbox refused the screen capture: no glass)
    bool wallpaperPending = false;
    bool ydeskGlass = false;                                   // (Win+N: YDesk draws the glass under the cards)
    HWND notificationWindow = nullptr;
    RECT notificationAnchorSample{};
    bool notificationPositioned = false;
    std::wstring lastCardText;
    std::vector<std::function<void()>> later;                  // (Later: work for the next tick)
    bool mac = false;                                          // the macOS style (MacLook), else YDesk's
    bool light = false;                                        // a light backdrop
    float luminance = 0.3f;                                    // ... how light (0..1)
    std::array<winrt::Windows::UI::Color, kRoles> palette{};    // (SetPalette)
    std::unordered_map<uint32_t, int> roles;                   // a brush's colour -> its role
    wux::Media::SolidColorBrush labelBrush{nullptr};   // the tiles' names, on the backdrop: dark over light, white over dark
    wux::Media::SolidColorBrush symbolBrush{nullptr};  // words and symbols on the glass (YDesk: white; macOS: as the labels)
    ydesk::GlassLook tileLook, moduleLook;
    ydesk::ElasticMotion open{ydesk::StartTuning()};
    winrt::event_token rendering{};
    bool ticking = false, shown = false, dirty = false, opening = false;
    ULONGLONG followUntil = 0, shownAt = 0, drawnAt = 0, lastTick = 0;
    // Windows of other apps opening, closing or moving behind while it is open: the glass follows.
    std::vector<HWINEVENTHOOK> liveHooks;
    bool behindDirty = false;
    ULONGLONG behindAt = 0;
    bool hoverLogged = false;
    ULONGLONG relookAt = 0;  // (when to judge the look again, after what is behind changed)
};
thread_local ThreadState* t_state = nullptr;
thread_local bool t_stopping = false;
thread_local int t_step = 0;  // (diagnostics: how far attaching got)

ThreadState& State() {
    if (!t_state) t_state = new ThreadState();
    return *t_state;
}

// Quick Settings' own window (on this thread): where its XAML is on screen.
constexpr wchar_t kNotificationLayoutEpoch[] = L"YDesk.NotificationLayoutEpoch";
constexpr wchar_t kNotificationSurface[] = L"YDesk.NotificationSurface";
constexpr wchar_t kNotificationGlassEpoch[] = L"YDesk.NotificationGlassEpoch";
constexpr wchar_t kNotificationGlassOwner[] = L"YDesk.NotificationGlassOwner";
bool NotificationBounds(HWND window, RECT& bounds) {
    return window && GetWindowRect(window, &bounds) &&
        bounds.right - bounds.left >= 160 && bounds.bottom - bounds.top >= 120;
}

HWND QuickSettingsWindow() {
    if (t_state && t_state->notificationWindow && IsWindow(t_state->notificationWindow))
        return t_state->notificationWindow;
    struct Windows { HWND panel = nullptr, foreground = GetForegroundWindow(); } found;
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND h, LPARAM p) -> BOOL {
            auto& found = *reinterpret_cast<Windows*>(p);
            wchar_t cls[32]{};
            if (!GetClassNameW(h, cls, 32)) return TRUE;
            if (g_target != Target::ShellExperienceHost) {
                if (wcscmp(cls, L"ControlCenterWindow")) return TRUE;
                found.panel = h;
                return FALSE;
            }
            if (wcscmp(cls, L"Windows.UI.Core.CoreWindow")) return TRUE;
            wchar_t title[64]{};
            GetWindowTextW(h, title, 64);
            if (IsWindowVisible(h) && (!wcscmp(title, L"Notification Center") || !wcscmp(title, L"通知中心"))) {
                found.panel = h;
                return FALSE;
            }
            // The cold boot window initially has the host's generic title.
            // Only consider it on the notification XAML thread while it has focus.
            RECT bounds{};
            if (h == found.foreground && NotificationBounds(h, bounds) &&
                !wcscmp(title, L"Windows Shell Experience Host")) found.panel = h;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&found));
    return found.panel;
}
// Windows' tile buttons (ControlCenter.PaginatedToggleButton is not a ToggleButton).
bool IsTileButton(winrt::Windows::Foundation::IInspectable const& o) {
    if (!o) return false;
    auto name = winrt::get_class_name(o);
    return name == L"ControlCenter.PaginatedToggleButton" || name == L"QuickActions.AccessibleToggleButton" ||
           o.try_as<winrt::Windows::UI::Xaml::Controls::Primitives::ToggleButton>() != nullptr;
}
bool IsShown(wux::FrameworkElement const& e) { return e.Visibility() == wux::Visibility::Visible && e.ActualWidth() > 1; }
bool OnScreen(HWND h) {
    if (!h || !IsWindowVisible(h)) return false;
    DWORD cloaked = 0;
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    return cloaked == 0;
}

// Where an element is laid out, in dips from Quick Settings' top-left: its layout offsets up the
// tree, less what scroll viewers have scrolled (not TransformToVisual: here it put the cards 580
// dips above the screen, and composition offsets keep their animations' start values; 11:51 log).
// `clip`: the nearest scroll viewer's area, where it can be seen.
struct Located {
    wfn::float2 pos{};
    bool clipped = false;
    wfn::float2 clipPos{}, clipSize{};
};
Located Locate(wux::FrameworkElement const& e) {
    Located l;
    bool first = true;
    wux::Controls::ScrollViewer viewer{nullptr};
    for (wux::DependencyObject node = e; node; node = wux::Media::VisualTreeHelper::GetParent(node)) {
        auto ui = node.try_as<wux::UIElement>();
        if (!ui) continue;
        auto o = ui.ActualOffset();
        l.pos += {o.x, o.y};
        if (auto sv = node.try_as<wux::Controls::ScrollViewer>(); sv && !first) {
            l.pos -= {static_cast<float>(sv.HorizontalOffset()), static_cast<float>(sv.VerticalOffset())};
            if (!viewer) viewer = sv;
        }
        first = false;
    }
    if (viewer) {
        auto vl = Locate(viewer);
        l.clipped = true;
        l.clipPos = vl.pos;
        l.clipSize = {static_cast<float>(viewer.ActualWidth()), static_cast<float>(viewer.ActualHeight())};
    }
    return l;
}

// The glass pieces of a host laid out where their controls are now; true if any moved (Layout
// then redrew it).
wux::FrameworkElement FindNamed(wux::DependencyObject const& node, std::wstring_view name, int depth);

bool Place(Host& host) {
    auto panel = host.panelRef.get();
    if (!panel || !host.layer) return false;
    auto root = panel.XamlRoot();
    HWND window = QuickSettingsWindow();
    if (!root || !window) return false;
    RECT wr{};
    if (g_target == Target::ShellExperienceHost ? !NotificationBounds(window, wr) : !GetWindowRect(window, &wr)) return false;
    float s = static_cast<float>(root.RasterizationScale()), m = kMarginDips * s;
    auto lp = Locate(host.layer);
    float hx = wr.left + lp.pos.x * s, hy = wr.top + lp.pos.y * s;  // the layer's top-left, screen px
    host.root.Scale({1 / s, 1 / s, 1});                              // (the glass works in screen px)
    auto targets = host.targets(panel);
    auto const& c = State().gpu->Compositor();
    // A tile is one pill: the box around all of its buttons (a split tile's toggle and chevron).
    struct Box {
        Located at;
        float w = 0, h = 0;
    };
    std::vector<Box> boxes;
    for (auto const& t : targets) {
        Box b{Locate(t), static_cast<float>(t.ActualWidth()), static_cast<float>(t.ActualHeight())};
        if (host.kind == Kind::Tile && !boxes.empty()) {
            auto& u = boxes[0];
            float l = std::min(u.at.pos.x, b.at.pos.x), top = std::min(u.at.pos.y, b.at.pos.y);
            float r = std::max(u.at.pos.x + u.w, b.at.pos.x + b.w), bottom = std::max(u.at.pos.y + u.h, b.at.pos.y + b.h);
            u.at.pos = {l, top};
            u.w = r - l;
            u.h = bottom - top;
            continue;
        }
        boxes.push_back(b);
    }
    while (host.pieces.size() < boxes.size()) {
        auto piece = std::make_unique<Piece>();
        // One material for every card, tile, slider row and pill (user, 2026-11-29):
        //  - 果冻玻璃 · 清澈: the Dock's clear jelly (lens 1.4, near-white highlight compression); the tiles are the
        //    clear jelly buttons of the saved second theme (2026-11-06), which the user liked.
        //  - 果冻玻璃 · 立体: the panel glass (readable), the jelly's light blur.
        bool volumetric = VolumetricJellyMaterial();
        ydesk::LiquidStyle style;
        if (volumetric) {
            style = ydesk::PanelStyle(host.radius);
            style.blur = 0.6f;
            if (host.kind == Kind::Tile || host.radius < 20) {
                style.bezel = 22;  // (small capsules: the dock label's narrower edge band)
                style.depth = 10;
            }
        } else {
            style.lens = 1.4f;
            style.highlightKnee = 0.73f;
            style.highlightSlope = 0.32f;
        }
        bool frosted = volumetric;  // (which adaptive look: the panel's, or the dock's clear one)
        style.radius = host.radius;
        // Small controls close together: short, soft shadows (a panel's deep one under each row
        // made dark bands below them over a white window; user, 2026-11-06: "黑色阴影很明显很脏").
        bool small = host.kind != Kind::Module;
        style.shadowBlur = small ? 8.0f : 12.0f;
        style.shadowOffset = small ? 2.5f : 3.5f;
        style.shadowOpacity = small ? 0.08f : 0.09f;
        if (host.kind == Kind::Knob) {
            // A slider's knob as macOS 26 draws it: a clear lens, strongly bent at its rim
            // (user, 2026-11-07: "下方两个滑块的质感做成和mac一样的液态玻璃按钮").
            style.lens = 1.3f;
            style.blur = 0;
            style.shadowBlur = 6.0f;
            style.shadowOffset = 2.0f;
            style.shadowOpacity = 0.16f;
        }
        piece->glass = std::make_unique<ydesk::LiquidGlass>(*State().gpu, *State().wallpaper, State().behind.get(), style, s);
        // Notification pieces supply layout here; their visible glass is drawn by YDesk.
        if (g_target == Target::ShellExperienceHost) piece->glass->SetOffscreen(true);
        auto const& look = frosted ? State().moduleLook : State().tileLook;
        piece->glass->SetAdaptive(look.lo, look.hi, look.shadow);
        piece->glass->SetDepth(look.depth);
        piece->frame = c.CreateContainerVisual();
        piece->frame.Children().InsertAtTop(piece->glass->Visual());
        if (host.kind == Kind::Knob && State().fillBrush) {
            piece->tail = c.CreateSpriteVisual();
            piece->tail.Brush(State().fillBrush);
            piece->tail.Clip(c.CreateGeometricClip(c.CreateRoundedRectangleGeometry()));  // (a pill: round ends, user 02:21)
            piece->frame.Children().InsertAtTop(piece->tail);
        }
        piece->shape = c.CreateRoundedRectangleGeometry();
        piece->tint = c.CreateSpriteVisual();
        piece->tint.Brush(host.kind == Kind::Knob ? c.CreateColorBrush({0x1C, 255, 255, 255}).as<wuc::CompositionBrush>() : State().tintBrush.as<wuc::CompositionBrush>());
        piece->tint.Clip(c.CreateGeometricClip(piece->shape));
        piece->frame.Children().InsertAtTop(piece->tint);
        piece->glow = c.CreateSpriteVisual();
        piece->glow.Brush(State().glowBrush);
        piece->glow.Clip(c.CreateGeometricClip(piece->shape));
        piece->glow.Opacity(0);
        piece->frame.Children().InsertAtTop(piece->glow);
        host.root.Children().InsertAtTop(piece->frame);
        host.pieces.push_back(std::move(piece));
    }
    while (host.pieces.size() > boxes.size()) {
        host.root.Children().Remove(host.pieces.back()->frame);
        host.pieces.pop_back();
    }
    bool moved = false;
    for (size_t i = 0; i < boxes.size(); i++) {
        auto& p = *host.pieces[i];
        p.windowBounds = wr;
        auto const& lt = boxes[i].at;
        float w = boxes[i].w * s, h = boxes[i].h * s;
        float x = wr.left + lt.pos.x * s, y = wr.top + lt.pos.y * s;
        // Hidden behind the edge of its scroll viewer (another page of tiles): not drawn.
        bool visible = w >= 4 && h >= 4;
        if (visible && lt.clipped) {
            float cx = wr.left + lt.clipPos.x * s, cy = wr.top + lt.clipPos.y * s;
            visible = x + w > cx && x < cx + lt.clipSize.x * s && y + h > cy && y < cy + lt.clipSize.y * s;
        }
        p.frame.IsVisible(visible && g_target != Target::ShellExperienceHost);  // (Win+N: YDesk draws the glass, notification_glass.h)
        p.visible = visible;
        if (!visible) continue;
        float radius = std::min(host.radius * s, std::min(w, h) / 2);  // as LiquidGlass draws it
        float lx = x - hx, ly = y - hy;
        p.frame.Offset({lx - m, 0, 0});
        p.frame.CenterPoint({m + w / 2, ly + h / 2, 0});  // (a held knob swells about its middle)
        p.glass->Layout(m, ly, w, h, {static_cast<LONG>(std::lround(x - m)), static_cast<LONG>(std::lround(hy))}, w + 2 * m, 1.0f, x, y);
        p.tint.Offset({m, ly, 0});
        p.tint.Size({w, h});
        p.glow.Offset({m, ly, 0});
        p.glow.Size({w, h});
        if (p.tail) {
            // The fill reaches the knob's middle (user, 01:30: "色条要进入到滑块中间"), when there is one.
            bool filled = false;
            if (i < targets.size())
                if (auto parent = wux::Media::VisualTreeHelper::GetParent(targets[i]))
                    if (auto decrease = FindNamed(parent, L"HorizontalDecreaseRect", 0)) filled = decrease.ActualWidth() > 1;
            float th = 6 * s;
            p.tail.IsVisible(filled);
            p.tail.Offset({m, ly + h / 2 - th / 2, 0});
            p.tail.Size({w / 2, th});
            if (auto clip = p.tail.Clip().try_as<wuc::CompositionGeometricClip>())
                if (auto pill = clip.Geometry().try_as<wuc::CompositionRoundedRectangleGeometry>()) {
                    pill.Size({w / 2, th});
                    pill.CornerRadius({th / 2, th / 2});
                }
        }
        p.shape.Size({w, h});
        p.shape.CornerRadius({radius, radius});
        moved |= x != p.x || y != p.y || w != p.w || h != p.h;
        p.x = x;
        p.y = y;
        p.w = w;
        p.h = h;
    }
    // The hover plate (tiles): around the tile and its name, under its glass, as Start's.
    if (host.kind == Kind::Tile) {
        auto item = host.item.get();
        bool shown = item && IsShown(item) && !host.pieces.empty() && host.pieces[0]->visible;
        if (shown && !host.plate && State().plateBrush) {
            host.plate = c.CreateSpriteVisual();
            host.plate.Brush(State().plateBrush);
            host.plate.Opacity(0);
            host.plateShape = c.CreateRoundedRectangleGeometry();
            host.plate.Clip(c.CreateGeometricClip(host.plateShape));
            host.root.Children().InsertAtBottom(host.plate);
        }
        if (host.plate) {
            host.plate.IsVisible(shown);
            if (shown) {
                auto il = Locate(item);
                float inset = 2 * s;
                float ix = wr.left + il.pos.x * s + inset, iy = wr.top + il.pos.y * s + inset;
                float iw = static_cast<float>(item.ActualWidth()) * s - 2 * inset, ih = static_cast<float>(item.ActualHeight()) * s - 2 * inset;
                host.plate.Offset({ix - hx, iy - hy, 0});
                host.plate.Size({iw, ih});
                host.plateShape.Size({iw, ih});
                host.plateShape.CornerRadius({16 * s, 16 * s});
            }
        }
    }
    return moved;
}

void RedrawNow() {
    auto* s = t_state;
    if (!s) return;
    s->dirty = false;
    s->drawnAt = GetTickCount64();
    for (auto& h : s->hosts)
        for (auto& p : h->pieces)
            if (p->visible && p->glass) p->glass->Redraw();
    if (g_target == Target::ShellHost && s->wallpaper && s->wallpaper->Bitmap()) {
        for (auto& h : s->hosts) {
            auto panel = h->panelRef.get();
            if (!panel || (panel.Name() != L"ControlCenterRegion" && panel.Name() != L"MediaTransportControlsRegion")) continue;
            if (auto grid = panel.try_as<wux::Controls::Grid>(); grid && grid.Background()) {
                if (auto brush = grid.Background().try_as<wux::Media::SolidColorBrush>(); brush && brush.Color().A == 0xB0)
                    brush.Color({0x32, 0x20, 0x25, 0x2E});
            }
        }
    }
}
// Asked by every new wallpaper or window frame: done at the next tick, at most ~30 times a second.
void RedrawSoon() {
    if (t_state && t_state->shown) t_state->dirty = true;
}

void Tick();
void StartTicking() {
    if (t_stopping) return;
    auto& s = State();
    if (s.ticking) return;
    s.ticking = true;
    s.lastTick = GetTickCount64();
    s.rendering = wux::Media::CompositionTarget::Rendering([](wf::IInspectable const&, wf::IInspectable const&) {
        try {
            Tick();
        } catch (...) {
        }
    });
}
// Work put off a moment (after Windows has applied a visual state or finished building its tree):
// in this mod's own list, run from its own frame tick. Not in Windows' dispatcher queue: a callback
// still queued there could outlive the DLL. The recorded 02:53 / 03:03 crashes
// were instead Host destruction; keeping this queue owned still prevents a separate lifetime risk.
void Later(std::function<void()> f) {
    if (t_stopping) return;
    State().later.push_back(std::move(f));
    StartTicking();
}

void StopTicking() {
    auto* s = t_state;
    if (!s || !s->ticking) return;
    wux::Media::CompositionTarget::Rendering(s->rendering);
    s->ticking = false;
}

void Follow(ULONGLONG ms) {
    auto& s = State();
    s.followUntil = std::max(s.followUntil, GetTickCount64() + ms);
    if (s.shown) StartTicking();
}

// YDesk's opening (StartTuning: the status panels' elastic glass): the cards grow from the corner
// under the bar, squashed and stretched with the area kept, as YDesk's own panels do.
void ApplyOpening() {
    auto* s = t_state;
    if (!s) return;
    float p = s->open.Open(), from = 0.92f, k = from + (1 - from) * p;
    float sx = k * s->open.StretchX(), sy = k * s->open.StretchY();
    // The anchor: the top-right corner of everything that opens, in each card's own dips.
    bool any = false;
    float right = 0, top = 0;
    for (auto& w : s->cards)
        if (auto e = w.get()) {
            auto l = Locate(e);
            float r = l.pos.x + static_cast<float>(e.ActualWidth());
            right = any ? std::max(right, r) : r;
            top = any ? std::min(top, l.pos.y) : l.pos.y;
            any = true;
        }
    for (auto& w : s->cards)
        if (auto e = w.get()) {
            auto l = Locate(e);
            auto v = ElementCompositionPreview::GetElementVisual(e);
            v.CenterPoint({right - l.pos.x, top - l.pos.y, 0});
            v.Scale({sx, sy, 1});
        }
}

void Settled();
void Relook();
void QuickSettingsAtAnchor();
bool NotificationsAtTop();
void UpdateNotificationReadiness();

bool NotificationGlassReady() {
    HWND glass = FindWindowW(L"YDeskNotificationGlass", nullptr);
    if (!glass || !IsWindowVisible(glass)) return false;
    auto& s = State();
    if (!s.notificationWindow || GetPropW(glass, kNotificationGlassOwner) != s.notificationWindow ||
        GetPropW(glass, kNotificationGlassEpoch) != reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(s.shownAt))) return false;
    auto ready = static_cast<ULONGLONG>(reinterpret_cast<UINT_PTR>(GetPropW(glass,L"YDesk.NotificationGlassReadyAt")));
    return ready && ready >= s.shownAt && GetTickCount64()-ready < 500;
}

bool OppositePanelHasFocus() {
    HWND foreground = GetForegroundWindow();
    wchar_t cls[64]{};
    if (!foreground || !GetClassNameW(foreground, cls, 64)) return false;
    if (g_target == Target::ShellExperienceHost) return wcscmp(cls, L"ControlCenterWindow") == 0;
    if (wcscmp(cls, L"Windows.UI.Core.CoreWindow") != 0) return false;
    wchar_t title[64]{};
    GetWindowTextW(foreground, title, 64);
    return GetPropW(foreground, kNotificationLayoutEpoch) ||
        wcscmp(title, L"Notification Center") == 0 || wcscmp(title, L"通知中心") == 0;
}

void RestoreHandoffOpacity(ThreadState& state) {
    for (auto const& [ref, opacity] : state.handoffOpacity) {
        try {
            if (auto element = ref.get()) {
                auto visual = ElementCompositionPreview::GetElementVisual(element);
                if (visual.Opacity() == 0) visual.Opacity(opacity);
            }
        } catch (...) {}
    }
    state.handoffOpacity.clear();
}

void SyncPanelHandoff() {
    auto* s = t_state;
    if (!s || !s->shown) return;
    const bool notifications = g_target == Target::ShellExperienceHost;
    const HWND externalGlass = notifications ? FindWindowW(L"YDeskNotificationGlass", nullptr) : nullptr;
    if (notifications && !externalGlass) {
        // The glass is a child of these cards. Their Windows exit transition moves both together.
        RestoreHandoffOpacity(*s);
        return;
    }
    bool waitingForGlass = externalGlass && !s->ydeskGlass && GetTickCount64() - s->shownAt < 120;
    if (!waitingForGlass && !OppositePanelHasFocus()) {
        RestoreHandoffOpacity(*s);
        return;
    }
    auto suppress = [&](wux::FrameworkElement const& element) {
        if (!element) return;
        if (std::ranges::any_of(s->handoffOpacity, [&](auto const& saved) { return saved.first.get() == element; })) return;
        auto visual = ElementCompositionPreview::GetElementVisual(element);
        s->handoffOpacity.emplace_back(winrt::make_weak(element), visual.Opacity());
        visual.Opacity(0);
    };
    for (auto const& card : s->cards) suppress(card.get());
    if (g_target == Target::ShellHost) {
        for (auto const& host : s->hosts) {
            auto panel = host->panelRef.get();
            if (panel && panel.Name() == L"FullScreenPageRoot") suppress(panel);
        }
    }
}

// Win+N: where its two cards are on screen, for YDesk, which draws its glass under them (this
// sandbox cannot draw it: no capture). Card rectangles and the window geometry sampled with them.
// Written to this process's temp folder, which YDesk can read (native/ydesk/src/notification_glass.h).
void WriteCards(bool shown) {
    auto* s = t_state;
    if (!s || g_target != Target::ShellExperienceHost) return;
    std::wstring text;
    HWND window = s->notificationWindow;
    RECT bounds{};
    if (!shown && window) RemovePropW(window, kNotificationLayoutEpoch);
    if (shown && s->notificationPositioned && NotificationBounds(window, bounds))
        for (auto& h : s->hosts) {
            auto panel = h->panelRef.get();
            if (!panel || (panel.Name() != L"NotificationCenterGrid" && panel.Name() != L"CalendarCenterGrid")) continue;
            for (auto& p : h->pieces) {
                if (!p->visible || p->w < 8 || p->h < 8) continue;
                float scale = panel.XamlRoot() ? static_cast<float>(panel.XamlRoot().RasterizationScale()) : 1.0f;
                // Layout may be from the geometry immediately before the shell moved.
                // Wait for the next Place before publishing a mismatched sample.
                if (!EqualRect(&p->windowBounds, &bounds)) continue;
                wchar_t line[96];
                swprintf(line, 96, L"%.0f %.0f %.0f %.0f %.0f\n",
                         p->x, p->y, p->w, p->h, h->radius * scale);
                text += line;
            }
        }
    if (shown && text.empty()) return;
    if (!shown) text = L"hidden\n";
    else {
        if (!SetPropW(window, kNotificationLayoutEpoch, reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(s->shownAt)))) return;
        wchar_t origin[128]{};
        swprintf(origin, 128, L"@ %llu %ld %ld\n! %ld %ld %llu\n", static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(window)),
                 bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top, s->shownAt);
        text += origin;
    }
    if (text == s->lastCardText) return;
    wchar_t temp[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temp)) return;
    std::wstring path = std::wstring(temp) + L"ydesk-cards.txt", tmp = path + L".tmp";
    if (FILE* f = _wfopen(tmp.c_str(), L"w")) {
        fputws(text.c_str(), f);
        fclose(f);
        if (MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            s->lastCardText = text; // failed writes must be retried, including a final hide
            if (HWND glass = FindWindowW(L"YDeskNotificationGlass", nullptr))
                PostMessageW(glass, WM_APP + 0x63, 0, 0);
        }
    }
}

RECT GlassBand(ThreadState const& state) {
    RECT band{};
    for (auto const& host : state.hosts)
        for (auto const& piece : host->pieces) {
            if (!piece->visible) continue;
            RECT pieceBounds{static_cast<LONG>(piece->x), static_cast<LONG>(piece->y),
                             static_cast<LONG>(piece->x + piece->w), static_cast<LONG>(piece->y + piece->h)};
            UnionRect(&band, &band, &pieceBounds);
        }
    if (!IsRectEmpty(&band)) InflateRect(&band, 8, 8);
    return band;
}

void Tick() {
    auto* s = t_state;
    if (!s) return;
    // Work put off until Windows has done its part (Later): run on this tick, never left with Windows.
    if (!s->later.empty()) {
        auto work = std::move(s->later);
        s->later.clear();
        for (auto& f : work) {
            try {
                f();
            } catch (...) {
            }
        }
        if (!t_state) return;
    }
    ULONGLONG now = GetTickCount64();
    float dt = std::clamp((now - s->lastTick) / 1000.0f, 1.0f / 240.0f, 0.05f);
    s->lastTick = now;
    bool notifications = g_target == Target::ShellExperienceHost;
    bool following = now < s->followUntil;
    if (following) {
        if (!notifications) QuickSettingsAtAnchor();
        else if (!s->notificationPositioned) s->notificationPositioned = NotificationsAtTop();
    }
    if (following)
        for (auto& h : s->hosts) Place(*h);
    if (s->shown && notifications) UpdateNotificationReadiness();
    SyncPanelHandoff();
    bool animated = s->opening;
    if (s->opening) {
        s->open.Step(dt);
        ApplyOpening();
        if (s->open.Settled()) s->opening = false;
    }
    if (following || animated) WriteCards(s->shown);
    // Another app's window came, went or moved behind: what is behind found again (its picture
    // comes with its first frame, which redraws the glass).
    if (s->shown && !s->opening && s->behind && (s->behindDirty || s->behind->HasUnstarted()) && now - s->behindAt >= 120) {
        s->behindDirty = false;
        s->behindAt = now;
        RECT band = GlassBand(*s);
        if (!IsRectEmpty(&band)) {
            s->behind->Update(QuickSettingsWindow(), band);
            s->dirty = true;
            s->relookAt = now + 350;  // (once the window there has drawn itself)
        } else s->behindDirty = true;
    }
    if (s->relookAt && now >= s->relookAt) {
        s->relookAt = 0;
        if (s->shown) Relook();
    }
    if (s->dirty && now - s->drawnAt >= kRedrawMs) RedrawNow();
    if (!following && s->followUntil) {
        s->followUntil = 0;
        Settled();
    }
    if (s->shown && !following && !s->opening && s->wallpaperPending) {
        s->wallpaperPending = false;
        if (!s->wallpaper->Start()) {
            s->noCapture = true;
            ydesk::Log(L"YDesk: wallpaper capture unavailable in Quick Settings");
        }
        RedrawSoon();
    }
    if (!s->shown && !s->opening && s->later.empty()) StopTicking();
}

// ---- colour from the background ---------------------------------------------------------------

struct Hsl {
    float h = 0, s = 0, l = 0;
};
Hsl ToHsl(float r, float g, float b) {
    float mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
    Hsl o;
    o.l = (mx + mn) / 2;
    if (d < 1e-4f) return o;
    o.s = o.l > 0.5f ? d / (2 - mx - mn) : d / (mx + mn);
    if (mx == r) o.h = std::fmod((g - b) / d + 6, 6.0f);
    else if (mx == g) o.h = (b - r) / d + 2;
    else o.h = (r - g) / d + 4;
    o.h /= 6;
    return o;
}
winrt::Windows::UI::Color FromHsl(Hsl c, uint8_t a) {
    auto f = [&](float n) {
        float k = std::fmod(n + c.h * 12, 12.0f), q = c.s * std::min(c.l, 1 - c.l);
        return c.l - q * std::max(-1.0f, std::min({k - 3, 9 - k, 1.0f}));
    };
    auto byte = [](float v) { return static_cast<uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); };
    return {a, byte(f(0)), byte(f(8)), byte(f(4))};
}
// The screen's colour where Quick Settings opens: the mean, and the saturation-weighted hue (so a
// blue sky over a white window still reads blue).
struct Backdrop {
    float r = 0.5f, g = 0.5f, b = 0.5f;
    Hsl vivid;
    float coverage = 0;  // how much of it is coloured (0 white/grey .. 1 all vivid)
};
Backdrop SampleColour(RECT rect) {
    Backdrop out;
    constexpr int n = 24;
    int w = rect.right - rect.left, h = rect.bottom - rect.top;
    if (w <= 0 || h <= 0) return out;
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), n, -n, 1, 32, BI_RGB};
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto old = SelectObject(dc, bmp);
    SetStretchBltMode(dc, HALFTONE);
    StretchBlt(dc, 0, 0, n, n, screen, rect.left, rect.top, w, h, SRCCOPY);
    double sr = 0, sg = 0, sb = 0, hx = 0, hy = 0, weight = 0, sat = 0;
    auto const* px = static_cast<uint8_t const*>(bits);
    for (int i = 0; px && i < n * n; i++) {
        float b = px[i * 4] / 255.0f, g = px[i * 4 + 1] / 255.0f, r = px[i * 4 + 2] / 255.0f;
        sr += r;
        sg += g;
        sb += b;
        auto c = ToHsl(r, g, b);
        float wgt = c.s * (1 - std::fabs(2 * c.l - 1));  // vivid, mid-light pixels count most
        hx += std::cos(c.h * 6.2831853) * wgt;
        hy += std::sin(c.h * 6.2831853) * wgt;
        weight += wgt;
        sat += c.s * wgt;
    }
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    out.r = static_cast<float>(sr / (n * n));
    out.g = static_cast<float>(sg / (n * n));
    out.b = static_cast<float>(sb / (n * n));
    out.coverage = static_cast<float>(std::clamp(weight / (n * n * 0.35), 0.0, 1.0));
    if (weight > 1e-3) {
        double hue = std::atan2(hy, hx) / 6.2831853;
        out.vivid.h = static_cast<float>(hue < 0 ? hue + 1 : hue);
        out.vivid.s = static_cast<float>(sat / weight);
        out.vivid.l = 0.5f;
    }
    return out;
}

winrt::Windows::UI::Color SystemAccent() {
    try {
        return winrt::Windows::UI::ViewManagement::UISettings().GetColorValue(winrt::Windows::UI::ViewManagement::UIColorType::Accent);
    } catch (...) {
        return {255, 10, 132, 255};
    }
}

// The wallpaper's own colour (its theme colour): from YDesk's live capture of the desktop (so a
// Wallpaper Engine scene counts as it is now), shrunk on the GPU to 32 x 32 and read back. The hue
// is the strongest of 36 hue bins (vivid, mid-light pixels weigh most), so a wallpaper of orange
// and blue gives one of them, not a grey purple between; then the mean of that hue's pixels.
// False if there is no capture or the wallpaper has no colour to speak of.
bool WallpaperTheme(winrt::Windows::UI::Color& out) {
    auto* s = t_state;
    if (!s || !s->wallpaper || !s->gpu) { ydesk::Log(L"YDesk: wallpaper colour: no capture"); return false; }
    // The captured wallpaper texture, copied whole to a texture the CPU can read, and sampled on a
    // 32 x 32 grid (02:29: shrinking it with Direct2D read back black after the first time).
    auto* source = s->wallpaper->Bitmap();
    if (!source) { ydesk::Log(L"YDesk: wallpaper colour: no capture bitmap"); return false; }
    winrt::com_ptr<IDXGISurface> surface;
    if (FAILED(source->GetSurface(surface.put())) || !surface) { ydesk::Log(L"YDesk: wallpaper colour: no surface"); return false; }
    auto texture = surface.try_as<ID3D11Texture2D>();
    if (!texture) { ydesk::Log(L"YDesk: wallpaper colour: no texture"); return false; }
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    winrt::com_ptr<ID3D11Texture2D> staging;
    if (FAILED(s->gpu->D3D()->CreateTexture2D(&desc, nullptr, staging.put()))) { ydesk::Log(L"YDesk: wallpaper colour: staging"); return false; }
    auto* context = s->gpu->Context();
    context->CopyResource(staging.get(), texture.get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped))) { ydesk::Log(L"YDesk: wallpaper colour: map"); return false; }
    constexpr UINT n = 32;
    struct Px {
        Hsl c;
        float w;
    };
    std::vector<Px> pixels;
    double bins[36]{};
    for (UINT y = 0; y < n; y++)
        for (UINT x = 0; x < n; x++) {
            UINT px = (x * 2 + 1) * desc.Width / (n * 2), py = (y * 2 + 1) * desc.Height / (n * 2);
            auto const* p = static_cast<uint8_t const*>(mapped.pData) + py * mapped.RowPitch + px * 4;
            auto c = ToHsl(p[2] / 255.0f, p[1] / 255.0f, p[0] / 255.0f);
            float w = c.s * (1 - std::fabs(2 * c.l - 1));
            pixels.push_back({c, w});
            bins[std::min(35, static_cast<int>(c.h * 36))] += w;
        }
    context->Unmap(staging.get(), 0);
    int peak = 0;
    double best = -1, total = 0;
    for (int i = 0; i < 36; i++) {
        double v = bins[i] + 0.5 * (bins[(i + 35) % 36] + bins[(i + 1) % 36]);
        total += bins[i];
        if (v > best) best = v, peak = i;
    }
    if (total < n * n * 0.04) { ydesk::Log(L"YDesk: wallpaper colour: too grey (%.1f)", total); return false; }  // (a grey or black wallpaper)
    float centre = (peak + 0.5f) / 36;
    double hx = 0, hy = 0, sat = 0, light = 0, weight = 0;
    for (auto const& p : pixels) {
        float d = std::fabs(p.c.h - centre);
        if (std::min(d, 1 - d) > 0.045f || p.w <= 0) continue;  // (within about 16 degrees)
        hx += std::cos(p.c.h * 6.2831853) * p.w;
        hy += std::sin(p.c.h * 6.2831853) * p.w;
        sat += p.c.s * p.w;
        light += p.c.l * p.w;
        weight += p.w;
    }
    if (weight <= 1e-4) { ydesk::Log(L"YDesk: wallpaper colour: no weight"); return false; }
    double hue = std::atan2(hy, hx) / 6.2831853;
    Hsl theme{static_cast<float>(hue < 0 ? hue + 1 : hue), static_cast<float>(sat / weight), static_cast<float>(light / weight)};
    // A control's colour: vivid enough to read as "on", mid-light under a white symbol.
    // Clean and light (user, 2026-11-07 00:44: "太暗太脏了 ... 再干净、再浅一些"): the hue kept, a clear
    // mid saturation, lifted lightness.
    theme.s = std::clamp(theme.s * 1.05f, 0.55f, 0.80f);
    theme.l = std::clamp(theme.l + 0.12f, 0.64f, 0.72f);
    out = FromHsl(theme, 255);
    return true;
}

// ---- the palette: every colour the look gives Windows' brushes, by role --------------------------
// The theme gives the brushes of Windows' visual states placeholder colours (its dark palette, accent
// #0A84FF). A brush is recognised by its colour (a placeholder, or what this mod gave it last) and
// gets its role's colour for the current light/dark appearance and accent, in place, so Windows'
// states (hover, pressed, on/off) keep working. Every role colour is unique within and across the
// two palettes (the alpha bytes differ), so no colour stands for two roles.
using Colour = winrt::Windows::UI::Color;
inline uint32_t Key(Colour c) { return (uint32_t{c.A} << 24) | (uint32_t{c.R} << 16) | (uint32_t{c.G} << 8) | c.B; }
inline Colour Alpha(Colour c, uint8_t a) {
    c.A = a;
    return c;
}
enum class Palette { MacDark, MacLight, YDesk };
std::array<Colour, kRoles> MakePalette(Palette look, Colour accent) {
    std::array<Colour, kRoles> p{};
    if (look == Palette::YDesk) {
        // YDesk (the dock): white symbols on the adaptive glass, which dims itself over a bright
        // backdrop so they stay readable; on = a capsule in the wallpaper's colour (`accent` is
        // WallpaperTheme's here) with a white symbol; the sliders filled with it too.
        auto lighter = [&](float dl) {
            float r = accent.R / 255.0f, g = accent.G / 255.0f, b = accent.B / 255.0f;
            auto c = ToHsl(r, g, b);
            c.l = std::clamp(c.l + dl, 0.0f, 1.0f);
            return FromHsl(c, 255);
        };
        // (Near opaque: the dimmed glass under a translucent fill made it look dark and muddy.)
        p[kFill] = Alpha(accent, 0xF8), p[kFillHover] = Alpha(lighter(0.05f), 0xF6), p[kFillPressed] = Alpha(lighter(-0.06f), 0xE8);
        p[kOn] = {0xFB, 255, 255, 255}, p[kOff] = {0xFC, 255, 255, 255}, p[kOffPressed] = {0xE3, 255, 255, 255};
        p[kHoverOff] = {0x3A, 0xD6, 0xD6, 0xDA}, p[kPressedOff] = {0x0D, 255, 255, 255}, p[kTrack] = {0x45, 255, 255, 255}, p[kText] = {0xF0, 255, 255, 255};
        p[kSliderFill] = Alpha(accent, 0xF3);
    } else if (look == Palette::MacLight) {
        // On: a solid accent capsule with a white symbol (on light glass a white "on" fill would vanish).
        p[kFill] = Alpha(accent, 0xEB), p[kFillHover] = Alpha(accent, 0xFA), p[kFillPressed] = Alpha(accent, 0xD2);
        p[kOn] = {0xFE, 255, 255, 255}, p[kOff] = {0xE6, 0x1C, 0x1C, 0x1E}, p[kOffPressed] = {0xB3, 0x1C, 0x1C, 0x1E};
        p[kHoverOff] = {0x12, 0, 0, 0}, p[kPressedOff] = {0x1E, 0, 0, 0}, p[kTrack] = {0x2E, 0, 0, 0}, p[kText] = {0xD9, 0, 0, 0};
        p[kSliderFill] = {0xF5, 255, 255, 255};  // (white, as the theme's placeholder)
    } else {
        // On: white glass with a symbol in the accent (macOS 26 over a dark or vivid desktop).
        p[kFill] = {0xEB, 255, 255, 255}, p[kFillHover] = {0xFA, 255, 255, 255}, p[kFillPressed] = {0xD2, 255, 255, 255};
        p[kOn] = Alpha(accent, 0xFD), p[kOff] = {0xFF, 255, 255, 255}, p[kOffPressed] = {0xE6, 255, 255, 255};
        p[kHoverOff] = {0x16, 255, 255, 255}, p[kPressedOff] = {0x0A, 255, 255, 255}, p[kTrack] = {0x40, 255, 255, 255}, p[kText] = {0xF2, 255, 255, 255};
        p[kSliderFill] = {0xF5, 255, 255, 255};  // (the theme's placeholder: HorizontalDecreaseRect)
    }
    if (look == Palette::YDesk && ydesk::BlackInk()) {  // Settings > Text colour: black
        p[kOff] = {0xFC, 12, 12, 14}, p[kOffPressed] = {0xE3, 12, 12, 14}, p[kText] = {0xF0, 12, 12, 14};
        p[kOn] = {0xFB, 12, 12, 14};
    }
    p[kCard] = {0x01, 0x10, 0x10, 0x10};  // (Win+N's cards: the theme's placeholder; SetPalette gives the look's)
    return p;
}
void SetPalette(Palette look, Colour accent) {
    auto& s = State();
    if (s.roles.empty()) {
        // The theme's placeholders (theme.cpp) are the macOS dark palette with #0A84FF.
        auto placeholders = MakePalette(Palette::MacDark, {255, 0x0A, 0x84, 0xFF});
        for (int r = 0; r < kRoles; r++) s.roles[Key(placeholders[r])] = r;
        s.roles[Key(Colour{0xE8,0x2E,0x2E,0x34})] = kCard;
        s.roles[Key(Colour{0xFF, 0x0A, 0x84, 0xFF})] = kOn;  // (Foreground@Checked*)
    }
    s.palette = MakePalette(look, accent);
    // Win+N's cards: clear over the YDesk glass; where the sandbox refuses the screen capture (no
    // glass), YDesk's dimmed-glass grey, darker over a light backdrop so white words stay readable.
    {
        // Continuous with how light the backdrop is (as YDesk's glass dims): clearer and darker over a
        // dark one, a denser lighter grey over a light one; always white words on it.
        float t = std::clamp((s.luminance - 0.20f) / 0.65f, 0.0f, 1.0f);
        t = t * t * (3 - 2 * t);
        auto mix = [&](int a, int b) { return static_cast<uint8_t>(a + (b - a) * t + 0.5f); };
        bool ready = g_target == Target::ShellExperienceHost ? true : !s.noCapture;  // (Win+N: always clear, never Windows' own panel colour while the glass comes up)
        s.palette[kCard] = ready ? Colour{0x01, 0x10, 0x10, 0x10} : Colour{0xE8, mix(0x2E, 0x5C), mix(0x2E, 0x5C), mix(0x34, 0x63)};
    }
    for (int r = 0; r < kRoles; r++) s.roles[Key(s.palette[r])] = r;  // (recognised next time)
}
// One of Windows' brushes in its role's colour now.
void Recolour(wux::Media::Brush const& brush) {
    auto* s = t_state;
    auto solid = brush.try_as<wux::Media::SolidColorBrush>();
    if (!s || !solid) return;
    auto c = solid.Color();
    auto it = s->roles.find(Key(c));
    int role = it != s->roles.end() ? it->second : -1;
    if (role < 0) {
        // A colour from the wallpaper or backdrop that an earlier load of this mod gave the brush
        // (its palette is gone with it, 00:58 2026-11-07: the "on" tiles kept the old dark rose
        // after an update): known by its alpha byte, which is unique to each coloured role.
        bool coloured = std::max({c.R, c.G, c.B}) - std::min({c.R, c.G, c.B}) > 24;
        if (coloured) switch (c.A) {
                case 0xEE: case 0xF8: case 0xEB: role = kFill; break;
                case 0xF7: case 0xF6: case 0xFA: role = kFillHover; break;
                case 0xD5: case 0xE8: case 0xD2: role = kFillPressed; break;
                case 0xF3: role = kSliderFill; break;
                case 0xFD: role = kOn; break;
                default: break;
            }
        if (role < 0) return;
        s->roles[Key(c)] = role;
    }
    auto want = s->palette[role];
    if (Key(want) != Key(solid.Color())) solid.Color(want);
}

// Tint and accent from what is behind (Apple: tinted glass "changes hue, brightness and saturation
// depending on what's behind"; tint only for emphasis, never a solid fill).
void TakeColour(RECT where, bool live = false) {
    auto& s = State();
    auto bd = SampleColour(where);
    auto mean = ToHsl(bd.r, bd.g, bd.b);
    bool grey = bd.vivid.s < 0.12f;
    // As much colour as there is behind: a few blue pixels on a white page tint it only a little
    // (macOS: near-neutral glass over white), a blue desktop makes it blue glass.
    float colour = std::clamp(bd.coverage, 0.0f, 1.0f);
    Hsl tint = grey ? mean : Hsl{bd.vivid.h, std::min(0.75f, bd.vivid.s * 1.35f) * (0.25f + 0.75f * colour), std::clamp(mean.l, 0.32f, 0.6f)};
    if (grey) tint.s = std::min(tint.s, 0.08f);
    uint8_t alpha = static_cast<uint8_t>(255 * std::clamp(0.06f + 0.22f * tint.s * (0.4f + 0.6f * colour), 0.06f, 0.26f));
    if (!s.tintBrush) s.tintBrush = s.gpu->Compositor().CreateColorBrush();
    // (YDesk's style is the dock's clear glass: no tint.)
    s.tintBrush.Color(s.mac ? FromHsl(tint, alpha) : Colour{0, 0, 0, 0});
    if (grey) {
        s.accent = SystemAccent();
    } else {
        s.accent = FromHsl({bd.vivid.h, std::max(0.78f, bd.vivid.s), 0.5f}, 255);
    }
    float luminance = 0.2126f * bd.r + 0.7152f * bd.g + 0.0722f * bd.b;
    s.luminance = luminance;
    s.light = live ? (s.light ? luminance > 0.47f : luminance > 0.63f) : luminance > 0.55f;
    // macOS: light or dark controls for what is behind (small controls flip between light and dark
    // with the background, and so do their symbols). YDesk: the dock's white symbols, always.
    SetPalette(!s.mac ? Palette::YDesk : s.light ? Palette::MacLight : Palette::MacDark, !s.mac ? s.theme : s.accent);
    // The tiles' names are on the backdrop itself (not on glass): readable on it in both styles.
    // White (user, 2026-11-07 10:20: "win+a里的字色改为白色"). Over a white page they vanished (11:15);
    // since 11:45 the main card has its own glass behind them (AttachNow, ControlCenterRegion), as the
    // pages do, so YDesk's style keeps them white; macOS' still flips to dark over a light backdrop.
    Colour label = !s.mac && ydesk::BlackInk() ? Colour{0xF2, 12, 12, 14} : s.mac && s.light ? Colour{0xDB, 0, 0, 0} : Colour{0xF2, 255, 255, 255};
    if (!s.labelBrush) s.labelBrush = wux::Media::SolidColorBrush(label);
    else s.labelBrush.Color(label);
    if (s.fillBrush) s.fillBrush.Color(s.palette[kSliderFill]);
    auto symbol = s.palette[kText];
    if (!s.symbolBrush) s.symbolBrush = wux::Media::SolidColorBrush(symbol);
    else s.symbolBrush.Color(symbol);
    if (!live) ydesk::Log(L"YDesk: colour behind: mean %.2f,%.2f,%.2f vivid hue %.2f sat %.2f -> tint #%02X%02X%02X%02X accent #%02X%02X%02X", bd.r, bd.g,
               bd.b, bd.vivid.h, bd.vivid.s, s.tintBrush.Color().A, s.tintBrush.Color().R, s.tintBrush.Color().G, s.tintBrush.Color().B,
               s.accent.R, s.accent.G, s.accent.B);
}

template <typename T> std::vector<T> Descendants(wux::DependencyObject const& node, std::function<bool(T const&)> keep, int depth = 0) {
    std::vector<T> out;
    if (!node || depth > 14) return out;
    int n = wux::Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < n; i++) {
        auto child = wux::Media::VisualTreeHelper::GetChild(node, i);
        if (auto t = child.try_as<T>(); t && keep(t)) {
            out.push_back(t);
            continue;
        }
        auto more = Descendants<T>(child, keep, depth + 1);
        out.insert(out.end(), more.begin(), more.end());
    }
    return out;
}

wux::FrameworkElement FindNamed(wux::DependencyObject const& node, std::wstring_view name, int depth = 0) {
    if (!node || depth > 12) return nullptr;
    int n = wux::Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < n; i++) {
        auto child = wux::Media::VisualTreeHelper::GetChild(node, i);
        if (auto fe = child.try_as<wux::FrameworkElement>(); fe && fe.Name() == name) return fe;
        if (auto found = FindNamed(child, name, depth + 1)) return found;
    }
    return nullptr;
}

// (Diagnostics: a tile's elements, once, to the log: class, name, offset, size, margin, padding,
// border — to see the Wi-Fi seam and how page tiles lay out their chevron.)
void DumpTree(wux::DependencyObject const& node, int depth, std::wstring& out, int maxDepth = 9) {
    if (!node || depth > maxDepth) return;
    if (auto fe = node.try_as<wux::FrameworkElement>()) {
        auto o = fe.ActualOffset();
        auto m = fe.Margin();
        wchar_t line[400];
        swprintf(line, 400, L"\n%*ls%ls #%ls @%.1f,%.1f %.1fx%.1f m%.0f,%.0f,%.0f,%.0f op%.2f", depth * 2, L"", winrt::get_class_name(fe).c_str(),
                 fe.Name().c_str(), o.x, o.y, fe.ActualWidth(), fe.ActualHeight(), m.Left, m.Top, m.Right, m.Bottom, fe.Opacity());
        out += line;
        if (auto b = fe.try_as<wux::Controls::Border>()) {
            auto t = b.BorderThickness();
            swprintf(line, 400, L" border%.1f,%.1f,%.1f,%.1f", t.Left, t.Top, t.Right, t.Bottom);
            out += line;
        }
        if (auto cp = fe.try_as<wux::Controls::ContentPresenter>()) {
            auto t = cp.BorderThickness();
            auto p = cp.Padding();
            swprintf(line, 400, L" border%.1f,%.1f,%.1f,%.1f pad%.0f,%.0f,%.0f,%.0f", t.Left, t.Top, t.Right, t.Bottom, p.Left, p.Top, p.Right, p.Bottom);
            out += line;
        }
        if (auto tb = fe.try_as<wux::Controls::TextBlock>()) {
            out += L" '" + std::wstring(tb.Text()) + L"'";
            if (auto fg = tb.Foreground().try_as<wux::Media::SolidColorBrush>()) {
                auto c = fg.Color();
                swprintf(line, 400, L" fg #%02X%02X%02X%02X x%.2f", c.A, c.R, c.G, c.B, fg.Opacity());
                out += line;
            }
        }
        if (auto pnl = fe.try_as<wux::Controls::Panel>())
            if (auto bg = pnl.Background().try_as<wux::Media::SolidColorBrush>()) {
                auto c = bg.Color();
                swprintf(line, 400, L" bg #%02X%02X%02X%02X", c.A, c.R, c.G, c.B);
                out += line;
            }
        if (auto fi = fe.try_as<wux::Controls::FontIcon>()) {
            swprintf(line, 400, L" glyph U+%04X size %.0f", fi.Glyph().size() ? fi.Glyph()[0] : 0, fi.FontSize());
            out += line;
        }
    }
    int n = wux::Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < n; i++) DumpTree(wux::Media::VisualTreeHelper::GetChild(node, i), depth + 1, out, maxDepth);
}

// The "on" tiles' symbols in the colour taken from the background (the brush Windows' visual state
// set on them is recoloured in place, so the state keeps working).
void ColourToggles(Host& host) {
    auto& s = State();
    if (!host.dumped)
        if (auto panel = host.panelRef.get(); panel && IsShown(panel)) {
            host.dumped = true;
            // (The chevron half of a split tile, line by line: the log cuts long lines.)
            if (auto l2 = FindNamed(panel, L"SplitL2Button")) {
                std::wstring tree;
                DumpTree(l2, 0, tree);
                size_t start = 0;
                while (start < tree.size()) {
                    size_t end = tree.find(L'\n', start + 1);
                    if (end == std::wstring::npos) end = tree.size();
                    ydesk::Log(L"YDesk: split L2:%ls", tree.substr(start, end - start).c_str());
                    start = end;
                }
            }
        }
    // Page tiles (one button, its symbol and a chevron "›" side by side in the middle) laid out as
    // the split tiles are: the symbol in the middle of the left half, the chevron in the middle of
    // the right (user, 01:01: "所有可以跳转的页面图标样式请统一").
    if (auto panel = host.panelRef.get())
        for (auto child : panel.as<wux::Controls::Panel>().Children()) {
            auto button = child.try_as<wux::FrameworkElement>();
            if (!button || !IsTileButton(child) || button.Name() == L"SplitL2Button" || FindNamed(panel, L"SplitL2Button")) continue;
            wux::Controls::FontIcon chevron{nullptr};
            for (auto f : Descendants<wux::Controls::FontIcon>(button, [](auto const& i) { return i.Glyph() == L"\xE974"; })) chevron = f;
            if (!chevron) continue;
            chevron.FontSize(16);  // (the split tiles' chevron size)
            auto group = wux::Media::VisualTreeHelper::GetParent(chevron).try_as<wux::FrameworkElement>();
            if (!group) continue;
            float w = static_cast<float>(button.ActualWidth()), gx = Locate(group).pos.x - Locate(button).pos.x;
            for (int i = 0, n = wux::Media::VisualTreeHelper::GetChildrenCount(group); i < n; i++) {
                auto part = wux::Media::VisualTreeHelper::GetChild(group, i).try_as<wux::FrameworkElement>();
                if (!part || !IsShown(part)) continue;
                bool isChevron = part == chevron;
                float centre = gx + part.ActualOffset().x + static_cast<float>(part.ActualWidth()) / 2;
                float want = w * (isChevron ? 0.75f : 0.257f);  // (as the split tiles: 72 and 24.7 of 96)
                ElementCompositionPreview::SetIsTranslationEnabled(part, true);
                ElementCompositionPreview::GetElementVisual(part).Properties().InsertVector3(L"Translation", {want - centre, 0, 0});
            }
        }
    std::vector<std::pair<float, wux::Controls::ContentPresenter>> shown;
    std::vector<wux::FrameworkElement> buttons;  // (as they are now: a split tile's second button may come later)
    if (auto panel = host.panelRef.get())
        for (auto child : panel.as<wux::Controls::Panel>().Children())
            if (IsTileButton(child)) buttons.push_back(child.as<wux::FrameworkElement>());
    for (auto const& t : buttons) {
        auto cp = FindNamed(t, L"ContentPresenter").try_as<wux::Controls::ContentPresenter>();
        if (!cp) continue;
        if (IsShown(t)) shown.push_back({t.ActualOffset().x, cp});
        // The brushes Windows' visual state put on it now, in the current palette.
        if (auto b = cp.Background()) Recolour(b);
        if (auto f = cp.Foreground()) Recolour(f);
    }
    // Capsules; a split tile is one pill: round outside, a straight seam between toggle and chevron.
    std::sort(shown.begin(), shown.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
    for (size_t i = 0; i < shown.size(); i++) {
        double l = i == 0 ? 24 : 0, r = i + 1 == shown.size() ? 24 : 0;
        shown[i].second.CornerRadius({l, r, r, l});
        // One pill with no seam (user, 00:44: "wifi中间明显有一道缝隙，请贴合"): the halves meet,
        // each reaching a pixel over the join.
        if (shown.size() > 1) shown[i].second.Margin({i == 0 ? 0.0 : -1.0, 0, i + 1 == shown.size() ? 0.0 : -1.0, 0});
    }
    // ... and a divider Windows draws between them (Wi-Fi's) not shown.
    if (shown.size() > 1)
        if (auto panel = host.panelRef.get())
            for (auto child : panel.as<wux::Controls::Panel>().Children())
                if (auto fe = child.try_as<wux::FrameworkElement>(); fe && !IsTileButton(child) && fe.Name() != kHostName && fe.ActualWidth() > 0 &&
                                                                    fe.ActualWidth() <= 3)
                    fe.Opacity(0);
    for (auto const& t : buttons)
        for (auto line : Descendants<wux::FrameworkElement>(t, [](auto const& e) {
                 auto n = e.Name();
                 return n.size() && (std::wstring_view(n).find(L"Divider") != std::wstring_view::npos ||
                                     std::wstring_view(n).find(L"Separator") != std::wstring_view::npos);
             }))
            if (shown.size() > 1) line.Opacity(0);
    // Its name, readable on what is behind (Apple: symbols and text flip for contrast).
    if (s.labelBrush)
        for (auto& ref : host.labels)
            if (auto label = ref.get()) label.Foreground(s.labelBrush);
}
// A module's slider tracks in the palette, and its white symbols and words in the text colour (dark
// on light glass): those Windows drew white, or this mod coloured before.
void ColourModule(Host& host) {
    auto& s = State();
    auto panel = host.panelRef.get();
    if (!panel || !s.symbolBrush) return;
    // A card's own background (Win+N's two cards: the kCard placeholder, theme.cpp).
    if (auto p = panel.try_as<wux::Controls::Panel>())
        if (auto b = p.Background()) Recolour(b);
    auto whiteish = [&](wux::Media::Brush const& b) {
        if (b == s.symbolBrush || b == s.labelBrush) return true;
        auto solid = b.try_as<wux::Media::SolidColorBrush>();
        if (!solid) return false;
        auto c = solid.Color();
        return c.A > 0x80 && c.R > 200 && c.G > 200 && c.B > 200;
    };
    for (auto const& t : host.targets(panel)) {
        for (auto rect : Descendants<wux::Shapes::Rectangle>(t, [](auto const& r) { return r.Name() == L"HorizontalTrackRect" || r.Name() == L"HorizontalDecreaseRect" || r.Name() == L"SwitchKnobBounds"; }))
            if (auto fill = rect.Fill()) Recolour(fill);
        for (auto text : Descendants<wux::Controls::TextBlock>(t, [](auto const&) { return true; }))
            if (auto f = text.Foreground(); f && whiteish(f)) text.Foreground(s.symbolBrush);
        for (auto icon : Descendants<wux::Controls::IconElement>(t, [](auto const&) { return true; }))
            if (auto f = icon.Foreground(); f && whiteish(f)) icon.Foreground(s.symbolBrush);
    }
}

void ColourSoon(Host* host) {
    // After Windows has applied the new visual state.
    Later([host] {
        if (t_state)
            for (auto& h : t_state->hosts)
                if (h.get() == host) ColourToggles(*h);
    });
}

void UpdateNotificationReadiness() {
    auto& s = State();
    bool ready = NotificationGlassReady();
    if (ready == s.ydeskGlass) return;
    s.ydeskGlass = ready;
    SetPalette(!s.mac ? Palette::YDesk : s.light ? Palette::MacLight : Palette::MacDark, !s.mac ? s.theme : s.accent);
    for (auto& h : s.hosts) if (h->kind == Kind::Module) ColourModule(*h);
    ydesk::Log(L"Win+N: background %ls", ready ? L"ready" : L"fallback");
}

// ---- showing --------------------------------------------------------------------------------

void LogPlacement(wchar_t const* when) {
    auto* s = t_state;
    if (!s) return;
    size_t pieces = 0, visible = 0;
    for (auto& h : s->hosts)
        for (auto& p : h->pieces) {
            pieces++;
            visible += p->visible;
        }
    ydesk::Log(L"YDesk: %ls: %zu layer(s), %zu glass piece(s), %zu drawn; behind %zu (%zu with a picture)", when, s->hosts.size(), pieces, visible,
               s->behind ? s->behind->Count() : 0, s->behind ? s->behind->Ready() : 0);
}

// While it is open, other apps' windows behind it (one opening from it, one closing, moving): the
// glass shows them as they are now (user, 2026-11-06: "打开别的应用，它的背景还是原来的").
void CALLBACK OnBehindEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
    auto* s = t_state;
    if (!s || !s->shown || object != OBJID_WINDOW || child != CHILDID_SELF || !hwnd) return;
    if (GetAncestor(hwnd, GA_ROOT) != hwnd) return;
    if (event == EVENT_SYSTEM_FOREGROUND) {
        try { SyncPanelHandoff(); } catch (...) {}
    }
    if (s->behind) s->behindDirty = true;
}
void WatchBehind(bool on) {
    auto& s = State();
    if (!on) {
        for (auto hook : s.liveHooks) UnhookWinEvent(hook);
        s.liveHooks.clear();
        return;
    }
    if (!s.liveHooks.empty()) return;
    DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
    for (auto range : {std::pair<DWORD, DWORD>{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
                       {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
                       {EVENT_OBJECT_DESTROY, EVENT_OBJECT_REORDER},  // (destroy, show, hide, reorder)
                       {EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE},
                       {EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED}})
        if (auto hook = SetWinEventHook(range.first, range.second, nullptr, &OnBehindEvent, 0, 0, flags)) s.liveHooks.push_back(hook);
}

void SolveLooks(RECT sample, bool live);

// The wallpaper's colour, kept (HKCU\Software\YDesk ControlCenterTheme, ARGB) for an opening
// before the wallpaper capture has its first frame.
void SaveTheme(Colour c) {
    DWORD v = Key(c);
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\YDesk", L"ControlCenterTheme", REG_DWORD, &v, sizeof(v));
}
bool LoadTheme(Colour& c) {
    DWORD v = 0, size = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\YDesk", L"ControlCenterTheme", RRF_RT_REG_DWORD, nullptr, &v, &size) != ERROR_SUCCESS) return false;
    c = {static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
    return true;
}
// The wallpaper capture's first frame, when an opening had to do without it: its colour now, the
// "on" tiles and sliders recoloured.
void ThemeFromFirstFrame() {
    auto* s = t_state;
    // Also while it is open, as the wallpaper changes (user, 01:30: "切换桌面背景后不能及时更换主题色"):
    // the capture's frames, read at most every 0.7 s, a new colour taken when it differs.
    if (!s || (!s->themePending && !s->shown)) return;
    if (g_target != Target::ShellExperienceHost && s->shown && (s->opening || GetTickCount64() - s->shownAt < 800)) return;
    static ULONGLONG last = 0;
    ULONGLONG now = GetTickCount64();
    if (!s->themePending && now - last < 700) return;
    last = now;
    Colour c{};
    if (!WallpaperTheme(c)) return;
    bool same = std::abs(c.R - s->theme.R) + std::abs(c.G - s->theme.G) + std::abs(c.B - s->theme.B) < 12;
    bool first = s->themePending;
    s->themePending = false;
    if (same && !first) return;
    s->theme = c;
    SaveTheme(c);
    ydesk::Log(L"YDesk: theme colour #%02X%02X%02X (the wallpaper's, %ls)", c.R, c.G, c.B, first ? L"from its first frame" : L"it changed");
    if (s->mac) return;
    SetPalette(Palette::YDesk, c);
    if (s->fillBrush) s->fillBrush.Color(s->palette[kSliderFill]);
    for (auto& h : s->hosts) {
        if (h->kind == Kind::Tile) ColourToggles(*h);
        else if (h->kind == Kind::Module) ColourModule(*h);
    }
}

// Quick Settings came on screen: colour and look from what is behind it now, then YDesk's opening.
// Win+N (ShellExperienceHost): its window moved to the top of the work area, under YDesk's bar,
// as Win+A opens (user, 05:01: "位置...和ydesk不一样"; the SetWindowPos hook alone did not move it).
// Logged: where Windows put it, so the next round knows how that window is laid out.
// Win+N's window reaches from under the bar to the screen's bottom (06:14 log: [2020,78 540x1522])
// and Windows aligns the notification and calendar cards to its bottom. They go to its top instead:
// every bottom-aligned element from the notification card up to the window's root, top-aligned.
// The chain is logged once (what Windows' layout there is).
thread_local winrt::weak_ref<wux::FrameworkElement> g_notificationGrid;
long g_workTop = 0, g_workBottom = 0;

RECT QuickSettingsCardBounds(RECT const& wr) {
    RECT cards{};
    for (auto& ref : State().cards) if (auto e = ref.get(); e && IsShown(e) && e.XamlRoot()) {
        auto at = Locate(e); float scale = static_cast<float>(e.XamlRoot().RasterizationScale());
        RECT r{wr.left + static_cast<LONG>(std::lround(at.pos.x * scale)), wr.top + static_cast<LONG>(std::lround(at.pos.y * scale)),
               wr.left + static_cast<LONG>(std::lround((at.pos.x + e.ActualWidth()) * scale)),
               wr.top + static_cast<LONG>(std::lround((at.pos.y + e.ActualHeight()) * scale))};
        UnionRect(&cards, &cards, &r);
    }
    return cards;
}

void QuickSettingsAtAnchor() {
    HWND bar = FindWindowW(L"YDeskStatusBar", nullptr), w = QuickSettingsWindow();
    RECT br{}, wr{};
    if (!bar || !w || !IsWindowVisible(bar) || !GetWindowRect(bar, &br) || !GetWindowRect(w, &wr)) return;
    auto anchor = GetPropW(bar, L"YDesk.QuickSettingsAnchorRight");
    if (!anchor || MonitorFromWindow(bar, MONITOR_DEFAULTTONEAREST) != MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST)) return;
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi)) return;
    RECT cards = QuickSettingsCardBounds(wr);
    if (IsRectEmpty(&cards)) return;
    LONG right = std::clamp(static_cast<LONG>(reinterpret_cast<INT_PTR>(anchor)),
                            std::min(mi.rcWork.right, mi.rcWork.left + cards.right - cards.left), mi.rcWork.right);
    LONG top = std::max(br.bottom, mi.rcWork.top) + MulDiv(8, GetDpiForWindow(w), 96);
    LONG dx = right - cards.right, dy = top - cards.top;
    if (std::abs(dx) <= 2 && std::abs(dy) <= 2) return;
    SetWindowPos(w, nullptr, wr.left + dx, wr.top + dy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void NotificationsContentAtTop(wux::FrameworkElement const& grid) {
    if (grid) g_notificationGrid = winrt::make_weak(grid);
    auto start = g_notificationGrid.get();
    if (!start) return;
    static bool logged = false;
    int changed = 0;
    for (wux::DependencyObject n = start; n; n = wux::Media::VisualTreeHelper::GetParent(n)) {
        auto fe = n.try_as<wux::FrameworkElement>();
        if (!fe) continue;
        if (!logged)
            ydesk::Log(L"YDesk: Win+N chain: %ls #%ls valign %d height %.0f", winrt::get_class_name(fe).c_str(), fe.Name().c_str(),
                       static_cast<int>(fe.VerticalAlignment()), fe.ActualHeight());
        // Windows draws only the bottom part of its window (where it lays the cards out); aligned higher,
        // they vanish (10:11). So Windows' own layout stays; the window is slid up instead
        // (NotificationsAtTop). An earlier build's top alignment in a live panel is put back.
        if (fe.Name() == L"NotificationCenterGrid" && fe.VerticalAlignment() == wux::VerticalAlignment::Top) {
            fe.VerticalAlignment(wux::VerticalAlignment::Bottom);
            changed++;
        }
        if (fe.Name() == L"RootContent" && fe.VerticalAlignment() == wux::VerticalAlignment::Top) {
            fe.VerticalAlignment(wux::VerticalAlignment::Stretch);
            changed++;
        }
    }
    if (!logged || changed) ydesk::Log(L"YDesk: Win+N content: %d element(s) moved from the bottom to the top", changed);
    logged = true;
}

bool NotificationsAtTop() {
    auto& s = State();
    HWND w = s.notificationWindow;
    RECT r{};
    if (!NotificationBounds(w, r)) return false;
    auto grid = g_notificationGrid.get();
    if (!grid || !grid.XamlRoot() || grid.ActualWidth() <= 1 || grid.ActualHeight() <= 1) return false;
    auto root = grid.XamlRoot();
    float scale = static_cast<float>(root.RasterizationScale());
    LONG width = r.right - r.left, height = r.bottom - r.top;
    auto rootSize = root.Size();
    if (!std::isfinite(scale) || scale <= 0 || std::fabs(rootSize.Height * scale - height) > 6) return false;
    auto location = Locate(grid).pos;
    if (!std::isfinite(location.x) || !std::isfinite(location.y) || location.y < 0 || location.y >= rootSize.Height) return false;
    LONG offsetX = std::lround(location.x * scale), offsetY = std::lround(location.y * scale);
    RECT sample{offsetX, offsetY, offsetX + width, offsetY + height};
    if (!EqualRect(&sample, &s.notificationAnchorSample)) {
        s.notificationAnchorSample = sample;
        return false;
    }
    wchar_t title[64]{};
    GetWindowTextW(w, title, 64);
    MONITORINFO mi{sizeof(mi)};
    if (!GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi)) return true;
    UINT dpi = GetDpiForWindow(w);
    // (The sandbox sees the whole screen as its work area: YDesk's reading, ApplyBeacon, has the real one.)
    if (g_workBottom > g_workTop) mi.rcWork.top = g_workTop, mi.rcWork.bottom = g_workBottom;
    else if (mi.rcWork.top == mi.rcMonitor.top) mi.rcWork.top += MulDiv(34, dpi ? dpi : 96, 96);  // (no reading yet: YDesk's bar, 34 dips)
    int top = mi.rcWork.top + MulDiv(12, dpi ? dpi : 96, 96);
    ydesk::Log(L"YDesk: Win+N stable window '%ls' at [%ld,%ld %ldx%ld]", title, r.left, r.top, width, height);
    // Where Windows laid the first card (the notifications one) out, in screen px: slide the window up
    // so it sits 12 dips under the bar. Only a move (no resize, no re-layout): the part Windows draws
    // moves with the window (10:11: aligning the cards higher instead left them undrawn).
    int cardTop = r.top + offsetY;
    int delta = cardTop - top;
    if (std::abs(delta) <= 2) return true;
    BOOL moved = SetWindowPos(w, nullptr, r.left, top - offsetY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    ydesk::Log(L"YDesk: Win+N window slid up %d px (first card %d -> %d): %ls", delta, cardTop, top, moved ? L"ok" : L"refused");
    return true;  // if Windows refused the move, follow its actual position
}

// Win+N's sandbox cannot read the screen; YDesk writes how light it is where Win+N opens, and the
// wallpaper colour, into this process's temp folder (native/ydesk/src/backdrop_beacon.h). Taken
// here at each opening: light or dark, the cards' shade, the colour of what is on.
void ApplyBeacon() {
    auto& s = State();
    s.noCapture = true;  // (no glass can be drawn here: YDesk draws it, or the cards carry the material)
    wchar_t temp[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temp)) return;
    std::wstring path = std::wstring(temp) + L"ydesk-backdrop.txt";
    float mean = 0, bright = 0, busy = 0;
    unsigned theme = 0;
    long long when = 0;
    FILE* f = _wfopen(path.c_str(), L"r");
    if (!f) {
        ydesk::Log(L"YDesk: Win+N: no backdrop reading from YDesk (%ls)", path.c_str());
        SetPalette(Palette::YDesk, s.theme);
        return;
    }
    long workTop = 0, workBottom = 0;
    int got = fwscanf(f, L"%f %f %f %x %lld %ld %ld", &mean, &bright, &busy, &theme, &when, &workTop, &workBottom);
    if (got >= 7 && workBottom > workTop) g_workTop = workTop, g_workBottom = workBottom;
    fclose(f);
    if (got < 3) return;
    s.luminance = std::pow(std::clamp(mean, 0.0f, 1.0f), 1 / 2.2f);  // (linear -> as SampleColour reads it)
    s.light = s.luminance > 0.55f;
    // YDesk is running (its reading is fresh): it draws the glass under the cards (notification_glass.h).
    s.ydeskGlass = NotificationGlassReady();
    if (got >= 4 && (theme >> 24)) {
        s.theme = {static_cast<uint8_t>(theme >> 24), static_cast<uint8_t>(theme >> 16), static_cast<uint8_t>(theme >> 8), static_cast<uint8_t>(theme)};
        s.themePending = false;
    }
    SetPalette(!s.mac ? Palette::YDesk : s.light ? Palette::MacLight : Palette::MacDark, !s.mac ? s.theme : s.accent);
    if (s.fillBrush) s.fillBrush.Color(s.palette[kSliderFill]);
    ydesk::Log(L"YDesk: Win+N: backdrop from YDesk luminance %.2f (%ls), theme #%02X%02X%02X, card #%02X%02X%02X%02X, %lld s old", s.luminance,
               s.light ? L"light" : L"dark", s.theme.R, s.theme.G, s.theme.B, s.palette[kCard].A, s.palette[kCard].R, s.palette[kCard].G,
               s.palette[kCard].B, when ? static_cast<long long>(time(nullptr)) - when : -1);
}

void Shown() {
    auto& s = State();
    ULONGLONG now = GetTickCount64();
    if (s.shown) return; // repeated layout/activation notifications must not restart the opening
    bool notifications = g_target == Target::ShellExperienceHost;
    HWND window = QuickSettingsWindow();
    RECT column{};
    if (notifications) {
        if (!NotificationBounds(window, column) || !OnScreen(window) || !g_notificationGrid.get()) return;
        s.notificationWindow = window;
        SetPropW(window, kNotificationSurface, reinterpret_cast<HANDLE>(1));
        s.notificationPositioned = false;
        s.notificationAnchorSample = {};
    }
    s.shown = true;
    s.shownAt = now;
    s.behindAt = now;
    s.behindDirty = !notifications;
    s.mac = MacLook();
    std::erase_if(s.hosts, [](auto const& h) { return !h->panelRef.get(); });
    std::erase_if(s.cards, [](auto const& c) { return !c.get(); });
    // From the screen where the controls will be (the upper part of Quick Settings' column): Windows
    // has not laid them out yet, and a moment later its own content is on screen.
    if (notifications) {
        ApplyBeacon();  // (YDesk's reading first: the real work area)
        if (column.right > column.left) SolveLooks(column, false);  // (dimmed from its first frame)
    } else {
        QuickSettingsAtAnchor();
        if (window) GetWindowRect(window, &column);
        RECT cards = QuickSettingsCardBounds(column);
        if (!IsRectEmpty(&cards)) {
            InflateRect(&cards, 8, 8);
            column = cards;
        } else {
            column.bottom = column.top + (column.bottom - column.top) * 3 / 5;
        }
    }
    s.hoverLogged = false;
    s.hoverHost = nullptr;
    // The wallpaper's colour for "on" and the sliders (YDesk's style), as the wallpaper is now.
    // (No frame from the wallpaper capture yet, as just after this mod loads: the colour it last
    // had, taken again when the first frame comes, ThemeFromFirstFrame.)
    if (!notifications) {
        if (!LoadTheme(s.theme)) s.theme = SystemAccent();
        s.themePending = true;
        ydesk::Log(L"YDesk: theme colour #%02X%02X%02X (cached)", s.theme.R, s.theme.G, s.theme.B);
    }
    if (column.right > column.left && !notifications) SolveLooks(column, false);
    for (auto& h : s.hosts) {
        Place(*h);
        if (h->kind == Kind::Tile) ColourToggles(*h);
        else if (h->kind == Kind::Module) ColourModule(*h);
    }
    if (s.behind) {
        RECT band = GlassBand(s);
        if (!IsRectEmpty(&band)) s.behind->Update(window, band, true);
    }
    RedrawNow();  // (always: at the same place Layout alone would keep the last picture)
    if (MotionOn()) {
        s.open.Reset(0);
        s.open.Aim(1);
        s.opening = true;
        ApplyOpening();
    }
    SyncPanelHandoff();
    Follow(800);
    StartTicking();
    WatchBehind(true);
    LogPlacement(L"shown");
}

// The look for what is behind (`sample`, screen px): light or dark, how much the glass dims, its
// shadows. `live`: while open, from beside the controls; light and dark then change only past a
// margin, so a backdrop near the middle does not make it flicker.
void SolveLooks(RECT sample, bool live) {
    auto& s = State();
    {
        auto backdrop = ydesk::ReadBackdrop(sample);
        TakeColour(sample, live);
        if (s.mac && s.light) {
            // macOS, light glass: dark symbols on it, so nothing is dimmed (YDesk's adaptive dimming
            // is for white symbols on a bright backdrop).
            ydesk::GlassLook clear;
            clear.lo = 0.10f;
            clear.hi = 1.0f;
            clear.shadow = 0.7f;
            clear.depth = 0;
            s.tileLook = s.moduleLook = clear;
        } else {
            // YDesk (and macOS over dark): the dock's glass, dimmed as much as a bright backdrop
            // needs for white symbols (adaptive_material.h SolveGlass).
            s.tileLook = ydesk::SolveGlass(ydesk::Glass::Tinted, backdrop);
            s.moduleLook = ydesk::SolveGlass(ydesk::Glass::Tinted, backdrop);
        }
        // Shadows lighter over a light backdrop (Apple: glass "casts a lower shadow" on light
        // backgrounds); down to a third over white.
        float t = std::clamp((s.luminance - 0.40f) / 0.45f, 0.0f, 1.0f);
        float soften = 1 - 0.65f * t * t * (3 - 2 * t);
        s.tileLook.shadow *= soften;
        s.moduleLook.shadow *= soften;
        // The pointer's light on a control: white on the dark glass, a shade on macOS' light glass.
        if (s.glowBrush) s.glowBrush.Color(s.mac && s.light ? Colour{0x10, 0, 0, 0} : Colour{0x1C, 255, 255, 255});
        // Start's plate: white over a dark backdrop, a soft shade over a light one (white would vanish).
        if (auto plate = s.plateBrush.try_as<wuc::CompositionLinearGradientBrush>(); plate && plate.ColorStops().Size() == 2) {
            plate.ColorStops().GetAt(0).Color(s.light ? Colour{0x1A, 0, 0, 0} : Colour{0x29, 255, 255, 255});
            plate.ColorStops().GetAt(1).Color(s.light ? Colour{0x0C, 0, 0, 0} : Colour{0x12, 255, 255, 255});
        }
        if (!live) ydesk::Log(L"YDesk: %ls style, backdrop luminance %.2f (%ls)%ls, shadow x%.2f", s.mac ? L"macOS" : L"YDesk", s.luminance,
                   s.light ? L"light" : L"dark", live ? L" beside it, while open" : L"", soften);
        for (auto& h : s.hosts)
            for (auto& p : h->pieces) {
                auto const& look = h->kind == Kind::Module ? s.moduleLook : s.tileLook;
                p->glass->SetAdaptive(look.lo, look.hi, look.shadow);
                p->glass->SetDepth(look.depth);
            }
    }
}

// While open, after what is behind changed: the look again, from a strip just left of the controls
// (the screen under them shows Quick Settings itself; the windows behind them mostly reach past
// their edge — 00:12 2026-11-07: a white window opened behind under a look solved for a dark one
// left white symbols and names on white).
void Relook() {
    auto* s = t_state;
    if (!s || !s->shown) return;
    RECT all{};
    bool any = false;
    for (auto& h : s->hosts)
        for (auto& p : h->pieces) {
            if (!p->visible) continue;
            RECT r{static_cast<LONG>(p->x), static_cast<LONG>(p->y), static_cast<LONG>(p->x + p->w), static_cast<LONG>(p->y + p->h)};
            if (!any) all = r;
            else UnionRect(&all, &all, &r);
            any = true;
        }
    if (!any) return;
    HMONITOR monitor = MonitorFromRect(&all, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(monitor, &mi);
    RECT strip{all.left - 60, all.top, all.left - 24, all.bottom};  // (past the glass's soft shadow)
    if (strip.left < mi.rcMonitor.left) strip = {all.right + 24, all.top, all.right + 60, all.bottom};
    if (strip.right > mi.rcMonitor.right) return;
    bool wasLight = s->light;
    float was = s->luminance;
    SolveLooks(strip, true);
    s->dirty = true;  // (the glass with its new dimming)
    if (s->light == wasLight && std::fabs(s->luminance - was) < 0.04f) return;
    if (s->light != wasLight)
        ydesk::Log(L"YDesk: behind changed while open: luminance %.2f -> %.2f, now %ls", was, s->luminance, s->light ? L"light" : L"dark");
    for (auto& h : s->hosts) {
        if (h->kind == Kind::Tile) ColourToggles(*h);
        else if (h->kind == Kind::Module) ColourModule(*h);
    }
}

void HoverReset();
void FooterReset();

void Hidden() {
    auto* s = t_state;
    if (!s || !s->shown) return;
    RestoreHandoffOpacity(*s);
    WriteCards(false);
    if (s->notificationWindow) RemovePropW(s->notificationWindow, kNotificationSurface);
    s->notificationWindow = nullptr;
    // The window captures are kept (as YDesk's dock keeps its own); a window that has left is
    // dropped by the next opening's Update.
    WatchBehind(false);
    HoverReset();
    FooterReset();
    // A tile the pointer was on when it closed: at rest for the next opening.
    for (auto& h : s->hosts) {
        if (!h->hovered) continue;
        h->hovered = false;
        for (auto& p : h->pieces)
            if (p->glow) {
                p->glow.StopAnimation(L"Opacity");
                p->glow.Opacity(0);
            }
        if (auto panel = h->panelRef.get()) {
            auto v = ElementCompositionPreview::GetElementVisual(panel);
            v.StopAnimation(L"Scale");
            v.Scale({1, 1, 1});
            v.StopAnimation(L"Translation");
            v.Properties().InsertVector3(L"Translation", {0, 0, 0});
        }
        for (auto& p : h->pieces)
            if (p->glass) p->glass->SetAdaptive(s->tileLook.lo, s->tileLook.hi, s->tileLook.shadow);
    }
    s->shown = false;
    s->opening = false;
    s->open.Reset(1);
    ApplyOpening();  // (at rest for the next time)
}

// The controls have stopped moving: the windows behind exactly their final places, drawn afresh.
void Settled() {
    auto* s = t_state;
    if (!s || !s->shown) return;
    if (g_target == Target::ShellExperienceHost) {
        for (auto& host : s->hosts) Place(*host);
        WriteCards(true);
    }
    // (Diagnostics, once per load: Win+N's two cards' trees, line by line — the empty notifications
    // card and the half-covered clock, 09:26.)
    static bool dumped = false;
    if (g_target == Target::ShellExperienceHost && !dumped) {
        dumped = true;
        for (auto& h : s->hosts) {
            auto panel = h->panelRef.get();
            if (!panel || (panel.Name() != L"NotificationCenterGrid" && panel.Name() != L"CalendarCenterGrid")) continue;
            std::wstring tree;
            DumpTree(panel, 0, tree, 12);
            size_t start = 0;
            while (start < tree.size()) {
                size_t end = tree.find(L'\n', start + 1);
                if (end == std::wstring::npos) end = tree.size();
                ydesk::Log(L"YDesk: card tree: %ls", tree.substr(start + 1, end - start - 1).c_str());
                start = end;
            }
        }
    }
    if (s->behind) {
        s->behindDirty = true;
        ThemeFromFirstFrame();
    }
    RedrawNow();
    LogPlacement(L"settled");
}

void CALLBACK OnWindowEvent(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
    if (object != OBJID_WINDOW || child != CHILDID_SELF || !t_state || t_stopping) return;
    wchar_t cls[32]{};
    if (!GetClassNameW(hwnd, cls, 32) ||
        (wcscmp(cls, L"ControlCenterWindow") &&
         !(g_target == Target::ShellExperienceHost && !wcscmp(cls, L"Windows.UI.Core.CoreWindow")))) return;
    DWORD owner=GetWindowThreadProcessId(hwnd,nullptr);
    if(owner != GetCurrentThreadId())return;
    try {
        if (g_target == Target::ShellExperienceHost && hwnd != QuickSettingsWindow()) return;
        if (OnScreen(hwnd)) Shown();
        else Hidden();
    } catch (...) {
        ydesk::Log(L"YDesk: show/hide failed %08X", winrt::to_hresult());
    }
}

void EnsureShared(wuc::Compositor const& compositor) {
    auto& s = State();
    if (s.gpu) return;
    auto started = GetTickCount64();
    s.gpu = std::make_unique<ydesk::Gpu>(compositor);
    s.wallpaper = std::make_unique<ydesk::WallpaperSource>(*s.gpu);
    if (g_target == Target::ShellExperienceHost) {
        s.noCapture = true;
    } else {
#ifndef YDESK_CONTROL_CENTER_STANDALONE
        s.wallpaperPending = true;
#endif
    }
#ifndef YDESK_CONTROL_CENTER_STANDALONE
    if (g_target != Target::ShellExperienceHost) {
        s.behind = std::make_unique<ydesk::BehindWindows>(*s.gpu, true);
        s.behind->onChange = [] { RedrawSoon(); };
    }
#endif
    s.wallpaper->Listen([] {
        RedrawSoon();
#ifndef YDESK_CONTROL_CENTER_STANDALONE
        ThemeFromFirstFrame();
#endif
    });
    s.tintBrush = compositor.CreateColorBrush({30, 255, 255, 255});
    s.glowBrush = compositor.CreateColorBrush({0x1C, 255, 255, 255});
    s.fillBrush = compositor.CreateColorBrush({0xF3, 0xE0, 0xA0, 0x8F});
    // (No hover plate: the user wants the tile itself to grow and float, as the dock's icons, 00:44.)
    for (auto range : {std::pair{EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE}, std::pair{EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED}}) {
        // (any thread of this process; the callback still comes on this one)
        if (auto hook = SetWinEventHook(range.first, range.second, nullptr, &OnWindowEvent, GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT))
            s.hooks.push_back(hook);
    }
    if (g_target == Target::ShellExperienceHost)
        if (auto hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &OnWindowEvent,
                                        GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT)) s.hooks.push_back(hook);
    // At first XAML creation the shell window still spans an unlaid-out region.
    // Capturing that whole rectangle starts unrelated app captures on the input
    // thread, then Shown immediately throws them away. Capture the actual card
    // column only, once Shown has applied the anchor and obtained its bounds.
    ydesk::Log(L"Control Center: shared resources initialized in %llu ms", GetTickCount64()-started);
}

// ---- attaching --------------------------------------------------------------------------------

void ShowLater();

// This mod's layer, first in `panel` (a Grid of Windows'), spanning it, invisible to the pointer;
// `above`: last instead, over Windows' controls there (the knobs' clear glass).
Host* AddHost(wux::Controls::Panel const& panel, Kind kind,
              std::function<std::vector<wux::FrameworkElement>(wux::FrameworkElement const&)> targets, bool above = false) {
    auto& s = State();
    auto fe = panel.as<wux::FrameworkElement>();
    bool first = true;  // (the first of this mod's layers in this panel)
    for (auto& h : s.hosts)
        if (h->panelRef.get() == fe) {
            if (h->kind == kind) return nullptr;
            first = false;
        }
    // A layer left by an earlier build whose teardown did not finish: taken out first.
    t_step = 1;
    auto children = panel.Children();
    for (uint32_t i = first ? children.Size() : 0; i-- > 0;) {
        auto old = children.GetAt(i).try_as<wux::Controls::Grid>();
        if (old && (old.Name() == kHostName || (!old.IsHitTestVisible() && wux::Controls::Grid::GetRowSpan(old) == 64 &&
                                                 wux::Controls::Grid::GetColumnSpan(old) == 64 && old.Children().Size() == 0))) {
            ElementCompositionPreview::SetElementChildVisual(old, nullptr);
            children.RemoveAt(i);
        }
    }
    t_step = 2;
    auto host = std::make_unique<Host>();
    host->kind = kind;
    host->panelRef = winrt::make_weak(fe);
    host->targets = std::move(targets);
    host->layer = wux::Controls::Grid();
    host->layer.Name(kHostName);
    host->layer.IsHitTestVisible(false);
    wux::Controls::Grid::SetRowSpan(host->layer, 64);
    wux::Controls::Grid::SetColumnSpan(host->layer, 64);
    t_step = 3;
    if (above) children.Append(host->layer);
    else children.InsertAt(0, host->layer);
    t_step = 4;
    auto compositor = ElementCompositionPreview::GetElementVisual(host->layer).Compositor();
    t_step = 5;
    EnsureShared(compositor);
    t_step = 6;
    host->root = compositor.CreateContainerVisual();
    t_step = 7;
    ElementCompositionPreview::SetElementChildVisual(host->layer, host->root);
    t_step = 8;
    // Followed again whenever Windows lays it out anew (a sub-page, the media card coming or going).
    host->layoutToken = fe.LayoutUpdated([](wf::IInspectable const&, wf::IInspectable const&) {
        if (t_state && t_state->shown) Follow(300);
        else if (g_target == Target::ShellExperienceHost) ShowLater();
    });
    t_step = 9;
    auto* raw = host.get();
    s.hosts.push_back(std::move(host));
    return raw;
}



// Controls met while Quick Settings is already on screen: Windows builds its tree at the first
// opening after this mod loads, after the "shown" event this mod would have waited for (00:08
// 2026-11-07: that opening had no glass and Windows' own colours). Shown (or, already shown, the
// new controls coloured) just after the controls queued with it are attached.
bool t_showQueued = false;
void ShowLater() {
    if (t_stopping) return;
    if (t_showQueued || !OnScreen(QuickSettingsWindow())) return;
    t_showQueued = true;
    Later([] {
        t_showQueued = false;
        try {
            auto* s = t_state;
            if (!s || !OnScreen(QuickSettingsWindow())) return;
            if (!s->shown) {
                ydesk::Log(L"YDesk: controls met while open: shown now");
                Shown();
                // The tiles' own colours come with their templates, in the next passes: Windows' placeholder white is not shown
                // for longer than a frame.
                static int passes = 0;
                static void (*again)() = nullptr;
                passes = 6;
                again = [] {
                    auto* s = t_state;
                    if (!s || !s->shown || passes-- <= 0) return;
                    for (auto& h : s->hosts) if (h->kind == Kind::Tile) ColourToggles(*h);
                    Later([] { try { again(); } catch (...) {} });
                };
                again();
                return;
            }
            for (auto& h : s->hosts) {
                if (h->kind == Kind::Tile) ColourToggles(*h);
                else if (h->kind == Kind::Module) ColourModule(*h);
            }
            Follow(300);
            RedrawSoon();
        } catch (...) {
            ydesk::Log(L"YDesk: late show failed %08X", winrt::to_hresult());
        }
    });
}

// The dock's springs (motion.h Spring: critically damped, damping = 2 sqrt(k)), as composition
// springs: period = 2 pi / sqrt(k), damping ratio 1.
void SpringVisual(wuc::Visual const& v, float to, float stiffness) {
    auto a = v.Compositor().CreateSpringVector3Animation();
    a.FinalValue(wf::IReference<wfn::float3>(wfn::float3{to, to, 1}));
    a.DampingRatio(1.0f);
    a.Period(std::chrono::duration_cast<wf::TimeSpan>(std::chrono::duration<float>(6.2831853f / std::sqrt(stiffness))));
    v.StartAnimation(L"Scale", a);
}
void Spring(wux::FrameworkElement const& e, float to, float stiffness) {
    auto v = ElementCompositionPreview::GetElementVisual(e);
    v.CenterPoint({static_cast<float>(e.ActualWidth()) / 2, static_cast<float>(e.ActualHeight()) / 2, 0});
    auto a = v.Compositor().CreateSpringVector3Animation();
    a.FinalValue(wf::IReference<wfn::float3>(wfn::float3{to, to, 1}));
    a.DampingRatio(1.0f);
    a.Period(std::chrono::duration_cast<wf::TimeSpan>(std::chrono::duration<float>(6.2831853f / std::sqrt(stiffness))));
    v.StartAnimation(L"Scale", a);
}
// Under the pointer the pill itself stays its size, as a Start menu cell does (its symbol grows:
// HoverTiles); pressed it springs in and bounces back.
// No hover motion (user, 01:30: "无法复刻我们的ydesk效果那就恢复原来它的选中效果，不要动效了"): Windows'
// own hover state, its fill a soft light grey (kHoverOff), as YDesk's Start.
constexpr bool kHoverMotion = false;
// Glass under Quick Settings pages: off. The two builds that had it made ShellHost abort and hang
// when the mod unloaded (02:53, 03:03 2026-11-07); until that is understood, pages get a rounded
// grey card from the theme (theme.cpp), drawn by Windows itself.
constexpr bool kPageGlass = true;  // weak page ownership + posted lifecycle teardown
constexpr float kHoverScale = 1.0f;
// Quick: up as soon as the pointer is on it, down as soon as it leaves (user, 01:00: "响应速度再快一些")
// — critically damped still, about 0.12 s to settle instead of 0.25 s.
constexpr float kHoverStiffness = 1800;  // (01:18: "参考dock栏生态的速度，很快": settles in about 0.1 s)

// Let go: the dock Start button's bounce (out past rest, then back), from where the press left it.
void Release(wux::FrameworkElement const& e) {
    auto v = ElementCompositionPreview::GetElementVisual(e);
    auto c = v.Compositor();
    v.CenterPoint({static_cast<float>(e.ActualWidth()) / 2, static_cast<float>(e.ActualHeight()) / 2, 0});
    auto out = c.CreateCubicBezierEasingFunction({0.2f, 0.9f}, {0.3f, 1.25f});
    auto a = c.CreateVector3KeyFrameAnimation();
    a.InsertExpressionKeyFrame(0.0f, L"this.StartingValue");
    a.InsertKeyFrame(0.55f, {kHoverScale + 0.03f, kHoverScale + 0.03f, 1}, out);
    a.InsertKeyFrame(1.0f, {kHoverScale, kHoverScale, 1});  // (still under the pointer: the hover size)
    a.Duration(420ms);
    v.StartAnimation(L"Scale", a);
}

// The pointer's light on a tile's glass, faded in quickly and out slowly.
void Glow(Host* host, bool on) {
    if (!kHoverMotion) return;
    auto* s = t_state;
    if (!s) return;
    for (auto& h : s->hosts) {
        if (h.get() != host) continue;
        h->hovered = on;
        for (auto& p : h->pieces) {
            if (!p->glow) continue;
            auto a = p->glow.Compositor().CreateScalarKeyFrameAnimation();
            a.InsertKeyFrame(1.0f, on ? 1.0f : 0.0f);
            a.Duration(on ? 140ms : 280ms);
            p->glow.StartAnimation(L"Opacity", a);
            // Raised: a deeper, longer shadow under it while it floats (the dock's lifted icon).
            if (p->glass) {
                auto const& look = s->tileLook;
                p->glass->SetAdaptive(look.lo, look.hi, look.shadow * (on ? 2.6f : 1.0f));
                s->dirty = true;
            }
        }
        // ... and it rises a little, on the dock's hover spring.
        if (auto panel = h->panelRef.get()) {
            ElementCompositionPreview::SetIsTranslationEnabled(panel, true);
            auto v = ElementCompositionPreview::GetElementVisual(panel);
            auto a = v.Compositor().CreateSpringVector3Animation();
            float dy = on ? -3.0f : 0.0f;
            a.FinalValue(wf::IReference<wfn::float3>(wfn::float3{0, dy, 0}));
            a.DampingRatio(1.0f);
            a.Period(std::chrono::duration_cast<wf::TimeSpan>(std::chrono::duration<float>(6.2831853f / std::sqrt(kHoverStiffness))));
            v.StartAnimation(L"Translation", a);
        }
        if (on && !s->hoverLogged) {
            s->hoverLogged = true;
            ydesk::Log(L"YDesk: pointer on a tile: raised hover (x1.08, up 3, deeper shadow, symbol 1.22)");
        }
    }
}

// A tile's symbols (the glyphs in its button or buttons), which grow under the pointer.
std::vector<wux::FrameworkElement> TileSymbols(wux::FrameworkElement const& panel) {
    std::vector<wux::FrameworkElement> out;
    for (auto child : panel.as<wux::Controls::Panel>().Children()) {
        if (!IsTileButton(child)) continue;
        auto icons = Descendants<wux::Controls::IconElement>(child, [](auto const& i) { return IsShown(i); });
        if (icons.empty()) {
            // No icon element: the button's content as a whole.
            if (auto cp = FindNamed(child, L"ContentPresenter"); cp && wux::Media::VisualTreeHelper::GetChildrenCount(cp) > 0)
                if (auto content = wux::Media::VisualTreeHelper::GetChild(cp, 0).try_as<wux::FrameworkElement>()) out.push_back(content);
            continue;
        }
        for (auto& i : icons) out.push_back(i);
    }
    return out;
}

// The Start menu's hover (start_panel.h; user, 2026-11-07: "动效要和start menu这种效果一样，鼠标悬浮时
// 按钮的动效"): the tile under the pointer gets Start's light plate behind it and its name, its
// symbol grows to 1.22 on Start's spring (k 420), its neighbours in the row to 1.08; the rest
// back to 1. `hovered` null: none.
void HoverTiles(Host* hovered) {
    if (!kHoverMotion) return;
    auto* s = t_state;
    if (!s) return;
    s->hoverHost = hovered;
    Piece const* at = nullptr;
    for (auto& h : s->hosts)
        if (h.get() == hovered && !h->pieces.empty() && h->pieces[0]->visible) at = h->pieces[0].get();
    for (auto& h : s->hosts) {
        if (h->kind != Kind::Tile) continue;
        float grow = 1;
        if (h.get() == hovered) {
            grow = 1.22f;  // (Start's: the user's 01:22 video of YDesk's Start panel)
        } else if (at && !h->pieces.empty() && h->pieces[0]->visible) {
            auto const& p = *h->pieces[0];
            float dx = std::fabs((p.x + p.w / 2) - (at->x + at->w / 2)), dy = std::fabs((p.y + p.h / 2) - (at->y + at->h / 2));
            (void)dx, (void)dy;  // (neighbours stay: the hovered tile alone rises)
        }
        if (h->plate) {
            auto a = h->plate.Compositor().CreateScalarKeyFrameAnimation();
            a.InsertKeyFrame(1.0f, h.get() == hovered ? 1.0f : 0.0f);
            a.Duration(h.get() == hovered ? 120ms : 220ms);
            h->plate.StartAnimation(L"Opacity", a);
        }
        if (grow == h->grow) continue;
        h->grow = grow;
        if (auto panel = h->panelRef.get())
            for (auto const& symbol : TileSymbols(panel)) Spring(symbol, grow, kHoverStiffness);
    }
}
// Closed with the pointer on a tile: everything at rest for the next opening.
void HoverReset() {
    auto* s = t_state;
    if (!s) return;
    s->hoverHost = nullptr;
    for (auto& h : s->hosts) {
        if (h->kind != Kind::Tile) continue;
        if (h->plate) {
            h->plate.StopAnimation(L"Opacity");
            h->plate.Opacity(0);
        }
        if (h->grow == 1) continue;
        h->grow = 1;
        if (auto panel = h->panelRef.get())
            for (auto const& symbol : TileSymbols(panel)) {
                auto v = ElementCompositionPreview::GetElementVisual(symbol);
                v.StopAnimation(L"Scale");
                v.Scale({1, 1, 1});
            }
    }
}

void AttachTile(wux::FrameworkElement const& toggle) {
    auto panel = wux::Media::VisualTreeHelper::GetParent(toggle).try_as<wux::Controls::Grid>();
    if (!panel) return;
    // One pill for the tile: around Windows' toggle button(s) in this Grid (a split tile's toggle
    // and chevron together; not the label, which some tiles keep in the same Grid).
    auto* host = AddHost(panel, Kind::Tile, [](wux::FrameworkElement const& p) {
        std::vector<wux::FrameworkElement> buttons;
        for (auto child : p.as<wux::Controls::Panel>().Children())
            if (auto b = child.try_as<wux::FrameworkElement>(); b && IsTileButton(child) && IsShown(b)) buttons.push_back(b);
        return buttons;
    });
    if (!host) return;
    t_step = 10;
    // Its label (outside the glass, as Windows lays it out): coloured for contrast at each opening.
    wux::DependencyObject item = panel;
    while (item && !item.try_as<wux::Controls::GridViewItem>()) item = wux::Media::VisualTreeHelper::GetParent(item);
    if (item) host->item = winrt::make_weak(item.as<wux::FrameworkElement>());  // (the hover plate's box)
    if (item)
        for (auto label : Descendants<wux::Controls::TextBlock>(item, [](auto const& tb) {
                 for (wux::DependencyObject n = tb; n; n = wux::Media::VisualTreeHelper::GetParent(n))
                     if (n.try_as<wux::Controls::Primitives::ToggleButton>()) return false;  // (a symbol in a button)
                     else if (n.try_as<wux::Controls::GridViewItem>()) break;
                 return true;
             }))
            host->labels.push_back(winrt::make_weak(label));
    t_step = 11;
    if (MotionOn()) {
        auto add = [&](wux::RoutedEvent const& event, std::function<void(wux::FrameworkElement const&)> act) {
            wux::Input::PointerEventHandler handler([act, weak = winrt::make_weak(panel.as<wux::FrameworkElement>())](wf::IInspectable const&, wux::Input::PointerRoutedEventArgs const&) {
                try {
                    if (auto e = weak.get()) act(e);
                } catch (...) {
                }
            });
            auto boxed = winrt::box_value(handler);
            panel.AddHandler(event, boxed, true);  // (also when Windows' button has handled it)
            host->handlers.push_back({event, boxed});
        };
        auto leave = [host](wux::FrameworkElement const& e) {
            Spring(e, 1.0f, kHoverStiffness);
            Glow(host, false);
            if (t_state && t_state->hoverHost == host) HoverTiles(nullptr);
        };
        add(wux::UIElement::PointerEnteredEvent(), [host](auto const& e) {
            Spring(e, kHoverScale, kHoverStiffness);
            Glow(host, true);
            HoverTiles(host);
        });
        {
            // Exited bubbles up from the tile's own parts too (from its toggle onto its chevron):
            // only a pointer that is outside the tile has left it.
            wux::Input::PointerEventHandler handler([leave, weak = winrt::make_weak(panel.as<wux::FrameworkElement>())](
                                                        wf::IInspectable const&, wux::Input::PointerRoutedEventArgs const& args) {
                try {
                    auto e = weak.get();
                    if (!e) return;
                    auto at = args.GetCurrentPoint(e).Position();
                    if (at.X >= 0 && at.Y >= 0 && at.X < e.ActualWidth() && at.Y < e.ActualHeight()) return;
                    leave(e);
                } catch (...) {
                }
            });
            auto boxed = winrt::box_value(handler);
            panel.AddHandler(wux::UIElement::PointerExitedEvent(), boxed, true);
            host->handlers.push_back({wux::UIElement::PointerExitedEvent(), boxed});
        }
        add(wux::UIElement::PointerPressedEvent(), [](auto const& e) { Spring(e, 0.92f, 420); });
        add(wux::UIElement::PointerReleasedEvent(), [](auto const& e) { Release(e); });
        // Capture lost: after every click too (Windows' button lets the pointer go after release),
        // when the pointer is still on it and the release bounce must play out; back to rest only
        // if the pointer has left.
        auto rest = [host, leave](wux::FrameworkElement const& e) {
            bool on = false;
            if (t_state)
                for (auto& h : t_state->hosts) on |= h.get() == host && h->hovered;
            if (!on) leave(e);
        };
        add(wux::UIElement::PointerCaptureLostEvent(), rest);
        add(wux::UIElement::PointerCanceledEvent(), leave);
    }
    // Keyboard focus (Tab, arrows; Win+A opens with it on the first tile): the whole pill lit, in
    // place of Windows' ring around one of its buttons.
    for (bool on : {true, false}) {
        wux::RoutedEventHandler handler([host, on](wf::IInspectable const&, wux::RoutedEventArgs const& args) {
            try {
                auto* s = t_state;
                if (!s || std::none_of(s->hosts.begin(), s->hosts.end(), [&](auto const& h) { return h.get() == host; })) return;
                auto control = args.OriginalSource().try_as<wux::Controls::Control>();
                bool keyboard = control && control.FocusState() == wux::FocusState::Keyboard;
                if (host->hovered) return;  // (the pointer's light already)
                for (auto& p : host->pieces) {
                    if (!p->glow) continue;
                    p->glow.StopAnimation(L"Opacity");
                    p->glow.Opacity(on && keyboard ? 1.0f : 0.0f);
                }
            } catch (...) {
            }
        });
        (on ? host->focusIn : host->focusOut) = on ? panel.GotFocus(handler) : panel.LostFocus(handler);
    }
    t_step = 12;
    // The "on" symbol colour and the pill's corners, whenever Windows changes the tile's state.
    for (auto child : panel.Children())
        if (IsTileButton(child)) host->buttons.push_back(winrt::make_weak(child.as<wux::FrameworkElement>()));
    for (auto const& event : {wux::UIElement::PointerEnteredEvent(), wux::UIElement::PointerExitedEvent(), wux::UIElement::PointerReleasedEvent()}) {
        wux::Input::PointerEventHandler handler([host](wf::IInspectable const&, wux::Input::PointerRoutedEventArgs const&) { ColourSoon(host); });
        auto boxed = winrt::box_value(handler);
        panel.AddHandler(event, boxed, true);
        host->handlers.push_back({event, boxed});
    }
    t_step = 13;
    // Pages of tiles: followed while they slide.
    auto& s = State();
    for (wux::DependencyObject node = panel; node; node = wux::Media::VisualTreeHelper::GetParent(node)) {
        auto sv = node.try_as<wux::Controls::ScrollViewer>();
        if (!sv) continue;
        bool known = false;
        for (auto& [ref, token] : s.scrollers) known |= ref.get() == sv;
        if (!known) {
            auto token = sv.ViewChanged([](auto&&, auto&&) {
                if (t_state && t_state->shown) Follow(300);
            });
            s.scrollers.push_back({winrt::make_weak(sv), token});
        }
        break;
    }
    ShowLater();
}

void AttachModules(wux::Controls::Panel const& panel, std::function<std::vector<wux::FrameworkElement>(wux::FrameworkElement const&)> targets) {
    if (AddHost(panel, Kind::Module, std::move(targets))) ShowLater();
}

// A slider's knob is always YDesk's glass, at rest and held (user, 2026-11-29: "还是做成光学玻璃的材质，不要这个渐变效果了"):
// Windows' own thumb is clear (theme.cpp), and held the glass swells a little.
void KnobHeld(Piece* piece, bool held) {
    if (piece && piece->frame) SpringVisual(piece->frame, held ? 1.22f : 1.0f, held ? 420.0f : 260.0f);
}

// The sliders' knobs: clear glass capsules over them (in a layer above the sliders, which lets the
// pointer through to Windows' own knob, so dragging is Windows' as ever), following them as they move.
void AttachKnobs(wux::Controls::Panel const& panel, winrt::weak_ref<wux::FrameworkElement> group) {
    auto* host = AddHost(
        panel, Kind::Knob,
        [group](wux::FrameworkElement const&) {
            std::vector<wux::FrameworkElement> knobs;
            if (auto g = group.get())
                for (auto row : Descendants<wux::Controls::GridViewItem>(g, [](auto const& i) { return IsShown(i); }))
                    for (auto thumb : Descendants<wux::Controls::Primitives::Thumb>(row, [](auto const& t) { return t.Name() == L"HorizontalThumb" && IsShown(t); }))
                        knobs.push_back(thumb);
            return knobs;
        },
        true);
    if (!host) return;
    // Held (Windows' knob pressed, then dragged): its glass swells into a lens, as macOS 26's knob
    // does, and settles back when let go; on the dock's springs.
    auto add = [&](wux::RoutedEvent const& event, bool down) {
        wux::Input::PointerEventHandler handler([host, down](wf::IInspectable const&, wux::Input::PointerRoutedEventArgs const& args) {
            try {
                auto* s = t_state;
                if (!s || std::none_of(s->hosts.begin(), s->hosts.end(), [&](auto const& h) { return h.get() == host; })) return;
                if (!down) {
                    for (auto& piece : host->pieces) KnobHeld(piece.get(), false);
                    return;
                }
                wux::FrameworkElement thumb{nullptr};
                for (wux::DependencyObject n = args.OriginalSource().try_as<wux::DependencyObject>(); n && !thumb; n = wux::Media::VisualTreeHelper::GetParent(n))
                    if (auto t = n.try_as<wux::Controls::Primitives::Thumb>(); t && t.Name() == L"HorizontalThumb") thumb = t;
                auto panel = host->panelRef.get();
                if (!thumb || !panel) return;
                auto knobs = host->targets(panel);
                for (size_t i = 0; i < knobs.size() && i < host->pieces.size(); i++)
                    if (knobs[i] == thumb) KnobHeld(host->pieces[i].get(), true);
            } catch (...) {
            }
        });
        auto boxed = winrt::box_value(handler);
        panel.AddHandler(event, boxed, true);  // (Windows' knob handles the press itself)
        host->handlers.push_back({event, boxed});
    };
    if (MotionOn()) {
        add(wux::UIElement::PointerPressedEvent(), true);
        add(wux::UIElement::PointerReleasedEvent(), false);
        add(wux::UIElement::PointerCaptureLostEvent(), false);
        add(wux::UIElement::PointerCanceledEvent(), false);
    }
    ShowLater();
}

}  // namespace ydeskcc

namespace ydeskcc {
void AttachNow(wux::FrameworkElement const& element, std::wstring const& typeName);
}

// Called by the engine while Windows is still building its tree: the work is done just after
// (inserting this mod's layer into a Grid Windows is filling failed with 800F1000 at the first
// opening after ShellHost restarted, 13:35 log).
void YDeskOnElementAdded(winrt::Windows::UI::Xaml::FrameworkElement const& element, PCWSTR type) {
    using namespace ydeskcc;
    if (t_stopping) return;
    try {
        if (!GlassOn()) return;
        auto name = element.Name();
        std::wstring kind = type ? type : L"";
        bool wanted = kind == L"ControlCenter.PaginatedToggleButton" || kind == L"QuickActions.AccessibleToggleButton" ||
                      name == L"ControlCenterRegion" || name == L"MediaTransportControlsRegion" || name == L"SlidersGroup" || name == L"FooterGrid" ||
                      name == L"PageContent" || name == L"FullScreenPageRoot" ||
                      name == L"NotificationCenterGrid" || name == L"CalendarCenterGrid";
        if (!wanted) return;
        auto weak = winrt::make_weak(element);
#ifdef YDESK_CONTROL_CENTER_STANDALONE
        if (g_target == Target::ShellHost && name == L"ControlCenterRegion" && element.Dispatcher()) {
            // The main card establishes the material before the deferred tile and slider work.
            element.Dispatcher().RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::High, [weak, kind] {
                if (!t_stopping) if (auto e = weak.get()) AttachNow(e, kind);
            });
            return;
        }
#endif
        Later([weak, kind] {
            if (auto e = weak.get()) AttachNow(e, kind);
        });
    } catch (...) {
        ydesk::Log(L"YDesk: queueing %s failed %08X", type ? type : L"", winrt::to_hresult());
    }
}

namespace ydeskcc {
// The battery and settings buttons get the tiles' raised hover (user, 01:00: "最下面两个电量和设置的
// 按钮也要加入动效"): under the pointer the button and its glass grow to 1.08 on the quick spring and
// rise 3 dips; pressed, they spring in; let go or left, back. (The glass is in this mod's layer,
// not in the button: both are moved.) Which button is under the pointer is worked out from the
// pointer's position at every pointer event over the footer (an exit routed up from a button's
// inner parts did not always say which button it left: 01:11, the battery stayed big).
void FooterButtonTo(Host* host, size_t i, float scale, float k, bool raised) {
    auto* s = t_state;
    auto panel = host->panelRef.get();
    if (!s || !panel) return;
    auto buttons = host->targets(panel);
    if (i >= buttons.size() || i >= host->pieces.size()) return;
    auto const& button = buttons[i];
    auto& p = *host->pieces[i];
    Spring(button, scale, k);
    SpringVisual(p.frame, scale, k);
    ElementCompositionPreview::SetIsTranslationEnabled(button, true);
    // (A composition visual of this mod's own has "Translation" only once it is put in its
    // properties: animating it before threw, 01:18, and the battery button stayed big.)
    wfn::float3 was{};
    if (p.frame.Properties().TryGetVector3(L"Translation", was) == wuc::CompositionGetValueStatus::NotFound)
        p.frame.Properties().InsertVector3(L"Translation", {0, 0, 0});
    float px = static_cast<float>(panel.XamlRoot().RasterizationScale());
    for (auto const& v : {ElementCompositionPreview::GetElementVisual(button), wuc::Visual(p.frame)}) {
        auto a = v.Compositor().CreateSpringVector3Animation();
        float dy = raised ? -3.0f * (v == p.frame ? px : 1.0f) : 0.0f;  // (the glass works in px, the button in dips)
        a.FinalValue(wf::IReference<wfn::float3>(wfn::float3{0, dy, 0}));
        a.DampingRatio(1.0f);
        a.Period(std::chrono::duration_cast<wf::TimeSpan>(std::chrono::duration<float>(6.2831853f / std::sqrt(kHoverStiffness))));
        v.StartAnimation(L"Translation", a);
    }
    p.glass->SetAdaptive(s->moduleLook.lo, s->moduleLook.hi, s->moduleLook.shadow * (raised ? 2.2f : 1.0f));
    s->dirty = true;
}
void AttachFooterMotion(wux::Controls::Panel const& panel) {
    if (!MotionOn()) return;
    Host* host = nullptr;
    for (auto& h : State().hosts)
        if (h->panelRef.get() == panel.as<wux::FrameworkElement>() && h->kind == Kind::Module) host = h.get();
    if (!host) return;
    // A button an earlier load of this mod left grown or raised: at rest.
    for (auto b : Descendants<wux::Controls::Button>(panel, [](auto const&) { return true; })) {
        auto v = ElementCompositionPreview::GetElementVisual(b);
        v.StopAnimation(L"Scale");
        v.Scale({1, 1, 1});
        ElementCompositionPreview::SetIsTranslationEnabled(b, true);
        v.StopAnimation(L"Translation");
        v.Properties().InsertVector3(L"Translation", {0, 0, 0});
        if (!kHoverMotion) continue;  // (hover: Windows' own, in the soft grey — user 01:30)
        // Its own pointer events (enter/leave are the button's, not routed guesses).
        auto weak = winrt::make_weak(b.as<wux::FrameworkElement>());
        auto on = [host, weak](int act) {  // 0 enter, 1 leave, 2 press, 3 release
            try {
                auto* s = t_state;
                auto button = weak.get();
                auto panel = host->panelRef.get();
                if (!s || !button || !panel || std::none_of(s->hosts.begin(), s->hosts.end(), [&](auto const& h) { return h.get() == host; })) return;
                auto buttons = host->targets(panel);
                for (size_t i = 0; i < buttons.size(); i++) {
                    if (buttons[i] != button) continue;
                    if (act == 2) FooterButtonTo(host, i, 0.92f, 420, true);
                    else FooterButtonTo(host, i, act == 1 ? 1.0f : kHoverScale, kHoverStiffness, act != 1);
                    host->footerHover = act == 1 ? -1 : static_cast<int>(i);
                }
            } catch (...) {
            }
        };
        for (auto const& [event, act] : {std::pair{wux::UIElement::PointerEnteredEvent(), 0}, std::pair{wux::UIElement::PointerExitedEvent(), 1},
                                         std::pair{wux::UIElement::PointerCanceledEvent(), 1}, std::pair{wux::UIElement::PointerCaptureLostEvent(), 3},
                                         std::pair{wux::UIElement::PointerPressedEvent(), 2}, std::pair{wux::UIElement::PointerReleasedEvent(), 3}}) {
            wux::Input::PointerEventHandler handler([on, act, weak](wf::IInspectable const&, wux::Input::PointerRoutedEventArgs const& args) {
                // Released or capture lost: raised again only if the pointer is still on it.
                int a = act;
                if (a == 3)
                    if (auto button = weak.get()) {
                        auto at = args.GetCurrentPoint(button).Position();
                        a = at.X >= 0 && at.Y >= 0 && at.X < button.ActualWidth() && at.Y < button.ActualHeight() ? 0 : 1;
                    }
                on(a);
            });
            auto boxed = winrt::box_value(handler);
            b.AddHandler(event, boxed, true);
            host->elementHandlers.push_back({winrt::make_weak(b.as<wux::UIElement>()), event, boxed});
        }
    }
}
// Closed with the pointer on a footer button: back to rest.
void FooterReset() {
    auto* s = t_state;
    if (!s) return;
    for (auto& h : s->hosts)
        if (h->kind == Kind::Module && h->footerHover >= 0) {
            FooterButtonTo(h.get(), h->footerHover, 1.0f, kHoverStiffness, false);
            h->footerHover = -1;
        }
}
}  // namespace ydeskcc

void ydeskcc::AttachNow(wux::FrameworkElement const& element, std::wstring const& typeName) {
    PCWSTR type = typeName.c_str();
    try {
        std::wstring_view kind = typeName;
        auto name = element.Name();
        if (name == L"ControlCenterRegion" || name == L"MediaTransportControlsRegion" || name == L"NotificationCenterGrid" || name == L"CalendarCenterGrid")
            State().cards.push_back(winrt::make_weak(element));
        if (kind == L"ControlCenter.PaginatedToggleButton" || kind == L"QuickActions.AccessibleToggleButton") {
            AttachTile(element);
        } else if (name == L"FullScreenPageRoot" && kPageGlass && g_target == Target::ShellHost) {
            if (auto grid = element.try_as<wux::Controls::Grid>()) {
                AttachModules(grid, [](wux::FrameworkElement const& p) {
                    return IsShown(p) ? std::vector<wux::FrameworkElement>{p} : std::vector<wux::FrameworkElement>{};
                });
                for (auto& h : State().hosts)
                    if (h->panelRef.get() == element) h->radius = 26;
            }
        } else if (name == L"PageContent" && kPageGlass) {
            // A Quick Settings page (Wi-Fi, Bluetooth, Cast = Win+K, Project = Win+P, sound output...):
            // one rounded YDesk glass card behind the whole page, its header included (the page is
            // in the Grid above its content), shown only while the page is (user, 02:27: "win+a内部的
            // wifi、蓝牙等跳转界面也进行ydesk化"; without it the cleared page was white words on a
            // white window, 02:47).
            wux::DependencyObject up = wux::Media::VisualTreeHelper::GetParent(element);
            while (up && !up.try_as<wux::Controls::Grid>()) up = wux::Media::VisualTreeHelper::GetParent(up);
            if (auto grid = up.try_as<wux::Controls::Grid>()) {
                auto content = winrt::make_weak(element);
                AttachModules(grid, [content](wux::FrameworkElement const& p) {
                    if (auto page = content.get()) {
                        auto dedicated = FindNamed(page, L"FullScreenPageRoot", 12);
                        if (dedicated && std::ranges::any_of(State().hosts, [&](auto const& h) {
                                return h->kind == Kind::Module && h->panelRef.get() == dedicated;
                            })) return std::vector<wux::FrameworkElement>{};
                    }
                    return IsShown(p) ? std::vector<wux::FrameworkElement>{p} : std::vector<wux::FrameworkElement>{};
                });
                for (auto& h : State().hosts)
                    if (h->panelRef.get() == grid.as<wux::FrameworkElement>()) h->radius = 26;
            }
        } else if (name == L"ControlCenterRegion" && kPageGlass) {
            // Win+A's main card: one rounded YDesk glass behind all of it, as the pages and the media
            // card have, so its white words (the tiles' names) are always on glass (user 11:45: "为什么
            // 这些界面的白字都清晰可见，而win+a主界面我们需要改变颜色的方式"). The tiles, sliders and footer
            // keep their own glass over it.
            wux::Controls::Grid grid = element.try_as<wux::Controls::Grid>();
            if (!grid) {
                wux::DependencyObject up = wux::Media::VisualTreeHelper::GetParent(element);
                while (up && !up.try_as<wux::Controls::Grid>()) up = wux::Media::VisualTreeHelper::GetParent(up);
                grid = up.try_as<wux::Controls::Grid>();
            }
            if (grid) {
                auto region = winrt::make_weak(element);
                AttachModules(grid, [region](wux::FrameworkElement const&) {
                    auto r = region.get();
                    return r && IsShown(r) ? std::vector<wux::FrameworkElement>{r} : std::vector<wux::FrameworkElement>{};
                });
                for (auto& h : State().hosts)
                    if (h->panelRef.get() == grid.as<wux::FrameworkElement>()) {
                        h->radius = 26;
                        h->clearCard = true;  // (its pieces are made later, by ShowLater)
                    }
            }
        } else if (name == L"MediaTransportControlsRegion" || name == L"NotificationCenterGrid" || name == L"CalendarCenterGrid") {
            if (auto grid = element.try_as<wux::Controls::Grid>()) {
                AttachModules(grid, [](wux::FrameworkElement const& p) { return std::vector<wux::FrameworkElement>{p}; });
                for (auto& h : State().hosts)
                    if (h->panelRef.get() == element) {
                        h->radius = 26;
                        h->clearCard = name == L"MediaTransportControlsRegion";
                    }
            }
            if (name == L"NotificationCenterGrid") NotificationsContentAtTop(element);
        } else if (name == L"SlidersGroup") {
            // Each slider row its own capsule (macOS: Display, Sound); the layer in the card's Grid.
            if (auto grid = wux::Media::VisualTreeHelper::GetParent(element).try_as<wux::Controls::Grid>()) {
                auto group = winrt::make_weak(element);
                AttachModules(grid, [group](wux::FrameworkElement const&) {
                    std::vector<wux::FrameworkElement> rows;
                    if (auto g = group.get())
                        for (auto item : Descendants<wux::Controls::GridViewItem>(g, [](auto const& i) { return IsShown(i); })) rows.push_back(item);
                    return rows;
                });
                AttachKnobs(grid, group);
            }
        } else if (name == L"FooterGrid") {
            // The battery and settings buttons: small pills.
            if (auto grid = element.try_as<wux::Controls::Grid>())
            {
                AttachModules(grid, [](wux::FrameworkElement const& p) {
                    std::vector<wux::FrameworkElement> buttons;
                    for (auto b : Descendants<wux::Controls::Button>(p, [](auto const& x) { return IsShown(x) && x.ActualWidth() >= 24; })) buttons.push_back(b);
                    return buttons;
                });
                AttachFooterMotion(grid);
            }
        }
    } catch (...) {
        ydesk::Log(L"YDesk: element %s failed %08X at step %d", type ? type : L"", winrt::to_hresult(), t_step);
    }
}

void YDeskUninitializeForCurrentThread() {
    using namespace ydeskcc;
    auto* s = t_state;
    if (!s) return;
    t_stopping = true;
    s->shown = false;
    s->opening = false;
    ydesk::Log(L"YDesk: teardown begin, send-context=%lu, hosts=%zu", InSendMessageEx(nullptr), s->hosts.size());
    // Every step on its own: one that fails must not skip the rest (01:46 2026-11-07: resetting a
    // "Translation" Windows had not enabled threw, the captures were then let go on this thread,
    // and ShellHost aborted in libc++).
    auto step = [](wchar_t const* what, auto&& f) {
        try {
            f();
        } catch (...) {
            ydesk::Log(L"YDesk: uninitialize, %ls failed %08X", what, winrt::to_hresult());
        }
    };
    auto rest = [](wux::UIElement const& e) {
        auto v = ElementCompositionPreview::GetElementVisual(e);
        v.StopAnimation(L"Scale");
        v.Scale({1, 1, 1});
        ElementCompositionPreview::SetIsTranslationEnabled(e, true);
        v.StopAnimation(L"Translation");
        v.Properties().InsertVector3(L"Translation", {0, 0, 0});
    };
    step(L"hooks", [&] {
        for (auto hook : s->hooks) UnhookWinEvent(hook);
        for (auto hook : s->liveHooks) UnhookWinEvent(hook);
        s->liveHooks.clear();
    });
    step(L"ticking", [&] { StopTicking(); });
    step(L"handoff opacity", [&] { RestoreHandoffOpacity(*s); });
    step(L"notification layout", [&] { WriteCards(false); });
    step(L"deferred work", [&] { s->later.clear(); t_showQueued = false; });
    step(L"scrollers", [&] {
        for (auto& [ref, token] : s->scrollers)
            if (auto sv = ref.get()) sv.ViewChanged(token);
    });
    step(L"cards", [&] {
        for (auto& w : s->cards)
            if (auto e = w.get()) ElementCompositionPreview::GetElementVisual(e).Scale({1, 1, 1});
    });
    for (auto& h : s->hosts) {
        auto panel = h->panelRef.get();
        if (panel) {
            step(L"layout", [&] {
                if (h->layoutToken) panel.LayoutUpdated(h->layoutToken);
            });
            step(L"handlers", [&] {
                for (auto& [event, handler] : h->handlers) panel.RemoveHandler(event, handler);
                if (h->focusIn) panel.GotFocus(h->focusIn);
                if (h->focusOut) panel.LostFocus(h->focusOut);
            });
            for (auto& [ref, event, handler] : h->elementHandlers)
                if (auto e = ref.get())
                    step(L"a button", [&] {
                        e.RemoveHandler(event, handler);
                        rest(e);
                    });
            step(L"a panel's motion", [&] { rest(panel); });
        }
        step(L"a layer", [&] {
            if (!h->layer) return;
            ElementCompositionPreview::SetElementChildVisual(h->layer, nullptr);
            uint32_t index = 0;
            if (auto p = panel ? panel.try_as<wux::Controls::Panel>() : nullptr)
                if (p.Children().IndexOf(h->layer, index)) p.Children().RemoveAt(index);
        });
        step(L"pieces", [&] { h->pieces.clear(); });
    }
    step(L"hosts", [&] { s->hosts.clear(); });
    // RunUiTask now dispatches OUTSIDE SendMessage, on the owning apartment.
    // Do not destroy STA capture resources on an uninitialized worker thread.
    step(L"captures", [&] {
        s->behind.reset();
        s->wallpaper.reset();
    });
    step(L"gpu", [&] { s->gpu.reset(); });
    // Remaining state is released on its owning UI thread, outside SendMessage.
    step(L"state", [&] { delete s; });
    t_state = nullptr;
    t_stopping = false;
    ydesk::Log(L"YDesk: teardown complete");
}

// ===== Win+N at the top (user, 2026-11-07: "通知栏不在上方") =====
// The taskbar is YDesk's bar at the top, and Win+A opens under it; Windows still put the
// Notification Center window (ShellExperienceHost) at the bottom, above the dock. When Windows
// places that window, it goes to the top of the work area instead, 12 px under the bar, at the
// right-hand position Windows chose. Only that window, only in ShellExperienceHost.
using SetWindowPos_t = decltype(&SetWindowPos);
SetWindowPos_t g_ydeskSetWindowPos = nullptr;

static bool YDeskIsNotificationCenter(HWND h) {
    wchar_t cls[48]{}, title[64]{};
    if (!GetClassNameW(h, cls, 48) || wcscmp(cls, L"Windows.UI.Core.CoreWindow")) return false;
    GetWindowTextW(h, title, 64);
    return !wcscmp(title, L"Notification Center") || !wcscmp(title, L"通知中心");
}

static BOOL WINAPI YDeskSetWindowPosHook(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags) {
    if (!(flags & SWP_NOMOVE) && YDeskIsNotificationCenter(h)) {
        int w = cx, ht = cy;
        RECT now{};
        if ((flags & SWP_NOSIZE) && GetWindowRect(h, &now)) {
            w = now.right - now.left;
            ht = now.bottom - now.top;
        }
        HMONITOR monitor = MonitorFromPoint({x + w / 2, y + ht / 2}, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(monitor, &mi)) {
            UINT dpi = 96;
            if (auto f = reinterpret_cast<UINT(WINAPI*)(HWND)>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"))) dpi = f(h);
            int top = mi.rcWork.top + MulDiv(12, dpi, 96);
            if (y != top) {
                static int logged = 0;
                if (logged++ < 3) ydesk::Log(L"YDesk: Win+N window placed at the top: y %d -> %d", y, top);
                y = top;
            }
        }
    }
    return g_ydeskSetWindowPos(h, after, x, y, cx, cy, flags);
}

// Called from Wh_ModInit (patched in by Build-ControlCenterMod.ps1), after the target is known.
void YDeskModInit() {
    // (No longer hooked: moving the Notification Center window after Windows laid it out cut its
    // calendar card off, 08:55; Windows already places it just under YDesk's bar. Kept for reference.)
    return;
    if (g_target != Target::ShellExperienceHost) return;
    if (!Wh_SetFunctionHook(reinterpret_cast<void*>(SetWindowPos), reinterpret_cast<void*>(YDeskSetWindowPosHook),
                            reinterpret_cast<void**>(&g_ydeskSetWindowPos)))
        ydesk::Log(L"YDesk: could not hook SetWindowPos (Win+N stays where Windows puts it)");
}
