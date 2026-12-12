// YDesk Settings, in YDesk's jelly glass.
//
// As macOS Tahoe's System Settings (user, 2026-11-28): the window's body is smoked glass whose rim stays clear jelly
// glass; the sidebar floats over it as a pane of clear jelly glass of its own (the search field, the five panes with
// their coloured tiles and a lens that springs to the chosen one, and whether YDesk is running). On the right: the
// toolbar (back and forward, the pane's name), then the pane: its header card and grouped lists. Tools open from the
// Tools grid as a second level, with Back.
// Everything that moves is kept between frames: the hover and focus plates glide to what is under the pointer or the
// keyboard, the content scrolls by its offset, a pane slides in when chosen, and switches, segmented controls and
// sliders spring. A pane is drawn again only when what it shows changes (a value, the pane, the search).
//
// As macOS System Settings and PowerToys: changes take effect at once; settings that need a restart say so, and the
// bar at the bottom offers it. Tools that run inside Explorer or other apps ask once before they are switched on.
#pragma once

#include "process_memory.h"

#include <optional>
#include <winrt/Windows.Graphics.h>
#include "settings_app.h"
#include "module_catalog.h"
#include "module_language_sync.h"
#include "json_patch.h"
#include "tool_app_exclusions_dialog.h"
#include "tool_usage.h"
#include "package_module.h"
#include "adaptive_material.h"
#include "icon_sources.h"
#include "soft_art.h"
#include "scene_backdrop.h"
#include "glass_menu.h"
#include "launchpad_material.h"
#include "liquid_glass.h"
#include "productivity_tools.h"
#include "provider_status.h"
#include "settings_model.h"
#include "text_frost.h"
#include <imm.h>
#include <windowsx.h>
#include <algorithm>
#include <climits>
#include <cwctype>
#include <functional>
#include <memory>
#include <thread>
#include <string>
#include <unordered_map>
#include <vector>

namespace ydesk {

// Windows' own (windows.graphics.interop.h): hands a Direct2D geometry to the compositor.
struct IGeometrySource2DInteropY : ::IUnknown {
    virtual HRESULT __stdcall GetGeometry(ID2D1Geometry** value) noexcept = 0;
    virtual HRESULT __stdcall TryGetGeometryUsingFactory(ID2D1Factory* factory, ID2D1Geometry** value) noexcept = 0;
};
}  // namespace ydesk
__CRT_UUID_DECL(ydesk::IGeometrySource2DInteropY, 0x0657AF73, 0x53FD, 0x47CF, 0x84, 0xFF, 0xC8, 0x49, 0x2D, 0x2A, 0x80, 0xA3)
namespace ydesk {
struct PathSource : winrt::implements<PathSource, winrt::Windows::Graphics::IGeometrySource2D, IGeometrySource2DInteropY> {
    winrt::com_ptr<ID2D1Geometry> geometry;
    explicit PathSource(winrt::com_ptr<ID2D1Geometry> g) : geometry(std::move(g)) {}
    HRESULT __stdcall GetGeometry(ID2D1Geometry** value) noexcept override { geometry.copy_to(value); return S_OK; }
    HRESULT __stdcall TryGetGeometryUsingFactory(ID2D1Factory*, ID2D1Geometry** value) noexcept override { *value = nullptr; return E_NOTIMPL; }
};

class SettingsPanel {
public:
    SettingsPanel(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance)
        : m_gpu(gpu), m_wallpaper(wallpaper), m_instance(instance),
          m_model(SettingsPath(), SettingsModel::Load::OnFirstShow) { ResolvePendingUpdate(); }
    ~SettingsPanel() {
        *m_alive = false;
        if (m_behind) { m_behind->onChange = {}; m_behind->SetSuspended(true); m_behind->Clear(); }
        if (m_hwnd) DestroyWindow(m_hwnd);
    }
    SettingsPanel(SettingsPanel const&) = delete;
    SettingsPanel& operator=(SettingsPanel const&) = delete;
    std::function<void(std::wstring const&)> onChanged;
    // Launches the independent material switch and returns its process handle.
    std::function<winrt::handle()> onSwitch;
    std::function<winrt::handle(bool)> onClassicMenuRestart;
    std::function<void()> onRestart, onRestartAll, onEditApps, onArrangeTray, onHidden;
    HWND Hwnd() const { return m_hwnd; }
    bool Visible() const { return m_shown; }
    void Show(std::wstring page = L"") {
        bool opening = !m_shown;
        if (opening) {
            if (!m_model.Dirty()) m_model.Reload();
            m_focus = -1;
            m_search.clear();
            m_searchActive = false;
            if (page.empty()) RestoreView();  // (where it was left)
        }
        SelectPage(page);
        EnsureWindow();
        m_previous = GetForegroundWindow() != m_hwnd ? GetForegroundWindow() : m_previous;
        if (opening) Cloak(true);
        try {
            Place();
            m_shown = true;
            m_builtPage = INT_MIN;
            Render();
            SetTimer(m_hwnd, kLiveTimer, 250, nullptr);
        } catch (...) {
            m_shown = false;
            SuspendBackdrop();
            ShowWindow(m_hwnd, SW_HIDE);
            if (opening) Cloak(false);
            throw;
        }
        // Opening: kept off the screen (cloaked) until the picture behind it is there and its tone is settled; shown before that, it
        // came up empty, then with the glass, then in another tone (user, 2026-11-30: "打开时会闪烁两下").
        if (opening) {
            m_revealAt = GetTickCount64() + 900;
            m_revealSteps = 0;
            m_revealPending = SetTimer(m_hwnd, kOpenTimer, 15, nullptr) != 0;
        }
        if (IsIconic(m_hwnd)) ShowWindow(m_hwnd, SW_RESTORE);
        // Show without the launcher's STARTF_USESHOWWINDOW override. The
        // compositor reveals the completed frame after the backdrop is ready.
        SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (!m_revealPending) {
            if (opening) Cloak(false);
            SetForegroundWindow(m_hwnd);
            SetFocus(m_hwnd);
            PostMessageW(m_hwnd, kRefreshBackdrop, 0, 0);
        }
    }
    // Another page, in the open window (a second launch to a page).
    void ShowPage(std::wstring page) {
        EndShortcutEdit();
        int was = m_page;
        float at = m_scroll;
        if (SelectPage(page) && m_page != was) { m_back.push_back({was, at}); m_forward.clear(); }
        Render();  // (also when the page is unknown: an open shortcut editor has just closed)
    }
    void Hide() {
        if (!m_shown) return;
        FlushCommit();
        EndShortcutEdit();
        SetSearchActive(false, false);
        m_popover.clear();
        CloseSheet();
        SaveView();
        // Drafts survive programmatic hiding (for example opening a tool).
        HandBack(m_hwnd, m_previous);
        m_shown = false;
        m_revealPending = false;
        m_windowMotion = false;
        m_resumeBackdropUntil = 0;
        KillTimer(m_hwnd, kLiveTimer);
        KillTimer(m_hwnd, kOpenTimer);
        KillTimer(m_hwnd, kWindowMotionTimer);
        SuspendBackdrop();
        ShowWindow(m_hwnd, SW_HIDE);
        Cloak(false);
        if (onHidden && !m_switching && !m_classicMenuProcess) onHidden();
    }

private:
#ifdef YDESK_PREVIEW
    friend struct SettingsPanelLifecycleTest;
#endif
    using float2 = winrt::Windows::Foundation::Numerics::float2;
    using float3 = winrt::Windows::Foundation::Numerics::float3;
    enum class RowKind { Setting, Action, Group, Tool, Note, Module, Header, Hero };
    struct Row {
        RowKind kind = RowKind::Note;
        std::wstring id, title, detail;
        ProductivityTool const* tool = nullptr;
        std::function<void()> action;
        float height = 76;
        std::wstring keys;               // more words it is found by (its words in the other language)
        wchar_t const* glyph = nullptr;  // a note's own glyph
    };
    // Where a hit and its plates live: the fixed frame (sidebar, header, window buttons), the scrolled body, or over
    // everything (the changes bar, the dialogs).
    enum class Layer { Fixed, Body, Over };
    enum class Hover { Plate, Close, None };
    struct Hit {
        D2D1_RECT_F rect{};  // panel dips; in the body, y is in the content (before scrolling)
        std::function<void(int)> activate;
        Layer layer = Layer::Fixed;
        bool adjustable = false;
        std::wstring sw;      // a switch: the setting it flips (its knob turns into a lens while held)
        std::wstring slider;  // a slider: the setting it sets (dragged)
        float radius = 12;
        Hover hover = Hover::Plate;
        D2D1_RECT_F plate{};  // where the hover plate goes (empty: the hit's own rect)
        bool search = false;  // the search field (or its clear button)
        float trackX = 0, trackW = 0;  // a slider's track, panel dips
        std::wstring key;  // what it is, beside where (a button's words): keyboard focus stays on the same thing across drawing
    };
    // A place to draw: its back (under the hover plate) and front, with the offsets from local dips to the visual and
    // to the hit coordinates.
    struct Canvas {
        wuc::ContainerVisual back{nullptr}, front{nullptr};
        Layer layer = Layer::Fixed;
        float vx = 0, vy = 0, hx = 0, hy = 0;
    };
    struct Layered {
        wuc::ContainerVisual root{nullptr}, back{nullptr}, front{nullptr};
        wuc::ShapeVisual plate{nullptr}, ring{nullptr};
        wuc::CompositionRoundedRectangleGeometry plateShape{nullptr}, ringShape{nullptr};
        wuc::CompositionSpriteShape plateInk{nullptr};
        bool plateShown = false, ringShown = false;
    };
    struct Tile { wchar_t const* glyph; unsigned top, bottom; std::wstring art = {}; };
    enum class Control { None, Switch, Segmented, Menu, Slider, Shortcut, Stepper, Button };
    struct Range { int min = 0, max = 0, step = 5; };

    static constexpr UINT kRedraw = WM_APP + 61, kRefreshBackdrop = WM_APP + 62, kReleaseBackdrop = WM_APP + 63, kShowSettings = WM_APP + 65;
    static constexpr UINT_PTR kLiveTimer = 8, kScrollbarTimer = 9, kCommitTimer = 10, kSwitchTimer = 12, kClassicMenuTimer = 13;
    // No margin around the glass: the window is exactly what is seen, so nothing invisible sits over the Dock or the
    // desktop beside it (a transparent margin still took the pointer, as Windows passes it on only within one thread).
    static constexpr float kPad = 0;
    static constexpr float kRadius = 30, kInset = 10, kGutter = 10;
    static constexpr float kNavH = 44, kNavStep = 48, kNavR = 16;
    static constexpr float kTitleFont = 13.5f, kDetailFont = 12;
    static constexpr int kSearchPage = 9000;
    static constexpr unsigned kAccent = 0xFF7C9DF5, kTrackOff = 0x30FFFFFF;

    Gpu const& m_gpu;
    WallpaperSource& m_wallpaper;
    HINSTANCE m_instance{};
    HWND m_hwnd{}, m_previous{};
    SettingsModel m_model;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::unique_ptr<LiquidGlass> m_glass, m_sideGlass;  // the window's glass; the sidebar's pane of glass
    std::unique_ptr<BehindWindows> m_behind;
    std::unique_ptr<TextFrost> m_frost;
    winrt::Windows::UI::Composition::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr}, m_content{nullptr};
    wuc::SpriteVisual m_veil{nullptr}, m_thumb{nullptr}, m_edge{nullptr}, m_sideLift{nullptr};
    wuc::CompositionColorBrush m_veilBrush{nullptr};
    std::map<std::wstring, wuc::CompositionDrawingSurface> m_artCache;
    wuc::CompositionDrawingSurface m_mark{nullptr};  // the exe's own icon
    float m_halo = 0.3f;  // the glow behind white words (SolveGlass: adaptive to the desktop behind)
    wuc::CompositionRoundedRectangleGeometry m_veilShape{nullptr};
    wuc::CompositionBrush m_selectionBrush{nullptr}, m_pressBrush{nullptr}, m_closeBrush{nullptr}, m_cardFill{nullptr}, m_tileFill{nullptr},
        m_chipFill{nullptr}, m_accentFill{nullptr}, m_cardFrost{nullptr}, m_overlayFrost{nullptr};
    FolderRim m_rim;
    Backdrop m_backdrop;
    SceneBackdrop m_sceneProbe;
    std::wstring m_popover;  // the setting whose list of choices is open (a popover in the window)
    D2D1_RECT_F m_popoverAnchor{}, m_popoverRect{};
    bool m_popoverShown = false;
    int m_popoverFocus = -1;  // the chosen value's row, where the keyboard starts
    GlassMode m_glassMode = GlassMode::Automatic;
    Layered m_fixed, m_body, m_over;
    wuc::ContainerVisual m_viewport{nullptr}, m_pageLayer{nullptr}, m_headerBack{nullptr}, m_headerFront{nullptr}, m_navLens{nullptr};
    std::vector<Hit> m_hits;
    std::vector<Row> m_rows;
    std::unordered_map<std::wstring, ToolAppExclusionsDialog::Entries> m_labAppExclusions;
    std::optional<std::vector<ProcessMemoryEntry>> m_processSnapshot;
    std::unordered_map<std::wstring, wuc::CompositionDrawingSurface> m_inkCache;
    std::unordered_map<std::wstring, Gpu::TextSurface> m_glyphCache;
    RECT m_window{};
    D2D1_RECT_F m_bannerRect{};
    float m_bodyTop = 120, m_bodyBottom = 600;
    float m_scale = 1, m_width = 900, m_height = 660, m_nav = 240, m_scroll = 0, m_contentHeight = 0;
    float m_navY[5]{};
    float m_mouseX = -1, m_mouseY = -1, m_caretX = 0, m_caretY = 0;
    std::wstring m_title, m_intro;
    std::wstring m_installed;  // the installed version (Installed(): read once per placement)
    bool m_barWanted = false;  // the restart bar was wanted at the last drawing
    int m_page = 0, m_focus = -1, m_pressed = -1, m_hover = -1, m_builtPage = INT_MIN, m_lensAt = -1, m_found = 0;
    bool m_focusVisible = false, m_mouseIn = false;
    bool m_maximized = false;
    bool m_dragMoved = false;
    float m_animFromOffset = 0, m_dragStartX = 0, m_dragDX = 0, m_lensBaseX = 0, m_lensTop = 0, m_lensRest = 0;
    wuc::ContainerVisual m_lens{nullptr};  // the held knob (a lens), moved directly while dragged
    wuc::ContainerVisual m_lensMag{nullptr};  // what the switch lens magnifies (its track), moved against the lens
    float m_lensMagX = 0;
    wuc::SpriteVisual m_lensTrack{nullptr};  // the held switch's track (cut out under the lens) and its colour
    wuc::CompositionColorBrush m_lensBrush{nullptr};
    wuc::ShapeVisual m_sliderFlare{nullptr};  // the fill bent outward where it enters the held slider knob
    std::wstring m_animSwitch, m_pressedSwitch;  // the switch whose knob springs across now / is held
    std::wstring m_animSegment;  // the segmented control whose thumb springs across now (from m_segmentFromX)
    float m_segmentFromX = 0;
    // A slider being dragged: its value and the pieces that follow the pointer.
    std::wstring m_sliderId;
    int m_sliderValue = 0;
    float m_sliderTrackX = 0, m_sliderTrackW = 0, m_sliderPanelX = 0, m_sliderPanelW = 0, m_sliderMid = 0, m_sliderLabelX = 0;
    wuc::ContainerVisual m_sliderKnob{nullptr}, m_sliderCanvas{nullptr};
    wuc::SpriteVisual m_sliderFill{nullptr}, m_sliderLabel{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_sliderFillShape{nullptr};
    std::wstring m_capturing;  // setting id whose shortcut is being captured
    std::wstring m_captureValue;
    bool m_captureInvalid = false;
    int m_snapWant = -1; bool m_explorerPending = false;
    bool m_shown = false, m_minimized = false, m_restartPending = false, m_rendering = false, m_queued = false, m_placing = false;
    std::wstring m_error;
    std::wstring m_search;  // what the search field holds (results replace the pane while it is not empty)
    bool m_searchActive = false;  // typing goes into the search field
    bool m_sheet = false, m_sheetShown = false, m_bannerShown = false;  // the "apply your changes?" sheet; the changes bar
    std::function<void()> m_sheetNext;
    std::wstring m_askTitle, m_askText, m_askOk;  // a question asked in the window (AskFirst)
    std::function<void()> m_askAction;
    bool m_ydeskRunning = false;
    struct Visit { int page = 0; float scroll = 0; };
    std::vector<Visit> m_back, m_forward;  // the panes visited and how far each was scrolled, for Back and Forward
    float m_goScroll = 0;         // where the pane being opened is scrolled to
    float m_toolsScroll = 0;      // where Tools was left (Back from a tool opened directly)
    winrt::handle m_switchProcess;
    bool m_switching = false, m_switchAgain = false, m_switchFailed = false;
    winrt::handle m_classicMenuProcess;
    std::optional<DWORD> m_classicMenuResult;
    bool m_commitDue = false;  // a keyboard-stepped slider value waits to be saved (kCommitTimer)

    float Px(float n) const { return n * m_scale; }
    float BodyH() const { return m_bodyBottom - m_bodyTop; }
    float ContentX() const { return kInset + m_nav + 26; }
    float ContentW() const { return m_width - ContentX() - 28; }
    float CaptionLeft() const { return m_width - 12 - 3 * 46; }

    // ---- the window ------------------------------------------------------------------------------------------------
    void EnsureWindow() {
        if (m_hwnd) return;
        WNDCLASSEXW wc{sizeof(wc)};
        wc.hInstance = m_instance; wc.lpfnWndProc = StaticProc; wc.lpszClassName = SettingsWindowClass();
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassExW(&wc);
        HWND created = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_APPWINDOW, wc.lpszClassName,
            kSettingsDisplayName, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_THICKFRAME /* (no frame is drawn; it makes the Dock treat this as a normal window) */, 0, 0, 1, 1, nullptr, nullptr, m_instance, this);
        if (!created) winrt::throw_last_error();
        // Publish the HWND only after every graphics object and listener exists.
        // On a device/COM allocation failure, locals release before this guard
        // destroys the hidden HWND, leaving the next Show free to retry.
        struct PendingWindow {
            HWND hwnd;
            ~PendingWindow() { if (hwnd) DestroyWindow(hwnd); }
        } pending{created};
        DWORD corner = 1; DwmSetWindowAttribute(created, 33, &corner, sizeof(corner));
        COLORREF noBorder = 0xFFFFFFFE; DwmSetWindowAttribute(created, 34, &noBorder, sizeof(noBorder));  // DWMWA_BORDER_COLOR: none
        ImmAssociateContext(created, nullptr);  // no input method until the search field is typed in
        auto const& c = m_gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::Windows::UI::Composition::Desktop::DesktopWindowTarget target{nullptr};
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(created, FALSE, winrt::put_abi(target)));
        auto root = c.CreateContainerVisual(); target.Root(root);
        std::weak_ptr<bool> alive = m_alive;
        auto queue = [this, alive] {
            auto life = alive.lock();
            if (life && *life && m_shown && !m_minimized && !m_windowMotion && !m_resumeBackdropUntil && !m_queued) {
                m_queued = true;
                PostMessageW(m_hwnd, kRedraw, 0, 0);
            }
        };
        m_behind = std::make_unique<BehindWindows>(m_gpu);
        m_behind->SetSuspended(true);
        m_behind->onChange = queue;
        m_wallpaper.Listen(queue);
        m_target = std::move(target); m_root = std::move(root);
        m_hwnd = created;
        pending.hwnd = nullptr;
    }
    void Cloak(bool on) {
        BOOL value = on;
        DwmSetWindowAttribute(m_hwnd, 13 /* DWMWA_CLOAK */, &value, sizeof(value));
    }
    void FinishOpen() {
        KillTimer(m_hwnd, kOpenTimer);
        m_revealPending = false;
        Cloak(false);
        if (!m_shown || !m_glass || IsIconic(m_hwnd)) return;
        m_lastSample = GetTickCount64();
        SetForegroundWindow(m_hwnd);
        SetFocus(m_hwnd);
    }
    void OpenTick() {
        if (!m_revealPending) return;
        if (!m_shown || !m_glass || IsIconic(m_hwnd)) { FinishOpen(); return; }
        try {
            if (!m_revealSteps) {
                bool late = GetTickCount64() >= m_revealAt;
                RefreshBackdrop();
                bool ready = m_wallpaper.Frames() && !m_behind->HasUnstarted() && m_behind->Ready() >= m_behind->Count();
                if (!ready && !late) return;
                Backdrop b = m_sceneProbe.Read(m_gpu, m_wallpaper, WallpaperOnlyLab() ? nullptr : m_behind.get(), PanelScreen());
                if (b.valid) m_backdrop = b;
                else if (!late) return;
                ApplyMaterial();
                RedrawGlass();
                Render();  // (the words' glow follows the tone)
                // Commit the initial animation pose while still cloaked.
                m_content.Offset({Px(kPad), Px(kPad + 10), 0});
                m_content.Opacity(0.4f);
            }
        } catch (...) {
            FinishOpen();
            throw;
        }
        if (++m_revealSteps < 4) return;  // (a few frames for the desktop compositor to have all of it)
        FinishOpen();
        AnimateOpen();
    }
    static constexpr UINT_PTR kOpenTimer = 31;
    ULONGLONG m_revealAt = 0;
    int m_revealSteps = 0;
    bool m_revealPending = false;
    static constexpr UINT_PTR kWindowMotionTimer = 32;
    bool m_windowMotion = false;
    ULONGLONG m_resumeBackdropUntil = 0;
    void HoldWindowFrame() {
        // Let DWM animate the last complete composition. Do not lay out or
        // repaint the glass using the temporary minimized window bounds.
        m_behind->SetSuspended(true);
        m_resumeBackdropUntil = 0;
        m_windowMotion = SetTimer(m_hwnd, kWindowMotionTimer, 240, nullptr) != 0;
        if (!m_windowMotion) FinishWindowMotion();
    }
    void FinishWindowMotion() {
        KillTimer(m_hwnd, kWindowMotionTimer);
        m_windowMotion = false;
        if (!m_shown || !m_glass) return;
        if (IsIconic(m_hwnd)) { m_behind->Clear(); return; }
        m_resumeBackdropUntil = GetTickCount64() + 450;
        SetTimer(m_hwnd, kLiveTimer, 250, nullptr);
        LiveTick();
    }
    // Everything made again where it is (the material changed): never hidden, moved or behind another window meanwhile.
    void Rebuild() {
        if (!m_hwnd || !m_shown || m_placing) return;
        m_inPlace = true;
        Place();
        m_inPlace = false;
        Render();
        RedrawGlass();
        PostMessageW(m_hwnd, kRefreshBackdrop, 0, 0);
    }
    bool m_inPlace = false;
    std::wstring ViewPath() const {
        std::wstring path = SettingsPath();
        return path.substr(0, path.find_last_of(L"\\/") + 1) + L"settings-view.ini";
    }
    void SaveView() {
        WritePrivateProfileStringW(L"view", L"page", std::to_wstring(m_page).c_str(), ViewPath().c_str());
        WritePrivateProfileStringW(L"view", L"scroll", std::to_wstring(static_cast<int>(m_scroll)).c_str(), ViewPath().c_str());
    }
    void RestoreView() {
        int page = GetPrivateProfileIntW(L"view", L"page", 0, ViewPath().c_str());
        if (page < 0 || (page > 4 && page < 100) || (page >= 100 && !*ToolOfPage(page))) return;
        m_page = page;
        m_scroll = static_cast<float>(GetPrivateProfileIntW(L"view", L"scroll", 0, ViewPath().c_str()));
    }
    void Switch() {
        if (!onSwitch) { if (onRestart) onRestart(); return; }
        if (m_switching) { m_switchAgain = true; return; }
        m_switchFailed = false;
        m_wallpaper.SetCaptureSuspended(true);
        if (!SetTimer(m_hwnd, kSwitchTimer, 100, nullptr) || !(m_switchProcess = onSwitch())) {
            SwitchDone(false);
            return;
        }
        m_switching = true;
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);  // (in front while Explorer comes back)
        if (m_shown) Render();
    }
    void CheckSwitch() {
        DWORD wait = WaitForSingleObject(m_switchProcess.get(), 0);
        if (wait == WAIT_TIMEOUT) return;
        DWORD result = ERROR_GEN_FAILURE;
        SwitchDone(wait == WAIT_OBJECT_0 && GetExitCodeProcess(m_switchProcess.get(), &result) && result == ERROR_SUCCESS);
    }
    void SwitchDone(bool succeeded) {
        KillTimer(m_hwnd, kSwitchTimer);
        m_switchProcess = {};
        m_switching = false;
        if (m_switchAgain) { m_switchAgain = false; Switch(); return; }
        m_switchFailed = !succeeded;
        m_wallpaper.SetCaptureSuspended(false);
        SetWindowPos(m_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (!m_shown) { if (onHidden && !m_classicMenuProcess) onHidden(); return; }
        m_wallpaper.RefreshCapture();
        Render();
        RedrawGlass();
        PostMessageW(m_hwnd, kRefreshBackdrop, 0, 0);
    }
    void StartClassicMenuRestart() {
        if (!onClassicMenuRestart || m_classicMenuProcess) return;
        m_classicMenuResult.reset();
        if (!SetTimer(m_hwnd, kClassicMenuTimer, 100, nullptr) ||
            !(m_classicMenuProcess = onClassicMenuRestart(m_model.Value(L"classicmenu.enabled") == L"1"))) {
            KillTimer(m_hwnd, kClassicMenuTimer);
            m_classicMenuResult = ERROR_GEN_FAILURE;
        }
        Render();
    }
    void CheckClassicMenuRestart() {
        DWORD wait = WaitForSingleObject(m_classicMenuProcess.get(), 0);
        if (wait == WAIT_TIMEOUT) return;
        DWORD result = ERROR_GEN_FAILURE;
        if (wait != WAIT_OBJECT_0 || !GetExitCodeProcess(m_classicMenuProcess.get(), &result)) result = ERROR_GEN_FAILURE;
        m_classicMenuResult = result;
        KillTimer(m_hwnd, kClassicMenuTimer);
        m_classicMenuProcess = {};
        if (!m_shown) { if (onHidden && !m_switching) onHidden(); return; }
        if (!m_switching) {
            m_wallpaper.RefreshCapture();
            PostMessageW(m_hwnd, kRefreshBackdrop, 0, 0);
        }
        Render();
    }
    void Place() {
        if (m_placing) return;
        m_placing = true;
        struct Reset { bool& value; ~Reset() { value = false; } } reset{m_placing};
        bool wasVisible = IsWindowVisible(m_hwnd) != FALSE;
        if (!m_inPlace) {
        if (wasVisible) ShowWindow(m_hwnd, SW_HIDE);
        POINT cursor{}; GetCursorPos(&cursor);
        MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &mi);
        // Put the HWND on the selected monitor before reading its actual DPI.
        SetWindowPos(m_hwnd, nullptr, mi.rcWork.left, mi.rcWork.top, 1, 1, SWP_NOACTIVATE | SWP_NOZORDER);
        m_scale = std::max(1.0f, GetDpiForWindow(m_hwnd) / 96.0f);
        m_width = std::min(980.0f, (mi.rcWork.right - mi.rcWork.left) / m_scale - 32);
        m_height = std::min(690.0f, (mi.rcWork.bottom - mi.rcWork.top) / m_scale - 32);
        LONG w = static_cast<LONG>(Px(m_width + 2 * kPad)), h = static_cast<LONG>(Px(m_height + 2 * kPad));
        // Margins are inside the work area as well, above the Dock and below the status bar.
        w = std::min(w, mi.rcWork.right - mi.rcWork.left);
        h = std::min(h, mi.rcWork.bottom - mi.rcWork.top);
        m_width = w / m_scale - 2 * kPad; m_height = h / m_scale - 2 * kPad;
        LONG x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2;
        LONG y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - h) / 2;
        if (m_maximized) {
            // Maximized: the panel fills the work area (the transparent margin for the shadow lies outside it).
            LONG margin = static_cast<LONG>(Px(kPad));
            x = mi.rcWork.left - margin; y = mi.rcWork.top - margin;
            w = mi.rcWork.right - mi.rcWork.left + 2 * margin; h = mi.rcWork.bottom - mi.rcWork.top + 2 * margin;
            m_width = (w - 2 * margin) / m_scale; m_height = (h - 2 * margin) / m_scale;
        }
        m_nav = m_width < 720 ? 188 : 240;
        m_window = {x, y, x + w, y + h};
        SetWindowPos(m_hwnd, HWND_TOP, x, y, w, h, SWP_NOACTIVATE);
        if (m_maximized) SetWindowRgn(m_hwnd, nullptr, FALSE);
        else {  // only the glass and its lift take clicks: the rounded outline of the panel plus the margin
            int round = static_cast<int>(Px(kRadius + kPad) * 2);
            SetWindowRgn(m_hwnd, CreateRoundRectRgn(0, 0, w + 1, h + 1, round, round), FALSE);
        }
        m_root.Size({static_cast<float>(w), static_cast<float>(h)});
        }
        m_root.Children().RemoveAll();
        auto const& c = m_gpu.Compositor();
        m_inkCache.clear();
        m_glyphCache.clear();
        m_cardFrost = nullptr; m_overlayFrost = nullptr;
        m_installed.clear();
        m_veilShape = c.CreateRoundedRectangleGeometry();
        m_veilShape.Size({Px(m_width), Px(m_height)});
        m_veilShape.CornerRadius({Px(kRadius), Px(kRadius)});
        LiquidStyle style = PanelStyle(kRadius);
        // YDesk's own panel glass, as Start: clear, frost only under the words (ApplyMaterial softens it over a window).
        style.shadowOpacity = 0;           // (no margin to cast it into)
        m_glass = std::make_unique<LiquidGlass>(m_gpu, m_wallpaper, m_behind.get(), style, m_scale);
        m_root.Children().InsertAtTop(m_glass->Visual());
        m_veil = c.CreateSpriteVisual();
        m_veilBrush = c.CreateColorBrush(Argb(0));  // SolveGlass's veil: clear unless transparency is off
        m_veil.Brush(m_veilBrush);
        m_veil.Clip(c.CreateGeometricClip(m_veilShape));
        m_veil.Offset({Px(kPad), Px(kPad), 0});
        m_veil.Size({Px(m_width), Px(m_height)});
        m_root.Children().InsertAtTop(m_veil);
        m_rim = {};
        if (!m_glass->OwnsRim()) {
            m_rim.Make(c, Px(1.2f));
            m_rim.Place(Px(kPad), Px(kPad), Px(m_width), Px(m_height), Px(kRadius));
            m_root.Children().InsertAtTop(m_rim.visual);
        }
        // The sidebar floats over it: a pane of clear jelly glass of its own, lit a little along its face.
        LiquidStyle side = PanelStyle(kRadius - kInset);
        side.shadowOpacity = 0.26f;
        side.shadowBlur = 14;
        side.shadowOffset = 4;
        m_sideGlass = std::make_unique<LiquidGlass>(m_gpu, m_wallpaper, m_behind.get(), side, m_scale);
        if (WallpaperOnlyLab()) { m_glass->SetWallpaperOnly(true); m_sideGlass->SetWallpaperOnly(true); }
        m_root.Children().InsertAtTop(m_sideGlass->Visual());
        {
            auto shape = c.CreateRoundedRectangleGeometry();
            shape.Size({Px(m_nav), Px(m_height - 2 * kInset)});
            shape.CornerRadius({Px(kRadius - kInset), Px(kRadius - kInset)});
            auto veil = c.CreateSpriteVisual();  // the window's veil over this pane too (it dims with the window)
            veil.Brush(m_veilBrush);
            veil.Clip(c.CreateGeometricClip(shape));
            veil.Offset({Px(kPad + kInset), Px(kPad + kInset), 0});
            veil.Size({Px(m_nav), Px(m_height - 2 * kInset)});
            m_root.Children().InsertAtTop(veil);
            m_sideLift = c.CreateSpriteVisual();  // the light caught on its face (fading as the glass dims: never paler than the pane)
            m_sideLift.Brush(TopLit(c, 0x14FFFFFF, 0x04FFFFFF));
            m_sideLift.Clip(c.CreateGeometricClip(shape));
            m_sideLift.Offset({Px(kPad + kInset), Px(kPad + kInset), 0});
            m_sideLift.Size({Px(m_nav), Px(m_height - 2 * kInset)});
            m_root.Children().InsertAtTop(m_sideLift);
            if (!m_sideGlass->OwnsRim()) {
                FolderRim edge; edge.Make(c, Px(1.2f));
                edge.Place(Px(kPad + kInset), Px(kPad + kInset), Px(m_nav), Px(m_height - 2 * kInset), Px(kRadius - kInset));
                m_root.Children().InsertAtTop(edge.visual);
            }
        }
        // The materials of the pieces.
        m_selectionBrush = SelectionHighlight(c);
        m_pressBrush = TopLit(c, 0x3CFFFFFF, 0x22FFFFFF);
        m_closeBrush = c.CreateColorBrush(Argb(0xF0C42B1C));
        m_cardFill = TopLit(c, 0x18FFFFFF, 0x0AFFFFFF);  // a grouped list: frost behind its words, a plate of clear glass lit from above
        m_tileFill = TopLit(c, 0x14FFFFFF, 0x0AFFFFFF);
        m_chipFill = TopLit(c, 0x2EFFFFFF, 0x1AFFFFFF);
        m_accentFill = TopLit(c, 0xFF98B8FA, 0xFF7B97F0);
        // The scene: the frame (sidebar, header, window buttons), the scrolled body in its viewport, the scroll bar,
        // and what lies over everything.
        m_content = c.CreateContainerVisual();
        m_content.Offset({Px(kPad), Px(kPad), 0});
        m_root.Children().InsertAtTop(m_content);
        m_fixed = MakeLayer(); m_body = MakeLayer(); m_over = MakeLayer();
        m_navLens = MakeNavLens();
        m_fixed.root.Children().InsertAbove(m_navLens, m_fixed.back);
        m_headerBack = c.CreateContainerVisual(); m_headerFront = c.CreateContainerVisual();
        m_viewport = c.CreateContainerVisual();
        m_viewport.Clip(c.CreateInsetClip());
        m_pageLayer = c.CreateContainerVisual();
        m_viewport.Children().InsertAtTop(m_pageLayer);
        m_pageLayer.Children().InsertAtTop(m_body.root);
        m_content.Children().InsertAtTop(m_fixed.root);
        m_content.Children().InsertAtTop(m_viewport);
        // The toolbar's edge: what scrolls up under it fades into the smoked glass.
        m_edge = c.CreateSpriteVisual();
        m_edge.Brush(c.CreateColorBrush(Argb(0)));  // (clear glass: the pane simply ends under the toolbar)
        m_edge.Opacity(0);
        m_content.Children().InsertAtTop(m_edge);
        m_thumb = c.CreateSpriteVisual();
        m_thumb.Brush(c.CreateColorBrush(Argb(0x66FFFFFF)));
        m_thumb.Opacity(0);
        m_content.Children().InsertAtTop(m_thumb);
        m_content.Children().InsertAtTop(m_over.root);
        m_lensAt = -1; m_bannerShown = false; m_sheetShown = false; m_hover = -1;
        m_frost = std::make_unique<TextFrost>(m_gpu, m_scale);
        m_frost->SetPad(8);  // the loose lines here stand apart: a wider patch keeps a window behind from reading through
        m_lastSample = 0;
        ApplyMaterial();
        LayoutGlass();
        if (wasVisible && m_shown && !m_inPlace) {
            ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
            PostMessageW(m_hwnd, kRefreshBackdrop, 0, 0);
        }
    }
    Layered MakeLayer() {
        auto const& c = m_gpu.Compositor();
        Layered l;
        l.root = c.CreateContainerVisual();
        l.back = c.CreateContainerVisual();
        l.front = c.CreateContainerVisual();
        float2 big{Px(m_width + 40), Px(20000)};
        l.plate = c.CreateShapeVisual();
        l.plate.Size(big);
        l.plateShape = c.CreateRoundedRectangleGeometry();
        l.plateInk = c.CreateSpriteShape(l.plateShape);
        l.plateInk.FillBrush(m_selectionBrush);
        l.plate.Shapes().Append(l.plateInk);
        l.plate.Opacity(0);
        l.ring = c.CreateShapeVisual();
        l.ring.Size(big);
        l.ringShape = c.CreateRoundedRectangleGeometry();
        auto ink = c.CreateSpriteShape(l.ringShape);
        ink.StrokeBrush(c.CreateColorBrush(Argb(0xE868B8FF)));
        ink.StrokeThickness(Px(2));
        l.ring.Shapes().Append(ink);
        l.ring.Opacity(0);
        l.root.Children().InsertAtTop(l.back);
        l.root.Children().InsertAtTop(l.plate);
        l.root.Children().InsertAtTop(l.front);
        l.root.Children().InsertAtTop(l.ring);
        return l;
    }
    // The lens over the chosen pane in the sidebar: raised clear glass, lit along its top, with a rim.
    wuc::ContainerVisual MakeNavLens() {
        auto const& c = m_gpu.Compositor();
        float w = m_nav - 16, h = kNavH;
        auto lens = c.CreateContainerVisual();
        lens.Size({Px(w), Px(h)});
        lens.CenterPoint({Px(w / 2), Px(h / 2), 0});
        Plate(lens, 0, 1.5f, w, h, kNavR, 0x22000000);  // its shadow
        Plate(lens, 0, 0, w, h, kNavR, TopLit(c, 0x42FFFFFF, 0x1CFFFFFF));
        Plate(lens, 6, 2, w - 12, h * 0.42f, h * 0.2f, TopLit(c, 0x26FFFFFF, 0x00FFFFFF));  // the light along its top
        FolderRim edge; edge.Make(c, Px(1));
        edge.Place(0, 0, Px(w), Px(h), Px(kNavR));
        edge.visual.Opacity(0.9f);
        lens.Children().InsertAtTop(edge.visual);
        lens.Opacity(0);
        return lens;
    }
    ULONGLONG m_lastSample = 0;
    // Another window really under the panel (not merely near its edge): at least 1 % of it covered.
    bool WindowsBehind() const {
        if (WallpaperOnlyLab() || !m_behind) return false;
        RECT r = PanelScreen();
        long long area = 1LL * (r.right - r.left) * (r.bottom - r.top);
        return m_behind->Overlapping(r, std::max(1LL, area / 100)) > 0;
    }
    void SuspendBackdrop() {
        m_behind->SetSuspended(true);
        PostMessageW(m_hwnd, kReleaseBackdrop, 0, 0);
    }
    void RefreshBackdrop() {
        if (onSwitch) m_wallpaper.RefreshCapture();
        m_behind->SetSuspended(false);
        RECT r = PanelScreen();
        m_behind->Update(m_hwnd, {r.left - 8, r.top - 8, r.right + 8, r.bottom + 8}, 2, true);
    }
    void LiveTick() {
        if (!m_shown || m_revealPending || m_windowMotion || !m_glass || IsIconic(m_hwnd) || m_placing || m_rendering) return;
        if (m_resumeBackdropUntil) GetWindowRect(m_hwnd, &m_window);
        RefreshBackdrop();
        ULONGLONG now = GetTickCount64();
        bool resumed = m_resumeBackdropUntil != 0;
        if (resumed) {
            if (now < m_resumeBackdropUntil && (m_behind->HasUnstarted() || m_behind->Ready() < m_behind->Count())) return;
            m_resumeBackdropUntil = 0;
            m_lastSample = 0;
        }
        if ((FindWindowW(kDockWindowClass, nullptr) != nullptr) != m_ydeskRunning && m_pressed < 0 && m_sliderId.empty() && m_pressedSwitch.empty()) Render();
        bool change = resumed || m_glassMode != CurrentGlassMode();
        if (m_wallpaper.Frames() && now - m_lastSample >= 450) {
            m_lastSample = now;
            Backdrop b = m_sceneProbe.Read(m_gpu, m_wallpaper, WallpaperOnlyLab() ? nullptr : m_behind.get(), PanelScreen());
            if (b.valid && (!m_backdrop.valid || std::fabs(b.mean - m_backdrop.mean) >= 0.04f ||
                std::fabs(b.bright - m_backdrop.bright) >= 0.04f || std::fabs(b.busy - m_backdrop.busy) >= 0.02f)) {
                m_backdrop = b;
                change = true;
            }
        }
        if (!change) return;
        float halo = m_halo;
        ApplyMaterial();
        if (resumed) LayoutGlass();
        RedrawGlass();
        if (std::fabs(m_halo - halo) > 0.15f && !m_searchActive && m_pressed < 0 && m_sliderId.empty() && m_pressedSwitch.empty()) Render();  // (the words' glow follows)
    }
    void RedrawGlass() {
        m_glass->Redraw();
        if (m_sideGlass) m_sideGlass->Redraw();
    }
    void LayoutGlass() {
        float canvas = static_cast<float>(m_window.right - m_window.left);
        m_glass->Layout(Px(kPad), Px(kPad), Px(m_width), Px(m_height), {m_window.left, m_window.top},
            canvas, 1, m_window.left + Px(kPad), m_window.top + Px(kPad));
        if (m_sideGlass)
            m_sideGlass->Layout(Px(kPad + kInset), Px(kPad + kInset), Px(m_nav), Px(m_height - 2 * kInset), {m_window.left, m_window.top},
                canvas, 1, m_window.left + Px(kPad + kInset), m_window.top + Px(kPad + kInset));
    }
    RECT PanelScreen() const {
        return {m_window.left + static_cast<LONG>(Px(kPad)), m_window.top + static_cast<LONG>(Px(kPad)),
            m_window.right - static_cast<LONG>(Px(kPad)), m_window.bottom - static_cast<LONG>(Px(kPad))};
    }
    void ApplyMaterial() {
        m_glassMode = CurrentGlassMode();
        auto look = SolveGlass(Glass::Tinted, m_backdrop, m_glassMode);  // the same glass and tone as Start
        // Crystal clear over the bare desktop; softened while another window is behind, whose words would read through.
        // Clear everywhere, over the desktop and over other windows alike (user, 2026-11-28): only the words have frost under them.
        float blur = FrostedMaterial() ? 3.0f : PanelStyle(kRadius).blur;  // (果冻玻璃 · 朦胧 stays frosted, as LiquidGlass makes it)
        m_glass->SetBlur(LabBlur(blur));
        if (m_sideGlass) m_sideGlass->SetBlur(LabBlur(blur));
        // Light, Dark and Automatic as on every other YDesk surface. (A veil of its own stood here, strongest where the glass was
        // clearest: Light came out darker than Dark; user, 2026-11-30: "明暗切换现在和整体刚好反了".)
        float bright = m_backdrop.valid ? LinearToSrgb(m_backdrop.mean) : 0.45f;
        float clearGlass = 1 - std::clamp(look.depth, 0.0f, 1.0f);  // (the Light tone: what is behind at full brightness)
        float peak = m_backdrop.valid ? LinearToSrgb(m_backdrop.bright) : 0.45f;
        float need = std::max(Smooth(0.55f, 0.9f, bright), clearGlass * Smooth(0.55f, 0.97f, peak));
        // (Glass that already dims what is behind needs less; the Light tone, which lets it through at full brightness, more.)
        if (BlackInk()) need = 0;  // (black words: the glass is raised, never dimmed)
        unsigned dim = static_cast<unsigned>(need * 0x48);  // (one light veil under white words, the same in every tone: Light stays the lighter)
        m_veilBrush.Color(Argb((look.veil >> 24) >= 0xE6 ? look.veil : (std::max(look.veil >> 24, dim) << 24) | kVeilRgb));
        m_halo = std::max(look.halo, 0.20f + 0.5f * need);  // the glow behind white words (also in the Light tone)
        m_glass->SetAdaptive(look.lo, look.hi, look.shadow);
        m_glass->SetDepth(look.depth);
        if (m_sideGlass) { m_sideGlass->SetAdaptive(look.lo, look.hi, look.shadow); m_sideGlass->SetDepth(look.depth); }
        if (m_sideLift) m_sideLift.Opacity(1 - 0.85f * std::max(look.depth, need));
        // Frost under the loose words, more of it over a bright, busy window (whose own text would read through).
        m_frost->SetAmount(Px(std::max(3.5f + 6.0f * Smooth(0.55f, 0.9f, bright), look.frost)));
    }
    // A test instance may try another softening of the glass (YDESK_SETTINGS_BLUR, dips), for comparisons.
    static float LabBlur(float blur) {
        wchar_t v[16]{};
        if (SettingsLab() && GetEnvironmentVariableW(L"YDESK_SETTINGS_BLUR", v, 16)) blur = std::clamp(static_cast<float>(_wtof(v)), 0.0f, 12.0f);
        return blur;
    }
    // A test instance can show only the wallpaper behind it (YDESK_SETTINGS_WALLPAPER=1), as over a bare desktop.
    static bool WallpaperOnlyLab() {
        wchar_t v[4]{};
        return SettingsLab() && GetEnvironmentVariableW(L"YDESK_SETTINGS_WALLPAPER", v, 4) && v[0] == L'1';
    }
    // A test instance (`--lab`) never reaches outside itself: what it would have done is written to its log instead.
    static bool Outward(wchar_t const* what) {
        if (!SettingsLab()) return true;
        std::wstring dir = LabSettingsPath();
        dir.resize(dir.find_last_of(L'\\') + 1);
        std::wstring line = std::wstring(L"outward ") + what + L"\r\n";
        HANDLE f = CreateFileW((dir + L"lab-actions.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD put = 0; WriteFile(f, line.data(), static_cast<DWORD>(line.size() * sizeof(wchar_t)), &put, nullptr); CloseHandle(f);
        }
        return false;
    }

    // ---- the panes and their rows ----------------------------------------------------------------------------------
    static wchar_t const* PageName(int page) {
        switch (page) {
        case 0: return ToolText(L"General", L"常规");
        case 1: return ToolText(L"Appearance", L"外观");
        case 2: return ToolText(L"Dock & Apps", L"Dock 与应用");
        case 3: return ToolText(L"Status bar", L"状态栏");
        case 4: return ToolText(L"Tools", L"工具");
        case 5: return ToolText(L"Ydesk processes and memory", L"Ydesk 进程与内存");
        default: return ToolText(L"Runtime", L"运行管理");
        }
    }
    void Setting(wchar_t const* id, wchar_t const* en, wchar_t const* zh, wchar_t const* detailEn, wchar_t const* detailZh) {
        m_rows.push_back({RowKind::Setting, id, ToolText(en, zh), ToolText(detailEn, detailZh), nullptr, {}, 76,
            std::wstring(en) + L" " + zh + L" " + detailEn + L" " + detailZh});
    }
    void Action(std::wstring title, std::wstring detail, std::function<void()> action, float height = 76) {
        m_rows.push_back({RowKind::Action, L"", std::move(title), std::move(detail), nullptr, std::move(action), height});
    }
    // A tool as one tile: its state, a switch (the module's own on/off); the tile opens its page.
    // A trigger in the interface's language (key names stay as they are).
    static std::wstring Chord(wchar_t const* chord) { return *ToolText(L"e", L"z") == L'z' ? ChordZh(chord) : std::wstring(chord); }
    void Module(std::wstring const& id, std::wstring title, int page, std::wstring keys = L"") {
        // Under its name, its way in: the switch beside it already says whether it is on. (Awake, which has no switch,
        // says its mode; a tool with a shortcut of its own shows that shortcut.)
        std::wstring detail;
        if (id == L"awake") detail = ModuleStatus(id);
        else if (id == L"colorpicker" || id == L"peek" || id == L"cmdpal")
            if (auto v = m_model.Value(id + L".hotkey"); !v.empty()) detail = ShortcutLabel(v);
        if (detail.empty())
            if (auto const* usage = FindToolUsage(id.c_str()); usage && usage->chord[0]) {
                detail = Chord(usage->chord);  // its first way in ("Ctrl+Space  ·  Space in Explorer": Ctrl+Space)
                if (auto more = detail.find(L"  ·  "); more != std::wstring::npos) detail.resize(more);
            }
        if (detail.empty()) detail = ModuleStatus(id);
        m_rows.push_back({RowKind::Module, id, std::move(title), std::move(detail), nullptr, [this, page] { Go(page); }, 72, std::move(keys)});
    }
    void Header(std::wstring title) { m_rows.push_back({RowKind::Header, L"", std::move(title), L"", nullptr, {}, 44}); }
    static void LaunchToolkit() {
        auto exe = std::filesystem::path(SettingsAppPath()).parent_path() / L"ydesk.exe";
        if (!StartToolProcess(exe.wstring(), L"--toolkit"))
            ProductivityError(L"Could not open YDesk Toolkit.", L"无法打开 YDesk Toolkit。");
    }
    // ---- software update: one action that checks, asks, and updates by itself ------------------------------------------
    // The newest release of YDesk's GitHub repository ([update] repo= in settings.ini overrides it) is compared with the
    // installed version. A newer one is offered ("Install X?"); on yes, its package and the release's SHA256SUMS.txt are
    // downloaded, the package is checked against its sum, and YDesk Setup updates YDesk in place (layout, pins and settings
    // kept) and starts it again. Which version that left installed is recorded here, as Setup's own journal always says
    // 1.0.0: the version is held as pending with ydesk.exe's fingerprint from before, and counts once ydesk.exe changed.
    enum class Update { Idle, Checking, Latest, Available, Downloading, Installing, Failed };
    // stage: 0 up to date, 3 available (its package and sums), 1 downloading, 2 checked and ready (package), -1 failed
    struct UpdateReply { int stage = -1; std::wstring version, package, error, packageUrl, sumsUrl; };
    static constexpr UINT kUpdateMessage = WM_APP + 71;
    static constexpr UINT_PTR kUpdateCloseTimer = 11;
    Update m_update = Update::Idle;
    std::wstring m_updateVersion, m_updateError, m_updatePackageUrl, m_updateSumsUrl;
    static std::wstring Trimmed(std::wstring v) {
        while (!v.empty() && (v.front() == L'v' || v.front() == L'V' || v.front() == L' ')) v.erase(v.begin());
        return v;
    }
    static std::wstring UpdateIni(wchar_t const* key) {
        wchar_t value[260]{};
        GetPrivateProfileStringW(L"update", key, L"", value, 260, SettingsPath().c_str());
        return value;
    }
    static void SetUpdateIni(wchar_t const* key, wchar_t const* value) { WritePrivateProfileStringW(L"update", key, value, SettingsPath().c_str()); }
    // The installed ydesk.exe beside this Settings, as its size and last write.
    static std::wstring YDeskFingerprint() {
        wchar_t self[MAX_PATH]{}; GetModuleFileNameW(nullptr, self, MAX_PATH);
        std::wstring exe = self; exe.resize(exe.find_last_of(L'\\') + 1); exe += L"ydesk.exe";
        WIN32_FILE_ATTRIBUTE_DATA a{};
        if (!GetFileAttributesExW(exe.c_str(), GetFileExInfoStandard, &a)) return L"none";
        wchar_t text[64];
        swprintf(text, 64, L"%lx-%lx-%lx-%lx", a.nFileSizeHigh, a.nFileSizeLow, a.ftLastWriteTime.dwHighDateTime, a.ftLastWriteTime.dwLowDateTime);
        return text;
    }
    // At start: an update started last time counts as installed once ydesk.exe has changed since.
    static void ResolvePendingUpdate() {
        auto pending = UpdateIni(L"pending");
        if (pending.empty()) return;
        if (YDeskFingerprint() != UpdateIni(L"before")) SetUpdateIni(L"installed", pending.c_str());
        SetUpdateIni(L"pending", nullptr);
        SetUpdateIni(L"before", nullptr);
    }
    // The installed version: recorded by an update made here, else what YDesk Setup wrote beside settings.ini, else 1.0.0.
    static std::wstring InstalledVersion() {
        if (auto installed = UpdateIni(L"installed"); !installed.empty()) return Trimmed(installed);
        std::wstring path = SettingsPath(); path.resize(path.find_last_of(L'\\') + 1); path += L"install.json";
        HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            char buffer[4096]{}; DWORD got = 0;
            ReadFile(f, buffer, sizeof(buffer) - 1, &got, nullptr); CloseHandle(f);
            std::string json(buffer, got);
            if (auto at = json.find("\"version\""); at != std::string::npos)
                if (auto open = json.find('"', json.find(':', at) + 1); open != std::string::npos)
                    if (auto close = json.find('"', open + 1); close != std::string::npos && close > open + 1)
                        return Trimmed(std::wstring(json.begin() + open + 1, json.begin() + close));
        }
        return L"1.0.0";
    }
    std::wstring const& Installed() { if (m_installed.empty()) m_installed = InstalledVersion(); return m_installed; }
    static bool Newer(std::wstring const& candidate, std::wstring const& current) {
        auto parts = [](std::wstring v) {
            std::vector<int> n; v = Trimmed(v);
            for (size_t at = 0; at <= v.size();) {
                size_t dot = v.find(L'.', at); if (dot == std::wstring::npos) dot = v.size();
                n.push_back(_wtoi(v.substr(at, dot - at).c_str())); at = dot + 1;
            }
            return n;
        };
        auto a = parts(candidate), b = parts(current);
        for (size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
            int x = i < a.size() ? a[i] : 0, y = i < b.size() ? b[i] : 0;
            if (x != y) return x > y;
        }
        return false;
    }
    static bool DownloadTo(std::wstring const& url, std::wstring const& file) {
        using Fetch = HRESULT(WINAPI*)(IUnknown*, LPCWSTR, LPCWSTR, DWORD, void*);
        static HMODULE urlmon = LoadLibraryExW(L"urlmon.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto fetch = urlmon ? reinterpret_cast<Fetch>(reinterpret_cast<void*>(GetProcAddress(urlmon, "URLDownloadToFileW"))) : nullptr;
        DeleteFileW(file.c_str());
        return fetch && SUCCEEDED(fetch(nullptr, url.c_str(), file.c_str(), 0, nullptr)) && GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES;
    }
    static std::string ReadAll(std::wstring const& file, size_t cap) {
        std::string data;
        HANDLE f = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return data;
        LARGE_INTEGER size{}; GetFileSizeEx(f, &size);
        data.resize(static_cast<size_t>(std::min<LONGLONG>(size.QuadPart, static_cast<LONGLONG>(cap))));
        DWORD got = 0; size_t at = 0;
        while (at < data.size() && ReadFile(f, data.data() + at, static_cast<DWORD>(std::min<size_t>(data.size() - at, 1 << 24)), &got, nullptr) && got) at += got;
        CloseHandle(f); data.resize(at);
        return data;
    }
    // SHA-256 of a file in lower-case hex (bcrypt, loaded when needed); empty when it could not be computed.
    static std::string Sha256(std::wstring const& file) {
        using Open = LONG(WINAPI*)(void**, LPCWSTR, LPCWSTR, ULONG);
        using Hash = LONG(WINAPI*)(void*, PUCHAR, ULONG, PUCHAR, ULONG, PUCHAR, ULONG);
        using Close = LONG(WINAPI*)(void*, ULONG);
        static HMODULE bcrypt = LoadLibraryExW(L"bcrypt.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!bcrypt) return {};
        auto open = reinterpret_cast<Open>(reinterpret_cast<void*>(GetProcAddress(bcrypt, "BCryptOpenAlgorithmProvider")));
        auto hash = reinterpret_cast<Hash>(reinterpret_cast<void*>(GetProcAddress(bcrypt, "BCryptHash")));
        auto close = reinterpret_cast<Close>(reinterpret_cast<void*>(GetProcAddress(bcrypt, "BCryptCloseAlgorithmProvider")));
        if (!open || !hash || !close) return {};
        std::string data = ReadAll(file, size_t(1) << 30);
        if (data.empty()) return {};
        void* alg = nullptr;
        if (open(&alg, L"SHA256", nullptr, 0) < 0) return {};
        unsigned char digest[32]{};
        LONG status = hash(alg, nullptr, 0, reinterpret_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), digest, 32);
        close(alg, 0);
        if (status < 0) return {};
        static char const hex[] = "0123456789abcdef";
        std::string out;
        for (unsigned char b : digest) { out += hex[b >> 4]; out += hex[b & 15]; }
        return out;
    }
    static std::string JsonString(std::string const& json, size_t from) {  // the string value after the key at `from`
        auto colon = json.find(':', from); if (colon == std::string::npos) return {};
        auto open = json.find('"', colon + 1); if (open == std::string::npos) return {};
        auto close = json.find('"', open + 1); if (close == std::string::npos) return {};
        return json.substr(open + 1, close - open - 1);
    }
    static std::string Lower(std::string s) { for (auto& ch : s) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch))); return s; }
    static std::wstring FileOfUrl(std::wstring const& url) {  // its last segment, kept to plain characters
        std::wstring name = url.substr(url.find_last_of(L'/') + 1);
        for (wchar_t ch : name)
            if (!iswalnum(ch) && ch != L'.' && ch != L'-' && ch != L'_') return L"YDesk-Update.zip";
        return name.empty() ? L"YDesk-Update.zip" : name;
    }
    std::wstring UpdateFolder() const {
        wchar_t temp[MAX_PATH]{}; GetTempPathW(MAX_PATH, temp);
        std::wstring dir = std::wstring(temp) + (SettingsLab() ? L"YDesk-Update-Lab\\" : L"YDesk-Update\\");
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir;
    }
    static void PostUpdate(HWND hwnd, UpdateReply reply) {
        auto* p = new UpdateReply(std::move(reply));
        if (!PostMessageW(hwnd, kUpdateMessage, 0, reinterpret_cast<LPARAM>(p))) delete p;
    }
    bool UpdateBusy() const { return m_update == Update::Checking || m_update == Update::Downloading || m_update == Update::Installing; }
    // The row's one button: check; or, with a newer version found and not yet taken, offer it again.
    void UpdateAction() {
        if (m_update == Update::Available) OfferUpdate();
        else CheckForUpdate();
    }
    void CheckForUpdate() {
        if (UpdateBusy()) return;
        m_update = Update::Checking; m_updateError.clear(); Render();
        std::wstring repo = UpdateIni(L"repo");
        if (repo.empty()) repo = L"jclllycf/YDesk";
        std::wstring api = L"https://api.github.com/repos/" + repo + L"/releases/latest?t=" + std::to_wstring(GetTickCount64());
        HWND hwnd = m_hwnd;
        std::wstring current = InstalledVersion(), dir = UpdateFolder();
        std::thread([hwnd, api, current, dir] {
            bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            [&] {
                std::wstring listing = dir + L"latest.json";
                if (!DownloadTo(api, listing)) { PostUpdate(hwnd, {-1, L"", L"", L"connect"}); return; }
                std::string json = ReadAll(listing, size_t(4) << 20);
                auto tagAt = json.find("\"tag_name\"");
                if (tagAt == std::string::npos) { PostUpdate(hwnd, {-1, L"", L"", L"norelease"}); return; }
                std::string tag = JsonString(json, tagAt);
                std::wstring version = Trimmed(std::wstring(tag.begin(), tag.end()));
                if (!Newer(version, current)) { PostUpdate(hwnd, {0, version}); return; }
                // The release's update package (YDesk-Update…zip), else its full package, and its checksums.
                std::string update, full, sums;
                for (size_t at = json.find("\"browser_download_url\""); at != std::string::npos; at = json.find("\"browser_download_url\"", at + 1)) {
                    std::string url = JsonString(json, at), lower = Lower(url);
                    if (lower.size() >= 15 && lower.compare(lower.size() - 15, 15, "/sha256sums.txt") == 0) { if (sums.empty()) sums = url; continue; }
                    if (lower.size() < 4 || lower.compare(lower.size() - 4, 4, ".zip")) continue;
                    if (lower.find("ydesk-update") != std::string::npos && update.empty()) update = url;
                    else if (lower.find("ydesk-full") != std::string::npos && full.empty()) full = url;
                }
                std::string package = !update.empty() ? update : full;
                if (package.empty()) { PostUpdate(hwnd, {-1, version, L"", L"noasset"}); return; }
                if (sums.empty()) { PostUpdate(hwnd, {-1, version, L"", L"nosums"}); return; }
                PostUpdate(hwnd, {3, version, L"", L"", std::wstring(package.begin(), package.end()), std::wstring(sums.begin(), sums.end())});
            }();
            if (com) CoUninitialize();
        }).detach();
    }
    // A newer YDesk was found: asked before anything is downloaded or installed.
    void OfferUpdate() {
        AskFirst(ToolText(L"Install YDesk ", L"安装 YDesk ") + m_updateVersion + ToolText(L"?", L"？"),
            ToolText(L"Its package is downloaded and checked, then YDesk updates in place and restarts by itself. Your layout, pins and settings stay.",
                     L"将下载并校验更新包，然后原地更新 YDesk 并自动重启。布局、固定项和设置都会保留。"),
            ToolText(L"Download and install", L"下载并安装"), [this] { DownloadUpdate(); });
    }
    void DownloadUpdate() {
        if (UpdateBusy() || m_updatePackageUrl.empty()) return;
        // (a test instance downloads and checks only when asked to, YDESK_SETTINGS_FETCH=1; it never installs)
        wchar_t fetch[4]{};
        bool labFetch = SettingsLab() && GetEnvironmentVariableW(L"YDESK_SETTINGS_FETCH", fetch, 4) && fetch[0] == L'1';
        if (!labFetch && !Outward(L"download update")) { m_update = Update::Failed; m_updateError = L"lab"; Render(); return; }
        m_update = Update::Downloading; Render();
        HWND hwnd = m_hwnd;
        std::wstring version = m_updateVersion, packageUrl = m_updatePackageUrl, sumsUrl = m_updateSumsUrl, dir = UpdateFolder();
        std::thread([hwnd, version, packageUrl, sumsUrl, dir] {
            bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            [&] {
                std::wstring sumsFile = dir + L"SHA256SUMS.txt", name = FileOfUrl(packageUrl), package = dir + name;
                if (!DownloadTo(sumsUrl, sumsFile) || !DownloadTo(packageUrl, package)) { PostUpdate(hwnd, {-1, version, L"", L"download"}); return; }
                // The package's line in SHA256SUMS.txt ("<sha256>  <file name>") against the package itself.
                std::string sums = ReadAll(sumsFile, 1 << 20), want, file = Lower(std::string(name.begin(), name.end()));
                for (size_t at = 0; at < sums.size();) {
                    size_t end = sums.find('\n', at); if (end == std::string::npos) end = sums.size();
                    std::string line = Lower(sums.substr(at, end - at));
                    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                    if (line.size() >= file.size() + 66 && line.compare(line.size() - file.size(), file.size(), file) == 0) want = line.substr(line.find_first_not_of("\xef\xbb\xbf"), 64);
                    at = end + 1;
                }
                std::string got = Sha256(package);
                if (want.size() != 64 || got != want) { DeleteFileW(package.c_str()); PostUpdate(hwnd, {-1, version, L"", L"verify"}); return; }
                PostUpdate(hwnd, {2, version, package});
            }();
            if (com) CoUninitialize();
        }).detach();
    }
    void UpdateArrived(UpdateReply const& reply) {
        if (!m_shown) { m_update = Update::Idle; return; }  // (closed meanwhile: nothing goes on, nothing is installed)
        if (!reply.version.empty()) m_updateVersion = reply.version;
        switch (reply.stage) {
        case 0: m_update = Update::Latest; break;
        case 3:
            m_update = Update::Available;
            m_updatePackageUrl = reply.packageUrl; m_updateSumsUrl = reply.sumsUrl;
            Render();
            OfferUpdate();
            return;
        case 2: {
            wchar_t self[MAX_PATH]{}; GetModuleFileNameW(nullptr, self, MAX_PATH);
            std::wstring dir = self; dir.resize(dir.find_last_of(L'\\'));
            std::wstring setup = dir + L"\\ydesk-setup.exe";
            if (!Outward(L"install update")) { m_update = Update::Failed; m_updateError = L"labverified"; break; }
            if (GetFileAttributesW(setup.c_str()) == INVALID_FILE_ATTRIBUTES) { m_update = Update::Failed; m_updateError = L"nosetup"; break; }
            // (YDesk Setup puts the path into PowerShell between single quotes)
            if (reply.package.find(L'\'') != std::wstring::npos) { m_update = Update::Failed; m_updateError = L"path"; break; }
            SetUpdateIni(L"pending", reply.version.c_str());
            SetUpdateIni(L"before", YDeskFingerprint().c_str());
            std::wstring command = L"\"" + setup + L"\" --update --silent --package \"" + reply.package + L"\"";
            STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
            if (!CreateProcessW(setup.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi)) {
                SetUpdateIni(L"pending", nullptr); SetUpdateIni(L"before", nullptr);
                m_update = Update::Failed; m_updateError = L"start"; break;
            }
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            m_update = Update::Installing;
            SetTimer(m_hwnd, kUpdateCloseTimer, 2200, nullptr);  // Settings closes, so Setup can replace it too
            break;
        }
        default: m_update = Update::Failed; m_updateError = reply.error; break;
        }
        Render();
    }
    std::wstring UpdateDetail() const {
        std::wstring v = m_updateVersion.empty() ? L"" : L" " + m_updateVersion;
        switch (m_update) {
        case Update::Checking: return ToolText(L"Looking for a newer YDesk…", L"正在检查新版本…");
        case Update::Latest: return ToolText(L"YDesk is up to date.", L"已是最新版本。");
        case Update::Available: return ToolText(L"YDesk", L"YDesk") + v + ToolText(L" is ready to install.", L" 可以安装。");
        case Update::Downloading: return ToolText(L"Downloading and checking YDesk", L"正在下载并校验 YDesk") + v + L"…";
        case Update::Installing: return ToolText(L"Installing", L"正在安装") + v + ToolText(L". YDesk restarts by itself when it is done.", L"，完成后 YDesk 会自动重启。");
        case Update::Failed:
            if (m_updateError == L"connect") return ToolText(L"Could not reach the update server. Check the connection and try again.", L"无法连接更新服务器，请检查网络后重试。");
            if (m_updateError == L"norelease") return ToolText(L"No release is available yet.", L"暂时没有可用的发布版本。");
            if (m_updateError == L"noasset") return ToolText(L"Version", L"版本") + v + ToolText(L" has no update package yet.", L" 还没有可用的更新包。");
            if (m_updateError == L"nosums") return ToolText(L"Version", L"版本") + v + ToolText(L" has no checksums (SHA256SUMS.txt), so it is not installed automatically.", L" 缺少校验文件（SHA256SUMS.txt），为安全起见不会自动安装。");
            if (m_updateError == L"download") return ToolText(L"Downloading", L"下载") + v + ToolText(L" failed. Try again later.", L" 失败，请稍后重试。");
            if (m_updateError == L"verify") return ToolText(L"The downloaded package did not match its checksum, so nothing was installed.", L"下载的更新包未通过校验，未进行安装。");
            if (m_updateError == L"path") return ToolText(L"The temporary folder's path contains an apostrophe, which YDesk Setup cannot take.", L"临时文件夹路径包含单引号，更新程序无法处理。");
            if (m_updateError == L"nosetup") return ToolText(L"YDesk Setup (ydesk-setup.exe) is missing beside YDesk.", L"YDesk 目录中缺少更新程序（ydesk-setup.exe）。");
            if (m_updateError == L"labverified") return ToolText(L"Downloaded", L"已下载") + v + ToolText(L" and it matched its checksum. A test instance does not install it.", L"并通过校验。测试实例不会安装。");
            if (m_updateError == L"lab") return ToolText(L"Found", L"发现新版本") + v + ToolText(L". A test instance does not download or install it.", L"。测试实例不会下载或安装。");
            return ToolText(L"The update could not start.", L"无法启动更新。");
        default: return ToolText(L"", L"");
        }
    }
    std::wstring UpdateButton() const {
        switch (m_update) {
        case Update::Checking: return ToolText(L"Checking…", L"正在检查…");
        case Update::Available: return ToolText(L"Install ", L"安装 ") + m_updateVersion;
        case Update::Downloading: return ToolText(L"Downloading…", L"正在下载…");
        case Update::Installing: return ToolText(L"Installing…", L"正在安装…");
        default: return ToolText(L"Check for updates", L"检查更新");
        }
    }
    void Note(std::wstring title, std::wstring detail, float height = 88) {
        m_rows.push_back({RowKind::Note, L"", std::move(title), std::move(detail), nullptr, {}, height});
    }
    void BuildProcessMemory() {
        Action(ToolText(L"Refresh process snapshot", L"刷新进程快照"), L"", [this] { m_processSnapshot.reset(); Render(); });
        m_rows.back().id = L"button:" + std::wstring(ToolText(L"Refresh", L"刷新"));
        if (!m_processSnapshot) {
            auto root = std::filesystem::path(SettingsAppPath()).parent_path();
            m_processSnapshot = ReadProcessMemory(root.wstring(), m_model.Value(L"cmdpal.enabled") == L"1");
        }
        auto const& processes = *m_processSnapshot;
        auto mib = [](size_t bytes) { return std::to_wstring((bytes + 512 * 1024) / (1024 * 1024)) + L" MiB"; };
        size_t privateBytes = 0, workingSet = 0;
        size_t count = 0;
        for (auto const& process : processes) {
            if (process.packaged) continue;
            ++count;
            privateBytes += process.privateBytes;
            workingSet += process.workingSet;
        }
        Note(ToolText(L"Ydesk total", L"Ydesk 合计"), std::to_wstring(count) +
            ToolText(L" processes  ·  Private commit ", L" 个进程  ·  私有提交 ") + mib(privateBytes) +
            ToolText(L"  ·  Working set ", L"  ·  工作集 ") + mib(workingSet));
        Header(ToolText(L"Ydesk and bundled tools", L"Ydesk 与内置工具"));
        for (auto const& process : processes) {
            if (process.packaged) continue;
            auto detail = process.measured ? ToolText(L"Private commit ", L"私有提交 ") + mib(process.privateBytes) :
                std::wstring(ToolText(L"Memory unavailable", L"内存无法读取"));
            Note(L"Ydesk  ·  " + process.image + L"  ·  PID " + std::to_wstring(process.pid), std::move(detail));
        }
        for (auto const& process : processes) {
            if (!process.packaged) continue;
            auto detail = process.measured ? ToolText(L"Private commit ", L"私有提交 ") + mib(process.privateBytes) :
                std::wstring(ToolText(L"Memory unavailable", L"内存无法读取"));
            Note(ToolText(L"Command Palette (associated)", L"关联的命令面板") + std::wstring(L"  ·  PID ") + std::to_wstring(process.pid),
                 std::move(detail));
        }
        Note(L"", ToolText(L"Totals use readable counters. Working sets may count shared pages more than once. Find a process by PID in Task Manager.",
            L"合计汇总可读取的数值。工作集可能重复计入共享页面。可在任务管理器按 PID 查找。"));
    }
    void Rows() {
        m_rows.clear();
        switch (m_page) {
        case 0:
            Header(ToolText(L"Interface", L"界面"));
            Setting(L"ui.language", L"Language", L"语言", L"", L"");
            Setting(L"glass.material", L"Material", L"界面材质", L"Switching restarts YDesk and Explorer.", L"切换时会重启 YDesk 和资源管理器。");
            Header(ToolText(L"Startup and takeover", L"启动与接管"));
            Setting(L"start.own", L"YDesk Start menu", L"YDesk 开始菜单", L"", L"");
            Setting(L"desktop.cover", L"Hide Windows taskbar", L"隐藏 Windows 任务栏", L"", L"");
            Header(ToolText(L"Software update", L"软件更新"));
            Action(L"YDesk " + Installed(), UpdateDetail(), [this] { UpdateAction(); });
            m_rows.back().id = L"button:" + UpdateButton();
            break;
        case 1:
            Setting(L"glass.mode", L"Glass tone", L"玻璃明暗", L"", L"");
            Setting(L"text.color", L"Text colour", L"全局字体颜色", L"", L"");
            Setting(L"input.theme", L"Inside the input panels", L"输入面板内容", L"The lists and cards inside Win+V and Win+.", L"Win+V、Win+. 里的输入框、卡片和列表。");
            Setting(L"input.adapt", L"Input panels adapt", L"输入法自动适应", L"Text: the words turn black or white. Glass: the glass dims or lightens.", L"字体：文字自动黑白。材质：玻璃自动明暗。");
            Setting(L"glass.strength", L"Material strength", L"材质强度", L"", L"");
            Setting(L"glass.adaptive", L"Adaptive contrast", L"自适应对比度", L"", L"");
            Setting(L"glass.rainbow", L"Edge color", L"边缘色散", L"", L"");
            Setting(L"skin.quicksettings", L"Quick Settings skin", L"快捷设置材质", L"", L"");
            break;
        case 2:
            Setting(L"desktop.apps_on_desktop", L"Show apps on the Windows desktop", L"在 Windows 桌面显示应用", L"", L"");
            Setting(L"desktop.files_on_desktop", L"Show files and folders on the Windows desktop", L"在 Windows 桌面显示文件和文件夹", L"", L"");
            Setting(L"icons.source", L"Apps and Dock icon source", L"Apps 与 Dock 图标来源", L"", L"");
            Setting(L"apps.icon_plate", L"Apps icon backgrounds", L"Apps 图标底板", L"", L"");
            Setting(L"dock.icon_plate", L"Dock icon backgrounds", L"Dock 图标底板", L"", L"");
            Setting(L"desktop.syncnew", L"Newly installed apps come to the Desktop", L"新安装的应用自动加入桌面", L"", L"");
            Action(ToolText(L"Sync Apps and Desktop now", L"立即同步 Apps 与桌面"), ToolText(L"", L""), [] {
                if (!Outward(L"sync apps")) return;
                if (HWND dock = FindWindowW(kDockWindowClass, nullptr)) PostMessageW(dock, kDockSyncAppsMessage, 0, 0);
            });
            m_rows.back().id = L"button:" + std::wstring(ToolText(L"Sync", L"同步"));
            Setting(L"dock.maximized", L"When an app is maximized", L"应用最大化时", L"", L"");
            Setting(L"dock.middleclose", L"Middle click closes the app", L"中键单击关闭应用", L"", L"");
            Setting(L"dock.middlekill", L"Ctrl + middle click ends the task", L"Ctrl + 中键强制结束任务", L"Ends the process at once, without asking.", L"直接结束进程，不再询问。");
            Setting(L"dock.volumewheel", L"Wheel over the Dock changes volume", L"在 Dock 上滚轮调节音量", L"", L"");
            Action(ToolText(L"Arrange Apps", L"整理 Apps"), ToolText(L"Open Apps to move items, edit collections and change collection size.", L"打开 Apps，移动应用、编辑收纳盒并调整收纳盒大小。"), [this] {
                WhenSettled([this] { Hide(); if (onEditApps) onEditApps(); });
            });
            Header(ToolText(L"How to use Apps", L"Apps 操作说明"));
            Note(ToolText(L"Edit", L"进入编辑"), ToolText(L"Hold an icon, press Ctrl+E, or right-click an empty place. Esc ends it.", L"长按图标、按 Ctrl+E，或右键空白处选“编辑布局”；按 Esc 结束。"));
            Note(ToolText(L"Select several", L"多选"), ToolText(L"While editing, Shift+click apps, then drag one to move them all.", L"编辑时按住 Shift 点击应用，再拖动其中一个，可一起移动。"));
            Note(ToolText(L"Move", L"移动位置"), ToolText(L"Drag apps and collections; the others make room. Hold at the screen edge to turn the page.", L"拖动应用或收纳盒，其它图标会自动让位；停在屏幕边缘可翻页。"));
            Note(ToolText(L"Collections", L"收纳盒"), ToolText(L"Rest an app on another to make one, or on a collection to open it. Drag it outside to leave.", L"把应用停在另一个应用上会新建收纳盒，停在收纳盒上会打开它；拖到盒外会自动回到外面。"));
            Note(ToolText(L"Add and remove", L"加入和移除应用"), ToolText(L"The minus only takes an app off the Desktop tab; nothing is uninstalled or deleted. Add apps brings it back.", L"减号只从“桌面应用”移除，不会卸载，也不会删除文件；用“加入应用”可以加回来。"));
            Note(ToolText(L"Search and keys", L"搜索与键盘"), ToolText(L"Just type, pinyin initials work too. Arrows select, Enter opens, Tab changes the tab, Page Up and Page Down turn pages.", L"直接输入即可搜索，支持拼音首字母；方向键选择，回车打开，Tab 切换标签，PageUp / PageDown 翻页。"));
            Note(ToolText(L"Right click", L"右键"), ToolText(L"An app: its icon and plate. A collection: its material, misty or clear.", L"右键应用可换图标和底板；右键收纳盒可换材质（缥缈、琉璃）。"));
            break;
        case 3:
            Setting(L"statusbar.enabled", L"Show status bar", L"显示状态栏", L"", L"");
            Setting(L"statusbar.reserve", L"Reserve space for status bar", L"为状态栏预留空间", L"", L"");
            Setting(L"statusbar.tray", L"Enable tray integration", L"启用系统托盘", L"", L"");
            Setting(L"winkeys.space", L"Win+Space in YDesk style", L"Win+Space 使用 YDesk 样式", L"", L"");
            Setting(kNativeVoiceGlassId, L"Win+H in YDesk style", L"Win+H 使用 YDesk 样式", L"", L"");
            Action(ToolText(L"Arrange tray icons", L"整理托盘图标"), ToolText(L"Open the tray grid. Right-click icons to pin or unpin, and drag to reorder.", L"打开托盘网格，右键固定或取消固定图标，拖动调整顺序。"), [this] { if (onArrangeTray) onArrangeTray(); });
            Header(ToolText(L"Visible items", L"显示项目"));
            for (auto const& widget : kBarWidgets) Setting(widget.id, widget.en, widget.zh, L"", L"");
            break;
        case 4: BuildTools(); break;
        case 5: BuildProcessMemory(); break;
        default: if (m_page >= 100) BuildModulePage(m_page - 100); else BuildTools(); break;
        }
    }
    std::wstring ModuleStatus(std::wstring const& module) const {
        bool on = module == L"awake" ? m_model.Value(L"awake.mode") != L"passive" : m_model.Value(module + L".enabled") == L"1";
        std::wstring text = on ? ToolText(L"On", L"已启用") : ToolText(L"Off", L"已关闭");
        if (module == L"colorpicker" || module == L"peek" || module == L"cmdpal") text += L" · " + m_model.Value(module + L".hotkey");
        if (module == L"awake" && on) text += L" · " + ValueLabel(L"awake.mode");
        return text;
    }
    // Windows' own "show snap layouts when I drag a window to the top" (HKCU ...\Explorer\Advanced\EnableSnapBar): on unless set to 0.
    // PowerToys FancyZones keeps this option in its own settings.json (and reads it again when the file changes).
    static void PatchFancyZonesRestore(bool on) {
        wchar_t base[MAX_PATH]{}; if (!GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH)) return;
        std::wstring path = std::wstring(base) + L"\\Microsoft\\PowerToys\\FancyZones\\settings.json";
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        LARGE_INTEGER size{}; GetFileSizeEx(file, &size);
        if (size.QuadPart <= 0 || size.QuadPart > 4 * 1024 * 1024) { CloseHandle(file); return; }
        std::string json(static_cast<size_t>(size.QuadPart), '\0'); DWORD got = 0;
        ReadFile(file, json.data(), static_cast<DWORD>(json.size()), &got, nullptr); CloseHandle(file); json.resize(got);
        if (!JsonPatchProperty(json, "fancyzones_restoreSize", on ? "{\"value\":true}" : "{\"value\":false}")) return;
        std::wstring temp = path + L".ydesk.tmp";
        HANDLE out = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (out == INVALID_HANDLE_VALUE) return;
        DWORD put = 0; WriteFile(out, json.data(), static_cast<DWORD>(json.size()), &put, nullptr); CloseHandle(out);
        MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    bool SnapShown() const { return m_snapWant >= 0 ? m_snapWant != 0 : SnapBarOn(); }
    bool Pending() const { return m_model.Dirty() || m_snapWant >= 0; }
    static bool SnapBarOn() {
        DWORD value = 1, size = sizeof(value);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"EnableSnapBar", RRF_RT_REG_DWORD, nullptr, &value, &size);
        return value != 0;
    }
    static void SetSnapBar(bool on) {
        DWORD value = on ? 1 : 0;
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"EnableSnapBar", REG_DWORD, &value, sizeof(value));
        SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"WindowsSettings"), SMTO_ABORTIFHUNG, 1000, nullptr);
    }
    // The tool a page belongs to (its id), for the usage text.
    static wchar_t const* ToolOfPage(int page) {
        if (page == 100) return L"awake";
        if (page == 101) return L"colorpicker";
        if (page >= 102 && page < 102 + static_cast<int>(std::size(kCatalog))) return kCatalog[page - 102].id;
        if (page >= 200 && page < 200 + static_cast<int>(std::size(kPackages))) return kPackages[page - 200].id;
        switch (page) { case 400: return L"peek"; case 500: return L"classicmenu"; case 510: return L"windowarrange"; case 520: return L"folderpicker"; case 530: return L"resredirect"; case 540: return L"filesizes"; }
        return L"";
    }
    // Every tool's own page.
    static std::vector<int> ToolPages() {
        std::vector<int> pages{100, 101};
        for (size_t i = 0; i < std::size(kCatalog); ++i) pages.push_back(102 + static_cast<int>(i));
        for (size_t i = 0; i < std::size(kPackages); ++i) pages.push_back(200 + static_cast<int>(i));
        for (int page : {400, 500, 510, 520, 530, 540}) pages.push_back(page);
        return pages;
    }
    void ModuleBack() {}  // (the way back is drawn in the header of a tool page)
    void ResetModule(std::wstring const& prefix) {
        Action(ToolText(L"Restore defaults", L"恢复默认设置"), ToolText(L"", L""), [this, prefix] {
            if (prefix == L"classicmenu." && onClassicMenuRestart) { SetValue(L"classicmenu.enabled", L"0"); return; }
            AskFirst(ToolText(L"Restore defaults?", L"要恢复默认设置吗？"),
                ToolText(L"This tool's options, its switch and shortcuts included, go back to how they were first, at once.",
                         L"此工具的选项（包括开关和快捷键）会立即恢复为初始设置。"),
                ToolText(L"Restore", L"恢复"), [this, prefix] {
                    for (auto const& s : kYDeskSettings) if (std::wstring(s.id).rfind(prefix, 0) == 0) m_model.Set(s.id, s.fallback);
                    Commit();
                });
        }, 76);
        m_rows.back().id = L"button:" + std::wstring(ToolText(L"Reset", L"重置"));
    }
    void ExcludedApps(std::wstring tool, std::wstring toolName, bool modifier = false) {
        bool drag = tool == L"grabandmove";
        std::wstring label = modifier ? ToolText(L"Exclude modifier handling", L"修饰键排除应用") :
                             drag ? ToolText(L"Excluded windows", L"排除窗口") :
                                        ToolText(L"Excluded apps", L"排除应用");
        auto detail = modifier ? ToolText(L"Let these foreground apps receive the modifier key normally.", L"这些应用在前台时，修饰键照常传给应用。") :
                      drag ? ToolText(L"Keep Grab And Move from moving or resizing these apps' windows.", L"抓取并移动不会调整这些应用的窗口位置或大小。") :
                             ToolText(L"Choose where this tool stays inactive.", L"指定此工具不生效的应用。");
        Action(label, detail,
            [this, tool = std::move(tool), title = std::move(toolName) + L" · " + label] {
                ToolAppExclusionsDialog::Entries original;
                if (SettingsLab()) original = m_labAppExclusions[tool];
                else if (!app_exclusions::Read(tool, original)) {
                    MessageBoxW(m_hwnd, ToolText(L"Could not load the excluded apps list.", L"无法读取排除应用列表。"),
                                L"YDesk", MB_OK | MB_ICONERROR);
                    return;
                }
                ToolAppExclusionsDialog::Show(m_hwnd, m_instance, title, original, [this, &tool, &original](auto const& entries) -> std::wstring {
                    if (SettingsLab()) { m_labAppExclusions[tool] = entries; return {}; }
                    ToolAppExclusionsDialog::Entries current;
                    if (!app_exclusions::Read(tool, current)) {
                        return ToolText(L"Could not load the excluded apps list. Try again.", L"无法读取排除应用列表，请重试。");
                    }
                    if (current != original) {
                        return ToolText(L"This list changed elsewhere. Reopen it to edit the new list.", L"列表已在别处更改，请重新打开编辑。");
                    }
                    if (!app_exclusions::Save(tool, entries, &original)) {
                        return ToolText(L"Could not save the excluded apps list.", L"无法保存排除应用列表。");
                    }
                    return {};
                });
            });
        m_rows.back().id = L"button:" + std::wstring(ToolText(L"Edit", L"编辑"));
        m_rows.back().keys = L"excluded apps exclusions 排除应用 应用排除";
    }
    void BuildCatalogPage(CatalogModule const& c) {
        ModuleBack();
        Note(ToolText(c.en, c.zh), ToolText(c.noteEn, c.noteZh), 96);
        Setting((std::wstring(c.id) + L".enabled").c_str(), c.en, c.zh, L"", L"");
        for (auto const& s : c.slots) if (s.slot) {
            m_rows.push_back({RowKind::Setting, std::wstring(c.id) + L".hotkey." + s.slot, ToolText(s.en, s.zh), L""});
        }
        if (!wcscmp(c.id, L"fancyzones"))
            Setting(L"fancyzones.restoresize", L"Restore the original size", L"脱离分区时恢复原大小", L"", L"");
        std::wstring_view id(c.id);
        if (id == L"quickaccent" || id == L"grabandmove" || id == L"findmymouse" || id == L"fancyzones" || id == L"alwaysontop")
            ExcludedApps(c.id, ToolText(c.en, c.zh));
        if (id == L"grabandmove") ExcludedApps(L"grabandmove.modifier", ToolText(c.en, c.zh), true);
        if (*c.openEvent) {
            std::wstring eventName = c.openEvent;
            Action(ToolText(L"Open ", L"打开") + std::wstring(ToolText(c.en, c.zh)), ToolText(L"", L""), [eventName] {
                if (!Outward(L"open tool")) return;
                RaiseNewPowerToysWindow();
                HANDLE h = OpenEventW(EVENT_MODIFY_STATE, FALSE, eventName.c_str());
                if (h) { SetEvent(h); CloseHandle(h); }
            }, 76);
            m_rows.back().id = L"button:" + std::wstring(ToolText(L"Open", L"打开"));
        }
        ResetModule(std::wstring(c.id) + L".");
    }
    void BuildPackagePage(int i) {
        wchar_t const* en[] = {L"File Locksmith", L"Image Resizer", L"PowerRename", L"New+", L"Command Palette"}; wchar_t const* zh[] = {L"文件锁定小工具", L"图像大小调整器", L"PowerRename 批量重命名", L"新建+", L"命令面板"};
        ModuleBack();
        if (i == 4) {
            Note(ToolText(en[i], zh[i]), ToolText(L"", L""), 120);
            Setting(L"cmdpal.enabled", en[i], zh[i], L"Installs or removes the Command Palette package.", L"安装或移除命令面板包。");
            Setting(L"cmdpal.hotkey", L"Activation shortcut", L"激活快捷键", L"", L"");
            Setting(L"cmdpal.autostart", L"Start with YDesk", L"随 YDesk 启动",
                    L"Preload the panel for a faster first opening. Turn this off to save memory until first use.",
                    L"预加载后首次打开更快。关闭此选项可在首次使用前节省内存。");
            ResetModule(L"cmdpal.");
            return;
        }
        Note(ToolText(en[i], zh[i]), ToolText(L"An Explorer right-click tool. Switching it on registers its signed package for your account (no admin rights); switching it off removes it. Restarting YDesk leaves it as it is. Changes are logged in package-journal.jsonl.", L"资源管理器右键菜单工具。启用时为当前账户注册其已签名的包（无需管理员权限），关闭时移除。重启 YDesk 不会改变其状态。变更记录在 package-journal.jsonl。"), 130);
        Setting((std::wstring(kPackages[i].id) + L".enabled").c_str(), en[i], zh[i], L"", L"");
        ResetModule(std::wstring(kPackages[i].id) + L".");
    }
    void BuildModulePage(int module) {
        if (module >= 440) {
            ModuleBack();
            Note(ToolText(L"Folder sizes in Explorer", L"资源管理器文件夹大小"), ToolText(L"Shows each folder's size in the Size column of the Details view.", L"在详细信息视图的“大小”列显示文件夹大小。"), 240);
            Setting(L"filesizes.enabled", L"Folder sizes in Explorer", L"资源管理器文件夹大小", L"", L"");
            ResetModule(L"filesizes.");
            return;
        }
        if (module >= 430) {
            ModuleBack();
            Note(ToolText(L"Resource redirect", L"资源重定向"), ToolText(L"Icons and other resources that Explorer loads from system files (for example imageres.dll) come from an alternative file in a theme folder instead, without changing system files. It runs inside Explorer through YDesk's shell adapter. Set the theme folder in %LOCALAPPDATA%\\YDesk\\inject\\resource-redirect.ini ([theme] path=...); the folder holds a theme.ini with [redirections] lines such as %SystemRoot%\\System32\\imageres.dll=imageres.dll. With no theme nothing is changed. Switching it off unloads it.", L"资源重定向：资源管理器从系统文件（例如 imageres.dll）加载的图标等资源，改为从主题文件夹中的替代文件加载，不修改系统文件。该功能通过 YDesk 的外壳适配器在资源管理器内运行。主题文件夹在 %LOCALAPPDATA%\\YDesk\\inject\\resource-redirect.ini 中设置（[theme] path=...）；文件夹内的 theme.ini 用 [redirections] 列出如 %SystemRoot%\\System32\\imageres.dll=imageres.dll 的规则。没有主题时不会改变任何内容。关闭后立即卸载。"), 220);
            Setting(L"resredirect.enabled", L"Resource redirect", L"资源重定向", L"", L"");
            ResetModule(L"resredirect.");
            return;
        }
        if (module >= 420) {
            ModuleBack();
            Note(ToolText(L"Modern folder picker", L"现代文件夹选择器"),
                 ToolText(L"Replaces the older folder tree with the modern picker in supported apps.", L"让仍使用旧版树形文件夹对话框的应用打开现代选择器。"));
            Setting(L"folderpicker.enabled", L"Modern folder picker", L"现代文件夹选择器",
                L"", L"");
            ExcludedApps(L"folderpicker", ToolText(L"Modern folder picker", L"现代文件夹选择器"));
            ResetModule(L"folderpicker.");
            Header(ToolText(L"Where it applies", L"适用范围"));
            Note(ToolText(L"Supported apps", L"支持的应用"), ToolText(L"Runs in standard apps for your account. Elevated apps, system processes, games and anti-cheat are excluded.",
                 L"适用于当前账户下运行的普通应用。管理员权限应用、系统进程、游戏及反作弊程序不受影响。"));
            return;
        }
        if (module >= 410) {
            ModuleBack();
            Note(ToolText(L"Window arrangement", L"窗口排列"), ToolText(L"A window let go while moving glides on a little and is caught by the screen's edges.", L"松手后窗口滑行一小段，并被屏幕边缘吸住。"), 150);
            Setting(L"windowarrange.enabled", L"Window arrangement", L"窗口排列", L"", L"");
            Setting(L"windowarrange.snap", L"Snap to edges", L"吸附边缘", L"Hold Alt while dragging to move freely.", L"拖动中按住 Alt 可自由移动。");
            Setting(L"windowarrange.center", L"Snap to the screen centre", L"吸附屏幕正中间", L"", L"");
            Setting(L"windowarrange.slide", L"Sliding animation", L"滑行动画", L"", L"");
            Setting(L"windowarrange.slowdown", L"Glide after release", L"松手滑行距离", L"", L"");
            Setting(L"windowarrange.grab", L"Also for Grab And Move", L"同样用于抓取并移动", L"Needs Grab And Move switched on.", L"需要先打开“抓取并移动”。");
            bool snapOn = SnapShown();
            Action(ToolText(L"Windows layouts bar when dragging to the top", L"拖到屏幕顶部时的 Windows 布局条"), snapOn ?
                ToolText(L"On: dragging a window to the top of the screen opens Windows' snap layouts. Turning it off takes effect once YDesk and Explorer restart together.", L"已开启：把窗口拖到屏幕顶部会出现 Windows 的贴靠布局。关闭后，一起重启 YDesk 和资源管理器即可生效。") :
                ToolText(L"Off: nothing appears when you drag a window to the top (takes effect once YDesk and Explorer restart).", L"已关闭：把窗口拖到顶部不会再出现布局条（一起重启 YDesk 和资源管理器后生效）。"),
                [this] { bool want = !SnapShown(); m_snapWant = want == SnapBarOn() ? -1 : (want ? 1 : 0); Commit(); }, 92);
            m_rows.back().id = L"button:" + std::wstring(snapOn ? ToolText(L"Turn off", L"关闭") : ToolText(L"Turn on", L"开启"));
            ResetModule(L"windowarrange.");
            return;
        }
        if (module >= 400) {
            ModuleBack();
            Note(ToolText(L"Classic context menu", L"经典右键菜单"),
                ToolText(L"Shows the full classic menu at once, without Show more options. Changing the setting takes effect after Explorer restarts.",
                         L"直接显示完整的经典右键菜单。更改此设置后，重启资源管理器即可生效。"), 150);
            Setting(L"classicmenu.enabled", L"Classic context menu", L"经典右键菜单", L"Use the classic menu for files, folders, and the desktop.", L"对文件、文件夹和桌面使用经典右键菜单。");
            if (onClassicMenuRestart) {
                if (m_classicMenuProcess) {
                    Note(ToolText(L"Applying context menu setting…", L"正在应用右键菜单设置…"),
                         ToolText(L"Explorer will restart once the setting is applied.", L"设置应用后将重启资源管理器。"));
                } else {
                    std::wstring detail;
                    if (m_classicMenuResult == ERROR_SUCCESS) detail = ToolText(L"Explorer restarted with the saved setting.", L"资源管理器已重启并应用保存的设置。");
                    else if (m_classicMenuResult == ERROR_RETRY || m_classicMenuResult == ERROR_CANCELLED) detail = ToolText(L"Saved setting could not be confirmed. Explorer restart was skipped.", L"无法确认已应用保存的设置，资源管理器尚未重启。");
                    else if (m_classicMenuResult) detail = ToolText(L"Setting saved. Explorer could not be restarted successfully.", L"设置已保存，资源管理器未能成功重启。");
                    Action(ToolText(L"Restart Explorer", L"重启资源管理器"), detail, [this] {
                        AskFirst(ToolText(L"Restart Explorer now?", L"现在重启资源管理器吗？"), ClassicMenuRestartNotice(),
                            ToolText(L"Restart Explorer", L"重启资源管理器"), [this] { StartClassicMenuRestart(); });
                    });
                    m_rows.back().id = L"button:" + std::wstring(ToolText(L"Restart", L"重启"));
                }
            }
            ResetModule(L"classicmenu.");
            return;
        }
        if (module >= 300) {
            ModuleBack();
            Note(L"Peek", ToolText(L"The original PowerToys Peek: select a file in Explorer and press the shortcut for a quick preview. YDesk starts it on the shortcut and releases it when idle. A bare Space key is not offered, because it would take Space away from every app.", L"原版 PowerToys 预览（Peek）：在资源管理器中选中文件后按快捷键即可快速预览。由 YDesk 在快捷键触发时启动，空闲后释放。不提供单独的空格键，因为这会让所有应用失去空格键。"), 130);
            Setting(L"peek.enabled", L"Enable Peek", L"启用预览", L"Nothing runs until the shortcut is pressed.", L"按下快捷键前不运行任何进程。");
            Setting(L"peek.space", L"Activate with Space in Explorer", L"在资源管理器中按空格预览", L"Like the original: only when File Explorer or the desktop is in front and no text box has focus. Space is untouched everywhere else.", L"与原版一致：仅当资源管理器或桌面在前台且没有文本框获得焦点时有效，其他场景空格键不受影响。");
            Setting(L"peek.hotkey", L"Activation shortcut", L"激活快捷键", L"", L"");
            ResetModule(L"peek.");
            return;
        }
        // Pages 200.. are the packages (module 100..); a page past the catalog shows Awake rather than reading beyond it.
        if (module >= 100 && module < 100 + static_cast<int>(std::size(kPackages))) { BuildPackagePage(module - 100); return; }
        if (module >= 2 && module < 2 + static_cast<int>(std::size(kCatalog))) { BuildCatalogPage(kCatalog[module - 2]); return; }
        if (module >= 2) module = 0;
        ModuleBack();
        if (module == 0) {
            Note(ToolText(L"Awake", L"保持唤醒"), ToolText(L"Keep the PC awake. Passive holds nothing; Indefinite, Timed and Until time keep the system awake and release it when finished or switched off. While the screen is locked the display is not held.", L"保持电脑唤醒。被动模式不占用任何资源；长期、限时、直到指定时间会阻止系统睡眠，结束或关闭后释放。屏幕锁定时不保持显示器常亮。"), 110);
            Setting(L"awake.mode", L"Mode", L"模式", L"Passive, Indefinite, Timed or Until time.", L"被动、长期、限时或直到指定时间。");
            Setting(L"awake.display", L"Keep screen on", L"保持屏幕常亮", L"Also keep the display on while active.", L"唤醒期间同时保持屏幕常亮。");
            Setting(L"awake.minutes", L"Timed duration", L"限时时长", L"Minutes for Timed mode (15, 30, 60, 120, 240, 480).", L"限时模式分钟数（15、30、60、120、240、480）。");
            Setting(L"awake.until", L"Keep awake until", L"保持唤醒直到", L"For Until time mode. The arrows move the deadline by one hour.", L"用于“直到指定时间”模式，箭头每次调整一小时。");
            ResetModule(L"awake.");
        } else {
            Note(ToolText(L"Color Picker", L"取色器"), ToolText(L"The original PowerToys Color Picker, started by YDesk on its shortcut and released when idle. Pick a color anywhere on screen; the editor holds the history and formats.", L"原版 PowerToys 取色器，由 YDesk 在快捷键触发时启动，空闲后释放。可在屏幕任意位置取色，编辑器提供历史记录和格式。"), 110);
            Header(ToolText(L"Activation", L"激活"));
            Setting(L"colorpicker.enabled", L"Enable Color Picker", L"启用取色器", L"Nothing runs until the shortcut is pressed.", L"按下快捷键前不运行任何进程。");
            Setting(L"colorpicker.hotkey", L"Activation shortcut", L"激活快捷键", L"", L"");
            Setting(L"colorpicker.activation", L"Activation behavior", L"激活行为", L"Open the picker directly, or open the editor first.", L"直接打开取色器，或先打开编辑器。");
            Header(ToolText(L"Mouse buttons while picking", L"取色时的鼠标按键"));
            Setting(L"colorpicker.primary", L"Primary click", L"主要按钮单击", L"What a left click does while picking.", L"取色时左键单击的行为。");
            Setting(L"colorpicker.middle", L"Middle click", L"鼠标中键单击", L"What a middle click does while picking.", L"取色时中键单击的行为。");
            Setting(L"colorpicker.secondary", L"Secondary click", L"辅助按钮单击", L"What a right click does while picking.", L"取色时右键单击的行为。");
            Header(ToolText(L"Format and display", L"格式与显示"));
            Setting(L"colorpicker.format", L"Copied color format", L"复制的颜色格式", L"Format copied to the clipboard.", L"复制到剪贴板的格式。");
            Setting(L"colorpicker.history", L"History size", L"历史记录数量", L"1–100 colors.", L"1–100 种颜色。");
            Setting(L"colorpicker.changecursor", L"Change cursor when picking", L"取色时更改光标", L"Shows a crosshair cursor while picking.", L"取色时显示十字光标。");
            Setting(L"colorpicker.showname", L"Show color name", L"显示颜色名称", L"Shows the nearest named color.", L"显示最接近的颜色名称。");
            ResetModule(L"colorpicker.");
        }
    }
    // The tools, as tiles in groups by what they are for.
    static int ToolFamily(std::wstring const& id) {
        static constexpr std::pair<wchar_t const*, int> families[] = {
            {L"fancyzones", 0}, {L"alwaysontop", 0}, {L"cropandlock", 0}, {L"grabandmove", 0}, {L"windowarrange", 0},
            {L"findmymouse", 1}, {L"mousehighlighter", 1}, {L"quickaccent", 1},
            {L"awake", 2}, {L"colorpicker", 2}, {L"peek", 2}, {L"textextractor", 2}, {L"advancedpaste", 2}, {L"shortcutguide", 2}, {L"measure", 2}, {L"cmdpal", 2},
            {L"fileexplorer", 3}, {L"filelocksmith", 3}, {L"imageresizer", 3}, {L"powerrename", 3}, {L"newplus", 3}, {L"classicmenu", 3}, {L"folderpicker", 3}, {L"filesizes", 3},
            {L"envvars", 4}, {L"registrypreview", 4}, {L"resredirect", 4},
            {L"toolkit", 5}, {L"browser.tabwheel", 5}, {L"browser.tabmiddleclose", 5},
        };
        for (auto const& [name, family] : families) if (id == name) return family;
        return 4;
    }
    void BuildTools() {
        struct Entry { std::wstring id, title, keys; int page; };
        std::vector<Entry> families[5];
        auto add = [&](std::wstring const& id, wchar_t const* en, wchar_t const* zh, int page) {
            families[std::min(ToolFamily(id), 4)].push_back({id, ToolText(en, zh), std::wstring(en) + L" " + zh, page});
        };
        add(L"awake", L"Awake", L"保持唤醒", 100);
        add(L"colorpicker", L"Color Picker", L"取色器", 101);
        add(L"peek", L"Peek", L"Peek 预览", 400);
        for (size_t i = 0; i < std::size(kCatalog); ++i) add(kCatalog[i].id, kCatalog[i].en, kCatalog[i].zh, 102 + static_cast<int>(i));
        {
            wchar_t const* en[] = {L"File Locksmith", L"Image Resizer", L"PowerRename", L"New+", L"Command Palette"}; wchar_t const* zh[] = {L"文件锁定小工具", L"图像大小调整器", L"PowerRename 批量重命名", L"新建+", L"命令面板"};
            for (size_t i = 0; i < std::size(kPackages) && i < std::size(en); ++i) add(kPackages[i].id, en[i], zh[i], 200 + static_cast<int>(i));
        }
        add(L"windowarrange", L"Window arrangement", L"窗口排列", 510);
        add(L"classicmenu", L"Classic context menu", L"经典右键菜单", 500);
        add(L"folderpicker", L"Modern folder picker", L"现代文件夹选择器", 520);
        add(L"filesizes", L"Folder sizes in Explorer", L"资源管理器文件夹大小", 540);
        add(L"resredirect", L"Resource redirect", L"资源重定向", 530);
        static wchar_t const* const names[5][2] = {{L"Windows & layout", L"窗口和布局"}, {L"Input & output", L"输入和输出"},
            {L"System tools", L"系统工具"}, {L"File management", L"文件管理"}, {L"Advanced", L"高级"}};
        for (int f = 0; f < 5; ++f) {
            if (families[f].empty()) continue;
            Header(ToolText(names[f][0], names[f][1]));
            for (auto& e : families[f]) Module(e.id, std::move(e.title), e.page, std::move(e.keys));
        }
        Header(ToolText(L"Control", L"总控"));
        Action(L"YDesk Toolkit", ToolText(L"The safety panel that works even if YDesk's own UI is stuck: settings, loaded modules, safe mode, exit. Hotkey Ctrl+Win+Y.", L"即使 YDesk 界面卡住也能用的安全面板：设置、已加载模块、安全模式、退出。快捷键 Ctrl+Win+Y。"), [] { if (Outward(L"toolkit")) LaunchToolkit(); }, 88);
        m_rows.back().id = L"button:" + std::wstring(ToolText(L"Open", L"打开"));
        Action(ToolText(L"Ydesk processes and memory", L"Ydesk 进程与内存"),
            ToolText(L"See the combined memory of Ydesk and its bundled tools, with PIDs for Task Manager.",
                     L"查看 Ydesk 和内置工具的内存合计，以及任务管理器可用的 PID。"), [this] { Go(5); });
        m_rows.back().id = L"button:" + std::wstring(ToolText(L"Open", L"打开"));
        Setting(L"browser.tabwheel", L"Scroll to switch browser tabs", L"滚轮切换浏览器标签页",
            L"Scroll over the tab strip in a supported browser.", L"在受支持浏览器的标签栏上滚动。");
        Setting(L"browser.tabmiddleclose", L"Middle-click closes browser tabs", L"中键关闭浏览器标签页",
            L"Allow the browser to close a tab when you middle-click it.", L"允许浏览器在标签上按中键关闭对应的标签页。");
    }
    // The rows of another pane, without disturbing this one (for the search).
    std::vector<Row> RowsOf(int page) {
        auto rows = std::move(m_rows);
        int was = m_page; bool restart = m_restartPending, explorer = m_explorerPending;
        m_rows.clear();
        m_page = page;
        Rows();
        auto out = std::move(m_rows);
        m_rows = std::move(rows);
        m_page = was; m_restartPending = restart; m_explorerPending = explorer;
        return out;
    }
    static std::wstring Folded(std::wstring text) {
        if (!text.empty()) CharLowerBuffW(text.data(), static_cast<DWORD>(text.size()));
        return text;
    }
    // The search: every setting, action and tool whose words hold what was typed, under the pane it belongs to. A
    // pane's or a tool's own name brings all of its settings.
    void ComposeSearch() {
        std::wstring q = Folded(m_search);
        while (!q.empty() && q.back() == L' ') q.pop_back();
        while (!q.empty() && q.front() == L' ') q.erase(q.begin());
        m_rows.clear();
        m_found = 0;
        if (q.empty()) return;
        auto has = [&](std::wstring const& text) { return Folded(text).find(q) != std::wstring::npos; };
        auto section = [&](std::wstring const& crumb, std::vector<Row>& rows, bool all) {
            std::vector<Row> found;
            for (auto& r : rows) {
                if (r.kind != RowKind::Setting && r.kind != RowKind::Action && r.kind != RowKind::Module) continue;
                // (a tool's tile is found by its name, not by its state: "off" would bring every tool that is off)
                if (all || has(r.title) || (r.kind != RowKind::Module && has(r.detail)) || has(r.keys)) found.push_back(std::move(r));
            }
            if (found.empty()) return;
            Header(crumb);
            m_found += static_cast<int>(found.size());
            for (auto& r : found) m_rows.push_back(std::move(r));
        };
        for (int page = 0; page < 5; ++page) {
            auto rows = RowsOf(page);
            section(PageName(page), rows, page < 4 && has(PageName(page)));
        }
        for (int page : ToolPages()) {
            auto rows = RowsOf(page);
            std::wstring name = !rows.empty() && rows.front().kind == RowKind::Note ? rows.front().title : L"";
            section(std::wstring(PageName(4)) + L"  ›  " + name, rows, !name.empty() && has(name));
        }
        if (!m_found)
            Note(ToolText(L"No results", L"没有找到结果"), ToolText(L"Try other words, such as Dock, glass or shortcut.", L"试试其他关键词，例如 Dock、玻璃 或 快捷键。"));
    }
    static bool IsShortcut(std::wstring const& id) { return id.find(L".hotkey") != std::wstring::npos; }
    static std::wstring ShortcutDefault(std::wstring const& id) {
        if (auto slot = id.find(L".hotkey."); slot != std::wstring::npos) {
            auto const* module = FindCatalog(id.substr(0, slot));
            return module ? CatalogShortcutDefault(*module, id.substr(slot + 8)) : std::wstring{};
        }
        auto const* setting = FindYDeskSetting(id);
        return setting ? setting->fallback : L"";
    }
    static std::wstring ShortcutLabel(std::wstring const& value) {
        auto chord = ParseChordText(value);
        if (!chord.Valid()) return ToolText(L"Unassigned", L"未分配");
        std::wstring text = FormatChord(chord), label;
        for (wchar_t ch : text) {
            if (ch == L'+') label += L" + ";
            else label += ch;
        }
        if (chord.key == VK_OEM_2) label.replace(label.rfind(L"VK191"), 5, L"/");
        return label;
    }
    std::wstring ValueLabel(std::wstring const& id) const {
        return ValueLabel(id, m_model.Value(id));
    }
    std::wstring ValueLabel(std::wstring const& id, std::wstring const& value) const {
        if (id == L"text.color") return value == L"black" ? ToolText(L"Black", L"黑色") : ToolText(L"White", L"白色");
        if (id == L"input.theme") return value == L"dark" ? ToolText(L"Dark", L"深色") : ToolText(L"Light", L"浅色");
        if (id == L"input.adapt") return value == L"text" ? ToolText(L"Text", L"字体") : ToolText(L"Glass", L"材质");
        if (id == L"glass.material") return value == L"jelly_volumetric" ? ToolText(L"Jelly glass · Volumetric", L"果冻玻璃 · 氤氲") :
                                           value == L"frosted" ? ToolText(L"Jelly glass · Frosted", L"果冻玻璃 · 朦胧") :
                                           value == L"optical_liquid" ? ToolText(L"Optical glass · Crystal", L"光学玻璃 · 晶莹") :
                                           value == L"optical_bright" ? ToolText(L"Optical glass · Brilliant", L"光学玻璃 · 剔透") :
                                           value == L"optical_soft" ? ToolText(L"Optical glass · Soft", L"光学玻璃 · 柔雾") :
                                           ToolText(L"Jelly glass · Clear", L"果冻玻璃 · 澄澈");
        if (id == L"glass.mode") return value == L"1" ? ToolText(L"Light", L"浅色") : value == L"2" ? ToolText(L"Dark", L"深色") : ToolText(L"Automatic", L"自动");
        if (id == L"ui.language") return value == L"zh-CN" ? L"简体中文" : L"English";
        if (IsShortcut(id)) return ShortcutLabel(value.empty() ? ShortcutDefault(id) : value);
        if (id == L"awake.mode") return value == L"indefinite" ? ToolText(L"Indefinite", L"长期") : value == L"timed" ? ToolText(L"Timed", L"限时") : value == L"expirable" ? ToolText(L"Until time", L"直到指定时间") : ToolText(L"Passive", L"被动");
        if (id == L"colorpicker.activation") return value == L"editor" ? ToolText(L"Open editor", L"打开编辑器") : ToolText(L"Open Color Picker", L"打开取色器");
        if (id == L"colorpicker.primary" || id == L"colorpicker.middle" || id == L"colorpicker.secondary") return value == L"copy" ? ToolText(L"Copy and close", L"复制并关闭") : value == L"close" ? ToolText(L"Close without copying", L"不复制直接关闭") : ToolText(L"Copy and open editor", L"复制并打开编辑器");
        if (id == L"colorpicker.format") return value;
        if (id == L"colorpicker.history") return value;
        if (id == L"awake.until") return value.empty() ? ToolText(L"Not set", L"未设置") : std::wstring(value).replace(10, 1, L" ");
        if (id == L"awake.minutes") return value + ToolText(L" min", L" 分钟");
        if (id == L"windowarrange.slowdown") return value == L"40" ? ToolText(L"Very short", L"很短") : value == L"28" ? ToolText(L"Short", L"短") : value == L"14" ? ToolText(L"Long", L"长") : value == L"9" ? ToolText(L"Very long", L"很长") : ToolText(L"Medium", L"中");
        if (id == L"dock.maximized") return value == L"keep" ? ToolText(L"Keep size", L"保持大小") : ToolText(L"Compact", L"紧凑");
        if (id == L"icons.source") return value == L"shell" ? ToolText(L"Windows", L"Windows") : ToolText(L"Best available", L"最高清");
        if (id == L"apps.icon_plate" || id == L"dock.icon_plate") {
            if (value == L"none") return ToolText(L"Original", L"原样");
            if (value == L"light") return ToolText(L"Light", L"浅色");
            if (value == L"dark") return ToolText(L"Dark", L"深色");
            return ToolText(L"Automatic", L"自动");
        }
        if (id == L"glass.strength" || id == L"glass.rainbow") return value + L" %";
        return value == L"0" ? ToolText(L"Off", L"关") : ToolText(L"On", L"开");
    }
    // A plain on/off setting (drawn as a switch); everything else keeps its labelled value.
    bool IsToggle(std::wstring const& id) const {
        auto label = ValueLabel(id);
        return label == ToolText(L"Off", L"关") || label == ToolText(L"On", L"开");
    }
    static std::vector<std::wstring> Choices(std::wstring const& id) {
        if (id == L"glass.mode") return {L"0", L"1", L"2"};
        if (id == L"text.color") return {L"white", L"black"};
        if (id == L"input.theme") return {L"light", L"dark"};
        if (id == L"input.adapt") return {L"text", L"glass"};
        if (id == L"glass.material") return {L"jelly_clear", L"jelly_volumetric", L"frosted", L"optical_liquid", L"optical_bright", L"optical_soft"};
        if (id == L"ui.language") return {L"en-US", L"zh-CN"};
        if (id == L"awake.mode") return {L"passive", L"indefinite", L"timed", L"expirable"};
        if (id == L"colorpicker.activation") return {L"picker", L"editor"};
        if (id == L"colorpicker.primary" || id == L"colorpicker.middle" || id == L"colorpicker.secondary")
            return {L"editor", L"copy", L"close"};
        if (id == L"colorpicker.format") return ColorFormats();
        if (id == L"windowarrange.slowdown") return {L"40", L"28", L"20", L"14", L"9"};
        if (id == L"awake.minutes") return {L"15", L"30", L"60", L"120", L"240", L"480"};
        if (id == L"dock.maximized") return {L"shrink", L"keep"};
        if (id == L"icons.source") return {L"auto", L"shell"};
        if (id == L"apps.icon_plate" || id == L"dock.icon_plate") return {L"auto", L"none", L"light", L"dark"};
        return {};
    }
    static Range SliderRange(std::wstring const& id) {
        if (id == L"glass.strength") return {0, 200, 5};
        if (id == L"glass.rainbow") return {0, 300, 5};
        if (id == L"colorpicker.history") return {1, 100, 1};
        return {};
    }
    // A longer list of choices opens as a popover of the same glass inside the window, under (or over) its button.
    // (The separate GlassMenu popup drew nothing in this process, in the earlier Settings as well.)
    void OpenChoices(std::wstring const& id, D2D1_RECT_F anchor) {
        m_popover = id;
        m_popoverAnchor = anchor;
        m_popoverShown = false;
        m_focus = -1;
        Render();
    }
    void ClosePopover() { m_popover.clear(); m_focus = -1; Render(); }
    void DrawPopover() {
        m_hits.clear();  // pointer and keyboard stay on the list until it closes
        auto const& c = m_gpu.Compositor();
        Canvas cv{m_over.back, m_over.front, Layer::Over};
        m_popoverFocus = -1;
        auto values = Choices(m_popover);
        auto current = m_model.Value(m_popover);
        float rowH = 34, w = m_popoverAnchor.right - m_popoverAnchor.left;
        for (auto const& v : values) w = std::max(w, Measure(ValueLabel(m_popover, v), 400, 12.5f).width + 62);
        rowH = std::min(rowH, std::max(24.0f, (m_height - 36) / std::max<size_t>(1, values.size())));  // (a long list on a short window)
        float h = values.size() * rowH + 12;
        float x = std::max(ContentX(), std::min(m_popoverAnchor.right - w, m_width - 16 - w));
        float y = m_popoverAnchor.bottom + 6;
        if (y + h > m_height - 12) y = std::max(12.0f, m_popoverAnchor.top - 6 - h);  // no room below: over the button
        auto box = c.CreateContainerVisual(), ink = c.CreateContainerVisual();
        cv.back.Children().InsertAtTop(box); cv.front.Children().InsertAtTop(ink);
        OverlayGlass(box, x, y, w, h, 16);
        for (size_t i = 0; i < values.size(); ++i) {
            float ry = y + 6 + i * rowH;
            bool on = values[i] == current;
            if (on) Icon(ink, L"\xE73E", 11, x + 10, ry, 22, rowH, 0.95f);
            Text(ink, ValueLabel(m_popover, values[i]), x + 38, ry + (rowH - 20) / 2, w - 48, 22, 12.5f, 1, on);
            auto& hit = AddHit(cv, x + 5, ry, w - 10, rowH, [this, value = values[i]](int) {
                auto id = m_popover; m_popover.clear(); m_focus = -1;
                SetValue(id, value);
            }, 10);
            hit.key = values[i];
            if (on) m_popoverFocus = static_cast<int>(m_hits.size()) - 1;
        }
        m_popoverRect = {x, y, x + w, y + h};
        if (!m_popoverShown) {  // it drops open from its button
            for (wuc::Visual v : {wuc::Visual(box), wuc::Visual(ink)}) {
                v.Opacity(0); Animate(v, L"Opacity", 1.0f, 140);
                v.Offset({0, Px(-6), 0}); Spring(v, {0, 0, 0}, 0.75f, 45);
            }
            m_popoverShown = true;
        }
    }
    void Change(std::wstring const& id, int direction) {
        auto value = m_model.Value(id);
        if (auto options = Choices(id); !options.empty() && id != L"awake.minutes") {
            size_t at = std::find(options.begin(), options.end(), value) - options.begin();
            value = options[(at + (direction < 0 ? options.size() - 1 : 1)) % options.size()];
        } else if (id == L"colorpicker.history") {
            int n = _wtoi(value.c_str()); n = std::clamp(n + (direction < 0 ? -5 : 5), 1, 100); value = std::to_wstring(n);
        } else if (id == L"awake.until") {
            // Keyboard-friendly stepping in whole hours from the later of now and the current value.
            SYSTEMTIME t{}; FILETIME f; GetLocalTime(&t);
            SYSTEMTIME cur{}; bool has = ParseAwakeUntil(value, cur);
            if (has) { FILETIME a, b; SystemTimeToFileTime(&cur, &a); SystemTimeToFileTime(&t, &b); if (CompareFileTime(&a, &b) < 0) has = false; }
            SYSTEMTIME base = has ? cur : t; base.wMinute = 0; base.wSecond = 0; base.wMilliseconds = 0;
            SystemTimeToFileTime(&base, &f);
            auto q = (static_cast<unsigned long long>(f.dwHighDateTime) << 32 | f.dwLowDateTime) + (direction < 0 ? -1LL : 1LL) * 36000000000LL;
            f.dwLowDateTime = static_cast<DWORD>(q); f.dwHighDateTime = static_cast<DWORD>(q >> 32);
            FileTimeToSystemTime(&f, &base);
            wchar_t buffer[24]; swprintf(buffer, 24, L"%04u-%02u-%02uT%02u:%02u", base.wYear, base.wMonth, base.wDay, base.wHour, base.wMinute);
            value = buffer;
        } else if (id == L"awake.minutes") {
            static constexpr int steps[] = {15, 30, 60, 120, 240, 480};
            int now = _wtoi(value.c_str()), at = 2;
            for (int i = 0; i < 6; ++i) if (steps[i] <= now) at = i;
            at = std::clamp(at + (direction < 0 ? -1 : 1), 0, 5);
            value = std::to_wstring(steps[at]);
        }
        else if (id == L"glass.strength" || id == L"glass.rainbow") value = std::to_wstring(std::clamp(_wtoi(value.c_str()) + (direction < 0 ? -5 : 5), 0, id == L"glass.strength" ? 200 : 300));
        else value = value == L"0" ? L"1" : L"0";
        SetValue(id, value);
    }
    // (A pane's title says what it is.)
    static wchar_t const* PageIntro(int) { return L""; }
    // Every pane has a tile of its own colour (as macOS System Settings), and so does every tool (by its group).
    static Tile PageTile(int page) {
        static constexpr wchar_t const* art[] = {L"general", L"appearance", L"dock", L"statusbar", L"tools"};
        auto tile = PageColours(page);
        tile.art = page >= 0 && page < 5 ? art[page] : L"search";
        return tile;
    }
    static Tile PageColours(int page) {
        switch (page) {
        case 0: return {L"\xE713", 0xFFA3AEC2, 0xFF5E6A80};
        case 1: return {L"\xE790", 0xFFC690FF, 0xFF7A4BF0};
        case 2: return {L"\xE71D", 0xFF5DBBFF, 0xFF1478EE};
        case 3: return {L"\xE7F4", 0xFF4FDAC5, 0xFF119E88};
        case 4: return {L"\xE90F", 0xFFFFBA4F, 0xFFF0850C};
        default: return {L"\xE721", 0xFF8E98AC, 0xFF565F72};
        }
    }
    static Tile ToolTile(std::wstring const& id) {
        static constexpr std::pair<wchar_t const*, wchar_t const*> glyphs[] = {
            {L"fancyzones", L"\xE8A9"}, {L"alwaysontop", L"\xE718"}, {L"cropandlock", L"\xE7A8"}, {L"grabandmove", L"\xE7C2"}, {L"windowarrange", L"\xE8A7"},
            {L"findmymouse", L"\xE81D"}, {L"mousehighlighter", L"\xE7E6"}, {L"quickaccent", L"\xE8D2"},
            {L"awake", L"\xE708"}, {L"colorpicker", L"\xEF3C"}, {L"peek", L"\xE890"}, {L"textextractor", L"\xE8C8"}, {L"advancedpaste", L"\xE77F"},
            {L"shortcutguide", L"\xE765"}, {L"measure", L"\xED5E"}, {L"cmdpal", L"\xE756"},
            {L"fileexplorer", L"\xEC50"}, {L"filelocksmith", L"\xE72E"}, {L"imageresizer", L"\xE8B9"}, {L"powerrename", L"\xE8AC"}, {L"newplus", L"\xE710"},
            {L"classicmenu", L"\xE700"}, {L"folderpicker", L"\xE838"}, {L"filesizes", L"\xEDA2"},
            {L"envvars", L"\xE943"}, {L"registrypreview", L"\xE81E"}, {L"resredirect", L"\xE8AB"},
            {L"toolkit", L"\xE90F"}, {L"browser-wheel", L"\xE774"},
        };
        static constexpr unsigned families[6][2] = {{0xFF8AA0FF, 0xFF4A62E6}, {0xFFFF86B6, 0xFFDE4482}, {0xFFFFBA4F, 0xFFF0850C},
            {0xFF55D8A8, 0xFF16996C}, {0xFFA3AEC2, 0xFF5E6A80}, {0xFF9AA4B6, 0xFF5A6478}};
        wchar_t const* glyph = L"\xE90F";
        for (auto const& [name, g] : glyphs) if (id == name) glyph = g;
        int f = ToolFamily(id);
        return {glyph, families[f][0], families[f][1], id == L"browser-wheel" ? std::wstring(L"wheel") : id};
    }

    // ---- drawing: the pieces --------------------------------------------------------------------------------------
    wuc::SpriteVisual Plate(wuc::ContainerVisual const& root, float x, float y, float w, float h, float r, wuc::CompositionBrush const& brush) {
        auto const& c = m_gpu.Compositor(); auto v = c.CreateSpriteVisual();
        v.Brush(brush);
        auto shape = c.CreateRoundedRectangleGeometry(); shape.Size({Px(w), Px(h)}); shape.CornerRadius({Px(r), Px(r)});
        v.Clip(c.CreateGeometricClip(shape)); v.Offset({Px(x), Px(y), 0}); v.Size({Px(w), Px(h)});
        root.Children().InsertAtTop(v);
        return v;
    }
    wuc::SpriteVisual Plate(wuc::ContainerVisual const& root, float x, float y, float w, float h, float r, unsigned color) {
        return Plate(root, x, y, w, h, r, m_gpu.Compositor().CreateColorBrush(Argb(color)));
    }
    void Rim(wuc::ContainerVisual const& root, float x, float y, float w, float h, float r, float opacity) {
        FolderRim edge; edge.Make(m_gpu.Compositor(), Px(1));
        edge.Place(Px(x), Px(y), Px(w), Px(h), Px(r));
        edge.visual.Opacity(BrightOpticalMaterial() ? std::min(1.0f, opacity * 1.9f) : opacity);  // (剔透: the bright edge)
        root.Children().InsertAtTop(edge.visual);
    }
    // The glass behind, frosted: under each card of words (the panel itself stays clear jelly glass), and stronger
    // under the sidebar.
    wuc::CompositionBrush Frost(float blur, float saturation) {
        auto const& c = m_gpu.Compositor();
        try {
            auto brush = c.CreateEffectFactory(MakeGlassEffect(Px(blur), saturation)).CreateBrush();
            brush.SetSourceParameter(L"source", c.CreateBackdropBrush());
            return brush;
        } catch (winrt::hresult_error const&) { return c.CreateColorBrush(Argb(0)); }
    }
    // The cards are of the material too: frosted only in the soft materials, a hair of softening under the words in the clear ones.
    static float CardBlur() {
        auto m = YDeskMaterial();
        return m == L"frosted" || m == L"optical_soft" ? 14.0f : m == L"jelly_volumetric" ? 8.0f : 4.5f;
    }
    wuc::CompositionBrush CardFrost() { if (!m_cardFrost) m_cardFrost = Frost(CardBlur(), 1.25f); return m_cardFrost; }
    // What floats over the pane (a popover, the restart bar, a sheet): the same glass, frosted enough that the rows under it
    // stay out of the way, lit from above, with its rim. No slab of colour, no hard shadow.
    void OverlayGlass(wuc::ContainerVisual const& root, float x, float y, float w, float h, float r) {
        if (!m_overlayFrost) m_overlayFrost = Frost(10 + CardBlur(), 1.3f);  // (a list over rows: always soft enough to read)
        Plate(root, x, y, w, h, r, m_overlayFrost);
        Plate(root, x, y, w, h, r, TopLit(m_gpu.Compositor(), 0x26FFFFFF, 0x0CFFFFFF));
        Rim(root, x, y, w, h, r, 0.8f);
    }
    void Card(Canvas const& cv, float x, float y, float w, float h, float r) {
        Plate(cv.back, x + cv.vx, y + cv.vy, w, h, r, CardFrost());
        Plate(cv.back, x + cv.vx, y + cv.vy, w, h, r, m_cardFill);
        Rim(cv.back, x + cv.vx, y + cv.vy, w, h, r, 0.26f);
    }
    // The faces: Latin in Segoe UI Variable (Display for titles, Text for body); Chinese in Microsoft YaHei UI.
    static bool HasCjk(std::wstring const& text) { for (wchar_t c : text) if (c >= 0x2E80) return true; return false; }
    static wchar_t const* FaceFor(std::wstring const& text, bool strong) {
        if (HasCjk(text)) return L"Microsoft YaHei UI";
        return strong ? L"Segoe UI Variable Display" : L"Segoe UI Variable Text";
    }
    // `single`: one line, cut with an ellipsis when it does not fit.
    winrt::com_ptr<IDWriteTextLayout> TextLayout(std::wstring const& text, float widthPx, float font, bool strong, bool single = false) const {
        if (widthPx <= 0 || text.empty()) return {};
        winrt::com_ptr<IDWriteTextFormat> format;
        float size = Px(font);
        if (FAILED(m_gpu.DWrite()->CreateTextFormat(FaceFor(text, strong), nullptr,
            strong && !HasCjk(text) ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, size, L"", format.put()))) return {};
        format->SetWordWrapping(single ? DWRITE_WORD_WRAPPING_NO_WRAP : DWRITE_WORD_WRAPPING_WRAP);
        format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, size * 1.5f, size * 1.13f);
        if (single) {
            DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            winrt::com_ptr<IDWriteInlineObject> ellipsis;
            if (SUCCEEDED(m_gpu.DWrite()->CreateEllipsisTrimmingSign(format.get(), ellipsis.put()))) format->SetTrimming(&trimming, ellipsis.get());
        }
        winrt::com_ptr<IDWriteTextLayout> layout;
        if (FAILED(m_gpu.DWrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.get(), widthPx, 16384, layout.put()))) return {};
        return layout;
    }
    D2D1_SIZE_F Measure(std::wstring const& text, float maxW, float font, bool strong = false) const {
        auto layout = TextLayout(text, std::floor(Px(maxW)), font, strong);
        if (!layout) return {};
        DWRITE_TEXT_METRICS m{}; layout->GetMetrics(&m);
        return {std::ceil(m.widthIncludingTrailingWhitespace / m_scale), std::ceil(m.height / m_scale)};
    }
    // A piece of text, drawn once and kept (the same words at the same size reuse their surface).
    wuc::CompositionDrawingSurface Ink(std::wstring const& text, int width, int height, float font, float alpha, bool strong, bool single = false) {
        std::wstring key = text;
        key += L'\x1F'; key += std::to_wstring(width); key += L'x'; key += std::to_wstring(height);
        key += L'/'; key += std::to_wstring(static_cast<int>(font * 100)); key += L'/'; key += std::to_wstring(static_cast<int>(alpha * 100));
        key += strong ? L'b' : L'n';
        key += single ? L'1' : L'*';
        if (auto it = m_inkCache.find(key); it != m_inkCache.end()) return it->second;
        auto layout = TextLayout(text, static_cast<float>(width), font, strong, single);
        if (!layout) return nullptr;
        auto surface = m_gpu.NewSurface(width, height);
        layout->SetMaxHeight(static_cast<float>(height));
        m_gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
            winrt::com_ptr<ID2D1SolidColorBrush> ink; dc->CreateSolidColorBrush(Gpu::InkColour(D2D1::ColorF(1, 1, 1, alpha)), ink.put());
            dc->DrawTextLayout({0, 0}, layout.get(), ink.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        });
        DWRITE_TEXT_METRICS metrics{}; layout->GetMetrics(&metrics);
        Gpu::MarkInk(surface, 0, 0, std::min(static_cast<float>(width), metrics.width), std::min(static_cast<float>(height), metrics.height));
        if (m_inkCache.size() > 700) m_inkCache.clear();
        m_inkCache.emplace(std::move(key), surface);
        return surface;
    }
    wuc::SpriteVisual Text(wuc::ContainerVisual const& root, std::wstring const& text, float x, float y, float w, float h,
                           float font = 13, float alpha = 1, bool strong = false, bool frost = false, bool single = false) {
        if (text.empty() || w <= 0 || h <= 0) return nullptr;
        int width = static_cast<int>(std::floor(Px(w))), height = static_cast<int>(std::ceil(Px(h)));
        if (width <= 0 || height <= 0) return nullptr;
        auto surface = Ink(text, width, height, font, alpha, strong, single);
        if (!surface) return nullptr;
        auto const& c = m_gpu.Compositor();
        auto v = c.CreateSpriteVisual(); v.Brush(c.CreateSurfaceBrush(surface));
        v.Size({static_cast<float>(width), static_cast<float>(height)}); v.Offset({std::round(Px(x)), std::round(Px(y)), 0});
        SetTextHalo(v, font < 13 ? std::min(0.86f, m_halo + 0.08f) : m_halo, Px(5));  // (small words: a little more glow)
        root.Children().InsertAtTop(v);
        if (frost) m_frost->Under(v, root);  // (under everything written here: over its neighbour it blurred that one's words)
        return v;
    }
    // A glyph centred in a box (dips): measured, so every icon sits in the middle whatever its own metrics.
    wuc::SpriteVisual Icon(wuc::ContainerVisual const& root, wchar_t const* glyph, float size, float x, float y, float w, float h, float alpha = 0.96f, bool halo = true) {
        auto const& c = m_gpu.Compositor();
        auto v = c.CreateSpriteVisual();
        std::wstring key = glyph; key += L'/'; key += std::to_wstring(static_cast<int>(size * 100)); key += L'/'; key += std::to_wstring(static_cast<int>(alpha * 100));
        auto it = m_glyphCache.find(key);
        if (it == m_glyphCache.end())
            it = m_glyphCache.emplace(key, m_gpu.MakeText(glyph, Px(size), D2D1::ColorF(1, 1, 1, alpha), DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons", 0)).first;
        auto const& t = it->second;
        if (!t.surface) return v;
        v.Brush(c.CreateSurfaceBrush(t.surface));
        v.Size({t.width, t.height});
        v.Offset({std::round(Px(x) + (Px(w) - t.width) / 2), std::round(Px(y) + (Px(h) - t.height) / 2), 0});
        if (halo) SetTextHalo(v, m_halo, Px(4));
        root.Children().InsertAtTop(v);
        return v;
    }
    // A coloured tile with its white glyph: lit from above, a gloss on its upper half, a soft shadow under it.
    void TileIcon(wuc::ContainerVisual const& root, Tile const& t, float x, float y, float size) {
        auto const& c = m_gpu.Compositor();
        if (!t.art.empty()) {
            int px = static_cast<int>(std::ceil(Px(size)));
            std::wstring key = t.art + L"/" + std::to_wstring(px);
            auto it = m_artCache.find(key);
            if (it == m_artCache.end()) it = m_artCache.emplace(key, SoftArtSurface(m_gpu, t.art, px)).first;
            if (it->second) {
                // (a soft lift under it, as the picture's own light says)
                for (int i = 2; i > 0; --i) Plate(root, x + size * 0.04f - i * 0.6f, y + size * 0.07f - i * 0.3f, size * 0.92f + i * 1.2f, size * 0.92f + i * 1.2f, size * 0.3f + i, 0x0E101830);
                auto v = c.CreateSpriteVisual();
                v.Brush(c.CreateSurfaceBrush(it->second));
                v.Size({static_cast<float>(px), static_cast<float>(px)});
                v.Offset({std::round(Px(x)), std::round(Px(y)), 0});
                root.Children().InsertAtTop(v);
                return;
            }
        }
        float r = size * 0.28f;
        Plate(root, x, y + size * 0.05f, size, size, r, 0x2A000000);
        Plate(root, x, y, size, size, r, TopLit(c, t.top, t.bottom));
        Plate(root, x + size * 0.08f, y + 1, size * 0.84f, size * 0.46f, r * 0.75f, TopLit(c, 0x3AFFFFFF, 0x00FFFFFF));
        if (t.glyph) Icon(root, t.glyph, size * 0.47f, x, y, size, size, 1, false);
    }
    Hit& AddHit(Canvas const& cv, float x, float y, float w, float h, std::function<void(int)> action, float radius = 12, Hover hover = Hover::Plate) {
        Hit hit;
        hit.rect = {x + cv.hx, y + cv.hy, x + cv.hx + w, y + cv.hy + h};
        hit.activate = std::move(action);
        hit.layer = cv.layer;
        hit.radius = radius;
        hit.hover = hover;
        m_hits.push_back(std::move(hit));
        return m_hits.back();
    }
    // A button: a pill of raised glass with its words (and a glyph before or after them); YDesk blue for the main one.
    void Chip(Canvas const& cv, std::wstring const& text, float x, float y, float w, std::function<void(int)> action,
              wchar_t const* trailing = nullptr, bool accent = false, float h = 30, wchar_t const* leading = nullptr) {
        float vx = x + cv.vx, vy = y + cv.vy;
        if (accent) {
            Plate(cv.back, vx, vy, w, h, h / 2, m_accentFill);
            Plate(cv.back, vx + 4, vy + 1, w - 8, h * 0.45f, h * 0.22f, TopLit(m_gpu.Compositor(), 0x30FFFFFF, 0x00FFFFFF));
        } else {
            Plate(cv.back, vx, vy, w, h, h / 2, m_chipFill);
            Rim(cv.back, vx, vy, w, h, h / 2, 0.45f);
        }
        auto ts = Measure(text, 400, 12.5f, accent);
        float glyphs = (trailing ? 14.0f : 0.0f) + (leading ? 16.0f : 0.0f);
        float tx = vx + (w - ts.width - glyphs) / 2 + (leading ? 16.0f : 0.0f);
        if (leading) Icon(cv.front, leading, 10, tx - 18, vy, 16, h, 0.9f);
        Text(cv.front, text, tx, vy + (h - ts.height) / 2, ts.width + 4, ts.height + 2, 12.5f, 0.97f, accent);
        if (trailing) Icon(cv.front, trailing, 9, tx + ts.width + 1, vy, 14, h, 0.75f);
        if (action) AddHit(cv, x, y, w, h, std::move(action), h / 2).key = text;
    }
    // A button at work: a turning arrow before its words, dimmed, and nothing to click.
    void BusyChip(Canvas const& cv, std::wstring const& text, float x, float y, float w) {
        float vx = x + cv.vx, vy = y + cv.vy, h = 30;
        Plate(cv.back, vx, vy, w, h, h / 2, m_chipFill);
        Rim(cv.back, vx, vy, w, h, h / 2, 0.3f);
        auto ts = Measure(text, 400, 12.5f);
        float tx = vx + (w - ts.width - 18) / 2 + 18;
        if (auto spin = Icon(cv.front, L"\xE895", 10, tx - 20, vy, 16, h, 0.7f, false)) {
            auto const& c = m_gpu.Compositor();
            auto turn = c.CreateScalarKeyFrameAnimation();  // (from where it was: a redraw does not jump it back)
            float from = static_cast<float>(GetTickCount64() % 1100) * 360.0f / 1100.0f;
            turn.InsertKeyFrame(0.0f, from);
            turn.InsertKeyFrame(1.0f, from + 360.0f, c.CreateLinearEasingFunction());
            turn.Duration(std::chrono::milliseconds(1100));
            turn.IterationBehavior(wuc::AnimationIterationBehavior::Forever);
            spin.CenterPoint({spin.Size().x / 2, spin.Size().y / 2, 0});
            spin.StartAnimation(L"RotationAngleInDegrees", turn);
        }
        Text(cv.front, text, tx, vy + (h - ts.height) / 2, ts.width + 4, ts.height + 2, 12.5f, 0.62f);
    }
    float ChipWidth(std::wstring const& text, bool glyph = true) const { return std::max(78.0f, Measure(text, 400, 12.5f).width + (glyph ? 44 : 32)); }

    // ---- motion ----------------------------------------------------------------------------------------------------
    wuc::CompositionEasingFunction Ease() const { return m_gpu.Compositor().CreateCubicBezierEasingFunction({0.2f, 0.9f}, {0.28f, 1.0f}); }
    void Animate(wuc::CompositionObject const& o, wchar_t const* property, float value, int ms, int delay = 0) {
        auto a = m_gpu.Compositor().CreateScalarKeyFrameAnimation();
        a.InsertKeyFrame(1.0f, value, Ease());
        a.Duration(std::chrono::milliseconds(ms));
        if (delay) a.DelayTime(std::chrono::milliseconds(delay));
        o.StartAnimation(property, a);
    }
    void Animate(wuc::CompositionObject const& o, wchar_t const* property, float2 value, int ms) {
        auto a = m_gpu.Compositor().CreateVector2KeyFrameAnimation();
        a.InsertKeyFrame(1.0f, value, Ease());
        a.Duration(std::chrono::milliseconds(ms));
        o.StartAnimation(property, a);
    }
    void Animate(wuc::CompositionObject const& o, wchar_t const* property, float3 value, int ms) {
        auto a = m_gpu.Compositor().CreateVector3KeyFrameAnimation();
        a.InsertKeyFrame(1.0f, value, Ease());
        a.Duration(std::chrono::milliseconds(ms));
        o.StartAnimation(property, a);
    }
    void Spring(wuc::Visual const& v, float3 to, float damping, int periodMs) {
        auto spring = m_gpu.Compositor().CreateSpringVector3Animation();
        spring.FinalValue(winrt::box_value(to).as<winrt::Windows::Foundation::IReference<float3>>());
        spring.DampingRatio(damping);
        spring.Period(std::chrono::milliseconds(periodMs));
        v.StartAnimation(L"Offset", spring);
    }
    // A jelly squash: wider and lower on the way, then back.
    void Squash(wuc::Visual const& v, float wide, int ms) {
        auto a = m_gpu.Compositor().CreateVector3KeyFrameAnimation();
        a.InsertKeyFrame(0.0f, {1, 1, 1});
        a.InsertKeyFrame(0.35f, {wide, 2 - wide, 1});
        a.InsertKeyFrame(1.0f, {1, 1, 1}, Ease());
        a.Duration(std::chrono::milliseconds(ms));
        v.StartAnimation(L"Scale", a);
    }
    void AnimateOpen() {
        if (!m_content) return;
        Animate(m_content, L"Opacity", 1.0f, 160);
        Spring(m_content, {Px(kPad), Px(kPad), 0}, 0.78f, 55);
    }
    // A pane comes in: from the right when it is deeper (a tool's page), from the left on the way back, else rising.
    void AnimatePageIn(int direction) {
        for (wuc::Visual v : {wuc::Visual(m_pageLayer), wuc::Visual(m_headerBack), wuc::Visual(m_headerFront)}) {
            v.StopAnimation(L"Offset");
            v.Offset({Px(22.0f * direction), Px(direction ? 0.0f : 10.0f), 0});
            Spring(v, {0, 0, 0}, 0.82f, 50);
            v.Opacity(0);
            Animate(v, L"Opacity", 1.0f, 210);
        }
    }

    // ---- hover, focus and scrolling (no drawing again) -----------------------------------------------------------
    Layered& LayerOf(Layer layer) { return layer == Layer::Body ? m_body : layer == Layer::Over ? m_over : m_fixed; }
    // A hit's rect where its layer draws it (pixels).
    D2D1_RECT_F VisualRect(Hit const& hit, D2D1_RECT_F r) const {
        if (hit.layer == Layer::Body) { float dx = ContentX() - kGutter; r.left -= dx; r.right -= dx; }
        return {Px(r.left), Px(r.top), Px(r.right), Px(r.bottom)};
    }
    static bool Empty(D2D1_RECT_F const& r) { return r.right <= r.left || r.bottom <= r.top; }
    void MoveShape(wuc::CompositionRoundedRectangleGeometry const& shape, D2D1_RECT_F r, float radius, bool glide) {
        float2 offset{r.left, r.top}, size{r.right - r.left, r.bottom - r.top};
        shape.CornerRadius({Px(radius), Px(radius)});
        if (!glide) {
            shape.StopAnimation(L"Offset"); shape.StopAnimation(L"Size");
            shape.Offset(offset); shape.Size(size);
            return;
        }
        Animate(shape, L"Offset", offset, 170);
        Animate(shape, L"Size", size, 170);
    }
    void SetHover(int index) {
        m_hover = index;
        Hit const* hit = index >= 0 && index < static_cast<int>(m_hits.size()) ? &m_hits[index] : nullptr;
        for (Layer layer : {Layer::Fixed, Layer::Body, Layer::Over}) {
            auto& l = LayerOf(layer);
            if (!hit || hit->layer != layer || hit->hover == Hover::None) {
                if (l.plateShown) { Animate(l.plate, L"Opacity", 0.0f, 140); l.plateShown = false; }
                continue;
            }
            l.plateInk.FillBrush(hit->hover == Hover::Close ? m_closeBrush : index == m_pressed ? m_pressBrush : m_selectionBrush);
            MoveShape(l.plateShape, VisualRect(*hit, Empty(hit->plate) ? hit->rect : hit->plate), hit->radius, l.plateShown);
            if (!l.plateShown) { Animate(l.plate, L"Opacity", 1.0f, 110); l.plateShown = true; }
        }
    }
    void RefreshHover() { SetHover(m_mouseIn ? HitAt(m_mouseX, m_mouseY) : -1); }
    void RefreshFocusRing() {
        Hit const* hit = m_focusVisible && m_focus >= 0 && m_focus < static_cast<int>(m_hits.size()) ? &m_hits[m_focus] : nullptr;
        for (Layer layer : {Layer::Fixed, Layer::Body, Layer::Over}) {
            auto& l = LayerOf(layer);
            if (!hit || hit->layer != layer) {
                if (l.ringShown) { Animate(l.ring, L"Opacity", 0.0f, 120); l.ringShown = false; }
                continue;
            }
            auto r = Empty(hit->plate) ? hit->rect : hit->plate;
            r = {r.left - 3, r.top - 3, r.right + 3, r.bottom + 3};
            MoveShape(l.ringShape, VisualRect(*hit, r), hit->radius + 3, l.ringShown);
            if (!l.ringShown) { Animate(l.ring, L"Opacity", 1.0f, 110); l.ringShown = true; }
        }
    }
    float ViewH() const { return BodyH() - (m_bannerShown ? 74.0f : 0.0f); }
    void SetScroll(float value, bool animate) {
        float most = std::max(0.0f, m_contentHeight - BodyH());
        value = std::clamp(value, 0.0f, most);
        bool moved = std::fabs(value - m_scroll) > 0.5f;
        m_scroll = value;
        float3 to{0, -Px(value), 0};
        if (animate && moved) Animate(m_body.root, L"Offset", to, 220);
        else { m_body.root.StopAnimation(L"Offset"); m_body.root.Offset(to); }
        UpdateThumb(moved);
        if (m_edge) Animate(m_edge, L"Opacity", value > 1 ? 1.0f : 0.0f, 160);
        if (moved) RefreshHover();
    }
    // The scroll bar: a thin bar that shows while the pane moves, then fades.
    void UpdateThumb(bool show) {
        if (!m_thumb) return;
        float view = BodyH();
        if (m_contentHeight <= view + 1) { m_thumb.StopAnimation(L"Opacity"); m_thumb.Opacity(0); return; }
        float thumb = std::max(32.0f, view * view / m_contentHeight);
        float y = m_bodyTop + (view - thumb) * m_scroll / (m_contentHeight - view);
        m_thumb.Size({Px(3.5f), Px(thumb)});
        auto shape = m_gpu.Compositor().CreateRoundedRectangleGeometry();
        shape.Size({Px(3.5f), Px(thumb)}); shape.CornerRadius({Px(1.75f), Px(1.75f)});
        m_thumb.Clip(m_gpu.Compositor().CreateGeometricClip(shape));
        Animate(m_thumb, L"Offset", float3{Px(m_width - 11), Px(y), 0}, show ? 220 : 1);
        if (show) {
            Animate(m_thumb, L"Opacity", 1.0f, 120);
            SetTimer(m_hwnd, kScrollbarTimer, 1100, nullptr);
        }
    }

    // ---- drawing: the window ---------------------------------------------------------------------------------------
    // Draws what the pane shows now. Hover, focus and scrolling move without it.
    void Render() {
        if (!m_hwnd || !m_glass || m_rendering) return;
        ToolTextLanguageScope language;
        m_rendering = true;
        struct Reset { bool& value; ~Reset() { value = false; } } reset{m_rendering};
        LARGE_INTEGER start{}; QueryPerformanceCounter(&start);
        int key = m_search.empty() ? m_page : kSearchPage;
        bool pageChanged = key != m_builtPage;
        int direction = 0;
        if (pageChanged && m_builtPage != INT_MIN && key != kSearchPage && m_builtPage != kSearchPage) {
            if (key >= 100 && m_builtPage < 100) direction = 1;
            else if (key < 100 && m_builtPage >= 100) direction = -1;
        }
        if (pageChanged) m_inkCache.clear();
        // Keyboard focus follows the thing it was on (same place, same words), never just its position in the list:
        // after Apply, the button where Apply was is "Restart".
        std::wstring focused = m_focus >= 0 && m_focus < static_cast<int>(m_hits.size()) ? HitKey(m_hits[m_focus]) : L"";
        for (auto* l : {&m_fixed, &m_body, &m_over}) { l->back.Children().RemoveAll(); l->front.Children().RemoveAll(); }
        m_headerBack.Children().RemoveAll(); m_headerFront.Children().RemoveAll();
        m_fixed.back.Children().InsertAtTop(m_headerBack);
        m_fixed.front.Children().InsertAtTop(m_headerFront);
        m_frost->Reset(); m_hits.clear();
        m_lens = nullptr; m_lensMag = nullptr; m_lensTrack = nullptr; m_lensBrush = nullptr; m_sliderFlare = nullptr; m_sliderKnob = nullptr; m_sliderFill = nullptr; m_sliderLabel = nullptr;
        ComposeRows();
        AddHero();
        DrawSidebar();
        DrawHeader();
        DrawBody();
        DrawBanner();
        DrawCaption();
        if (!m_capturing.empty()) DrawShortcutEditor();
        else if (m_sheet) DrawSheet();
        else if (!m_popover.empty()) DrawPopover();
        else m_sheetShown = false;
        m_animSwitch.clear();
        m_animSegment.clear();
        m_focus = -1;
        if (!focused.empty() && !pageChanged)
            for (int i = 0; i < static_cast<int>(m_hits.size()); ++i) if (HitKey(m_hits[i]) == focused) { m_focus = i; break; }
        if (m_focus < 0 && focused.find(L"|update|") != std::wstring::npos)  // (its words and width change as it works)
            for (int i = 0; i < static_cast<int>(m_hits.size()); ++i) if (m_hits[i].key == L"update") { m_focus = i; break; }
        if (!m_popover.empty() && m_focus < 0) m_focus = m_popoverFocus;
        PlaceNavLens();
        SetScroll(pageChanged && m_builtPage != INT_MIN ? std::exchange(m_goScroll, 0.0f) : m_scroll, false);
        if (bool bar = BannerWanted(); bar != m_barWanted) {
            m_barWanted = bar;
            float end = m_contentHeight - 16 - 74, covered = end - m_scroll - (BodyH() - 74);  // (the last words, under the bar's place)
            if (bar && covered > 0) SetScroll(m_scroll + covered + 8, true);
        }
        RefreshHover();
        RefreshFocusRing();
        if (pageChanged && m_builtPage != INT_MIN) AnimatePageIn(direction);
        m_builtPage = key;
        LARGE_INTEGER end{}, frequency{}; QueryPerformanceCounter(&end); QueryPerformanceFrequency(&frequency);
        double ms = (end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart;
        if (ms >= 80 || SettingsLab()) Log(L"Settings drawn in %.1f ms (pane %d, %zu rows, %zu hits)", ms, key, m_rows.size(), m_hits.size());
    }
    // The rows of the pane (or of the search), and its title and introduction.
    void ComposeRows() {
        m_title.clear(); m_intro.clear();
        if (!m_search.empty()) {
            ComposeSearch();
            m_title = ToolText(L"Search", L"搜索");
            m_intro = m_found ? std::to_wstring(m_found) + ToolText(L" results for “", L" 项与“") + m_search + ToolText(L"”", L"”相关的设置")
                              : ToolText(L"Nothing matches “", L"没有与“") + m_search + ToolText(L"”", L"”相关的设置");
            return;
        }
        Rows();
        if (m_page < 100) { m_title = PageName(m_page); m_intro = PageIntro(m_page); return; }
        if (m_page != 520) {  // how to use it: a footnote at the end of the pane (the head stays one line, then the settings)
            if (auto const* usage = FindToolUsage(ToolOfPage(m_page))) {
                std::wstring title = ToolText(L"How to use", L"使用方法");
                if (usage->chord[0]) title += L"  ·  " + Chord(usage->chord);
                if (!m_rows.empty() && m_rows[0].kind == RowKind::Note)
                    m_rows.push_back(Row{RowKind::Note, L"", std::move(title), ToolText(usage->en, usage->zh), nullptr, {}, 90, L"", L"\xE765"});
            }
        }
        if (m_rows.empty() || m_rows.front().kind != RowKind::Note) { m_title = PageName(4); return; }
        // A tool's own description becomes the head of its pane.
        m_title = m_rows.front().title;
        m_intro = m_rows.front().detail;
        m_rows.erase(m_rows.begin());
    }
    // The head of every pane, as the first card (macOS's pane header): its tile, its name, what it is for.
    void AddHero() {
        m_rows.insert(m_rows.begin(), Row{RowKind::Hero, L"", m_title, m_intro});
    }
    Tile HeroTile() const {
        if (!m_search.empty()) return PageTile(-1);
        if (m_page >= 100) return ToolTile(ToolOfPage(m_page));
        return PageTile(m_page);
    }
    static std::wstring HitKey(Hit const& hit) {
        wchar_t place[96];
        swprintf(place, 96, L"%d|%d|%d|%d|%d|", static_cast<int>(hit.layer), static_cast<int>(std::lround(hit.rect.left)), static_cast<int>(std::lround(hit.rect.top)),
                 static_cast<int>(std::lround(hit.rect.right)), static_cast<int>(std::lround(hit.rect.bottom)));
        return place + hit.key + L"|" + hit.sw + L"|" + hit.slider;
    }
    int NavPage() const { return !m_search.empty() ? -1 : m_page >= 100 ? 4 : std::clamp(m_page, 0, 4); }
    // The sidebar: its pane of clear jelly glass is drawn by m_sideGlass; here are the words on it (each with frost
    // under it, so a busy desktop behind never gets in the way of reading).
    void DrawSidebar() {
        Canvas cv{m_fixed.back, m_fixed.front, Layer::Fixed};
        float sx = kInset, sy = kInset, sw = m_nav, sh = m_height - 2 * kInset;
        // YDesk
        float bx = sx + 14, by = sy + 16;
        if (!m_mark) {
            wchar_t exe[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            if (HBITMAP art = LoadNativeIconArtwork(exe)) { m_mark = m_gpu.SurfaceFromBitmap(art, static_cast<int>(std::ceil(Px(38)))); DeleteObject(art); }
        }
        if (m_mark) {
            auto v = m_gpu.Compositor().CreateSpriteVisual();
            auto brush = m_gpu.Compositor().CreateSurfaceBrush(m_mark);
            brush.Stretch(wuc::CompositionStretch::Uniform);
            v.Brush(brush);
            v.Size({Px(38), Px(38)});
            v.Offset({std::round(Px(bx - 2)), std::round(Px(by - 2)), 0});
            cv.front.Children().InsertAtTop(v);
        } else TileIcon(cv.front, {nullptr, 0xFF54AEFF, 0xFF1569E6}, bx, by, 34);
        if (m_mark) {
        } else if (auto y = m_gpu.MakeText(L"Y", Px(19), D2D1::ColorF(1, 1, 1, 1), DWRITE_FONT_WEIGHT_BOLD, L"Segoe UI Variable Display", 0); y.surface) {
            auto v = m_gpu.Compositor().CreateSpriteVisual();
            v.Brush(m_gpu.Compositor().CreateSurfaceBrush(y.surface));
            v.Size({y.width, y.height});
            v.Offset({std::round(Px(bx) + (Px(34) - y.width) / 2), std::round(Px(by) + (Px(34) - y.height) / 2), 0});
            cv.front.Children().InsertAtTop(v);
        }
        Text(cv.front, L"YDesk", bx + 46, by - 1, sw - 76, 24, 15.5f, 1, true, true);
        Text(cv.front, ToolText(L"Settings", L"设置"), bx + 46, by + 19, sw - 76, 20, 11.5f, 0.8f, false, true);
        // The search field.
        float fx = sx + 12, fy = sy + 66, fw = sw - 24, fh = 34;
        Plate(cv.back, fx, fy, fw, fh, fh / 2, m_searchActive ? 0x38000000 : 0x24000000);  // a little well in the glass
        Plate(cv.back, fx, fy, fw, fh, 12, m_searchActive ? 0x22FFFFFF : 0x10FFFFFF);
        if (m_searchActive) Outline(cv.back, fx, fy, fw, fh, fh / 2, 0xD09DB8FF, 1.5f);
        else Rim(cv.back, fx, fy, fw, fh, fh / 2, 0.22f);
        Icon(cv.front, L"\xE721", 12.5f, fx + 4, fy, 28, fh, 0.75f);
        float tx = fx + 32, tw = fw - 32 - (m_search.empty() ? 8 : 30);
        if (m_search.empty() && !m_searchActive) Text(cv.front, ToolText(L"Search settings", L"搜索设置"), tx, fy + 8, tw, 22, 12.5f, 0.7f);
        else {
            // The end of what was typed stays in view.
            std::wstring shown = m_search;
            while (shown.size() > 1 && Measure(shown, 2000, 12.5f).width > tw - 6) shown.erase(shown.begin());
            float typed = shown.empty() ? 0 : Measure(shown, 2000, 12.5f).width;
            if (!shown.empty()) Text(cv.front, shown, tx, fy + 8, tw, 22, 12.5f, 1);
            m_caretX = tx + typed + 1; m_caretY = fy + 8;
            if (m_searchActive) Caret(cv.front, m_caretX, fy + 9, 17);
        }
        auto& field = AddHit(cv, fx, fy, fw, fh, [this](int) { SetSearchActive(true, true); }, 17);
        field.search = true;
        if (!m_search.empty()) {
            Icon(cv.front, L"\xE711", 9, fx + fw - 28, fy, 24, fh, 0.75f);
            auto& clear = AddHit(cv, fx + fw - 30, fy + 4, 26, fh - 8, [this](int) { m_search.clear(); SetSearchActive(true, false); SearchChanged(); }, 10);
            clear.search = true;
        }
        // The panes.
        int current = NavPage();
        float ny = fy + fh + 16;
        for (int i = 0; i < 5; ++i) {
            float y = ny + i * kNavStep;
            m_navY[i] = y;
            bool on = i == current;
            TileIcon(cv.front, PageTile(i), sx + 17, y + (kNavH - 30) / 2, 30);
            Text(cv.front, PageName(i), sx + 58, y + (kNavH - 21) / 2, sw - 66, 23, 13.5f, on ? 1.0f : 0.92f, on, true);
            AddHit(cv, sx + 8, y, sw - 16, kNavH, [this, i](int) { m_error.clear(); Go(i); }, kNavR, on ? Hover::None : Hover::Plate);
        }
        // Whether YDesk runs (checked again while the window is open), and the way to start it when it does not. A
        // running YDesk is restarted only from the changes bar, after saving something that needs it.
        m_ydeskRunning = FindWindowW(kDockWindowClass, nullptr) != nullptr;
        bool running = m_ydeskRunning;
        float ly = sy + sh - 50;
        Plate(cv.back, sx + 16, ly - 6, sw - 32, 1, 0.5f, 0x1CFFFFFF);
        Plate(cv.front, sx + 18, ly + 17, 8, 8, 4, m_switching ? 0xFFFFB84D : m_switchFailed ? 0xFFE5484D : running ? 0xFF3DD68C : 0x70FFFFFF);
        std::wstring button = m_switchFailed ? ToolText(L"Retry", L"重试") : ToolText(L"Start", L"启动");
        bool showButton = !m_switching && (m_switchFailed || !running);
        float bw = showButton ? ChipWidth(button, false) - 18 : 0.0f;
        Text(cv.front, m_switching ? ToolText(L"Switching material…", L"正在切换材质…") :
             m_switchFailed ? ToolText(L"Switch failed", L"材质切换失败") :
             running ? ToolText(L"YDesk is running", L"YDesk 正在运行") : ToolText(L"YDesk is not running", L"YDesk 未运行"),
             sx + 32, ly + 11, sw - 48 - bw, 20, 12, 0.8f, false, true);
        if (showButton) Chip(cv, button, sx + sw - 14 - bw, ly + 6, bw, [this](int) {
            WhenSettled([this] { if (m_switchFailed) Switch(); else if (onRestart) onRestart(); });
        }, nullptr, false, 28);
    }
    void Outline(wuc::ContainerVisual const& root, float x, float y, float w, float h, float r, unsigned color, float thickness) {
        auto const& c = m_gpu.Compositor();
        auto v = c.CreateShapeVisual();
        v.Size({Px(w + 4), Px(h + 4)});
        v.Offset({Px(x - 2), Px(y - 2), 0});
        auto shape = c.CreateRoundedRectangleGeometry();
        shape.Offset({Px(2), Px(2)}); shape.Size({Px(w), Px(h)}); shape.CornerRadius({Px(r), Px(r)});
        auto ink = c.CreateSpriteShape(shape);
        ink.StrokeBrush(c.CreateColorBrush(Argb(color)));
        ink.StrokeThickness(Px(thickness));
        v.Shapes().Append(ink);
        root.Children().InsertAtTop(v);
    }
    // The blinking caret of the search field.
    void Caret(wuc::ContainerVisual const& root, float x, float y, float h) {
        auto const& c = m_gpu.Compositor();
        auto v = Plate(root, x, y, 1.6f, h, 0.8f, 0xF0FFFFFF);
        auto blink = c.CreateScalarKeyFrameAnimation();
        blink.InsertKeyFrame(0.0f, 1.0f);
        blink.InsertKeyFrame(0.48f, 1.0f);
        blink.InsertKeyFrame(0.52f, 0.0f);
        blink.InsertKeyFrame(0.96f, 0.0f);
        blink.InsertKeyFrame(1.0f, 1.0f);
        blink.Duration(std::chrono::milliseconds(1060));
        blink.IterationBehavior(wuc::AnimationIterationBehavior::Forever);
        v.StartAnimation(L"Opacity", blink);
    }
    // The lens springs to the chosen pane, squashing as it travels.
    void PlaceNavLens() {
        int at = NavPage();
        if (at < 0) {
            if (m_lensAt >= 0) Animate(m_navLens, L"Opacity", 0.0f, 160);
            m_lensAt = -1;
            return;
        }
        float3 to{Px(kInset + 8), Px(m_navY[at]), 0};
        if (m_lensAt < 0) {
            m_navLens.StopAnimation(L"Offset");
            m_navLens.Offset(to);
            Animate(m_navLens, L"Opacity", 1.0f, 160);
        } else if (at != m_lensAt) {
            Spring(m_navLens, to, 0.62f, 52);
            Squash(m_navLens, 1.05f, 380);
        }
        m_lensAt = at;
    }
    // Minimize, maximize / restore, close: Windows' buttons, Windows' glyphs, top right as in every app.
    void DrawCaption() {
        Canvas cv{m_fixed.back, m_fixed.front, Layer::Fixed};
        struct Button { wchar_t const* glyph; std::function<void(int)> action; bool close; };
        Button buttons[3] = {{L"\xE921", [this](int) { ShowWindow(m_hwnd, SW_MINIMIZE); }, false},
                             {m_maximized ? L"\xE923" : L"\xE922", [this](int) { ToggleMaximized(); }, false},
                             {L"\xE8BB", [this](int) { RequestClose(); }, true}};
        float bw = 46, bh = 32, x0 = CaptionLeft(), y0 = 10;
        for (int i = 0; i < 3; ++i) {
            float x = x0 + i * bw;
            Icon(cv.front, buttons[i].glyph, 10, x + 2, y0, bw - 4, bh, 0.88f);
            AddHit(cv, x + 2, y0, bw - 4, bh, buttons[i].action, 10, buttons[i].close ? Hover::Close : Hover::Plate);
        }
    }
    void ToggleMaximized() { m_maximized = !m_maximized; Place(); m_builtPage = INT_MIN; Render(); }
    // The toolbar, as macOS System Settings': back and forward in a capsule of glass, then the pane's name. The pane
    // scrolls up under it and fades at its edge.
    static constexpr float kToolbarH = 68;
    void DrawHeader() {
        Canvas fixed{m_fixed.back, m_fixed.front, Layer::Fixed}, title{m_headerBack, m_headerFront, Layer::Fixed};
        float cx = ContentX(), y = 16, h = 32, bw = 36;
        bool back = CanGoBack(), forward = !m_forward.empty();
        Plate(fixed.back, cx, y, 2 * bw, h, h / 2, m_chipFill);
        Rim(fixed.back, cx, y, 2 * bw, h, h / 2, 0.4f);
        Plate(fixed.back, cx + bw, y + 10, 1, h - 20, 0.5f, 0x1CFFFFFF);
        Icon(fixed.front, L"\xE76B", 11, cx, y, bw, h, back ? 0.95f : 0.32f);
        Icon(fixed.front, L"\xE76C", 11, cx + bw, y, bw, h, forward ? 0.95f : 0.32f);
        if (back) AddHit(fixed, cx + 2, y + 2, bw - 2, h - 4, [this](int) { GoBack(); }, (h - 4) / 2).key = L"back";
        if (forward) AddHit(fixed, cx + bw, y + 2, bw - 2, h - 4, [this](int) { GoForward(); }, (h - 4) / 2).key = L"forward";
        float tx = cx + 2 * bw + 16, tw = CaptionLeft() - 12 - tx;
        if (m_page < 100 || !m_search.empty()) { TileIcon(title.front, HeroTile(), tx - 2, y, 32); tx += 42; tw -= 42; }
        Text(title.front, m_title, tx, y + 1, tw, 32, 19, 1, true, false, true);
        m_bodyTop = kToolbarH;
        m_bodyBottom = m_height - 6;
        m_edge.Offset({Px(cx - kGutter), Px(m_bodyTop), 0});
        m_edge.Size({Px(ContentW() + 2 * kGutter), Px(22)});
    }
    Control ControlOf(Row const& row) const {
        if (row.kind == RowKind::Action) return Control::Button;
        if (row.kind != RowKind::Setting) return Control::None;
        auto const& id = row.id;
        if (IsShortcut(id)) return Control::Shortcut;
        if (id == L"glass.material") return Control::Menu;  // (a list, as more arrive)
        if (SliderRange(id).max > 0) return Control::Slider;
        if (id == L"awake.until") return Control::Stepper;
        if (IsToggle(id)) return Control::Switch;
        auto options = Choices(id);
        if (!options.empty() && options.size() <= 4 && SegmentedWidth(id, options) <= std::min(300.0f, ContentW() * 0.5f)) return Control::Segmented;  // (long choices: a popup button)
        return Control::Menu;
    }
    std::vector<float> SegmentWidths(std::wstring const& id, std::vector<std::wstring> const& options) const {
        std::vector<float> widths;
        for (auto const& v : options) widths.push_back(std::max(54.0f, Measure(ValueLabel(id, v), 300, 12.5f, true).width + 26));
        return widths;
    }
    float SegmentedWidth(std::wstring const& id, std::vector<std::wstring> const& options) const {
        float total = 4;
        for (float w : SegmentWidths(id, options)) total += w;
        return total;
    }
    std::vector<std::wstring> KeyParts(std::wstring const& label) const {
        std::vector<std::wstring> parts;
        for (size_t at = 0;;) {
            auto plus = label.find(L" + ", at);
            parts.push_back(label.substr(at, plus == std::wstring::npos ? std::wstring::npos : plus - at));
            if (plus == std::wstring::npos) break;
            at = plus + 3;
        }
        return parts;
    }
    float KeyWidth(std::wstring const& key) const { return std::max(24.0f, Measure(key, 200, 12, true).width + 14); }
    float ControlWidth(Row const& row, Control control) const {
        float cw = ContentW();
        switch (control) {
        case Control::Switch: return kTrackW;
        case Control::Segmented: return SegmentedWidth(row.id, Choices(row.id));
        case Control::Slider: return std::clamp(cw * 0.42f, 180.0f, 280.0f);
        case Control::Stepper: return Measure(ValueLabel(row.id), 300, 12.5f).width + 72;
        case Control::Shortcut: {
            auto label = ValueLabel(row.id);
            if (!ParseChordText(m_model.Value(row.id).empty() ? ShortcutDefault(row.id) : m_model.Value(row.id)).Valid()) return Measure(label, 300, 12.5f).width + 48;
            float w = 12;
            for (auto const& k : KeyParts(label)) w += KeyWidth(k) + 4;
            return w + 26;
        }
        case Control::Menu: return std::clamp(Measure(ValueLabel(row.id), 300, 12.5f).width + 46, 96.0f, std::clamp(cw * 0.46f, 96.0f, 260.0f));
        case Control::Button: return ChipWidth(ButtonLabel(row));
        default: return 0;
        }
    }
    std::wstring ButtonLabel(Row const& row) const {
        return row.id.starts_with(L"button:") ? row.id.substr(7) : ToolText(L"Open", L"打开");
    }
    // The pane, as macOS System Settings': a line saying what the pane is for (a tool's own tile beside it), then
    // grouped lists on plates of glass under their section titles, with footnotes set under a group rather than in
    // cards of their own. Tools are rows of a list too (their tile, name and state, their switch), never cards in a card.
    void DrawBody() {
        float cx = ContentX(), cw = ContentW();
        Canvas cv{m_body.back, m_body.front, Layer::Body, kGutter, 0, cx, 0};
        const bool stacked = cw < 420;
        struct Slot { size_t row; float y, h, th, dh; int card; std::wstring detail; Control control; float controlW; };
        std::vector<Slot> slots;
        std::vector<D2D1_RECT_F> cards;
        auto rowDetail = [&](Row const& row) -> std::wstring {
            if (!IsShortcut(row.id)) return row.detail;
            auto chord = ShortcutDefault(row.id);
            return chord.empty() ? row.detail : ToolText(L"Default  ", L"默认  ") + ShortcutLabel(chord);
        };
        float y = 0;
        int card = -1;
        bool afterCard = false;  // a footnote tucks in under the group it belongs to
        auto closeCard = [&] { if (card >= 0) { y += 22; card = -1; afterCard = true; } };
        for (size_t i = 0; i < m_rows.size(); ++i) {
            auto const& row = m_rows[i];
            bool listed = row.kind == RowKind::Setting || row.kind == RowKind::Action || row.kind == RowKind::Module;
            if (listed) {
                if (card < 0) { cards.push_back({0, y, cw, y}); card = static_cast<int>(cards.size()) - 1; }
                float h, th = 0, dh = 0, controlW = 0;
                Control control = Control::None;
                std::wstring detail = rowDetail(row);
                if (row.kind == RowKind::Module) {
                    h = 64;
                } else {
                    control = ControlOf(row);
                    controlW = ControlWidth(row, control);
                    float textW = cw - 36 - (stacked ? 0 : controlW + 20);
                    th = Measure(row.title, textW, kTitleFont).height;
                    dh = detail.empty() ? 0 : Measure(detail, textW, kDetailFont).height;
                    h = std::max(58.0f, 15 + th + (dh > 0 ? 2 + dh : 0) + 15 + (stacked ? 42 : 0));
                }
                slots.push_back({i, y, h, th, dh, card, std::move(detail), control, controlW});
                y += h;
                cards[card].bottom = y;
                afterCard = false;
                continue;
            }
            closeCard();
            if (row.kind == RowKind::Hero) {
                if (row.detail.empty()) { afterCard = false; continue; }
                bool tile = m_search.empty() && m_page >= 100;
                float textX = tile ? 60.0f : 4.0f, textW = cw - textX - 4;
                float dh = Measure(row.detail, textW, 12.5f).height;
                float h = std::max(tile ? 44.0f : 0.0f, dh);
                slots.push_back({i, y, h, 0, dh, -1, row.detail, Control::None, 0});
                y += h + 20;
            } else if (row.kind == RowKind::Header) {
                if (y > 0 && !afterCard) y += 8;
                float th = Measure(row.title, cw - 12, 13, true).height;
                slots.push_back({i, y, th + 8, th, 0, -1, L"", Control::None, 0});
                y += th + 10;
            } else {  // a note: a footnote under the group above (or on its own), never a card
                if (afterCard) y -= 10;
                float textW = cw - 30;
                float th = row.title.empty() ? 0 : Measure(row.title, textW, 12.5f, true).height;
                float dh = row.detail.empty() ? 0 : Measure(row.detail, textW, 12).height;
                float h = th + (th > 0 && dh > 0 ? 3 : 0) + dh;
                slots.push_back({i, y, h, th, dh, -1, row.detail, Control::None, 0});
                y += h + 22;
            }
            afterCard = false;
        }
        bool bar = BannerWanted();
        m_contentHeight = y + 16 + (bar ? 74 : 0);
        // The body's hover plate and focus ring reach as far as the content does (a broad search is long).
        float2 reach{Px(m_width + 40), Px(std::max(m_contentHeight, m_height) + 40)};
        m_body.plate.Size(reach); m_body.ring.Size(reach);
        m_viewport.Offset({Px(cx - kGutter), Px(m_bodyTop), 0});
        m_viewport.Size({Px(cw + 2 * kGutter), Px(BodyH())});
        for (auto const& r : cards) Card(cv, r.left, r.top, r.right - r.left, r.bottom - r.top, 22);
        int lastCard = -1;
        for (auto const& s : slots) {
            auto const& row = m_rows[s.row];
            if (row.kind == RowKind::Header) {
                Text(cv.front, row.title, 6 + cv.vx, s.y + 2, cw - 12, s.th + 4, 12.5f, 0.82f, true, true);
                continue;
            }
            if (row.kind == RowKind::Hero) {
                bool tile = m_search.empty() && m_page >= 100;
                if (tile) TileIcon(cv.front, HeroTile(), 2 + cv.vx, s.y, 44);
                float textX = tile ? 60.0f : 4.0f;
                Text(cv.front, s.detail, textX + cv.vx, s.y + (tile ? std::max(0.0f, (44 - s.dh) / 2) : 0), cw - textX - 4, s.dh + 4, 12.5f, 0.88f, false, true);
                continue;
            }
            if (row.kind == RowKind::Note) {
                Icon(cv.front, row.glyph ? row.glyph : L"\xE946", 12, 4 + cv.vx, s.y, 20, s.th > 0 ? s.th : 20, 0.75f);
                if (s.th > 0) Text(cv.front, row.title, 28 + cv.vx, s.y, cw - 30, s.th + 4, 12.5f, 0.92f, true, true);
                if (s.dh > 0) Text(cv.front, s.detail, 28 + cv.vx, s.y + s.th + (s.th > 0 ? 3 : 0), cw - 30, s.dh + 4, 12, 0.85f, false, true);
                continue;
            }
            // A row of a group: a hairline between rows, inset as macOS's.
            if (s.card == lastCard) Plate(cv.back, (row.kind == RowKind::Module ? 58.0f : 18.0f) + cv.vx, s.y, cw - (row.kind == RowKind::Module ? 76.0f : 36.0f), 1, 0.5f, 0x0EFFFFFF);
            lastCard = s.card;
            if (row.kind == RowKind::Module) { DrawModuleRow(cv, row, s.y, cw, s.h); continue; }
            float textW = cw - 36 - (stacked ? 0 : s.controlW + 20);
            float block = s.th + (s.dh > 0 ? 2 + s.dh : 0);
            float ty = s.y + (s.h - (stacked ? 42 : 0) - block) / 2;
            Text(cv.front, row.title, 18 + cv.vx, ty, textW, s.th + 4, kTitleFont, 1);
            if (s.dh > 0) Text(cv.front, s.detail, 18 + cv.vx, ty + s.th + 2, textW, s.dh + 4, kDetailFont, 0.8f);
            if (auto const* def = row.kind == RowKind::Setting ? FindYDeskSetting(row.id) : nullptr; def && def->restart) RestartBadge(cv, row.title, 18, ty, textW);
            float right = cw - 18, mid = stacked ? s.y + s.h - 14 - 15 : s.y + s.h / 2;
            float left = stacked ? 18.0f : right - s.controlW;
            DrawControl(cv, row, s.control, left, mid, s.controlW);
        }
    }
    // A tool as a row: its coloured tile, its name and state (its shortcut), its switch, and the way into its page.
    void DrawModuleRow(Canvas const& cv, Row const& row, float y, float w, float h) {
        TileIcon(cv.front, ToolTile(row.id), 14 + cv.vx, y + (h - 36) / 2, 36);
        bool hasSwitch = row.id != L"awake";
        float tx = 62, tw = w - tx - (hasSwitch ? kTrackW + 56 : 40);
        float th = 21, dh = row.detail.empty() ? 0 : 18.0f, ty = y + (h - th - 1 - dh) / 2;
        Text(cv.front, row.title, tx + cv.vx, ty, tw, th + 3, kTitleFont, 1, false, false, true);
        if (dh > 0) Text(cv.front, row.detail, tx + cv.vx, ty + th + 1, tw, dh + 3, 11.5f, 0.8f, false, false, true);
        if (hasSwitch) SwitchControl(cv, row.id + L".enabled", w - 40 - kTrackW, y + h / 2);
        Icon(cv.front, L"\xE76C", 10, w - 34 + cv.vx, y, 20, h, 0.55f);
        auto action = row.action;
        auto& hit = AddHit(cv, 4, y + 3, w - 8, h - 6, [action](int) { if (action) action(); }, 10);
        hit.key = L"tool:" + row.id;
    }
    // "Restart" beside a setting's name: it takes effect once YDesk restarts.
    void RestartBadge(Canvas const& cv, std::wstring const& title, float x, float y, float textW) {
        std::wstring label = ToolText(L"Restart", L"需重启");
        float titleW = Measure(title, 2000, kTitleFont).width, bw = Measure(label, 200, 10.5f).width + 12;
        if (titleW + 8 + bw > textW) return;  // (a long name: no room on its line)
        float bx = x + titleW + 8, by = y + 2;
        Plate(cv.front, bx + cv.vx, by, bw, 17, 8.5f, 0x3CFFC2A0);
        Text(cv.front, label, bx + 6 + cv.vx, by + 0.5f, bw, 17, 10.5f, 0.95f);
    }
    void DrawControl(Canvas const& cv, Row const& row, Control control, float x, float mid, float w) {
        auto const& id = row.id;
        switch (control) {
        case Control::Switch: SwitchControl(cv, id, x, mid); break;
        case Control::Segmented: Segmented(cv, id, x, mid); break;
        case Control::Slider: Slider(cv, id, x, mid, w); break;
        case Control::Stepper: Stepper(cv, id, x, mid, w); break;
        case Control::Shortcut: Keycaps(cv, id, x, mid, w); break;
        case Control::Menu: {
            float cx = ContentX();
            Chip(cv, ValueLabel(id), x, mid - 15, w, [this, id, left = cx + x, right = cx + x + w, top = mid - 15](int d) {
                if (d == 0 && !Choices(id).empty()) {
                    float y = m_bodyTop + top - m_scroll;  // (where the button is now, as scrolled)
                    OpenChoices(id, {left, y, right, y + 30});
                } else Change(id, d == 0 ? 1 : d);
            }, L"\xE70D");
            m_hits.back().adjustable = true;
            break;
        }
        case Control::Button: {
            auto label = ButtonLabel(row);
            bool update = label == UpdateButton();
            if (update && UpdateBusy()) {  // (no second click while it works; the keyboard stays on it)
                BusyChip(cv, label, x, mid - 15, w);
                AddHit(cv, x, mid - 15, w, 30, [](int) {}, 15, Hover::None).key = L"update";
                break;
            }
            auto action = row.action;
            Chip(cv, label, x, mid - 15, w, [action](int) { if (action) action(); }, L"\xE76C");
            if (update) m_hits.back().key = L"update";
            break;
        }
        default: break;
        }
    }
    // The switch: a 50 x 28 track (YDesk blue when on) and a wide white pill of a knob. Held, the knob becomes a clear
    // glass lens a size larger, which can be dragged along the track; let go, it springs to the side it is nearer to
    // (a plain click flips it), squashing as it lands, while the track's colour follows.
    static constexpr float kHeldW = 46, kHeldH = 36, kHeldInside = 0.70f;  // the held knob: past the track all round; the track inside it, smaller
    static constexpr float kTrackW = 46, kTrackH = 26, kKnobW = 28, kKnobH = 22, kTravel = kTrackW - 4 - kKnobW;
    void SwitchControl(Canvas const& cv, std::wstring const& id, float x, float mid) {
        float y = mid - kTrackH / 2;
        bool on = m_model.Value(id) != L"0";
        Switch(cv.front, id, x + cv.vx, y + cv.vy, on);
        auto& hit = AddHit(cv, x - 4, y - 4, kTrackW + 8, kTrackH + 8, [this, id](int d) {
            // A click flips it; Left and Right set it off and on (so a held arrow key does not switch a module over and over).
            bool on = m_model.Value(id) != L"0", want = d == 0 ? !on : d > 0;
            if (want == on) return;
            m_animSwitch = id; m_animFromOffset = on ? kTravel : 0; SetValue(id, want ? L"1" : L"0");
        }, (kTrackH + 8) / 2);
        hit.adjustable = true;
        hit.sw = id;
    }
    // The held knob (macOS 26, the user's reference video): a clear capsule with a faint grey body, a fine line of light (brightest
    // at its top left, with a trace of `glow`, the colour it covers), a soft shadow, and the white of the resting pill fading off it.
    // Returns the clipped layer inside it, in the lens's own coordinates.
    wuc::ContainerVisual Lens(wuc::ContainerVisual const& lens, float lw, float lh, float restW, float restH, unsigned glow) {
        auto const& c = m_gpu.Compositor();
        lens.Size({Px(lw), Px(lh)});
        for (int i = 3; i > 0; --i) Plate(lens, -i * 1.2f, 1.5f - i * 0.6f, lw + i * 2.4f, lh + i * 1.8f, lh / 2 + i, 0x0A000000);
        auto clip = c.CreateContainerVisual();
        clip.Size({Px(lw), Px(lh)});
        auto shape = c.CreateRoundedRectangleGeometry();
        shape.Size({Px(lw), Px(lh)}); shape.CornerRadius({Px(lh / 2), Px(lh / 2)});
        clip.Clip(c.CreateGeometricClip(shape));
        lens.Children().InsertAtTop(clip);
        Plate(clip, 0, 0, lw, lh, lh / 2, 0x16FFFFFF);
        auto content = c.CreateContainerVisual();
        content.Size({Px(lw), Px(lh)});
        clip.Children().InsertAtTop(content);
        auto stroke = [&](float width, std::initializer_list<std::pair<float, unsigned>> stops) {
            auto line = c.CreateRoundedRectangleGeometry();
            line.Offset({Px(width / 2), Px(width / 2)});
            line.Size({Px(lw - width), Px(lh - width)});
            line.CornerRadius({Px((lh - width) / 2), Px((lh - width) / 2)});
            auto brush = c.CreateLinearGradientBrush();
            brush.StartPoint({0.1f, 0}); brush.EndPoint({0.9f, 1});
            for (auto const& [at, color] : stops) brush.ColorStops().Append(c.CreateColorGradientStop(at, Argb(color)));
            auto sprite = c.CreateSpriteShape(line);
            sprite.StrokeBrush(brush);
            sprite.StrokeThickness(Px(width));
            auto v = c.CreateShapeVisual();
            v.Size({Px(lw), Px(lh)});
            v.Shapes().Append(sprite);
            lens.Children().InsertAtTop(v);
        };
        unsigned rgb = glow & 0xFFFFFF;
        stroke(2.6f, {{0.0f, 0x30000000 | rgb}, {0.5f, 0x10FFFFFF}, {1.0f, 0x28000000 | rgb}});
        stroke(1.0f, {{0.0f, 0xF0EAF4FF}, {0.32f, 0x8CE4F0FF}, {0.6f, 0x34FFFFFF}, {1.0f, 0x7AFFFFFF}});
        // Pressed: from the white pill, swelling, its white gone within a moment.
        auto white = Plate(lens, 0, 0, lw, lh, lh / 2, 0xFFFFFFFF);
        auto fade = c.CreateScalarKeyFrameAnimation();
        fade.InsertKeyFrame(0.0f, 0.95f); fade.InsertKeyFrame(1.0f, 0.0f, Ease());
        fade.Duration(std::chrono::milliseconds(260));
        white.Opacity(0);
        white.StartAnimation(L"Opacity", fade);
        lens.CenterPoint({Px(lw / 2), Px(lh / 2), 0});
        auto grow = c.CreateVector3KeyFrameAnimation();
        grow.InsertKeyFrame(0.0f, {restW / lw, restH / lh, 1});
        grow.InsertKeyFrame(0.55f, {1.06f, 1.05f, 1}, Ease());
        grow.InsertKeyFrame(1.0f, {1, 1, 1}, Ease());
        grow.Duration(std::chrono::milliseconds(300));
        lens.StartAnimation(L"Scale", grow);
        return content;
    }
    // A track with the lens's shape taken out of it: inside the lens only what the lens shows is drawn.
    void CutTrack(float lensX) {  // (lensX: the lens's left, in the track's coordinates)
        if (!m_lensTrack) return;
        auto* f = m_gpu.D2DFactory();
        auto pill = [&](float x, float y, float w, float h) { return D2D1::RoundedRect(D2D1::RectF(Px(x), Px(y), Px(x + w), Px(y + h)), Px(h / 2), Px(h / 2)); };
        winrt::com_ptr<ID2D1RoundedRectangleGeometry> track, lens;
        winrt::com_ptr<ID2D1PathGeometry> path;
        winrt::com_ptr<ID2D1GeometrySink> sink;
        if (FAILED(f->CreateRoundedRectangleGeometry(pill(0, 0, kTrackW, kTrackH), track.put())) ||
            FAILED(f->CreateRoundedRectangleGeometry(pill(lensX, (kTrackH - kHeldH) / 2, kHeldW, kHeldH), lens.put())) ||
            FAILED(static_cast<ID2D1Factory*>(f)->CreatePathGeometry(path.put())) || FAILED(path->Open(sink.put()))) return;
        track->CombineWithGeometry(lens.get(), D2D1_COMBINE_MODE_EXCLUDE, nullptr, sink.get());
        if (FAILED(sink->Close())) return;
        auto const& c = m_gpu.Compositor();
        m_lensTrack.Clip(c.CreateGeometricClip(c.CreatePathGeometry(wuc::CompositionPath(winrt::make<PathSource>(path.as<ID2D1Geometry>())))));
    }
    static winrt::Windows::UI::Color Mix(unsigned a, unsigned b, float t) {
        auto ch = [&](int s) { return static_cast<uint8_t>(std::lround(((a >> s) & 0xFF) * (1 - t) + ((b >> s) & 0xFF) * t)); };
        return {ch(24), ch(16), ch(8), ch(0)};
    }
    void Switch(wuc::ContainerVisual const& root, std::wstring const& id, float x, float y, bool on) {
        auto const& c = m_gpu.Compositor();
        auto track = c.CreateColorBrush(Argb(on ? kAccent : kTrackOff));
        if (m_animSwitch == id) {
            track.Color(Argb(on ? kTrackOff : kAccent));
            auto fade = c.CreateColorKeyFrameAnimation();
            fade.InsertKeyFrame(1.0f, Argb(on ? kAccent : kTrackOff), Ease());
            fade.InterpolationColorSpace(wuc::CompositionColorSpace::Rgb);  // (the default passes through purple)
            fade.Duration(std::chrono::milliseconds(220));
            track.StartAnimation(L"Color", fade);
        }
        auto trackPlate = Plate(root, x, y, kTrackW, kTrackH, kTrackH / 2, track);  // (flat: no shade in it)
        float rest = on ? kTravel : 0, kx = x + 2 + rest, ky = y + 2;
        if (m_pressedSwitch == id) {
            // The lens, in a layer of its own so a drag moves it without drawing the page again.
            auto lens = c.CreateContainerVisual();
            float lx = kx + kKnobW / 2 - kHeldW / 2, ly = ky + kKnobH / 2 - kHeldH / 2;
            lens.Offset({Px(lx), Px(ly), 0});
            auto mag = Lens(lens, kHeldW, kHeldH, kKnobW, kKnobH, on ? kAccent : 0xFFFFFF);
            auto inside = c.CreateContainerVisual();  // the track seen through it: smaller, with a band of the lens around it
            inside.Size({Px(kTrackW), Px(kTrackH)});
            inside.CenterPoint({Px(kHeldW / 2 - (x - lx)), Px(kHeldH / 2 - (y - ly)), 0});
            inside.Scale({kHeldInside, kHeldInside, 1});
            Plate(inside, 0, 0, kTrackW, kTrackH, kTrackH / 2, track);
            inside.Offset({Px(x - lx), Px(y - ly), 0});
            mag.Children().InsertAtTop(inside);
            root.Children().InsertAtTop(lens);
            m_lens = lens;
            m_lensMag = inside;
            m_lensTrack = trackPlate;
            m_lensBrush = track;
            m_lensMagX = x - lx;
            m_lensBaseX = lx;
            m_lensTop = ly;
            CutTrack(lx - x);
            m_lensRest = rest;
            return;
        }
        auto knob = c.CreateContainerVisual();
        knob.Offset({Px(kx), Px(ky), 0});
        knob.Size({Px(kKnobW), Px(kKnobH)});
        Plate(knob, 0, 1.5f, kKnobW, kKnobH, kKnobH / 2, 0x30000000);  // the knob's shadow
        Plate(knob, 0, 0, kKnobW, kKnobH, kKnobH / 2, 0xFFFFFFFF);
        root.Children().InsertAtTop(knob);
        if (m_animSwitch == id) {
            float fromX = x + 2 + std::clamp(m_animFromOffset, 0.0f, kTravel);
            knob.Offset({Px(fromX), Px(ky), 0});
            Spring(knob, {Px(kx), Px(ky), 0}, 0.55f, 40);
            auto squash = c.CreateVector3KeyFrameAnimation();
            squash.InsertKeyFrame(0.0f, {1.18f, 1.18f, 1});
            squash.InsertKeyFrame(0.4f, {1.16f, 0.86f, 1});
            squash.InsertKeyFrame(1.0f, {1, 1, 1});
            squash.Duration(std::chrono::milliseconds(320));
            knob.CenterPoint({Px(kKnobW / 2), Px(kKnobH / 2), 0});
            knob.StartAnimation(L"Scale", squash);
        }
    }
    // Two to four choices side by side; the chosen one sits under a pill of glass that springs to another.
    void Segmented(Canvas const& cv, std::wstring const& id, float x, float mid) {
        auto const& c = m_gpu.Compositor();
        auto options = Choices(id);
        auto widths = SegmentWidths(id, options);
        float total = SegmentedWidth(id, options), h = 30, y = mid - h / 2;
        Plate(cv.back, x + cv.vx, y, total, h, h / 2, 0x26FFFFFF);
        Plate(cv.back, x + cv.vx, y, total, h * 0.5f, h / 4, TopLit(c, 0x14000000, 0x00000000));
        auto current = m_model.Value(id);
        size_t chosen = std::find(options.begin(), options.end(), current) - options.begin();
        if (chosen >= options.size()) chosen = 0;
        float at = x + 2;
        for (size_t i = 0; i < chosen; ++i) at += widths[i];
        auto thumb = c.CreateContainerVisual();
        float tw = widths[chosen], th = h - 4;
        thumb.Size({Px(tw), Px(th)});
        thumb.CenterPoint({Px(tw / 2), Px(th / 2), 0});
        Plate(thumb, 0, 1, tw, th, th / 2, 0x26000000);
        Plate(thumb, 0, 0, tw, th, th / 2, TopLit(c, 0x62FFFFFF, 0x38FFFFFF));
        FolderRim edge; edge.Make(c, Px(1)); edge.Place(0, 0, Px(tw), Px(th), Px(th / 2)); edge.visual.Opacity(0.85f);
        thumb.Children().InsertAtTop(edge.visual);
        thumb.Offset({Px(at + cv.vx), Px(y + 2), 0});
        cv.back.Children().InsertAtTop(thumb);
        if (m_animSegment == id) {
            thumb.Offset({Px(m_segmentFromX + cv.vx), Px(y + 2), 0});
            Spring(thumb, {Px(at + cv.vx), Px(y + 2), 0}, 0.62f, 48);
            Squash(thumb, 1.08f, 360);
        }
        float sx = x + 2;
        for (size_t i = 0; i < options.size(); ++i) {
            bool on = i == chosen;
            auto label = ValueLabel(id, options[i]);
            auto ts = Measure(label, 300, 12.5f, on);
            Text(cv.front, label, sx + (widths[i] - ts.width) / 2 + cv.vx, mid - ts.height / 2, ts.width + 4, ts.height + 2, 12.5f, on ? 1.0f : 0.8f, on);
            auto& hit = AddHit(cv, sx, y, widths[i], h, [this, id, value = options[i], from = at](int d) {
                m_animSegment = id; m_segmentFromX = from; m_error.clear();
                if (d == 0) { if (m_model.Value(id) != value) SetValue(id, value); }
                else Change(id, d);
            }, (h - 4) / 2, on ? Hover::None : Hover::Plate);
            hit.plate = {hit.rect.left + 2, hit.rect.top + 2, hit.rect.right - 2, hit.rect.bottom - 2};
            hit.adjustable = true;
            sx += widths[i];
        }
    }
    // A slider: a thin track, filled in YDesk blue up to the knob; held, the knob turns into a lens that follows the
    // pointer (the value beside it follows too) and the value is set when let go.
    static constexpr float kLensW = 48, kLensH = 30;  // the held slider knob, a lens
    void Slider(Canvas const& cv, std::wstring const& id, float x, float mid, float w) {
        auto const& c = m_gpu.Compositor();
        Range range = SliderRange(id);
        bool dragging = m_sliderId == id;
        int value = dragging ? m_sliderValue : std::clamp(_wtoi(m_model.Value(id).c_str()), range.min, range.max);
        float labelW = 52, trackX = x + 11, trackW = w - labelW - 22;
        float t = static_cast<float>(value - range.min) / std::max(1, range.max - range.min);
        float vx = cv.vx;
        Plate(cv.front, trackX + vx, mid - 2, trackW, 4, 2, 0x36FFFFFF);
        auto fill = c.CreateSpriteVisual();
        fill.Brush(c.CreateColorBrush(Argb(kAccent)));
        auto fillShape = c.CreateRoundedRectangleGeometry();
        float fw = std::max(4.0f, trackW * t);
        fillShape.Size({Px(fw), Px(4)}); fillShape.CornerRadius({Px(2), Px(2)});
        fill.Clip(c.CreateGeometricClip(fillShape));
        fill.Offset({Px(trackX + vx), Px(mid - 2), 0});
        fill.Size({Px(fw), Px(4)});
        cv.front.Children().InsertAtTop(fill);
        auto knob = c.CreateContainerVisual();
        float kw = dragging ? kLensW : 34.0f, kh = dragging ? kLensH : 22.0f;  // (macOS 26: a wide white pill; held, a wider lens)
        float kx = trackX + trackW * t - kw / 2 + vx, ky = mid - kh / 2;
        if (dragging) {
            auto mag = Lens(knob, kw, kh, 34.0f, 22.0f, kAccent);
            // The fill runs through at its own thickness to a round end; where it enters, the edge bends it outward.
            winrt::com_ptr<ID2D1GeometrySink> sink;
            winrt::com_ptr<ID2D1PathGeometry> path;
            if (SUCCEEDED(static_cast<ID2D1Factory*>(m_gpu.D2DFactory())->CreatePathGeometry(path.put())) && SUCCEEDED(path->Open(sink.put()))) {
                auto at = [&](float px, float py) { return D2D1::Point2F(Px(px), Px(py)); };
                float m = kh / 2;
                sink->BeginFigure(at(1.2f, m - 6.5f), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddBezier({at(3.0f, m - 2.6f), at(5.5f, m - 2), at(10, m - 2)});
                sink->AddLine(at(10, m + 2));
                sink->AddBezier({at(5.5f, m + 2), at(3.0f, m + 2.6f), at(1.2f, m + 6.5f)});
                sink->AddBezier({at(0.4f, m + 3), at(0.4f, m - 3), at(1.2f, m - 6.5f)});
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                auto flare = c.CreateSpriteShape(c.CreatePathGeometry(wuc::CompositionPath(winrt::make<PathSource>(path.as<ID2D1Geometry>()))));
                flare.FillBrush(c.CreateColorBrush(Argb(kAccent)));
                m_sliderFlare = c.CreateShapeVisual();
                m_sliderFlare.Size({Px(kw), Px(kh)});
                m_sliderFlare.Shapes().Append(flare);
                m_sliderFlare.IsVisible(trackW * t > kw / 2);
                mag.Children().InsertAtTop(m_sliderFlare);
            }
        } else {
            Plate(knob, 0, 1.5f, kw, kh, kh / 2, 0x34000000);
            Plate(knob, 0, 0, kw, kh, kh / 2, 0xFFFFFFFF);
        }
        knob.Offset({Px(kx), Px(ky), 0});
        cv.front.Children().InsertAtTop(knob);
        auto label = Text(cv.front, ValueLabel(id, std::to_wstring(value)), trackX + trackW + 14 + vx, mid - 10, labelW, 22, 12.5f, 0.92f, true);
        if (dragging) {
            m_sliderKnob = knob; m_sliderFill = fill; m_sliderFillShape = fillShape; m_sliderLabel = label; m_sliderCanvas = cv.front;
            m_sliderTrackX = trackX + vx; m_sliderTrackW = trackW; m_sliderMid = mid; m_sliderLabelX = trackX + trackW + 14 + vx;
        }
        auto& hit = AddHit(cv, x, mid - 16, w - labelW, 32, [this, id](int d) { if (d) StepSlider(id, d); }, 16, Hover::None);
        hit.adjustable = true;
        hit.slider = id;
        hit.trackX = trackX + cv.hx;
        hit.trackW = trackW;
    }
    void StepSlider(std::wstring const& id, int direction) {
        Range range = SliderRange(id);
        int step = id == L"colorpicker.history" ? 5 : range.step;
        int value = std::clamp(_wtoi(m_model.Value(id).c_str()) + (direction < 0 ? -step : step), range.min, range.max);
        // Stepped by the keyboard (perhaps held): shown at once, saved once it rests.
        m_model.Set(id, std::to_wstring(value)); m_error.clear(); Render();
        m_commitDue = true;
        SetTimer(m_hwnd, kCommitTimer, 400, nullptr);
    }
    void FlushCommit() {
        if (!m_commitDue) return;
        m_commitDue = false;
        KillTimer(m_hwnd, kCommitTimer);
        Commit();
    }
    int SliderValueAt(float panelX) const {
        Range range = SliderRange(m_sliderId);
        float t = std::clamp((panelX - m_sliderPanelX) / std::max(1.0f, m_sliderPanelW), 0.0f, 1.0f);
        int value = range.min + static_cast<int>(std::round(t * (range.max - range.min) / range.step)) * range.step;
        return std::clamp(value, range.min, range.max);
    }
    void BeginSlider(Hit const& hit, float panelX) {
        m_sliderId = hit.slider;
        m_sliderPanelX = hit.trackX; m_sliderPanelW = hit.trackW;
        m_sliderValue = SliderValueAt(panelX);
        Render();
    }
    void DragSlider(float panelX) {
        int value = SliderValueAt(panelX);
        if (value == m_sliderValue || !m_sliderKnob) return;
        m_sliderValue = value;
        Range range = SliderRange(m_sliderId);
        float t = static_cast<float>(value - range.min) / std::max(1, range.max - range.min);
        float fw = std::max(4.0f, m_sliderTrackW * t);
        float kx = m_sliderTrackX + m_sliderTrackW * t - kLensW / 2, ky = m_sliderMid - kLensH / 2;
        m_sliderKnob.Offset({Px(kx), Px(ky), 0});  // (moved at once, with what it magnifies, so the two stay together)
        m_sliderFill.Size({Px(fw), Px(4)});
        m_sliderFillShape.Size({Px(fw), Px(4)});
        if (m_sliderFlare) m_sliderFlare.IsVisible(m_sliderTrackW * t > kLensW / 2);
        if (m_sliderLabel) m_sliderCanvas.Children().Remove(m_sliderLabel);
        m_sliderLabel = Text(m_sliderCanvas, ValueLabel(m_sliderId, std::to_wstring(value)), m_sliderLabelX, m_sliderMid - 10, 52, 22, 12.5f, 0.92f, true);
    }
    void EndSlider() {
        if (m_sliderId.empty()) return;
        auto id = std::move(m_sliderId); m_sliderId.clear();
        SetValue(id, std::to_wstring(m_sliderValue));
    }
    // A time stepped with arrows on either side (Keep awake until).
    void Stepper(Canvas const& cv, std::wstring const& id, float x, float mid, float w) {
        float h = 30, y = mid - h / 2;
        Plate(cv.back, x + cv.vx, y, w, h, h / 2, m_chipFill);
        Rim(cv.back, x + cv.vx, y, w, h, h / 2, 0.45f);
        auto label = ValueLabel(id);
        auto ts = Measure(label, 300, 12.5f);
        Text(cv.front, label, x + (w - ts.width) / 2 + cv.vx, mid - ts.height / 2, ts.width + 4, ts.height + 2, 12.5f, 0.97f);
        Icon(cv.front, L"\xE76B", 10, x + 4 + cv.vx, y, 28, h, 0.85f);
        Icon(cv.front, L"\xE76C", 10, x + w - 32 + cv.vx, y, 28, h, 0.85f);
        AddHit(cv, x, y, 34, h, [this, id](int d) { Change(id, d == 0 ? -1 : d); }, h / 2).adjustable = true;
        AddHit(cv, x + w - 34, y, 34, h, [this, id](int d) { Change(id, d == 0 ? 1 : d); }, h / 2).adjustable = true;
    }
    // A shortcut as its keys, each a little keycap; pressing it records a new one.
    void Keycaps(Canvas const& cv, std::wstring const& id, float x, float mid, float w) {
        auto const& c = m_gpu.Compositor();
        float h = 30, y = mid - h / 2;
        Plate(cv.back, x + cv.vx, y, w, h, 11, TopLit(c, 0x22FFFFFF, 0x12FFFFFF));
        Rim(cv.back, x + cv.vx, y, w, h, 11, 0.4f);
        auto label = ValueLabel(id);
        auto value = m_model.Value(id);
        if (!ParseChordText(value.empty() ? ShortcutDefault(id) : value).Valid()) {
            Text(cv.front, label, x + 12 + cv.vx, mid - 10, w - 40, 22, 12.5f, 0.7f);
        } else {
            float kx = x + 8;
            for (auto const& key : KeyParts(label)) {
                float kw = KeyWidth(key);
                Plate(cv.front, kx + cv.vx, mid - 10.5f, kw, 21, 6, 0x2CFFFFFF);
                Plate(cv.front, kx + 1 + cv.vx, mid + 9.5f, kw - 2, 1.2f, 0.6f, 0x38000000);  // its lower edge
                auto ts = Measure(key, 200, 12, true);
                Text(cv.front, key, kx + (kw - ts.width) / 2 + cv.vx, mid - ts.height / 2 - 0.5f, ts.width + 4, ts.height + 2, 12, 1, true);
                kx += kw + 4;
            }
        }
        Icon(cv.front, L"\xE70F", 10.5f, x + w - 26 + cv.vx, y, 22, h, 0.72f);
        AddHit(cv, x, y, w, h, [this, id](int) { BeginShortcutEdit(id); }, 11);
    }
    // The bar at the bottom: a floating pill of glass while a restart is due (changes that take effect once YDesk, or
    // Explorer too, restarts) or a change could not be saved.
    bool BannerWanted() const { return m_restartPending || !m_error.empty(); }
    void DrawBanner() {
        if (!BannerWanted()) { m_bannerShown = false; m_bannerRect = {}; return; }
        Canvas cv{m_over.back, m_over.front, Layer::Over};
        float cx = ContentX(), cw = ContentW();
        wchar_t const* glyph = L"\xE72C"; unsigned tint = 0xFFFF9F0A;
        std::wstring status;
        struct Button { std::wstring label; std::function<void(int)> action; bool accent; };
        std::vector<Button> buttons;
        if (!m_error.empty()) {
            glyph = L"\xE7BA"; tint = 0xFFE5484D; status = m_error;
            buttons.push_back({ToolText(L"Undo", L"放弃更改"), [this](int) { m_model.Discard(); m_model.Reload(); m_snapWant = -1; m_error.clear(); Render(); }, false});
            buttons.push_back({ToolText(L"Try again", L"重试"), [this](int) { Commit(); }, true});
        } else {
            status = m_explorerPending ? ToolText(L"Takes effect after YDesk and Explorer restart.", L"重启 YDesk 和资源管理器后生效。")
                                       : ToolText(L"Takes effect after YDesk restarts.", L"重启 YDesk 后生效。");
            buttons.push_back({ToolText(L"Later", L"稍后"), [this](int) { m_restartPending = false; m_explorerPending = false; Render(); }, false});
            buttons.push_back({m_explorerPending ? ToolText(L"Restart both", L"一起重启") : ToolText(L"Restart YDesk", L"重启 YDesk"), [this](int) {
                WhenSettled([this] {
                    bool both = m_explorerPending;
                    m_restartPending = false; m_explorerPending = false; Render();  // (done: the bar goes)
                    if (both && onRestartAll) onRestartAll(); else if (onRestart) onRestart();
                });
            }, true});
        }
        float buttonsW = 0;
        for (auto const& b : buttons) buttonsW += ChipWidth(b.label, false) + 8;
        float bw = std::min(cw, std::max(340.0f, Measure(status, 600, 12.5f).width + buttonsW + 76)), bh = 52;
        float bx = cx + (cw - bw) / 2, by = m_height - 16 - bh;
        OverlayGlass(cv.back, bx, by, bw, bh, bh / 2);
        Plate(cv.front, bx + 11, by + 11, 30, 30, 15, tint);
        Icon(cv.front, glyph, 12.5f, bx + 11, by + 11, 30, 30, 1, false);
        float tx = bx + 52, tw = bw - 52 - buttonsW - 12;
        float th = Measure(status, tw, 12.5f).height;
        Text(cv.front, status, tx, by + (bh - th) / 2 - 1, tw, th + 4, 12.5f, 0.97f);
        float x = bx + bw - 11;
        for (size_t i = buttons.size(); i-- > 0;) {
            float w = ChipWidth(buttons[i].label, false);
            x -= w;
            Chip(cv, buttons[i].label, x, by + 11, w, buttons[i].action, nullptr, buttons[i].accent, 30);
            x -= 8;
        }
        m_bannerRect = {bx, by, bx + bw, by + bh};
        if (!m_bannerShown) {
            m_over.root.StopAnimation(L"Offset");
            m_over.root.Offset({0, Px(26), 0});
            Spring(m_over.root, {0, 0, 0}, 0.7f, 50);
            m_over.root.Opacity(0);
            Animate(m_over.root, L"Opacity", 1.0f, 180);
        }
        m_bannerShown = true;
    }

    // ---- changes take effect at once (as in macOS and PowerToys) ---------------------------------------------------
    // The tools that run inside Explorer or other apps ask once before they are switched on.
    static std::wstring ClassicMenuRestartNotice() {
        return ToolText(L"Finish any file operations before restarting Explorer. Open folder locations will be reopened where possible.",
                        L"请先完成正在进行的文件操作。重启后会尽量重新打开原来的文件夹位置。");
    }
    // What switching a setting on does beyond YDesk itself (empty: nothing to ask about).
    static std::wstring OnConsequence(std::wstring const& id) {
        if (id == L"filesizes.enabled" || id == L"resredirect.enabled" || id == L"folderpicker.enabled")
            return ToolText(L"It runs inside Explorer or other apps, through YDesk's adapter, from the moment it is on. Switching it off unloads it.",
                            L"开启后，它会立即通过 YDesk 的适配器在资源管理器或其他应用内运行。关闭即卸载。");
        for (auto const& p : kPackages)
            if (id == std::wstring(p.id) + L".enabled")
                return ToolText(L"Its signed package is installed for your account now (no admin rights). Switching it off removes it.",
                                L"开启后会立即为当前账户安装它的已签名包（无需管理员权限）。关闭即移除。");
        if (id == L"classicmenu.enabled")
            return ToolText(L"A per-user Windows override is set now. Explorer windows already open need Explorer restarted. Switching it off removes it.",
                            L"开启后会立即设置一项当前用户的 Windows 覆盖项，已打开的资源管理器窗口需重启资源管理器。关闭即移除。");
        return L"";
    }
    void SetValue(std::wstring const& id, std::wstring value) {
        if (id == L"classicmenu.enabled" && onClassicMenuRestart) {
            if (m_classicMenuProcess || value == m_model.Value(id)) { Render(); return; }
            bool enabled = value == L"1";
            AskFirst(enabled ? ToolText(L"Use the classic context menu?", L"切换到经典右键菜单吗？") :
                               ToolText(L"Use the Windows 11 context menu?", L"切换到 Windows 11 右键菜单吗？"),
                ClassicMenuRestartNotice(), ToolText(L"Switch and restart", L"切换并重启"),
                [this, id, value] { m_model.Set(id, value); m_error.clear(); Commit(); });
            return;
        }
        if (value == L"1" && m_model.Value(id) != L"1") {
            if (auto consequence = OnConsequence(id); !consequence.empty()) {
                AskFirst(ToolText(L"Turn this on?", L"要开启吗？"), std::move(consequence), ToolText(L"Turn on", L"开启"),
                    [this, id, value] { m_model.Set(id, value); m_error.clear(); Commit(); });
                return;
            }
        }
        if (!m_model.Set(id, std::move(value))) { Render(); return; }
        m_error.clear();
        Commit();
    }
    // Saves what changed and tells YDesk (which applies it live); draws again either way.
    void Commit() { if (Pending()) Apply(); else Render(); }
    bool Apply() {
        bool restart = m_model.RestartNeeded();
        std::vector<std::wstring> changed; DWORD error{};
        if (m_snapWant >= 0) { if (Outward(L"snap bar")) SetSnapBar(m_snapWant != 0); m_snapWant = -1; m_explorerPending = true; restart = true; }
        if (m_model.Dirty() && !m_model.Save(changed, error)) {
            m_error = error == ERROR_SHARING_VIOLATION ? ToolText(L"Settings changed elsewhere. Undo, or close and reopen.", L"设置已在别处更改。可放弃更改，或关闭后重新打开。") :
                ToolText(L"Could not save this change.", L"无法保存这项更改。");
            Render(); return false;
        }
        m_restartPending = m_restartPending || restart;
        for (auto const& id : changed) {
            if (id == L"glass.mode") {
                if (!SettingsLab()) SetGlassMode(CurrentGlassMode());
                ApplyMaterial();
                RedrawGlass();
            }
            if (id == L"glass.material" || id == L"text.color") {
                if (id == L"text.color") { Sleep(420); m_inkCache.clear(); m_glyphCache.clear(); }  // (BlackInk reads again every 400 ms)
                // One material, one look everywhere, at once (user, 2026-11-29): this window's glass is made again, and YDesk
                // restarts so every surface it draws is made again too (it then restarts Win+A's, Win+N's and the input
                // panels' hosts, control_center_loader.h).
                ++MaterialEpoch();
                Rebuild();
                Switch();
            }
            if (id == L"fancyzones.restoresize" && Outward(L"fancyzones restoresize")) PatchFancyZonesRestore(m_model.Value(id) != L"0");
            if (onChanged) onChanged(id);
            if (id == L"classicmenu.enabled") StartClassicMenuRestart();
        }
        m_error.clear();
        Render(); return true;
    }
    // Runs `next` at once with nothing unsaved (always, unless a save failed); else asks first.
    void WhenSettled(std::function<void()> next) {
        if (!Pending()) { next(); return; }
        m_sheetNext = std::move(next);
        m_sheet = true;
        m_focus = -1;
        Render();
    }
    // A question in the window: `ok` runs `action`, Cancel leaves everything as it was.
    void AskFirst(std::wstring title, std::wstring text, std::wstring ok, std::function<void()> action) {
        m_askTitle = std::move(title); m_askText = std::move(text); m_askOk = std::move(ok); m_askAction = std::move(action);
        m_sheet = true;
        m_focus = -1;
        Render();
    }
    void CloseSheet() { m_sheet = false; m_sheetNext = {}; m_askTitle.clear(); m_askAction = {}; m_focus = -1; }
    void SheetChoice(int choice) {  // 0 stay, 1 don't save, 2 save (or the question's own action)
        auto next = std::move(m_sheetNext);
        auto action = std::move(m_askAction);
        bool asking = !m_askTitle.empty();
        CloseSheet();
        if (choice == 0) { Render(); return; }
        if (asking) { if (action) action(); else Render(); return; }
        if (choice == 1) { m_model.Discard(); m_snapWant = -1; m_error.clear(); Render(); if (next) next(); return; }
        if (Apply() && next) next();
    }
    void RequestClose() { FlushCommit(); WhenSettled([this] { Hide(); }); }
    // A dimmed window and a card of glass in the middle (the sheet, the shortcut editor).
    void Dialog(Canvas const& cv, float x, float y, float w, float h) {
        Plate(cv.back, 0, 0, m_width, m_height, kRadius, 0x4C000000);
        OverlayGlass(cv.back, x, y, w, h, 22);
        if (!m_sheetShown) {
            m_over.root.StopAnimation(L"Offset");
            m_over.root.Offset({0, 0, 0});
            m_over.root.Opacity(0);
            Animate(m_over.root, L"Opacity", 1.0f, 160);
            m_sheetShown = true;
        }
    }
    void DrawSheet() {
        m_hits.clear();  // keep pointer and keyboard on this sheet until it closes
        Canvas cv{m_over.back, m_over.front, Layer::Over};
        bool asking = !m_askTitle.empty();
        std::wstring title = asking ? m_askTitle : ToolText(L"Save your change?", L"要保存更改吗？");
        std::wstring text = asking ? m_askText : m_error.empty() ? ToolText(L"A change has not been saved yet.", L"有更改尚未保存。") : m_error;
        float w = std::min(440.0f, m_width - 48.0f), textH = Measure(text, w - 94, 12.5f).height;
        float h = std::max(150.0f, 50 + textH + 72), x = (m_width - w) / 2, y = (m_height - h) / 2;
        Dialog(cv, x, y, w, h);
        TileIcon(cv.front, asking ? Tile{L"\xE946", 0xFFFFBA4F, 0xFFF0850C, L"info"} : Tile{L"\xE70F", 0xFF5DBBFF, 0xFF1478EE, L"edit"}, x + 22, y + 22, 36);
        Text(cv.front, title, x + 72, y + 22, w - 94, 26, 16, 1, true);
        Text(cv.front, text, x + 72, y + 50, w - 94, textH + 4, 12.5f, 0.8f);
        float by = y + h - 50, bx = x + w - 20;
        struct Button { std::wstring label; int choice; bool accent; };
        std::vector<Button> buttons;
        buttons.push_back({ToolText(L"Cancel", L"取消"), 0, false});
        if (asking) buttons.push_back({m_askOk, 2, true});
        else { buttons.push_back({ToolText(L"Don't save", L"不保存"), 1, false}); buttons.push_back({ToolText(L"Save", L"保存"), 2, true}); }
        for (size_t i = buttons.size(); i-- > 0;) {
            float bw = ChipWidth(buttons[i].label, false);
            bx -= bw;
            Chip(cv, buttons[i].label, bx, by, bw, [this, choice = buttons[i].choice](int) { SheetChoice(choice); }, nullptr, buttons[i].accent, 32);
            bx -= 8;
        }
    }

    // ---- the shortcut editor -------------------------------------------------------------------------------------
    void BeginShortcutEdit(std::wstring const& id) {
        m_capturing = id;
        SetPropW(m_hwnd, kShortcutEditorProperty, reinterpret_cast<HANDLE>(1));
        m_captureValue.clear();
        m_captureInvalid = false;
        m_focus = -1;
        Render();
    }
    void EndShortcutEdit() {
        if (m_hwnd) RemovePropW(m_hwnd, kShortcutEditorProperty);
        m_capturing.clear();
        m_captureValue.clear();
        m_captureInvalid = false;
        m_focus = -1;
    }
    void SaveShortcutEdit(std::wstring const& value) {
        if (!ValidYDeskSetting(m_capturing, value)) return;
        auto id = m_capturing;
        EndShortcutEdit();
        SetValue(id, value);
    }
    void DrawShortcutEditor() {
        m_hits.clear();  // keep pointer and keyboard on this editor until it closes
        Canvas cv{m_over.back, m_over.front, Layer::Over};
        float w = std::min(470.0f, m_width - 48.0f), h = 214, x = (m_width - w) / 2, y = (m_height - h) / 2;
        Dialog(cv, x, y, w, h);
        Text(cv.front, ToolText(L"Edit shortcut", L"编辑快捷键"), x + 24, y + 20, w - 48, 28, 17, 1, true);
        auto const& prompt = m_captureInvalid ? ToolText(L"Use a modifier and another key.", L"请同时按下修饰键和另一按键。")
                                             : ToolText(L"Press the new key combination.", L"按下新的组合键。");
        Text(cv.front, prompt, x + 24, y + 52, w - 48, 24, 12.5f, m_captureInvalid ? 1.0f : 0.8f);
        // The keys, as they will be.
        float fy = y + 84, fh = 50;
        Plate(cv.back, x + 24, fy, w - 48, fh, 14, 0x16FFFFFF);
        Rim(cv.back, x + 24, fy, w - 48, fh, 14, 0.35f);
        std::wstring value = m_captureValue.empty() ? (m_model.Value(m_capturing).empty() ? ShortcutDefault(m_capturing) : m_model.Value(m_capturing)) : m_captureValue;
        auto label = ShortcutLabel(value);
        if (!ParseChordText(value).Valid()) {
            Text(cv.front, label, x + 40, fy + 14, w - 80, 24, 14, 0.7f);
        } else {
            auto keys = KeyParts(label);
            float total = 0;
            for (auto const& k : keys) total += std::max(34.0f, Measure(k, 200, 14, true).width + 20) + 8;
            float kx = x + (w - total + 8) / 2;
            for (auto const& k : keys) {
                float kw = std::max(34.0f, Measure(k, 200, 14, true).width + 20);
                Plate(cv.front, kx, fy + 10, kw, 30, 8, m_captureValue.empty() ? 0x26FFFFFF : 0x3C2F8CFF);
                Plate(cv.front, kx + 1, fy + 39, kw - 2, 1.5f, 0.75f, 0x40000000);
                auto ts = Measure(k, 200, 14, true);
                Text(cv.front, k, kx + (kw - ts.width) / 2, fy + 25 - ts.height / 2, ts.width + 4, ts.height + 2, 14, 1, true);
                kx += kw + 8;
            }
        }
        if (m_captureValue.empty())
            Text(cv.front, ToolText(L"Current", L"当前"), x + 34, fy - 1, 100, 18, 10.5f, 0.55f);
        float bottom = y + h - 48;
        auto button = [&](wchar_t const* text, float left, float width, std::function<void(int)> action, bool accent = false) {
            Chip(cv, text, left, bottom, width, std::move(action), nullptr, accent, 32);
        };
        if (!ShortcutDefault(m_capturing).empty())
            button(ToolText(L"Restore default", L"恢复默认"), x + 24, ChipWidth(ToolText(L"Restore default", L"恢复默认"), false), [this](int) {
                auto const* setting = FindYDeskSetting(m_capturing);
                if (setting) SaveShortcutEdit(setting->fallback);
            });
        // Cancel, and Save once there is a new combination, at the right.
        bool savable = !m_captureValue.empty() && !m_captureInvalid;
        float sw = ChipWidth(ToolText(L"Save", L"保存"), false), cw = ChipWidth(ToolText(L"Cancel", L"取消"), false);
        button(ToolText(L"Cancel", L"取消"), x + w - 24 - cw - (savable ? sw + 8 : 0), cw, [this](int) { EndShortcutEdit(); Render(); });
        if (savable) button(ToolText(L"Save", L"保存"), x + w - 24 - sw, sw, [this](int) { SaveShortcutEdit(m_captureValue); }, true);
    }
    void CaptureKey(UINT vk) {
        if (vk == VK_ESCAPE) { EndShortcutEdit(); Render(); return; }
        if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) return;
        ChordSpec chord;
        chord.key = vk;
        chord.modifiers = (GetKeyState(VK_CONTROL) < 0 ? MOD_CONTROL : 0) | (GetKeyState(VK_MENU) < 0 ? MOD_ALT : 0) | (GetKeyState(VK_SHIFT) < 0 ? MOD_SHIFT : 0) | ((GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) ? MOD_WIN : 0);
        if (((chord.modifiers & ~MOD_SHIFT) == 0 && vk == VK_TAB) || (!chord.modifiers && (vk == VK_UP || vk == VK_DOWN))) {
            FocusStep(vk == VK_UP || (chord.modifiers & MOD_SHIFT) ? -1 : 1);
            return;
        }
        if (!chord.modifiers && (vk == VK_RETURN || vk == VK_SPACE)) {
            if (m_focus >= 0) Activate(m_focus);
            else if (!m_captureValue.empty() && !m_captureInvalid) SaveShortcutEdit(m_captureValue);
            return;
        }
        CaptureChord(chord);
    }
    void CaptureChord(ChordSpec chord) {
        auto text = FormatChord(chord);
        m_captureInvalid = !chord.modifiers || !ValidYDeskSetting(m_capturing, text);
        if (!m_captureInvalid) m_captureValue = std::move(text);
        m_focus = -1;
        Render();
    }

    // ---- navigation, search and input ----------------------------------------------------------------------------
    bool SelectPage(std::wstring const& page) {
        if (page.empty()) return false;
        static wchar_t const* pages[] = {L"general", L"appearance", L"dock", L"statusbar", L"tools"};
        int to = -1;
        for (int i = 0; i < 5; ++i) if (page == pages[i]) to = i;
        if (page == L"processes") to = 5;
        if (iswdigit(page[0])) to = _wtoi(page.c_str());
        if (to < 0) to = ResolveToolSettingsPage(page);
        if (to < 0) return false;
        if (m_page == 4) m_toolsScroll = m_scroll;
        m_processSnapshot.reset();
        m_page = to; m_scroll = 0; m_goScroll = 0; m_focus = -1;
        m_search.clear();
        m_popover.clear();
        SetSearchActive(false, false);
        return true;
    }
    // To another pane, remembered for Back (as a browser's history; Forward is cleared).
    void Go(int page) {
        if (page != m_page) {
            m_back.push_back({m_page, m_scroll});
            if (m_back.size() > 64) m_back.erase(m_back.begin());
            m_forward.clear();
        }
        Navigate({page, page == m_page ? m_scroll : 0.0f});
    }
    void Navigate(Visit to) {
        if (m_page == 4) m_toolsScroll = m_scroll;
        if (m_page != to.page) m_processSnapshot.reset();
        FlushCommit();
        EndShortcutEdit();
        m_popover.clear();
        m_search.clear();
        SetSearchActive(false, false);
        m_page = to.page; m_scroll = m_goScroll = to.scroll; m_focus = -1;
        Render();
        m_goScroll = 0;
    }
    // Back is there on a tool's page even without history (it goes to Tools).
    bool CanGoBack() const { return !m_back.empty() || (m_search.empty() && (m_page == 5 || m_page >= 100)); }
    void GoBack() {
        if (!m_search.empty()) { m_search.clear(); SetSearchActive(false, false); Render(); return; }
        if (!CanGoBack()) return;
        Visit to{4, m_toolsScroll};
        if (!m_back.empty()) { to = m_back.back(); m_back.pop_back(); }
        m_forward.push_back({m_page, m_scroll});
        Navigate(to);
    }
    void GoForward() {
        if (m_forward.empty()) return;
        Visit to = m_forward.back(); m_forward.pop_back();
        m_back.push_back({m_page, m_scroll});
        Navigate(to);
    }
    void SetSearchActive(bool on, bool render) {
        if (m_searchActive != on) {
            m_searchActive = on;
            if (m_hwnd) {
                if (on) { ImmAssociateContextEx(m_hwnd, nullptr, IACE_DEFAULT); PositionIme(); }
                else {
                    if (HIMC imc = ImmGetContext(m_hwnd)) { ImmNotifyIME(imc, NI_COMPOSITIONSTR, CPS_CANCEL, 0); ImmReleaseContext(m_hwnd, imc); }
                    ImmAssociateContext(m_hwnd, nullptr);
                }
            }
        }
        if (on) m_focusVisible = false;
        if (render) Render();
    }
    void SearchChanged() { m_scroll = 0; m_focus = -1; Render(); PositionIme(); }
    void PositionIme() {
        if (!m_hwnd || !m_searchActive) return;
        HIMC imc = ImmGetContext(m_hwnd);
        if (!imc) return;
        POINT p{static_cast<LONG>(Px(kPad + m_caretX)), static_cast<LONG>(Px(kPad + m_caretY))};
        COMPOSITIONFORM form{}; form.dwStyle = CFS_POINT; form.ptCurrentPos = p;
        ImmSetCompositionWindow(imc, &form);
        CANDIDATEFORM candidate{}; candidate.dwIndex = 0; candidate.dwStyle = CFS_CANDIDATEPOS; candidate.ptCurrentPos = {p.x, p.y + static_cast<LONG>(Px(24))};
        ImmSetCandidateWindow(imc, &candidate);
        ImmReleaseContext(m_hwnd, imc);
    }
    void PasteSearch() {
        if (!OpenClipboard(m_hwnd)) return;
        if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
            if (auto const* text = static_cast<wchar_t const*>(GlobalLock(data))) {
                std::wstring line = text;
                GlobalUnlock(data);
                if (auto end = line.find_first_of(L"\r\n"); end != std::wstring::npos) line.resize(end);
                m_search += line.substr(0, 60 - std::min<size_t>(60, m_search.size()));
            }
        }
        CloseClipboard();
        SearchChanged();
    }
    // Keys while typing in the search field; true when taken.
    bool SearchKey(WPARAM vk) {
        bool ctrl = GetKeyState(VK_CONTROL) < 0;
        switch (vk) {
        case VK_BACK:
            if (!m_search.empty()) {
                m_search.pop_back();
                if (!m_search.empty() && IS_HIGH_SURROGATE(m_search.back())) m_search.pop_back();
                SearchChanged();
            }
            return true;
        case VK_ESCAPE:
            if (!m_search.empty()) { m_search.clear(); SearchChanged(); }
            else SetSearchActive(false, true);
            return true;
        case VK_RETURN: case VK_DOWN: case VK_TAB: {
            SetSearchActive(false, true);
            for (int i = 0; i < static_cast<int>(m_hits.size()); ++i)
                if (m_hits[i].layer == Layer::Body) { m_focus = i - 1; FocusStep(1); break; }
            return true;
        }
        case 'V': if (ctrl) { PasteSearch(); return true; } return false;
        default: return false;
        }
    }
    void Activate(int index, int direction = 0) {
        if (index < 0 || index >= static_cast<int>(m_hits.size())) return;
        auto action = m_hits[index].activate; action(direction);
    }
    void FocusStep(int direction) {
        int count = static_cast<int>(m_hits.size()); if (!count) return;
        m_focus = m_focus < 0 ? (direction < 0 ? count - 1 : 0) : (m_focus + direction + count) % count;
        m_focusVisible = true;
        auto const& hit = m_hits[m_focus];
        if (hit.layer == Layer::Body) {
            if (hit.rect.top - 12 < m_scroll) SetScroll(hit.rect.top - 12, true);
            else if (hit.rect.bottom + 12 > m_scroll + ViewH()) SetScroll(hit.rect.bottom + 12 - ViewH(), true);
        }
        RefreshFocusRing();
    }
    bool Modal() const { return m_sheet || !m_capturing.empty() || !m_popover.empty(); }
    int HitAt(float x, float y) const {
        bool modal = Modal();
        for (Layer layer : {Layer::Over, Layer::Fixed, Layer::Body}) {
            for (int i = 0; i < static_cast<int>(m_hits.size()); ++i) {
                auto const& hit = m_hits[i];
                if (hit.layer != layer) continue;
                float hy = y;
                if (layer == Layer::Body) {
                    if (y < m_bodyTop || y > m_bodyBottom) continue;
                    hy = y - m_bodyTop + m_scroll;
                }
                if (x >= hit.rect.left && x <= hit.rect.right && hy >= hit.rect.top && hy <= hit.rect.bottom) return i;
            }
            if (layer == Layer::Over) {
                if (modal) return -1;
                if (m_bannerShown && x >= m_bannerRect.left && x <= m_bannerRect.right && y >= m_bannerRect.top && y <= m_bannerRect.bottom) return -1;
            }
        }
        return -1;
    }
    void PressPlate(bool pressed) {
        if (m_pressed < 0 || m_pressed >= static_cast<int>(m_hits.size())) return;
        auto const& hit = m_hits[m_pressed];
        if (hit.hover != Hover::Plate) return;
        auto& l = LayerOf(hit.layer);
        l.plateInk.FillBrush(pressed ? m_pressBrush : m_selectionBrush);
    }
    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto self = reinterpret_cast<SettingsPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) { self = static_cast<SettingsPanel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams); SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); }
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        try { return self->Proc(hwnd, msg, wp, lp); }
        catch (winrt::hresult_error const& e) { Log(L"Settings panel error: %08X", static_cast<unsigned>(e.code())); return 0; }
        catch (...) { Log(L"Settings panel error"); return 0; }
    }
    LRESULT Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_COPYDATA: {
            auto const* data = reinterpret_cast<COPYDATASTRUCT const*>(lp);
            if (data && data->dwData == kSettingsPageCopyData && data->lpData) {
                auto page = static_cast<wchar_t const*>(data->lpData);
                if (!m_shown) Show(page);
                else if (*page) ShowPage(page);
            }
            return TRUE;
        }
        case WM_SHOWWINDOW:
            // Older Dock builds restore the HWND directly when opening Settings without a page.
            if (wp && !m_shown && m_switching) PostMessageW(hwnd, kShowSettings, 0, 0);
            break;
        case kShowSettings:
            if (!m_shown) Show();
            return 0;
        // An app window with its frame hidden: the whole window is the glass's (and Windows still animates it).
        case WM_NCCALCSIZE: if (wp) return 0; break;
        case WM_NCACTIVATE: return DefWindowProcW(hwnd, msg, wp, -1);  // (no frame to repaint)
        case WM_NCPAINT: return 0;
        case WM_SIZE:
            if (wp == SIZE_MINIMIZED) {
                m_minimized = true;
                KillTimer(hwnd, kLiveTimer);
                if (m_revealPending) {
                    KillTimer(hwnd, kOpenTimer);
                    m_revealPending = false;
                    Cloak(false);
                }
                if (m_shown && m_behind) HoldWindowFrame();
            } else if (wp == SIZE_RESTORED || wp == SIZE_MAXIMIZED) {
                if (std::exchange(m_minimized, false) && m_shown) {
                    HoldWindowFrame();
                }
                if (m_shown && !m_placing) PostMessageW(hwnd, kRefreshBackdrop, 0, 0);
            }
            break;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && m_hover >= 0 && m_hover < static_cast<int>(m_hits.size()) && m_hits[m_hover].search) {
                SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            float x = GET_X_LPARAM(lp) / m_scale - kPad, y = GET_Y_LPARAM(lp) / m_scale - kPad;
            m_mouseX = x; m_mouseY = y;
            if (!m_mouseIn) {
                m_mouseIn = true;
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0}; TrackMouseEvent(&track);
            }
            if (!m_pressedSwitch.empty() && m_lens) {  // dragging a held knob along its track
                m_dragDX = std::clamp(GET_X_LPARAM(lp) / m_scale - m_dragStartX, -m_lensRest, kTravel - m_lensRest);
                if (std::fabs(GET_X_LPARAM(lp) / m_scale - m_dragStartX) > 3) m_dragMoved = true;
                m_lens.Offset({Px(m_lensBaseX + m_dragDX), Px(m_lensTop), 0});
                if (m_lensMag) {
                    m_lensMag.Offset({Px(m_lensMagX - m_dragDX), m_lensMag.Offset().y, 0});
                    m_lensMag.CenterPoint({Px(kHeldW / 2 - (m_lensMagX - m_dragDX)), m_lensMag.CenterPoint().y, 0});
                }
                CutTrack(m_dragDX - m_lensMagX);
                if (m_lensBrush) m_lensBrush.Color(Mix(kTrackOff, kAccent, std::clamp((m_lensRest + m_dragDX) / kTravel, 0.0f, 1.0f)));
                return 0;
            }
            if (!m_sliderId.empty()) { DragSlider(x); return 0; }
            int hot = HitAt(x, y);
            if (hot != m_hover) SetHover(hot);
            return 0;
        }
        case WM_MOUSELEAVE: m_mouseIn = false; if (m_hover >= 0) SetHover(-1); return 0;
        case WM_PAINT: { PAINTSTRUCT ps{}; BeginPaint(hwnd, &ps); EndPaint(hwnd, &ps); return 0; }
        case WM_CLOSE:
            if (!m_capturing.empty()) { EndShortcutEdit(); Render(); return 0; }
            if (m_sheet) { SheetChoice(0); return 0; }
            if (!m_popover.empty()) { ClosePopover(); return 0; }
            RequestClose(); return 0;
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
        case WM_NCHITTEST: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; ScreenToClient(hwnd, &p);
            float x = p.x / m_scale - kPad, y = p.y / m_scale - kPad;
            if (x < 0 || y < 0 || x >= m_width || y >= m_height) return HTTRANSPARENT;
            if (Modal()) return HTCLIENT;
            // Anything pressable is the panel's; the header, the top of the sidebar and the empty glass move the window.
            if (HitAt(x, y) >= 0) return HTCLIENT;
            bool sidebar = x < kInset + m_nav;
            if (!sidebar && y < m_bodyTop - 6) return HTCAPTION;
            if (sidebar && (y < kInset + 60 || (y > m_navY[4] + kNavH + 8 && y < m_height - kInset - 60))) return HTCAPTION;
            if (x < kInset || x > m_width - kInset || y < kInset || y > m_height - kInset) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_MOVE:
            // Keep the glass aligned with the wallpaper during a move.
            if (m_shown && m_glass && !m_placing && !m_minimized && !IsIconic(hwnd) && !m_windowMotion && !m_resumeBackdropUntil) {
                GetWindowRect(hwnd, &m_window);
                LayoutGlass();
            }
            break;
        case WM_TIMER:
            if (wp == kOpenTimer) { OpenTick(); return 0; }
            if (wp == kWindowMotionTimer) { FinishWindowMotion(); return 0; }
            if (wp == kLiveTimer) { LiveTick(); return 0; }
            if (wp == kScrollbarTimer) { KillTimer(hwnd, kScrollbarTimer); if (m_thumb) Animate(m_thumb, L"Opacity", 0.0f, 260); return 0; }
            if (wp == kCommitTimer) { FlushCommit(); return 0; }
            if (wp == kSwitchTimer) { if (m_switching) CheckSwitch(); return 0; }
            if (wp == kClassicMenuTimer) { if (m_classicMenuProcess) CheckClassicMenuRestart(); return 0; }
            if (wp == kUpdateCloseTimer) { KillTimer(hwnd, kUpdateCloseTimer); FlushCommit(); if (Pending()) Apply(); Hide(); return 0; }  // (Setup takes it from here)
            break;
        case WM_EXITSIZEMOVE:
            GetWindowRect(hwnd, &m_window);
            if (m_shown && m_glass) { LayoutGlass(); m_lastSample = 0; LiveTick(); }
            return 0;
        case WM_DPICHANGED:
            if (m_shown && !m_rendering && !m_placing) { Place(); m_builtPage = INT_MIN; Render(); } return 0;
        case WM_DISPLAYCHANGE: if (m_shown && !m_placing && !m_switching) { Place(); m_builtPage = INT_MIN; Render(); } return 0;
        case WM_LBUTTONDOWN: {
            float x = GET_X_LPARAM(lp) / m_scale - kPad, y = GET_Y_LPARAM(lp) / m_scale - kPad;
            bool wasFocusVisible = m_focusVisible;
            m_focusVisible = false;
            if (m_commitDue) { FlushCommit(); }  // (a stepped value is saved before anything else is pressed)
            int pressed = HitAt(x, y);
            bool redraw = false;
            if (!m_popover.empty() && pressed < 0) { ClosePopover(); return 0; }  // a click beside the list closes it
            if (m_searchActive && (pressed < 0 || !m_hits[pressed].search)) { SetSearchActive(false, false); redraw = true; }
            m_pressed = -1;
            if (pressed >= 0) {
                // (a copy: taking the capture can bring WM_CAPTURECHANGED, which may draw again; the press is noted after it)
                Hit hit = m_hits[pressed];
                SetCapture(hwnd);
                m_pressed = pressed; m_focus = pressed; m_pressedSwitch = hit.sw;
                m_dragStartX = GET_X_LPARAM(lp) / m_scale; m_dragDX = 0; m_dragMoved = false;
                if (!hit.slider.empty()) { BeginSlider(hit, x); return 0; }
                if (!m_pressedSwitch.empty()) redraw = true;  // the knob turns into a lens
                else PressPlate(true);
            }
            if (redraw) Render();
            else if (wasFocusVisible) RefreshFocusRing();
            return 0;
        }
        case WM_LBUTTONUP: {
            float x = GET_X_LPARAM(lp) / m_scale - kPad, y = GET_Y_LPARAM(lp) / m_scale - kPad;
            // (read the held knob and the slider before releasing capture: WM_CAPTURECHANGED clears them)
            std::wstring held = m_pressedSwitch; m_pressedSwitch.clear(); m_lens = nullptr;
            bool sliding = !m_sliderId.empty();
            int pressed = m_pressed;
            PressPlate(false);
            m_pressed = -1;
            if (sliding) { EndSlider(); if (GetCapture() == hwnd) ReleaseCapture(); return 0; }
            if (GetCapture() == hwnd) ReleaseCapture();
            if (!held.empty()) {
                // A held knob: dragged past the middle (or simply clicked) flips the switch; otherwise it springs back.
                bool on = m_model.Value(held) != L"0";
                float at = std::clamp(m_lensRest + m_dragDX, 0.0f, kTravel);
                bool dragged = m_dragMoved;  // (a hold that moved is a drag even if it came back)
                bool flip = dragged ? (at > kTravel / 2) != on : true;
                m_animSwitch = held; m_animFromOffset = at;
                if (flip) Change(held, 1); else Render();
                return 0;
            }
            int hit = HitAt(x, y);
            if (hit == pressed) Activate(hit);
            return 0;
        }
        case WM_CAPTURECHANGED:
            PressPlate(false);
            m_pressed = -1;
            if (!m_sliderId.empty()) { m_sliderId.clear(); Render(); }  // a drag cut short (Alt+Tab...) leaves the value as it was
            if (!m_pressedSwitch.empty()) { m_pressedSwitch.clear(); m_lens = nullptr; Render(); }
            return 0;
        case WM_XBUTTONUP:  // the mouse's own Back and Forward buttons
            if (!Modal()) { if (GET_XBUTTON_WPARAM(wp) == XBUTTON1) GoBack(); else GoForward(); }
            return TRUE;
        case WM_MOUSEWHEEL:
            if (!Modal()) SetScroll(m_scroll - GET_WHEEL_DELTA_WPARAM(wp) / 120.0f * 84, true);
            return 0;
        case WM_CHAR:
            if (m_searchActive && !Modal()) {
                wchar_t ch = static_cast<wchar_t>(wp);
                if (ch >= 0x20 && ch != 0x7F && m_search.size() < 60) { m_search.push_back(ch); SearchChanged(); }
            }
            return 0;
        case WM_IME_STARTCOMPOSITION: PositionIme(); break;
        case WM_SYSKEYDOWN:
            if (!m_capturing.empty()) { CaptureKey(static_cast<UINT>(wp)); return 0; }
            if ((wp == VK_LEFT || wp == VK_RIGHT) && !Modal()) { if (wp == VK_LEFT) GoBack(); else GoForward(); return 0; }  // Alt+Left / Alt+Right
            break;
        case WM_KEYDOWN: {
            if (!m_capturing.empty()) { CaptureKey(static_cast<UINT>(wp)); return 0; }
            bool ctrl = GetKeyState(VK_CONTROL) < 0;
            if (!m_popover.empty()) {
                if (wp == VK_ESCAPE) ClosePopover();
                else if (wp == VK_TAB || wp == VK_UP || wp == VK_DOWN) FocusStep(wp == VK_UP || GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
                else if ((wp == VK_RETURN || wp == VK_SPACE) && !(lp & (1 << 30))) Activate(m_focus);
                return 0;
            }
            if (m_sheet) {
                if (wp == VK_ESCAPE) SheetChoice(0);
                else if (wp == VK_TAB || wp == VK_LEFT || wp == VK_RIGHT) FocusStep(wp == VK_LEFT || GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
                else if ((wp == VK_RETURN || wp == VK_SPACE) && !(lp & (1 << 30))) { if (m_focus >= 0) Activate(m_focus); else if (wp == VK_RETURN) SheetChoice(2); }
                return 0;
            }
            if (m_searchActive) {
                if (wp == VK_PROCESSKEY || SearchKey(wp)) return 0;
                if (!ctrl) return 0;
            }
            if (ctrl && wp == 'F') { SetSearchActive(true, true); return 0; }
            if (ctrl && wp == 'S') { if (Pending()) Apply(); return 0; }
            if (ctrl && wp >= '1' && wp <= '5') { Go(static_cast<int>(wp - '1')); return 0; }
            if (wp == VK_ESCAPE) { if (!m_search.empty()) { m_search.clear(); Render(); } else RequestClose(); return 0; }
            if (wp == VK_BACK) { GoBack(); return 0; }
            if (wp == VK_TAB) { FocusStep(GetKeyState(VK_SHIFT) < 0 ? -1 : 1); return 0; }
            if (wp == VK_DOWN || wp == VK_UP) { FocusStep(wp == VK_UP ? -1 : 1); return 0; }
            if (wp == VK_RETURN || wp == VK_SPACE) { if (!(lp & (1 << 30))) Activate(m_focus); return 0; }  // (a held key does not press again)
            if (wp == VK_LEFT || wp == VK_RIGHT) {
                if (m_focus >= 0 && m_focus < static_cast<int>(m_hits.size()) && m_hits[m_focus].adjustable &&
                    (!(lp & (1 << 30)) || !m_hits[m_focus].slider.empty())) {  // (held: only a slider keeps moving, and saves when it rests)
                    m_focusVisible = true;
                    Activate(m_focus, wp == VK_LEFT ? -1 : 1);
                }
                return 0;
            }
            if (wp == VK_NEXT || wp == VK_PRIOR) { SetScroll(m_scroll + (wp == VK_NEXT ? 1 : -1) * ViewH() * 0.85f, true); return 0; }
            if (wp == VK_HOME || wp == VK_END) { SetScroll(wp == VK_HOME ? 0.0f : m_contentHeight, true); return 0; }
            break;
        }
        case kSettingsShortcutMessage:
            if (!m_capturing.empty() && GetForegroundWindow() == hwnd && wp > 0 && wp < 255 &&
                !(lp & ~(MOD_WIN | MOD_CONTROL | MOD_ALT | MOD_SHIFT)))
                CaptureChord({static_cast<UINT>(lp), static_cast<UINT>(wp)});
            return 0;
        case kUpdateMessage: {
            std::unique_ptr<UpdateReply> reply(reinterpret_cast<UpdateReply*>(lp));
            if (reply) UpdateArrived(*reply);
            return 0;
        }
        case kRedraw:
            m_queued = false;
            if (m_shown && !m_minimized && !m_windowMotion && !m_resumeBackdropUntil && m_glass) RedrawGlass();
            return 0;
        case kRefreshBackdrop:
            if (m_shown && !IsIconic(hwnd) && !m_placing) LiveTick();
            return 0;
        case kReleaseBackdrop:
            if (!m_shown || IsIconic(hwnd)) m_behind->Clear();
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};
} // namespace ydesk
