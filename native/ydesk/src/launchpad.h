// Apps: a full-screen glass collection, like macOS Launchpad. The Apps tab
// holds every installed app (as Start knows them), the Desktop tab everything
// on the Desktop, both in titled sections (what an app is for; what kind of
// item it is), laid out in pages that flip sideways (wheel, Page Up/Down, a
// drag, or the page dots); the arrow keys move a selection, Enter opens it.
// Opens from the dock, searches both tabs as you type (IME and pinyin initials
// included), closes with Esc, a click on empty space or after launching.
#pragma once

#include "app_search.h"
#include "app_sync.h"
#include "apps_backdrop.h"
#include "apps_catalog.h"
#include "desktop_watch.h"
#include "launcher_layout.h"
#include "glass_menu.h"
#include "glass.h"
#include "launchpad_material.h"
#include "log.h"
#include "motion.h"
#include "scene_backdrop.h"
#include "strings.h"

#include <imm.h>
#include <windowsx.h>

#include <atomic>
#include <array>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <memory>
#include <set>
#include <thread>

namespace ydesk {

class Launchpad {
    friend struct LaunchpadInteractionTest;
    friend struct DesktopSyncTest;
public:
    static constexpr wchar_t kClassName[] = L"YDeskApps";

    Launchpad(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance,
             std::shared_future<MenuCatalog> initial = InitialMenuCatalog()) : m_gpu(gpu), m_wallpaper(&wallpaper) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &Launchpad::StaticProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
#ifdef YDESK_PREVIEW
        constexpr DWORD windowStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_APPWINDOW;
#else
        constexpr DWORD windowStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
#endif
        m_hwnd = CreateWindowExW(windowStyle, kClassName, L"YDesk Apps", WS_POPUP,
                                 0, 0, 1, 1, nullptr, nullptr, instance, this);
        DWORD corner = 1;
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        m_scale = GetDpiForWindow(m_hwnd) / 96.0f;

        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)));
        m_root = c.CreateContainerVisual();
        m_root.Opacity(0);
        m_target.Root(m_root);
        m_glassEnabled = LauncherGlassAllowed();
        m_backdrop = std::make_unique<AppsBackdrop>(gpu, wallpaper);
        m_glass = std::make_unique<GlassPanel>(gpu, wallpaper, LauncherMaterial::Backdrop(m_glassEnabled), m_scale);
        m_root.Children().InsertAtTop(m_glass->Visual());
        m_root.Children().InsertAtTop(m_backdrop->Visual());
        m_scrim = c.CreateSpriteVisual();  // what is behind an open collection steps back
        m_scrim.Brush(c.CreateColorBrush(Argb(BlackInk() ? 0xFFFFFFFF : 0xFF000000)));
        m_scrim.Opacity(0);
        m_root.Children().InsertAtTop(m_scrim);
        m_content = c.CreateContainerVisual();
        m_root.Children().InsertAtTop(m_content);
        m_header = c.CreateContainerVisual();
        m_content.Children().InsertAtTop(m_header);
        BuildHeader();
        m_folderLayer = c.CreateContainerVisual();
        m_content.Children().InsertAtTop(m_folderLayer);
        m_folderBrush = c.CreateColorBrush(Argb(m_glassEnabled ? LauncherMaterial::AppsTile() : LauncherMaterial::fallback));
        m_folderHoverBrush = c.CreateColorBrush(Argb(m_glassEnabled ? LauncherMaterial::AppsTileHover() : 0xFF344152));
        m_selectionBrush = SelectionHighlight(c);
        m_gridHost = c.CreateContainerVisual();
        m_gridClip = c.CreateInsetClip();
        m_gridHost.Clip(m_gridClip);
        m_content.Children().InsertAtTop(m_gridHost);
        BuildFolderPanel();
        m_grid = c.CreateContainerVisual();
        m_gridHost.Children().InsertAtTop(m_grid);
        m_empty = c.CreateSpriteVisual();
        m_content.Children().InsertAtTop(m_empty);
        Place();
        m_frameTarget = std::make_shared<MaterialTarget>(MaterialTarget{m_hwnd});
        wallpaper.Listen([weak = std::weak_ptr<MaterialTarget>(m_frameTarget)] {
            if (auto target = weak.lock(); target && !target->queued && IsWindowVisible(target->hwnd))
                target->queued = PostMessageW(target->hwnd, kMaterialMessage, 0, 0) != FALSE;
        });
        m_layout.Load(YDeskDataDir() / L"launcher-layout.tsv");
        if (m_layout.migrated) SaveLayout();
        // Its glass, like everything here, bends the softened wallpaper it lies on.
        m_menu = std::make_unique<GlassMenu>(gpu, m_backdrop->Soft(), instance, Material::Dock, true, m_hwnd);
        StartWorker(std::move(initial));
    }

    ~Launchpad() {
        m_appsWatch.reset();
        m_desktopWatch.reset();
        m_frameTarget.reset();
        m_wallpaper->NeedSurface(this, false);
        {
            std::lock_guard lock(m_mutex);
            m_stop = true;
        }
        m_wake.notify_all();
        if (m_worker.joinable()) m_worker.join();
        if (m_iconWorker.joinable()) m_iconWorker.join();
        for (auto& worker : m_firstOpenIconWorkers) if (worker.joinable()) worker.join();
        if (m_rescan.joinable()) m_rescan.join();
        MSG pending{};
        while (PeekMessageW(&pending, m_hwnd, kCatalogMessage, kCatalogMessage, PM_REMOVE))
            delete reinterpret_cast<Catalog*>(pending.lParam);
        while (PeekMessageW(&pending, m_hwnd, kIconMessage, kIconMessage, PM_REMOVE))
            delete reinterpret_cast<IconResult*>(pending.lParam);
        while (PeekMessageW(&pending, m_hwnd, kDesktopMessage, kDesktopMessage, PM_REMOVE))
            delete reinterpret_cast<std::vector<CatalogItem>*>(pending.lParam);
        while (PeekMessageW(&pending, m_hwnd, kAppsMessage, kAppsMessage, PM_REMOVE))
            delete reinterpret_cast<Catalog*>(pending.lParam);
        DestroyWindow(m_hwnd);
    }

    std::function<void(bool)> onVisibility;  // opened (true) or closed (false)

    HWND Hwnd() const { return m_hwnd; }
    bool Visible() const { return m_shown; }
    bool Animating() const { return m_animating; }

    void Toggle(HWND anchor = nullptr) {
        if (m_shown) {
            Hide();
        } else {
            Show(anchor);
        }
    }

    // Apps and Desktop catch up with what was installed (the Settings app's "Sync now" asks for this too).
    void SyncNow() { Rescan(); }
    std::function<void()> onAppIconChanged;
    void ReloadIconPreferences() {
        m_iconPlateChoice = IconPlateChoice(false);
        {
            std::lock_guard lock(m_mutex);
            m_jobs.clear();
        }
        for (auto& tab : m_cells) for (auto& cell : tab) if (cell.present || cell.shelved) ResetIcon(cell);
        if (m_shown) {
            Layout();
            if (FolderMode()) RefreshFolderPreviews();
            Wake();
        }
    }
    void Show(HWND anchor = nullptr) {
        if (m_shown) return;
        if (m_initialScanFailed || (m_catalogReady && GetTickCount64() - m_lastScan > 60000)) Rescan();  // (Store apps change no file)
        TraceVisibility(L"apps: show");
        KillTimer(m_hwnd, kHideTimer);
        KillTimer(m_hwnd, kReleaseTimer);
        m_focusing = true;
        m_shownAt = GetTickCount64();
        ++m_opening;
        m_shown = true;
        m_hadFocus = false;
        m_query.clear();
        m_cursor = {};
        m_launching = nullptr;
        if (std::exchange(m_adding, false)) RenderEdit();
        m_glide = false;
        m_tab = 1;
        SettleTabs();
        m_page = {};
        m_openFolder = -1;
        m_folderOpen = {};
        RefreshMaterialPolicy();
        POINT pointer{};
        Place(anchor ? MonitorFromWindow(anchor, MONITOR_DEFAULTTONEAREST) :
            GetCursorPos(&pointer) ? MonitorFromPoint(pointer, MONITOR_DEFAULTTONEAREST) : nullptr);
        m_openBackdrop = m_glassEnabled ? m_backdropProbe.Read(m_gpu, *m_wallpaper, nullptr, m_rect) : Backdrop{};
        ApplyAppearance();
        DrawBackdrop();
        RenderTabs();
        ApplyFilter();
        m_previousForeground = GetForegroundWindow();
        // Animate the content, keeping an opaque wallpaper plane over other apps.
        m_root.Opacity(1);
        m_content.Opacity(std::clamp(m_open.value, 0.0f, 1.0f));
        if (!m_coverVisible) {
            m_coverVisible = true;
            if (onVisibility) onVisibility(true);
        }
        ShowWindow(m_hwnd, SW_SHOW);
        TakeFocus();
        m_focusing = false;
        SetTimer(m_hwnd, kCaretTimer, 530, nullptr);
        SetTimer(m_hwnd, kFocusTimer, 200, nullptr);
        m_open.target = 1;
        Wake();
        WarmCurrentPageIcons();
        StartFirstOpenIconWorkers();
    }

    void Hide() {
        if (!m_shown) return;
        SetEditing(false);
        for (auto& cells : m_cells) for (auto& cell : cells) Wobble(cell, false);
        for (auto& f : m_folders) WobbleFolder(f, false);
        TraceVisibility(L"apps: hide");
        m_renameFolder = -1;
        if (m_menu) m_menu->Close();
        m_shown = false;
        StopFirstOpenIconWorkers();
        KillTimer(m_hwnd, kCaretTimer);
        KillTimer(m_hwnd, kFocusTimer);
        m_open.target = 0;
        Wake();
        // However slow frames get (a busy GPU, a fresh boot), the full-screen
        // window is gone shortly: it must never be left covering the desktop.
        SetTimer(m_hwnd, kHideTimer, 320, nullptr);
    }

    void FinishHiding() {
        KillTimer(m_hwnd, kHideTimer);
        m_open.Snap();
        m_root.Opacity(0);
        ShowWindow(m_hwnd, SW_HIDE);
        m_wallpaper->NeedSurface(this, false);
        // A menu may still be fading out over it.
        SetTimer(m_hwnd, kReleaseTimer, 250, nullptr);
        m_launching = nullptr;
        m_animating = false;
        NotifyCoverHidden();
    }

    void DismissForAppSwitch() { Hide(); FinishHiding(); }

    void ShowForEditing(HWND anchor = nullptr) { Show(anchor); SetEditing(true); }

    void Tick() try {
        auto now = std::chrono::steady_clock::now();
        float dt = std::clamp(std::chrono::duration<float>(now - m_last).count(), 1.0f / 240.0f, 0.05f);
        m_last = now;
        m_dt = dt;
        bool opening = !m_open.Settled();
        m_open.Step(dt, m_shown ? 210.0f : 420.0f);
        if (!m_swipe.active) m_page.Step(dt, 240);
        // The pill runs ahead with the edge it goes towards and drags the other after it.
        bool right = m_pillLeft.target > m_pillLeft.value;
        m_pillLeft.Step(dt, right ? 170.0f : 480.0f);
        m_pillRight.Step(dt, right ? 480.0f : 170.0f);
        m_tabSlide.Step(dt, 190);
        for (Spring* s : {&m_pillLeft, &m_pillRight, &m_tabSlide}) if (s->Settled()) s->Snap();
        for (int i = 0; i < 3; ++i) {
            float want = i == m_actionHover ? 1.0f : 0.0f;
            m_actionHot[i] += (want - m_actionHot[i]) * (1 - std::exp(-dt * 16));
            if (std::fabs(m_actionHot[i] - want) < 0.01f) m_actionHot[i] = want;
        }
        for (int i = 0; i < 2; ++i) m_tabHot[i] += ((i == m_tabHover ? 1.0f : 0.0f) - m_tabHot[i]) * (1 - std::exp(-dt * 14));
        for (int i = 0; i < 2; ++i) if (std::fabs(m_tabHot[i] - (i == m_tabHover)) < 0.01f) m_tabHot[i] = i == m_tabHover;
        m_folderOpen.Step(dt, m_folderOpen.target > 0 ? 300.0f : 380.0f);
        // A folder that has finished closing gives its apps back.
        if (m_openFolder >= 0 && m_folderOpen.target == 0 && m_folderOpen.value < 0.01f) {
            m_folderOpen.Snap();
            ReturnToCollection();
        }
        float open = std::clamp(m_open.value, 0.0f, 1.0f);
        m_content.Opacity(open);
        // Settles in from slightly larger, like Launchpad, while the wallpaper under it goes soft (the plane itself stays
        // opaque throughout: the windows behind never show through, user 2026-11-11).
        if (opening) DrawBackdrop();
        float s = 1.08f - 0.08f * open;
        m_content.Scale({s, s, 1});
        m_content.Offset({m_size.x / 2 * (1 - s), m_size.y / 2 * (1 - s), 0});
        Layout();
        m_dt = 0;
        m_animating = !m_open.Settled() || !m_page.Settled() || !m_folderOpen.Settled() || m_swipe.active || m_cellsMoving || m_foldersMoving ||
            !m_pillLeft.Settled() || !m_pillRight.Settled() || !m_tabSlide.Settled() || m_actionHot[0] != (m_actionHover == 0) || m_actionHot[1] != (m_actionHover == 1) || m_actionHot[2] != (m_actionHover == 2) || m_tabHot[0] != (m_tabHover == 0) || m_tabHot[1] != (m_tabHover == 1);
        if (!m_shown && m_open.value < 0.01f) {
            FinishHiding();
        }
    } catch (winrt::hresult_error const& error) {
        Log(L"Apps: animation stopped (%08X)", static_cast<unsigned>(error.code()));
        m_shown = m_animating = m_focusing = m_editing = m_adding = false;
        StopFirstOpenIconWorkers();
        m_open = {};
        ShowWindow(m_hwnd, SW_HIDE);
        KillTimer(m_hwnd, kCaretTimer);
        KillTimer(m_hwnd, kFocusTimer);
        KillTimer(m_hwnd, kHideTimer);
        KillTimer(m_hwnd, kHoldTimer);
        KillTimer(m_hwnd, kDragPageTimer);
        if (GetCapture() == m_hwnd) ReleaseCapture();
        m_wallpaper->NeedSurface(this, false);
        m_backdrop->Release();
        NotifyCoverHidden();
    }

private:
    void NotifyCoverHidden() {
        if (std::exchange(m_coverVisible, false) && onVisibility) onVisibility(false);
    }
    struct MaterialTarget { HWND hwnd; bool queued = false; };
    static constexpr UINT kCatalogMessage = WM_APP + 10, kIconMessage = WM_APP + 11,
                          kMaterialMessage = WM_APP + 13, kDesktopMessage = WM_APP + 14, kAppsMessage = WM_APP + 15,
                          kNextMenuMessage = WM_APP + 16;
    static constexpr UINT_PTR kCaretTimer = 1, kFocusTimer = 2, kHideTimer = 3, kMaterialTimer = 4, kDesktopTimer = 5;
    static constexpr UINT_PTR kHoldTimer = 6, kDragPageTimer = 7, kReflowTimer = 8, kReleaseTimer = 9, kSpringTimer = 10, kLeaveTimer = 11, kMergeTimer = 12;
    static constexpr UINT kSpringMs = 900, kLeaveMs = 300;  // resting on a collection opens it; outside the open one closes it
    static constexpr UINT kHoldMs = 450, kDragPageMs = 550;
    static constexpr int kMaterialFrameMs = 33;  // the lenses follow the wallpaper at most ~30 times a second
    // Layout in dips.
    // One picture size for all: a plate fills 92 % of its box (its edge and shadow need the rest), so artwork that brings
    // its own plate, and loose artwork, is drawn at 92 % too. Collections are a little larger; every centre and every
    // name's line in a row agree.
    static constexpr float kIcon = 94, kArt = 0.92f, kCellW = 150, kCellH = 156, kIconTop = 10, kSearchW = 370, kSearchH = 42,
                           kTabW = 96, kTabH = 36, kEditW = 98, kLabelSize = 13.5f, kDot = 7,
                           kDotGap = 17, kDotsBelow = 30;
    static constexpr int kIconSource = 256;  // preserve the shared jumbo-frame fallback and original detail
    // Folders (iPhone-like): the glass tile with a 3x3 preview, and the open panel.
    static constexpr float kFolder = 98, kFolderCellW = 188, kFolderCellH = 188, kMini = 21, kMiniGap = 6, kFolderRadius = 23,
                           kFolderTop = kIconTop, kLabelGap = 8, kLabelY = kFolderTop + kFolder + kLabelGap - (kFolder - kIcon) / 2,
                           kPanelPad = 34, kPanelRadius = 36, kPanelCellW = 164, kPanelCellH = 168;
    static constexpr float kSquircle = 0.235f;  // corner radius of a plated icon, as a share of its size

    struct Cell {
        CatalogItem item;
        wuc::ContainerVisual visual{nullptr};
        wuc::SpriteVisual hover{nullptr}, icon{nullptr}, label{nullptr};
        bool iconRequested = false, labelMade = false;
        bool plated = false, nativeTile = false;
        wuc::CompositionSurfaceBrush rawIcon{nullptr}, framedIcon{nullptr}, miniIcon{nullptr};
        Spring x{}, y{};            // where it is drawn, on its way to its place
        unsigned stamp = 0;         // the layout pass it was last drawn in
        float glow = 0, press = 0;  // its highlight, and how far it is pressed in
        bool wobbling = false;
        unsigned iconRevision = 0;
        ULONGLONG iconFailedOpening = 0;
        bool present = true;
        bool shelved = false;  // off the Desktop view, offered for adding
        wuc::SpriteVisual badge{nullptr};
    };
    struct Folder {
        int group = 0, page = 0;
        std::wstring name;
        std::vector<size_t> items;
        wuc::ContainerVisual visual{nullptr};
        wuc::SpriteVisual glass{nullptr}, hover{nullptr}, label{nullptr};
        wuc::ShapeVisual rim{nullptr};
        wuc::CompositionRoundedRectangleGeometry rimShape{nullptr};
        std::unique_ptr<LauncherLens> lens;
        bool clear = false;  // 琉璃
        bool wobbling = false;
        std::vector<wuc::SpriteVisual> minis;
        int labelTab = -1, labelGroup = -1;
        float x = 0, y = 0, width = kFolder, height = kFolder;
        int columns = 1, rows = 1;
    };
    // Where a shown cell or section title sits: its page, and its place on it.
    struct Placed {
        size_t cell;
        int page;
        float x, y;
        int tab;
    };
    // One thing of the overview: a collection (its id) or a loose app (its cell).
    struct Entry {
        bool folder;
        int id;
        bool operator==(Entry const&) const = default;
    };
    // What the arrow keys move: a collection or an item of the page shown.
    struct Cursor {
        bool on = false, folder = false;
        int index = -1;
    };

    float Px(float d) const { return d * m_scale; }
    Cell& CellOf(Placed const& p) { return m_cells[p.tab][p.cell]; }
    Cell const& CellOf(Placed const& p) const { return m_cells[p.tab][p.cell]; }

    // The softened wallpaper under everything; without it the plain blur (or, with reduced transparency, a plain fill).
    void DrawBackdrop() {
        bool drawn = m_glassEnabled && m_backdrop->Render(std::clamp(m_open.value, 0.0f, 1.0f));
        if (!drawn) m_backdrop->PassThrough();
        m_appearance = m_plainAppearance;
        if (drawn) {
            m_appearance.lo = BlackInk() ? 0.10f : 0.045f;
            m_appearance.hi = 1;
            m_appearance.depth = 0.2f;
        }
        m_glass->Visual().IsVisible(!drawn);
        m_wallpaper->NeedSurface(this, !drawn);
    }
    void RedrawGlass() {
        if (!m_glassEnabled) return;
        for (auto const& lens : {m_searchLens.get(), m_tabLens.get()}) if (lens) lens->Redraw();
        if (m_editing) for (auto const& lens : {m_editLens.get(), m_sortLens.get(), m_addLens.get()}) if (lens) lens->Redraw();
        if (FolderMode()) for (size_t i = 0; i < m_folderCount; ++i) {
            if (m_openFolder < 0 && m_folders[i].visual.IsVisible() && m_folders[i].visual.Opacity() > 0.01f) m_folders[i].lens->Redraw();
        }
        if (m_panelLens->Visual().IsVisible()) m_panelLens->Redraw();
    }

    void RefreshMaterialPolicy(bool force = false) {
        bool enabled = LauncherGlassAllowed();
        if (enabled == m_glassEnabled && !force) return;
        auto replacement = std::make_unique<GlassPanel>(m_gpu, *m_wallpaper, LauncherMaterial::Backdrop(enabled), m_scale);
        m_root.Children().Remove(m_glass->Visual());
        m_glass = std::move(replacement);
        m_root.Children().InsertAtBottom(m_glass->Visual());
        m_glassEnabled = enabled;
        m_folderBrush.Color(Argb(enabled ? LauncherMaterial::AppsTile() : LauncherMaterial::fallback));
        m_folderHoverBrush.Color(Argb(enabled ? LauncherMaterial::AppsTileHover() : 0xFF344152));
        m_panel.Brush(m_gpu.Compositor().CreateColorBrush(Argb(PanelColour(m_panelClear))));
        for (auto& f : m_folders) f.glass.Brush(m_gpu.Compositor().CreateColorBrush(Argb(TileColour(f.clear))));
    }

    void ApplyAppearance() {
        if (!m_glassEnabled) return;
        m_appearanceMode = CurrentGlassMode();
        m_appearance = SolveGlass(Glass::Tinted, m_openBackdrop, m_appearanceMode);
        auto tint = LauncherMaterial::Backdrop(true).tint;
        auto alpha = static_cast<unsigned>(std::lround(m_appearance.depth * 42.0f));
        m_glass->SetTint((tint & 0x00FFFFFF) | (((tint >> 24) + alpha) << 24));
        m_backdrop->SetTone(SolveAppsTone(m_appearanceMode));
        // The curve has fitted the brightness already: glass on it only lifts a little, and is never dimmed a second time.
        m_plainAppearance = m_appearance;
    }

    void Place(HMONITOR monitor = nullptr) {
        MONITORINFO mi{sizeof(mi)};
        if (!monitor) monitor = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST);
        if (!GetMonitorInfoW(monitor, &mi)) return;
        m_rect = mi.rcMonitor;
        m_placing = true;
        SetWindowPos(m_hwnd, HWND_TOPMOST, m_rect.left, m_rect.top, m_rect.right - m_rect.left, m_rect.bottom - m_rect.top, SWP_NOACTIVATE);
        m_placing = false;
        m_size = {static_cast<float>(m_rect.right - m_rect.left), static_cast<float>(m_rect.bottom - m_rect.top)};
        auto dpi = GetDpiForWindow(m_hwnd);
        if (dpi && m_scale != dpi / 96.0f) RebuildForDpi(dpi / 96.0f);
        m_root.Size(m_size);
        m_content.Size(m_size);
        m_header.Size(m_size);
        m_scrim.Size(m_size);
        m_glass->Layout(0, 0, m_size.x, m_size.y, {m_rect.left, m_rect.top});
        m_backdrop->Place(m_rect, m_scale);
    }

    void RebuildForDpi(float scale) {
        m_scale = scale;
        RefreshMaterialPolicy(true);
        m_header.Children().RemoveAll();
        m_badgeBrush = nullptr;
        BuildHeader();
        m_content.Children().Remove(m_panelTitle);
        m_gridHost.Children().RemoveAll();
        BuildFolderPanel();
        m_gridHost.Children().InsertAtTop(m_grid);
        m_folderLayer.Children().RemoveAll();
        m_folders.clear();
        m_folderCount = 0;
        m_openFolder = -1;
        m_folderOpen = {};
        for (auto const& dot : m_dots) m_content.Children().Remove(dot);
        m_dots.clear();
        // Icon workers hold Cell addresses. Rebuild their visuals in place.
        for (auto& tab : m_cells) for (auto& cell : tab) {
            if (cell.visual) m_grid.Children().Remove(cell.visual);
            auto raw = cell.rawIcon;
            auto framed = cell.framedIcon;
            auto mini = cell.miniIcon;
            bool nativeTile = cell.nativeTile;
            bool present = cell.present, shelved = cell.shelved;
            bool requested = cell.iconRequested;
            unsigned revision = cell.iconRevision;
            auto failedOpening = cell.iconFailedOpening;
            cell = Cell{std::move(cell.item)};
            cell.present = present;
            cell.shelved = shelved;
            cell.iconRequested = requested;
            cell.iconRevision = revision;
            cell.iconFailedOpening = failedOpening;
            cell.rawIcon = raw;
            cell.framedIcon = framed;
            cell.miniIcon = mini;
            cell.nativeTile = nativeTile;
            ApplyIcon(cell);
        }
    }

    float CollectionWidth() const {
        float margin = std::clamp(m_size.x * 0.055f, Px(18), Px(92));
        return std::max(Px(1), std::min(m_size.x - 2 * margin, Px(8 * kFolderCellW)));
    }
    struct Toolbar {
        D2D1_RECT_F search, tabs, edit, sort, add;
        float bottom;
    };
    static bool Contains(D2D1_RECT_F const& box, float x, float y) {
        return x >= box.left && x < box.right && y >= box.top && y < box.bottom;
    }
    Toolbar ToolbarBounds() const {
        float width = CollectionWidth(), left = (m_size.x - width) / 2, right = left + width;
        float top = std::clamp(m_size.y * 0.062f, Px(16), Px(72));
        float tabW = std::min(Px(2*kTabW), width), editW = std::min(Px(kEditW), width * 0.26f);
        float gap = Px(12), h = Px(kSearchH);
        bool singleRow = width >= Px(860);
        int actions = !m_editing ? 0 : m_adding ? 2 : m_tab == 1 ? 3 : 2;
        float actionsW = actions ? actions*editW + (actions-1)*gap : 0;
        float searchW = std::clamp(singleRow ? width - 2*(std::max(tabW, actionsW)+gap) :
            width - (m_editing ? actionsW + gap : 0), Px(1), Px(kSearchW));
        float searchX = singleRow || !m_editing ? (m_size.x - searchW)/2 : left;
        float tabsX = singleRow ? left : (m_size.x - tabW)/2;
        float tabsY = singleRow ? top + (h-Px(kTabH))/2 : top+h+Px(10);
        float editX = right-editW, sortX = editX-gap-editW;
        return {{searchX,top,searchX+searchW,top+h}, {tabsX,tabsY,tabsX+tabW,tabsY+Px(kTabH)},
                {editX,top,right,top+h}, {sortX,top,sortX+editW,top+h}, {sortX-gap-editW,top,sortX-gap,top+h}, std::max(top+h,tabsY+Px(kTabH))};
    }

    void BuildHeader() {
        auto const& c = m_gpu.Compositor();
        // The controls are the folders' own glass (one material everywhere), not flat fills.
        auto lens = [&](std::unique_ptr<LauncherLens>& made, float radius) {
            made = std::make_unique<LauncherLens>(m_gpu, m_backdrop->Soft(), radius, m_scale);
            m_header.Children().InsertAtTop(made->Visual());
        };
        lens(m_searchLens, kSearchH / 2);
        lens(m_tabLens, kTabH / 2);
        lens(m_editLens, kSearchH / 2);
        lens(m_sortLens, kSearchH / 2);
        lens(m_addLens, kSearchH / 2);
        m_search = c.CreateSpriteVisual();
        m_search.Brush(c.CreateColorBrush(Argb(BlackInk() ? 0x30FFFFFF : 0x12FFFFFF)));
        m_searchGeometry = c.CreateRoundedRectangleGeometry();
        m_search.Clip(c.CreateGeometricClip(m_searchGeometry));
        m_header.Children().InsertAtTop(m_search);
        auto rimShape = c.CreateSpriteShape(m_searchRim = c.CreateRoundedRectangleGeometry());
        rimShape.StrokeBrush(c.CreateColorBrush(Argb(0x40FFFFFF)));
        rimShape.StrokeThickness(Px(1));
        m_searchRimVisual = c.CreateShapeVisual();
        m_searchRimVisual.Shapes().Append(rimShape);
        m_header.Children().InsertAtTop(m_searchRimVisual);
        m_glyph = c.CreateSpriteVisual();
        m_header.Children().InsertAtTop(m_glyph);
        m_tabRail = c.CreateSpriteVisual();
        m_tabRail.Brush(c.CreateColorBrush(Argb(BlackInk() ? 0x22FFFFFF : 0x0CFFFFFF)));
        m_tabRailShape = c.CreateRoundedRectangleGeometry();
        m_tabRail.Clip(c.CreateGeometricClip(m_tabRailShape));
        m_header.Children().InsertAtTop(m_tabRail);
        m_queryText = c.CreateSpriteVisual();
        m_queryClip = c.CreateInsetClip();
        m_queryText.Clip(m_queryClip);
        m_header.Children().InsertAtTop(m_queryText);
        m_caret = c.CreateSpriteVisual();
        m_caret.Brush(c.CreateColorBrush(Argb(BlackInk() ? 0xE6000000 : 0xE6FFFFFF)));
        m_header.Children().InsertAtTop(m_caret);
        m_tabPill = c.CreateSpriteVisual();
        m_tabPill.Brush(TopLit(c, BlackInk() ? 0x90FFFFFF : 0x40FFFFFF, BlackInk() ? 0x70FFFFFF : 0x26FFFFFF));
        m_tabPillGeometry = c.CreateRoundedRectangleGeometry();
        m_tabPill.Clip(c.CreateGeometricClip(m_tabPillGeometry));
        m_header.Children().InsertAtTop(m_tabPill);
        for (int i = 0; i < 2; i++) {
            m_tabs[i] = c.CreateSpriteVisual();
            m_header.Children().InsertAtTop(m_tabs[i]);
        }
        // Segoe Fluent Icons E721: the search magnifier.
        auto glyph = m_gpu.MakeText(L"", Px(15), D2D1::ColorF(1, 1, 1, 0.75f), DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
        if (glyph.surface) {
            m_glyph.Brush(c.CreateSurfaceBrush(glyph.surface));
            m_glyph.Size({glyph.width, glyph.height});
        }
        // E711: clears what was typed.
        m_clear = c.CreateSpriteVisual();
        auto cross = m_gpu.MakeText(L"\xE711", Px(11), D2D1::ColorF(1, 1, 1, 0.78f), DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
        if (cross.surface) {
            m_clear.Brush(c.CreateSurfaceBrush(cross.surface));
            m_clear.Size({cross.width, cross.height});
        }
        m_clear.IsVisible(false);
        m_header.Children().InsertAtTop(m_clear);
        RenderTabs();
        m_editButton = c.CreateSpriteVisual();
        m_editShape = c.CreateRoundedRectangleGeometry();
        m_editButton.Clip(c.CreateGeometricClip(m_editShape));
        m_header.Children().InsertAtTop(m_editButton);
        m_editLabel = c.CreateSpriteVisual();
        m_editHint = c.CreateSpriteVisual();
        m_header.Children().InsertAtTop(m_editLabel);
        m_header.Children().InsertAtTop(m_editHint);
        m_sortButton = c.CreateSpriteVisual();
        m_sortButton.Brush(TopLit(c, 0x70FFFFFF, 0x38FFFFFF));
        m_sortShape = c.CreateRoundedRectangleGeometry();
        m_sortButton.Clip(c.CreateGeometricClip(m_sortShape));
        m_sortLabel = c.CreateSpriteVisual();
        auto sort = m_gpu.MakeText(LauncherText().sortApps, Px(13), D2D1::ColorF(1,1,1), DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (sort.surface) {
            m_sortLabel.Brush(c.CreateSurfaceBrush(sort.surface));
            m_sortLabel.Size({sort.width, sort.height});
        }
        SetTextHalo(m_sortLabel, 0.7f, Px(5));
        m_addButton = c.CreateSpriteVisual();
        m_addButton.Brush(TopLit(c, 0x70FFFFFF, 0x38FFFFFF));
        m_addShape = c.CreateRoundedRectangleGeometry();
        m_addButton.Clip(c.CreateGeometricClip(m_addShape));
        m_header.Children().InsertAtTop(m_addButton);
        m_addLabel = c.CreateSpriteVisual();
        auto add = m_gpu.MakeText(ToolText(L"Add apps", L"加入应用"), Px(13), D2D1::ColorF(1,1,1), DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (add.surface) {
            m_addLabel.Brush(c.CreateSurfaceBrush(add.surface));
            m_addLabel.Size({add.width, add.height});
        }
        SetTextHalo(m_addLabel, 0.7f, Px(5));
        m_header.Children().InsertAtTop(m_addLabel);
        m_header.Children().InsertAtTop(m_sortButton);
        m_header.Children().InsertAtTop(m_sortLabel);
        RenderEdit();
    }

    // 0 the left name (Desktop), 1 the right one.
    void SettleTabs() {
        m_pillLeft.target = static_cast<float>(1 - m_tab);
        m_pillRight.target = m_pillLeft.target + 1;
        m_pillLeft.Snap();
        m_pillRight.Snap();
        m_tabSlide = {};
        m_tabHover = m_actionHover = -1;
    }
    // What a new tab brings comes from its side, column after column.
    float TabShift(float x) const {
        float s = std::clamp(m_tabSlide.value, 0.0f, 1.0f);
        if (s <= 0.0005f) return 0;
        float along = std::clamp(x / std::max(1.0f, m_size.x), 0.0f, 1.0f);
        if (m_tabFrom < 0) along = 1 - along;
        return m_tabFrom * s * Px(60 + 130 * along);
    }
    float TabFade() const { return 1 - std::clamp(m_tabSlide.value, 0.0f, 1.0f); }

    void RenderTabs() {
        auto const& c = m_gpu.Compositor();
        wchar_t const* names[2] = {LauncherText().installedApps, LauncherText().desktopApps};
        for (int i = 0; i < 2; i++) {
            auto t = m_gpu.MakeText(names[i], Px(13.5f), D2D1::ColorF(1, 1, 1, 1.0f), DWRITE_FONT_WEIGHT_SEMI_BOLD);
            if (!t.surface) continue;
            m_tabs[i].Brush(c.CreateSurfaceBrush(t.surface));
            m_tabs[i].Size({t.width, t.height});
        }
    }

    void RenderEdit() {
        auto const& c = m_gpu.Compositor();
        m_editButton.Brush(TopLit(c, 0x86FFFFFF, 0x46FFFFFF));
        for (auto const& action : {m_editButton, m_editLabel}) action.IsVisible(m_editing);
        for (auto const& action : {m_sortButton, m_sortLabel}) action.IsVisible(m_editing);
        auto second = m_gpu.MakeText(m_adding ? ToolText(L"Choose files…", L"选择文件…") : LauncherText().sortApps, Px(13), D2D1::ColorF(1,1,1), DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (second.surface) { m_sortLabel.Brush(c.CreateSurfaceBrush(second.surface)); m_sortLabel.Size({second.width, second.height}); SetTextHalo(m_sortLabel, 0.7f, Px(5)); }
        for (auto const& action : {m_addButton, m_addLabel}) action.IsVisible(CanAdd());
        for (auto const& glass : {m_editLens.get(), m_sortLens.get()}) glass->Visual().IsVisible(m_editing && m_glassEnabled);
        auto label = m_gpu.MakeText(LauncherText().done, Px(13), D2D1::ColorF(1,1,1), DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (label.surface) { m_editLabel.Brush(c.CreateSurfaceBrush(label.surface)); m_editLabel.Size({label.width,label.height}); }
        auto hint = m_gpu.MakeText(m_adding ? ToolText(L"Click an app to put it on the Desktop tab. Type to search.", L"点击应用，加入桌面应用；输入可搜索。") :
            m_tab == 1 ? ToolText(L"Drag to arrange. The minus takes an app off this view; nothing is uninstalled or deleted.", L"拖动调整位置；点减号从这里移除应用，不会卸载，也不会删除文件。") :
            LauncherText().editHint, Px(12), D2D1::ColorF(1,1,1), DWRITE_FONT_WEIGHT_NORMAL);
        if (hint.surface) { m_editHint.Brush(c.CreateSurfaceBrush(hint.surface)); m_editHint.Size({hint.width,hint.height}); }
        SetTextHalo(m_editLabel, 0.7f, Px(5));
        SetTextHalo(m_editHint, 0.7f, Px(5));
        m_editHint.IsVisible(false);
    }
    bool InEditButton(float x, float y) const {
        return m_editing && Contains(ToolbarBounds().edit, x, y);
    }
    void SetEditing(bool editing) {
        CancelGesture();
        m_editing = editing;
        if (std::exchange(m_adding, false)) { m_query.clear(); ApplyFilter(); }
        m_glide = editing;
        m_cursor = {};
        m_selectedCells.clear();
        if (!editing && m_renameFolder >= 0) CommitRename();
        if (editing && !m_query.empty()) { m_query.clear(); ApplyFilter(); }
        RenderEdit(); Wake();
    }

    // ---- adding and removing (the Desktop tab, while editing) --------------
    bool InPick(float x, float y) const { return m_adding && Contains(ToolbarBounds().sort, x, y); }
    // What no scan finds: chosen in Windows' own dialog.
    void PickFiles() {
        winrt::com_ptr<IFileOpenDialog> picker;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(picker.put())))) return;
        COMDLG_FILTERSPEC kinds[] = {{ToolText(L"Programs and shortcuts", L"程序和快捷方式"), L"*.exe;*.lnk;*.url;*.bat;*.cmd;*.appref-ms"}, {ToolText(L"All files", L"所有文件"), L"*.*"}};
        picker->SetFileTypes(ARRAYSIZE(kinds), kinds);
        picker->SetTitle(ToolText(L"Choose what to add to the Desktop tab", L"选择要加入桌面应用的文件"));
        picker->SetOptions(FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_ALLOWMULTISELECT | FOS_NODEREFERENCELINKS);
        m_contextMenu = true;
        HRESULT chosen = picker->Show(m_hwnd);
        m_contextMenu = false;
        winrt::com_ptr<IShellItemArray> items;
        DWORD count = 0;
        if (SUCCEEDED(chosen) && SUCCEEDED(picker->GetResults(items.put()))) items->GetCount(&count);
        std::vector<std::wstring> paths;
        for (DWORD i = 0; i < count; ++i) {
            winrt::com_ptr<IShellItem> item;
            PWSTR path = nullptr;
            if (SUCCEEDED(items->GetItemAt(i, item.put())) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) paths.push_back(path);
            CoTaskMemFree(path);
        }
        AddFiles(paths);
        if (m_shown) TakeFocus();
    }
    void AddFiles(std::vector<std::wstring> const& paths) {
        auto& cells = m_cells[1];
        for (auto const& path : paths) {
            auto known = std::find_if(cells.begin(), cells.end(), [&](Cell const& c) { return Lower(c.item.launch) == Lower(path); });
            if (known != cells.end() && known->present) continue;
            AppSync::Get().AddFile(path);
            if (known == cells.end()) cells.push_back(Cell{AppSync::FileItem(path)});
            else { known->present = true; known->shelved = false; }
        }
        // Back on the page, where they now are: at the end.
        if (!paths.empty() && m_adding) {
            SetAdding(false);
            auto last = std::find_if(m_placed.rbegin(), m_placed.rend(), [&](Placed const& p) { return Lower(m_cells[1][p.cell].item.launch) == Lower(paths.back()); });
            if (last != m_placed.rend()) FlipTo(last->page);
        }
        Wake();
    }
    bool CanAdd() const { return m_editing && !m_adding && m_tab == 1 && m_renameFolder < 0; }
    void SetAdding(bool adding) {
        if (adding == m_adding || (adding && !CanAdd())) return;
        CancelGesture();
        m_adding = adding;
        m_glide = !adding;
        m_query.clear();
        m_selectedCells.clear();
        m_openFolder = -1;
        m_folderOpen = {};
        if (adding) {
            // Desktop items taken off earlier (perhaps before this start) are offered again.
            for (auto& item : AppSync::Get().HiddenItems()) {
                auto& cells = m_cells[1];
                auto known = std::find_if(cells.begin(), cells.end(), [&](Cell const& c) { return Lower(c.item.launch) == Lower(item.launch); });
                if (known == cells.end()) {
                    cells.push_back(Cell{std::move(item)});
                    known = std::prev(cells.end());
                    known->present = false;
                }
                if (!known->present) known->shelved = true;
            }
        }
        RenderEdit();
        ApplyFilter();
        Wake();
    }
    // Every installed app that is not on the Desktop tab yet, and what was taken off it.
    void PlaceOffers() {
        struct Offer { int rank, tab; size_t cell; std::wstring const* name; };
        std::vector<Offer> offers;
        std::set<std::wstring> names;
        for (auto const& cell : m_cells[1]) if (cell.present) { names.insert(Lower(cell.item.name)); names.insert(Lower(cell.item.launch)); }
        for (int tab : {1, 0}) for (size_t i = 0; i < m_cells[tab].size(); ++i) {
            auto const& cell = m_cells[tab][i];
            if (tab == 1 ? cell.present || !cell.shelved : !cell.present) continue;
            int rank = m_query.empty() ? 0 : AppMatch(cell.item.name, m_query);
            if (rank < 0 || names.contains(Lower(cell.item.launch)) || !names.insert(Lower(cell.item.name)).second) continue;
            offers.push_back({rank, tab, i, &cell.item.name});
        }
        std::stable_sort(offers.begin(), offers.end(), [](Offer const& a, Offer const& b) {
            if (a.rank != b.rank) return a.rank < b.rank;
            return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, a.name->c_str(), -1, b.name->c_str(), -1,
                                   nullptr, nullptr, 0) == CSTR_LESS_THAN;
        });
        int columns = FolderColumns(), perPage = columns * Rows();
        for (size_t n = 0; n < offers.size(); n++) {
            int at = static_cast<int>(n) % perPage;
            m_placed.push_back({offers[n].cell, static_cast<int>(n) / perPage, (at % columns) * Px(kFolderCellW) + Px((kFolderCellW - kCellW) / 2),
                                (at / columns) * PitchY() + Px((kFolder - kIcon) / 2), offers[n].tab});
        }
        m_pageCount = std::max(1, (static_cast<int>(offers.size()) + perPage - 1) / perPage);
    }
    void AddOffer(int n) {
        if (!m_adding || n < 0 || n >= static_cast<int>(m_placed.size())) return;
        auto placed = m_placed[n];
        auto item = CellOf(placed).item;
        AppSync::Get().Show(item.launch);
        auto& cells = m_cells[1];
        auto known = std::find_if(cells.begin(), cells.end(), [&](Cell const& c) { return Lower(c.item.launch) == Lower(item.launch); });
        if (known == cells.end()) {
            item.group = kShortcuts;
            cells.push_back(Cell{std::move(item)});
        } else {
            known->present = true;
            known->shelved = false;
        }
        Replace();
        Wake();
    }
    // Where the minus of a placed app is (in the window), if it has one.
    bool Removable(Placed const& p) const {
        return m_editing && !m_adding && FolderMode() && p.tab == 1 && m_tab == 1 && !m_editDrag.active && m_cells[1][p.cell].item.group == kShortcuts;
    }
    int BadgeAt(float x, float y) const {
        if (Closing()) return -1;
        for (size_t n = 0; n < m_placed.size(); ++n) {
            auto const& p = m_placed[n];
            if (p.page != CurrentPage() || !Removable(p)) continue;
            float bx = GridLeft() + p.x + (p.page - m_page.value) * m_size.x + Px((kCellW - kIcon * kArt) / 2 + 3);
            float by = GridTop() + p.y + Px(kIconTop + kIcon * (1 - kArt) / 2 + 3);
            if (std::hypot(x - bx, y - by) < Px(15)) return static_cast<int>(n);
        }
        return -1;
    }
    void ShowBadge(Cell& cell, bool shown) {
        if (!cell.badge && !shown) return;
        auto const& c = m_gpu.Compositor();
        int px = std::max(8, static_cast<int>(std::ceil(Px(24))));
        if (!m_badgeBrush) {
            auto surface = m_gpu.NewSurface(px, px);
            m_gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
                float r = px / 2.0f;
                winrt::com_ptr<ID2D1SolidColorBrush> plate, line;
                dc->CreateSolidColorBrush(D2D1::ColorF(0.93f, 0.94f, 0.95f, 0.95f), plate.put());
                dc->CreateSolidColorBrush(D2D1::ColorF(0.20f, 0.20f, 0.22f, 1), line.put());
                dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r, r), r - 1, r - 1), plate.get());
                dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r * 0.52f, r - Px(1.1f), r * 1.48f, r + Px(1.1f)), Px(1.1f), Px(1.1f)), line.get());
            });
            m_badgeBrush = c.CreateSurfaceBrush(surface);
        }
        if (!cell.badge) {
            cell.badge = c.CreateSpriteVisual();
            cell.badge.Brush(m_badgeBrush);
            cell.badge.Size({static_cast<float>(px), static_cast<float>(px)});
            cell.badge.Offset({std::round(Px((kCellW - kIcon * kArt) / 2 + 3) - px / 2.0f), std::round(Px(kIconTop + kIcon * (1 - kArt) / 2 + 3) - px / 2.0f), 0});
            cell.visual.Children().InsertAtTop(cell.badge);
        }
        cell.badge.IsVisible(shown);
    }
    void RemoveFromDesktop(size_t index) {
        auto& cell = m_cells[1][index];
        AppSync::Get().Hide(cell.item);
        cell.present = false;
        cell.shelved = true;
        ShowBadge(cell, false);
        m_selectedCells.clear();
        Replace();
        Wake();
    }

    void UpdateQueryText() {
        auto const& c = m_gpu.Compositor();
        bool empty = m_query.empty();
        auto t = m_gpu.MakeText(empty ? std::wstring(m_renameFolder >= 0 ? LauncherText().renameHint : Ui().search) : m_query, Px(15),
                                D2D1::ColorF(1, 1, 1, empty ? 0.72f : 0.98f), DWRITE_FONT_WEIGHT_NORMAL);
        if (t.surface) {
            m_queryText.Brush(c.CreateSurfaceBrush(t.surface));
            m_queryText.Size({t.width, t.height});
            m_queryWidth = empty ? 0 : t.width;
        }
        // Nothing found: a quiet line in the middle of the grid.
        bool none = !FolderMode() && m_placed.empty() && m_catalogReady;
        if (none) {
            auto n = m_gpu.MakeText(Ui().noMatches, Px(14), D2D1::ColorF(1, 1, 1, 0.6f));
            if (n.surface) {
                m_empty.Brush(c.CreateSurfaceBrush(n.surface));
                m_empty.Size({n.width, n.height});
            }
        }
        m_empty.Opacity(none ? 1.0f : 0.0f);
        Wake();
    }

    // ---- what a collection is made of (right click) -----------------------
    // 缥缈 (misty, the default): soft glass over the softened wallpaper, whatever Settings says.
    // 琉璃 (clear): 光学玻璃 · 晶莹, the wallpaper itself sharp in it.
    static std::wstring MaterialKey(int tab, int id) { return L"folder." + std::to_wstring(tab) + L"." + std::to_wstring(id); }
    static bool ClearCollection(int tab, int id) {
        wchar_t value[16]{}, all[16]{};
        GetPrivateProfileStringW(L"apps", L"folder_material", L"misty", all, ARRAYSIZE(all), SettingsPath().c_str());
        GetPrivateProfileStringW(L"apps", MaterialKey(tab, id).c_str(), all, value, ARRAYSIZE(value), SettingsPath().c_str());
        return !wcscmp(value, L"clear");
    }
    std::unique_ptr<LauncherLens> MakeCollectionLens(bool clear, float radius) {
        return std::make_unique<LauncherLens>(m_gpu, clear ? *m_wallpaper : m_backdrop->Soft(), radius, m_scale, clear ? L"optical_liquid" : L"optical_soft");
    }
    void ToneCollection(LauncherLens& lens, bool clear) const {
        auto const& look = clear ? m_plainAppearance : m_appearance;
        lens.SetTone(look.lo, look.hi, look.shadow, look.depth);
    }
    unsigned TileColour(bool clear) const {
        return !m_glassEnabled ? LauncherMaterial::fallback : clear ? PanelColour(true) : LauncherMaterial::AppsTile();
    }
    unsigned PanelColour(bool clear) const {
        // (Names are read on it: over the sharp wallpaper a little shade.)
        return !m_glassEnabled ? LauncherMaterial::fallback : clear ? (BlackInk() ? 0x60FFFFFFu : 0x38101012u) : LauncherMaterial::AppsPanel();
    }
    void DressFolder(Folder& f) {
        bool clear = ClearCollection(m_tab, f.group);
        if (f.lens && f.clear == clear) return;
        if (f.lens) f.visual.Children().Remove(f.lens->Visual());
        f.clear = clear;
        f.lens = MakeCollectionLens(clear, kFolderRadius);
        f.visual.Children().InsertAtBottom(f.lens->Visual());
        f.glass.Brush(m_gpu.Compositor().CreateColorBrush(Argb(TileColour(clear))));
    }
    void DressPanel() {
        bool clear = m_openFolder >= 0 && m_folders[m_openFolder].clear;
        if (clear != m_panelClear) {
            m_gridHost.Children().Remove(m_panelLens->Visual());
            m_panelClear = clear;
            m_panelLens = MakeCollectionLens(clear, kPanelRadius);
            m_gridHost.Children().InsertAtBottom(m_panelLens->Visual());
        }
        m_panel.Brush(m_gpu.Compositor().CreateColorBrush(Argb(PanelColour(clear))));
    }
    void SetCollectionMaterial(int id, bool clear, bool all) {
        auto path = SettingsPath();
        bool saved;
        if (all) {
            for (auto const& f : m_layout.folders) WritePrivateProfileStringW(L"apps", MaterialKey(f.tab, f.id).c_str(), nullptr, path.c_str());
            saved = WritePrivateProfileStringW(L"apps", L"folder_material", clear ? L"clear" : L"misty", path.c_str());
        } else saved = WritePrivateProfileStringW(L"apps", MaterialKey(m_tab, id).c_str(), clear ? L"clear" : L"misty", path.c_str());
        if (!saved) MessageBoxW(m_hwnd, LauncherText().saveFailed, L"YDesk", MB_OK | MB_ICONERROR);
        for (size_t i = 0; i < m_folderCount; ++i) DressFolder(m_folders[i]);
        if (m_openFolder >= 0) DressPanel();
        Layout();
        RedrawGlass();
        Wake();
    }

    // ---- folders ----------------------------------------------------------
    // Without a search, each section is a glass folder (iPhone-like): a tile
    // with a 3x3 preview of its first items and its name; a click springs it
    // open into a large glass panel, its name above, the items inside.
    bool FolderMode() const { return !m_adding && (m_query.empty() || m_renameFolder >= 0); }

    // The liquid glass edge: bright along the top, fading down the sides.
    wuc::ShapeVisual MakeRim(wuc::CompositionRoundedRectangleGeometry& shape) {
        auto const& c = m_gpu.Compositor();
        shape = c.CreateRoundedRectangleGeometry();
        auto stroke = c.CreateSpriteShape(shape);
        auto edge = c.CreateLinearGradientBrush();
        edge.StartPoint({0, 0});
        edge.EndPoint({0, 1});
        edge.ColorStops().Append(c.CreateColorGradientStop(0.0f, Argb(0xD9FFFFFF)));
        edge.ColorStops().Append(c.CreateColorGradientStop(0.45f, Argb(0x2EFFFFFF)));
        edge.ColorStops().Append(c.CreateColorGradientStop(1.0f, Argb(0x59FFFFFF)));
        stroke.StrokeBrush(edge);
        stroke.StrokeThickness(Px(1.2f));
        auto visual = c.CreateShapeVisual();
        visual.Shapes().Append(stroke);
        return visual;
    }
    void PlaceRim(wuc::ShapeVisual const& rim, wuc::CompositionRoundedRectangleGeometry const& shape, float x, float y, float w, float h, float r) {
        rim.Offset({x, y, 0});
        rim.Size({w, h});
        shape.Offset({Px(0.6f), Px(0.6f)});
        shape.Size({w - Px(1.2f), h - Px(1.2f)});
        shape.CornerRadius({r, r});
    }

    void BuildFolderPanel() {
        auto const& c = m_gpu.Compositor();
        m_panelClear = false;
        m_panelLens = MakeCollectionLens(false, kPanelRadius);
        m_panelLens->Visual().IsVisible(false);
        m_gridHost.Children().InsertAtTop(m_panelLens->Visual());
        m_panel = c.CreateSpriteVisual();
        m_panel.Brush(c.CreateColorBrush(Argb(m_glassEnabled ? LauncherMaterial::AppsPanel() : LauncherMaterial::fallback)));
        m_panelShape = c.CreateRoundedRectangleGeometry();
        m_panel.Clip(c.CreateGeometricClip(m_panelShape));
        m_panel.IsVisible(false);
        m_gridHost.Children().InsertAtTop(m_panel);
        m_panelRim = MakeRim(m_panelRimShape);
        m_panelRim.IsVisible(false);
        m_gridHost.Children().InsertAtTop(m_panelRim);
        m_panelTitle = c.CreateSpriteVisual();
        m_panelTitle.Opacity(0);
        m_content.Children().InsertAtTop(m_panelTitle);
    }

    Folder& FolderAtIndex(size_t i) {
        auto const& c = m_gpu.Compositor();
        while (m_folders.size() <= i) {
            Folder f;
            f.visual = c.CreateContainerVisual();
            f.visual.Size({Px(kFolderCellW), Px(kFolderCellH)});
            float gx = (Px(kFolderCellW) - Px(kFolder)) / 2, gy = Px(kFolderTop);
            f.lens = MakeCollectionLens(false, kFolderRadius);
            f.visual.Children().InsertAtTop(f.lens->Visual());
            f.glass = c.CreateSpriteVisual();
            f.glass.Brush(m_folderBrush);
            auto shape = c.CreateRoundedRectangleGeometry();
            shape.Size({Px(kFolder), Px(kFolder)});
            shape.CornerRadius({Px(kFolderRadius), Px(kFolderRadius)});
            f.glass.Clip(c.CreateGeometricClip(shape));
            f.glass.Size({Px(kFolder), Px(kFolder)});
            f.glass.Offset({gx, gy, 0});
            f.visual.Children().InsertAtTop(f.glass);
            f.hover = c.CreateSpriteVisual();
            f.hover.Brush(m_selectionBrush);
            f.hover.Clip(c.CreateGeometricClip(shape));
            f.hover.Size(f.glass.Size());
            f.hover.Offset(f.glass.Offset());
            f.hover.IsVisible(false);
            f.visual.Children().InsertAtTop(f.hover);
            f.rim = MakeRim(f.rimShape);
            PlaceRim(f.rim, f.rimShape, gx, gy, Px(kFolder), Px(kFolder), Px(kFolderRadius));
            f.visual.Children().InsertAtTop(f.rim);
            float inner = (Px(kFolder) - 3 * Px(kMini) - 2 * Px(kMiniGap)) / 2;
            for (int k = 0; k < 9; k++) {
                auto mini = c.CreateSpriteVisual();
                mini.Size({Px(kMini), Px(kMini)});
                mini.Offset({gx + inner + (k % 3) * (Px(kMini) + Px(kMiniGap)), gy + inner + (k / 3) * (Px(kMini) + Px(kMiniGap)), 0});
                f.visual.Children().InsertAtTop(mini);
                f.minis.push_back(mini);
            }
            f.label = c.CreateSpriteVisual();
            f.visual.Children().InsertAtTop(f.label);
            m_folderLayer.Children().InsertAtTop(f.visual);
            m_folders.push_back(std::move(f));
        }
        return m_folders[i];
    }

    void ResizeFolderVisual(Folder& f, int columns, int rows) {
        f.columns = columns; f.rows = rows;
        f.width = kFolder + (columns-1)*kFolderCellW;
        f.height = kFolder + (rows-1)*PitchY()/m_scale;
        float gx=Px((kFolderCellW-kFolder)/2), gy=Px(kFolderTop);
        f.visual.Size({Px(columns*kFolderCellW),rows*PitchY()});
        f.glass.Size({Px(f.width),Px(f.height)});
        auto shape=m_gpu.Compositor().CreateRoundedRectangleGeometry();
        shape.Size(f.glass.Size()); shape.CornerRadius({Px(kFolderRadius),Px(kFolderRadius)});
        f.glass.Clip(m_gpu.Compositor().CreateGeometricClip(shape));
        f.hover.Size(f.glass.Size());
        f.hover.Clip(m_gpu.Compositor().CreateGeometricClip(shape));
        PlaceRim(f.rim,f.rimShape,gx,gy,Px(f.width),Px(f.height),Px(kFolderRadius));
        // (A larger collection spreads its nine, without pushing them into its corners.)
        float inset=kFolder/2-1.5f*kMini-kMiniGap, gapX=std::min((f.width-2*inset-3*kMini)/2,kMini*2.2f), gapY=std::min((f.height-2*inset-3*kMini)/2,kMini*2.2f);
        float left=(f.width-3*kMini-2*gapX)/2, top=(f.height-3*kMini-2*gapY)/2;
        for(size_t k=0;k<f.minis.size();++k)
            f.minis[k].Offset({std::round(gx+Px(left+(k%3)*(kMini+gapX))), std::round(gy+Px(top+(k/3)*(kMini+gapY))),0});
    }

    // The previews follow the icons as they arrive.
    void RefreshFolderPreviews(Cell* changed = nullptr) {
        auto const& c = m_gpu.Compositor();
        auto& cells = m_cells[m_tab];
        for (size_t i = 0; i < m_folderCount; i++) {
            auto& f = m_folders[i];
            if (m_openFolder>=0 || f.page!=CurrentPage()) continue;
            for (size_t k = 0; k < f.minis.size(); k++) {
                bool has = k < f.items.size();
                if (changed && (!has || changed != &cells[f.items[k]])) continue;
                f.minis[k].IsVisible(has);
                if (!has) continue;
                Cell& cell = cells[f.items[k]];
                RequestIcon(&cell);
                f.minis[k].Brush(cell.miniIcon ? cell.miniIcon : IconBrush(cell));
                if (cell.plated && !f.minis[k].Clip()) {
                    auto shape = c.CreateRoundedRectangleGeometry();
                    shape.Size({Px(kMini), Px(kMini)});
                    shape.CornerRadius({Px(kMini) * kSquircle, Px(kMini) * kSquircle});
                    f.minis[k].Clip(c.CreateGeometricClip(shape));
                } else if (!cell.plated) {
                    f.minis[k].Clip(nullptr);
                }
            }
        }
    }

    void PlaceFolders() {
        auto& cells = m_cells[m_tab];
        std::map<int, std::vector<size_t>> grouped;
        std::vector<size_t> loose;
        for (size_t i = 0; i < cells.size(); ++i) {
            if (!cells[i].present) continue;
            int folder = m_layout.FolderFor(m_tab, cells[i].item.launch, cells[i].item.group);
            if (folder < 0) loose.push_back(i); else grouped[folder].push_back(i);
        }
        SortByLayout(loose);
        for (auto& [id, indices] : grouped) SortByLayout(indices);
        // While something is dragged, the others already make room for it.
        if (m_reflow.active && m_editDrag.cell >= 0) {
            auto held = SelectedFor(static_cast<size_t>(m_editDrag.cell));
            auto isHeld = [&](size_t i) { return std::find(held.begin(), held.end(), i) != held.end(); };
            if (m_reflow.group < 0) for (auto& [id, indices] : grouped) std::erase_if(indices, isHeld);
            else {
                std::erase_if(loose, isHeld);
                for (auto& [id, indices] : grouped) std::erase_if(indices, isHeld);
                grouped[m_reflow.group] = m_reflow.order;
            }
        }
        int cols = FolderColumns();
        int rows = Rows();
        int perPage = cols * rows;
        std::vector<bool> occupied;
        auto allocate = [&](int w, int h, int firstSlot = 0) {
            for(int slot=firstSlot;;++slot) {
                int at=slot%perPage, x=at%cols, y=at/cols;
                if(x+w>cols || y+h>rows) continue;
                if(static_cast<int>(occupied.size())<slot+perPage) occupied.resize(slot+perPage);
                bool free=true;
                for(int dy=0;dy<h;++dy) for(int dx=0;dx<w;++dx) if(occupied[slot+dy*cols+dx]) free=false;
                if(!free) continue;
                for(int dy=0;dy<h;++dy) for(int dx=0;dx<w;++dx) occupied[slot+dy*cols+dx]=true;
                return slot;
            }
        };
        int lastSlot=0;
        float left = (m_size.x - cols * Px(kFolderCellW)) / 2;
        auto position = [&](int n) {
            int at = n % perPage;
            return std::pair{left + (at % cols) * Px(kFolderCellW), GridTop() + (at / cols) * PitchY()};
        };
        // The order of the page: collections first, unless one was put among the apps.
        std::vector<Entry> sequence;
        std::vector<LauncherFolder const*> among;
        for (auto const& definition : m_layout.folders) {
            if (definition.tab != m_tab || !definition.enabled) continue;
            bool empty = grouped[definition.id].empty();
            bool dragSource = false;  // (its last app is in the hand)
            if (m_editDrag.active && m_editDrag.cell >= 0) {
                auto const& inHand = cells[m_editDrag.cell].item;
                dragSource = m_layout.FolderFor(m_tab, inHand.launch, inHand.group) == definition.id;
            }
            if (empty && definition.id < 100 && !dragSource) continue;
            if (definition.place < 0) sequence.push_back({true, definition.id});
            else among.push_back(&definition);
        }
        for (size_t i : loose) sequence.push_back({false, static_cast<int>(i)});
        std::stable_sort(among.begin(), among.end(), [](auto* a, auto* b) { return a->place < b->place; });
        for (auto* f : among) sequence.insert(sequence.begin() + std::min<size_t>(f->place, sequence.size()), Entry{true, f->id});
        if (m_reflow.active && m_reflow.group < 0) sequence = m_reflow.sequence;
        else m_sequence = sequence;
        // The open collection by its id: others may have come or gone before it.
        if (m_openFolder >= 0) {
            int ordinal = -1, at = 0;
            for (auto const& entry : sequence) if (entry.folder && m_layout.Find(m_tab, entry.id)) {
                if (entry.id == m_parentFolder) ordinal = at;
                ++at;
            }
            m_openFolder = ordinal;
            if (ordinal < 0) m_folderOpen = {};
        }
        size_t count = 0;
        int nextFolderSlot = 0;
        bool leading = true;
        for (auto const& entry : sequence) if (entry.folder) {
            auto* found = m_layout.Find(m_tab, entry.id);
            if (!found) continue;
            auto const& definition = *found;
            auto& members = grouped[definition.id];
            Folder& f = FolderAtIndex(count++);
            f.group = definition.id;
            f.name = definition.name;
            DressFolder(f);
            f.items = members;
            int w=std::min(cols,definition.columns), h=std::min(rows,definition.rows);
            int slot=allocate(w,h,leading ? nextFolderSlot : 0); lastSlot=std::max(lastSlot,slot+(h-1)*cols+w);
            nextFolderSlot = slot + 1;
            f.page = slot / perPage;
            auto [x,y] = position(slot); f.x = x; f.y = y;
            ResizeFolderVisual(f,w,h);
            auto t = m_gpu.MakeLabel(f.name, Px(kLabelSize), Px(std::max(f.width, kCellW - 8)), D2D1::ColorF(1,1,1,0.97f));
            if (t.surface) {
                f.label.Brush(m_gpu.Compositor().CreateSurfaceBrush(t.surface)); f.label.Size({t.width,t.height});
                f.label.Offset({std::round((Px(w*kFolderCellW)-t.width)/2), std::round(Px(kFolderTop+f.height+kLabelGap)), 0});
                SetTextHalo(f.label, kLabelHalo, Px(4));
            }
        } else {
            leading = false;
            size_t i = static_cast<size_t>(entry.id);
            int slot=allocate(1,1); lastSlot=std::max(lastSlot,slot+1);
            auto [x,y] = position(slot);
            if(m_openFolder<0) m_placed.push_back({i, slot / perPage, x - GridLeft() + Px((kFolderCellW-kCellW)/2),
                               y - GridTop() + Px((kFolder-kIcon)/2), m_tab});
        }
        m_folderCount = count;
        for (size_t i = 0; i < m_folders.size(); ++i) m_folders[i].visual.IsVisible(i < count);
        RefreshFolderPreviews();
        m_pageCount = std::max(1, (lastSlot+perPage-1)/perPage);
        if (m_openFolder >= static_cast<int>(count)) m_openFolder = -1;
        if (m_openFolder >= 0) PlaceOpenFolder();
    }

    // The open folder's items, page by page, inside its panel.
    void PlaceOpenFolder() {
        DressPanel();
        Folder const& f = m_folders[m_openFolder];
        int n = static_cast<int>(f.items.size());
        // As large as what is in it asks for: three columns up to nine items, then four, then five.
        int cols = std::clamp(static_cast<int>((m_size.x-Px(2*kPanelPad+48))/Px(kPanelCellW)), 1, n <= 9 ? 3 : n <= 16 ? 4 : 5);
        int rows = std::clamp(static_cast<int>((GridHeight() - Px(2 * kPanelPad + 70)) / Px(kPanelCellH)), 1, std::clamp((n + cols - 1) / cols, 1, 4));
        float pw = cols * Px(kPanelCellW) + 2 * Px(kPanelPad), ph = rows * Px(kPanelCellH) + 2 * Px(kPanelPad);
        float px = std::round((m_size.x - pw) / 2), py = std::round(GridTop() + (GridHeight() - ph) / 2 + Px(24));
        m_panelRect = {px, py, px + pw, py + ph};
        int perPage = cols * rows;
        for (int k = 0; k < n; k++) {
            int page = k / perPage, at = k % perPage;
            m_placed.push_back({f.items[k], page, px + Px(kPanelPad+(kPanelCellW-kCellW)/2) + (at % cols) * Px(kPanelCellW) - GridLeft(),
                                py - GridTop() + Px(kPanelPad+(kPanelCellH-kCellH)/2) + (at / cols) * Px(kPanelCellH), m_tab});
        }
        m_pageCount = std::max(1, (n + perPage - 1) / perPage);
        auto t = m_gpu.MakeText(f.name, Px(28), D2D1::ColorF(1, 1, 1, 0.98f),
                                DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (t.surface) {
            m_panelTitle.Brush(m_gpu.Compositor().CreateSurfaceBrush(t.surface));
            m_panelTitle.Size({t.width, t.height});
        }
    }

    int FolderAt(float x, float y) const {
        for (size_t i = 0; i < m_folderCount; i++) {
            auto const& f = m_folders[i];
            if (f.page != CurrentPage()) continue;
            float gx = f.x + (Px(kFolderCellW) - Px(kFolder)) / 2 + (f.page - m_page.value) * m_size.x;
            float gy = f.y + Px(kFolderTop);
            if (x >= gx && x < gx + Px(f.width) && y >= gy && y < gy + Px(f.height) + Px(26)) return static_cast<int>(i);
        }
        return -1;
    }

    void OpenFolder(int i) {
        if (i < 0 || i >= static_cast<int>(m_folderCount)) return;
        m_selectedCells.clear();
        m_parentPage = CurrentPage();
        m_parentFolder = m_folders[i].group;
        bool byKey = m_cursor.on;
        m_tabSlide = {};  // (its icons do not glide about inside the panel)
        m_openFolder = i;
        m_folderOpen.target = 1;
        m_folderHover = -1;
        ApplyFilter();
        if (byKey && !m_placed.empty()) m_cursor = {true, false, 0};
        Wake();
    }

    void CloseFolder() {
        m_selectedCells.clear();
        m_folderOpen.target = 0;
        m_hoverIndex = -1;
        Wake();
    }

    void RestoreOverviewPage(int page, int folderId) {
        for (size_t i = 0; i < m_folderCount; ++i)
            if (m_folders[i].group == folderId) { page = m_folders[i].page; break; }
        m_page.target = static_cast<float>(std::clamp(page, 0, m_pageCount - 1));
        m_page.Snap();
        RenderDots();
    }

    void ReturnToCollection() {
        bool byKey = m_cursor.on;
        m_openFolder = -1;
        m_folderOpen = {};
        ApplyFilter();
        RestoreOverviewPage(m_parentPage, m_parentFolder);
        if (byKey) for (size_t i = 0; i < m_folderCount; ++i)
            if (m_folders[i].group == m_parentFolder) m_cursor = {true, true, static_cast<int>(i)};
    }

    // The same page again after something in it changed places.
    void Replace() {
        int page = CurrentPage();
        ApplyFilter();
        m_page.target = static_cast<float>(std::clamp(page, 0, m_pageCount - 1));
        m_page.Snap();
        RenderDots();
    }

    bool InPanel(float x, float y) const {
        return m_openFolder >= 0 && x >= m_panelRect.left && x < m_panelRect.right && y >= m_panelRect.top && y < m_panelRect.bottom;
    }

    // Lays the matching items out (positions only; the visuals follow in
    // Layout): as folders, the open folder's items, or, while searching, as
    // one ranked grid.
    void ApplyFilter() {
        if (m_renameFolder >= 0) { UpdateQueryText(); return; }
        for (auto& cells : m_cells) {
            for (auto& cell : cells) if (cell.visual) {
                cell.visual.IsVisible(false);
                if (!m_editing || !FolderMode()) Wobble(cell, false);
            }
        }
        m_placed.clear();
        if (FolderMode()) {
            m_pageCount = 1;
            PlaceFolders();
            m_page = {};
            m_hoverIndex = -1;
            m_cursor = {};
            UpdateQueryText();
            RenderDots();
            return;
        }
        m_openFolder = -1;
        m_folderOpen = {};
        m_folderCount = 0;
        for (auto& f : m_folders) f.visual.IsVisible(false);
        if (m_adding) PlaceOffers();
        else PlaceResults();
        m_page = {};
        m_hoverIndex = -1;
        // The first result is the one Enter opens, and it shows.
        m_cursor = {!m_placed.empty(), false, m_placed.empty() ? -1 : 0};
        UpdateQueryText();
        RenderDots();
    }

    // What was typed, found in both tabs: best match first, apps before files. The Desktop's own shortcut stands for the
    // installed app of the same name.
    void PlaceResults() {
        struct Found { int rank; bool file; std::wstring const* name; int tab; size_t cell; };
        std::vector<Found> found;
        std::set<std::wstring> names;
        for (int tab : {1, 0}) {
            auto const& cells = m_cells[tab];
            for (size_t i = 0; i < cells.size(); i++) {
                auto const& item = cells[i].item;
                if (!cells[i].present) continue;
                int rank = AppMatch(item.name, m_query);
                if (rank < 0) continue;
                bool file = tab == 1 && item.group != kShortcuts;
                if (tab == 1 && !file) names.insert(Lower(item.name));
                if (tab == 0 && names.contains(Lower(item.name))) continue;
                found.push_back({rank, file, &item.name, tab, i});
            }
        }
        std::stable_sort(found.begin(), found.end(), [](Found const& a, Found const& b) {
            if (a.file != b.file) return b.file;
            if (a.rank != b.rank) return a.rank < b.rank;
            if (a.name->size() != b.name->size() && a.rank == 0) return a.name->size() < b.name->size();
            return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, a.name->c_str(), -1, b.name->c_str(), -1,
                                   nullptr, nullptr, 0) == CSTR_LESS_THAN;
        });
        int columns = FolderColumns(), perPage = columns * Rows();
        for (size_t n = 0; n < found.size(); n++) {
            int at = static_cast<int>(n) % perPage;
            m_placed.push_back({found[n].cell, static_cast<int>(n) / perPage, (at % columns) * Px(kFolderCellW) + Px((kFolderCellW - kCellW) / 2),
                                (at / columns) * PitchY() + Px((kFolder - kIcon) / 2), found[n].tab});
        }
        m_pageCount = std::max(1, (static_cast<int>(found.size()) + perPage - 1) / perPage);
    }

    static constexpr float kLabelHalo = 0.42f;
    int FolderColumns() const { return std::clamp(static_cast<int>(CollectionWidth() / Px(kFolderCellW)), 1, 8); }
    float GridTop() const { return ToolbarBounds().bottom + Px(40); }
    float GridHeight() const { return std::max(Px(1), m_size.y - GridTop() - Px(72)); }
    float GridLeft() const { return (m_size.x - FolderColumns() * Px(kFolderCellW)) / 2; }
    int Rows() const { return std::max(1, static_cast<int>(GridHeight() / Px(kFolderCellH))); }
    // The rows share the whole height: no empty strip under the last one.
    float PitchY() const { return std::round(std::clamp(GridHeight() / Rows(), Px(kFolderCellH), Px(kFolderCellH * 1.25f))); }
    int CurrentPage() const { return std::clamp(static_cast<int>(std::lround(m_page.target)), 0, m_pageCount - 1); }
    bool IsCurrentPageCell(Cell const* cell) const {
        for (auto const& p : m_placed)
            if (p.page == CurrentPage() && &CellOf(p) == cell) return true;
        return false;
    }

    // ---- the keyboard's selection ------------------------------------------
    struct Target { bool folder; int index, page; float x, y; };
    std::vector<Target> Targets() const {
        std::vector<Target> all;
        if (FolderMode() && m_openFolder < 0) {
            for (size_t i = 0; i < m_folderCount; ++i) {
                auto const& f = m_folders[i];
                all.push_back({true, static_cast<int>(i), f.page, f.x + Px((kFolderCellW - kFolder + f.width) / 2), f.y + Px(kFolderTop + f.height / 2)});
            }
        }
        for (size_t n = 0; n < m_placed.size(); ++n) {
            auto const& p = m_placed[n];
            all.push_back({false, static_cast<int>(n), p.page, GridLeft() + p.x + Px(kCellW / 2), GridTop() + p.y + Px(kIconTop + kIcon / 2)});
        }
        return all;
    }
    void Select(Target const& t) {
        if (t.page != CurrentPage()) FlipTo(t.page);
        m_cursor = {true, t.folder, t.index};
        m_hoverIndex = m_folderHover = -1;
        Wake();
    }
    // To the nearest one in that direction; past the edge of a page, to the next page's same row.
    void MoveCursor(int dx, int dy) {
        auto all = Targets();
        int page = CurrentPage();
        Target const* from = nullptr;
        for (auto const& t : all) if (m_cursor.on && t.folder == m_cursor.folder && t.index == m_cursor.index && t.page == page) from = &t;
        Target const* best = nullptr;
        float least = 0;
        auto consider = [&](Target const& t, float cost) {
            if (!best || cost < least) { best = &t; least = cost; }
        };
        if (!from) {
            for (auto const& t : all) if (t.page == page) consider(t, t.y * 4 + t.x);
        } else {
            float row = Px(kPanelCellH) * 0.6f;
            for (auto const& t : all) {
                if (t.page != page || &t == from) continue;
                float x = (t.x - from->x) * dx, y = (t.y - from->y) * dy;
                if (dx && x > Px(20) && std::fabs(t.y - from->y) < row) consider(t, x + 3 * std::fabs(t.y - from->y));
                if (dy && y > Px(20)) consider(t, y + 2 * std::fabs(t.x - from->x));
            }
            if (!best && dx) {
                for (auto const& t : all) if (t.page == page + dx) consider(t, 3 * std::fabs(t.y - from->y) + t.x * dx);
            }
        }
        if (best) Select(*best);
    }
    bool OpenCursor() {
        if (!m_cursor.on) return false;
        if (m_cursor.folder) {
            if (m_cursor.index < 0 || m_cursor.index >= static_cast<int>(m_folderCount) || m_folders[m_cursor.index].page != CurrentPage()) return false;
            OpenFolder(m_cursor.index);
        } else {
            if (m_cursor.index < 0 || m_cursor.index >= static_cast<int>(m_placed.size()) || m_placed[m_cursor.index].page != CurrentPage()) return false;
            Launch(m_cursor.index);
        }
        return true;
    }

    void FlipTo(int page) {
        m_page.target = static_cast<float>(std::clamp(page, 0, m_pageCount - 1));
        m_hoverIndex = -1;
        m_cursor = {};
        if(FolderMode() && m_openFolder<0) RefreshFolderPreviews();
        // Reprioritize pending work after a page change; a slow prior page
        // must not leave the new page behind all its queued extraction jobs.
        {
            std::lock_guard lock(m_mutex);
            std::stable_partition(m_jobs.begin(),m_jobs.end(),[&](IconJob const& job){
                return IsCurrentPageCell(job.cell);
            });
        }
        RenderDots();
        Wake();
    }

    float PageDotsY() const {
        return m_openFolder>=0 ? m_panelRect.bottom-Px(20) : GridTop()+GridHeight()+Px(kDotsBelow);
    }
    // Folder pages keep their controls inside the box.
    void RenderDots() {
        auto const& c = m_gpu.Compositor();
        while (static_cast<int>(m_dots.size()) < m_pageCount) {
            auto dot = c.CreateSpriteVisual();
            dot.Brush(c.CreateColorBrush(Argb(0xFFFFFFFF)));
            auto clip = c.CreateEllipseGeometry();
            clip.Center({Px(kDot) / 2, Px(kDot) / 2});
            clip.Radius({Px(kDot) / 2, Px(kDot) / 2});
            dot.Clip(c.CreateGeometricClip(clip));
            dot.Size({Px(kDot), Px(kDot)});
            m_content.Children().InsertAtTop(dot);
            m_dots.push_back(dot);
        }
        int current = CurrentPage();
        float width = (m_pageCount - 1) * Px(kDotGap), x0 = m_size.x / 2 - width / 2 - Px(kDot) / 2, y = PageDotsY();
        for (int i = 0; i < static_cast<int>(m_dots.size()); i++) {
            bool shown = i < m_pageCount && m_pageCount > 1;
            m_dots[i].IsVisible(shown);
            m_dots[i].Offset({std::round(x0 + i * Px(kDotGap)), std::round(y), 0});
            m_dots[i].Opacity(i == current ? 0.95f : 0.35f);
        }
    }

    int DotAt(float x, float y) const {
        if (m_pageCount < 2) return -1;
        float width = (m_pageCount - 1) * Px(kDotGap), x0 = m_size.x / 2 - width / 2, cy = PageDotsY() + Px(kDot) / 2;
        if (std::fabs(y - cy) > Px(12)) return -1;
        int i = static_cast<int>(std::lround((x - x0) / Px(kDotGap)));
        return i >= 0 && i < m_pageCount && std::fabs(x - (x0 + i * Px(kDotGap))) < Px(9) ? i : -1;
    }

    void Layout() {
        float cx = m_size.x / 2;
        auto toolbar = ToolbarBounds();
        float searchX = toolbar.search.left, searchY = toolbar.search.top;
        float searchW = toolbar.search.right - searchX;
        m_search.Offset({searchX, searchY, 0});
        m_search.Size({searchW, Px(kSearchH)});
        m_searchGeometry.Size({searchW, Px(kSearchH)});
        m_searchGeometry.CornerRadius({Px(kSearchH) / 2, Px(kSearchH) / 2});
        m_searchRimVisual.Offset({searchX, searchY, 0});
        m_searchRimVisual.Size({searchW, Px(kSearchH)});
        m_searchRim.Offset({Px(0.5f), Px(0.5f)});
        m_searchRim.Size({std::max(0.0f, searchW - Px(1)), Px(kSearchH) - Px(1)});
        m_searchRim.CornerRadius({Px(kSearchH) / 2, Px(kSearchH) / 2});
        m_searchRimVisual.IsVisible(!m_glassEnabled);  // the lens draws its own edge
        PlaceLens(m_searchLens, toolbar.search, true);
        PlaceLens(m_tabLens, toolbar.tabs, true);
        PlaceLens(m_editLens, toolbar.edit, m_editing);
        PlaceLens(m_sortLens, toolbar.sort, m_editing);
        PlaceLens(m_addLens, toolbar.add, CanAdd());
        float addW = toolbar.add.right - toolbar.add.left, addH = toolbar.add.bottom - toolbar.add.top;
        m_addButton.Offset({toolbar.add.left, toolbar.add.top, 0});
        m_addButton.Size({addW, addH});
        m_addShape.Size({addW, addH});
        m_addShape.CornerRadius({addH / 2, addH / 2});
        auto addSize = m_addLabel.Size();
        m_addLabel.Offset({toolbar.add.left + (addW - addSize.x) / 2, toolbar.add.top + (addH - addSize.y) / 2, 0});
        auto clearSize = m_clear.Size();
        bool clearable = !m_query.empty() && m_renameFolder < 0;
        m_clear.IsVisible(clearable);
        m_clear.Offset({std::round(toolbar.search.right - Px(18) - clearSize.x), std::round(searchY + (Px(kSearchH) - clearSize.y) / 2), 0});
        auto glyphSize = m_glyph.Size();
        m_glyph.Offset({searchX + Px(16), searchY + (Px(kSearchH) - glyphSize.y) / 2, 0});
        auto qs = m_queryText.Size();
        float textX = searchX + Px(44);
        float textWidth = std::max(0.0f, toolbar.search.right - textX - Px(clearable ? 42 : 14));
        float textScroll = std::max(0.0f, m_queryWidth - textWidth);
        m_queryText.Offset({textX - textScroll, searchY + (Px(kSearchH) - qs.y) / 2, 0});
        m_queryClip.LeftInset(textScroll);
        m_queryClip.RightInset(std::max(0.0f, qs.x - textWidth - textScroll));
        m_caretPos = {textX + std::min(m_queryWidth, textWidth) + Px(1), searchY + Px(11)};
        m_caret.Offset({m_caretPos.x, m_caretPos.y, 0});
        m_caret.Size({m_editing && !m_adding && m_renameFolder < 0 ? 0 : Px(1.5f), Px(18)});

        float tabW = (toolbar.tabs.right-toolbar.tabs.left)/2, tabH = Px(kTabH);
        float tabsX = toolbar.tabs.left, tabsY = toolbar.tabs.top;
        m_tabRail.Offset({tabsX, tabsY, 0});
        m_tabRail.Size({2*tabW, tabH});
        m_tabRailShape.Size({2*tabW, tabH});
        m_tabRailShape.CornerRadius({tabH / 2, tabH / 2});
        float inset = Px(2);
        // Stretched, it gets slimmer, as a drop does; pressed, it spreads.
        float pillL = std::clamp(m_pillLeft.value, -0.05f, 1.0f), pillR = std::clamp(m_pillRight.value, 1.0f, 2.05f);
        float stretch = std::clamp(pillR - pillL - 1, 0.0f, 1.0f), slim = Px(5) * stretch;
        float pillW = std::max(1.0f, (pillR - pillL) * tabW - 2 * inset), pillH = std::max(1.0f, tabH - 2 * inset - 2 * slim);
        m_tabPill.Offset({tabsX + pillL * tabW + inset, tabsY + inset + slim, 0});
        m_tabPill.Size({pillW, pillH});
        m_tabPillGeometry.Size({pillW, pillH});
        m_tabPillGeometry.CornerRadius({pillH / 2, pillH / 2});
        for (int i = 0; i < 2; i++) {
            auto s = m_tabs[i].Size();
            // Each name lights up by how much of the pill lies under it, and grows a little with it.
            float from = static_cast<float>(1 - i);
            float covered = std::clamp(std::min(pillR, from + 1) - std::max(pillL, from), 0.0f, 1.0f);
            float grow = 0.95f + 0.05f * covered + 0.03f * m_tabHot[i] * (1 - covered);
            m_tabs[i].CenterPoint({s.x / 2, s.y / 2, 0});
            m_tabs[i].Scale({grow, grow, 1});
            m_tabs[i].Opacity(std::min(1.0f, 0.66f + 0.34f * covered + 0.2f * m_tabHot[i]));
            m_tabs[i].Offset({std::round(tabsX + (1-i) * tabW + (tabW - s.x) / 2), std::round(tabsY + (tabH - s.y) / 2), 0});
        }
        float editX = toolbar.edit.left, editY = toolbar.edit.top, editW = toolbar.edit.right - editX;
        m_editButton.Offset({editX, editY, 0});
        float editH = toolbar.edit.bottom - editY;
        m_editButton.Size({editW, editH});
        m_editShape.Size({editW, editH});
        m_editShape.CornerRadius({editH/2, editH/2});
        auto editSize = m_editLabel.Size();
        m_editLabel.Offset({editX + (editW-editSize.x)/2, editY + (editH-editSize.y)/2, 0});
        auto sort = toolbar.sort;
        float sortW = sort.right - sort.left, sortH = sort.bottom - sort.top;
        m_sortButton.Offset({sort.left, sort.top, 0});
        m_sortButton.Size({sortW, sortH});
        m_sortShape.Size({sortW, sortH});
        m_sortShape.CornerRadius({sortH/2, sortH/2});
        auto sortSize = m_sortLabel.Size();
        m_sortLabel.Offset({sort.left+(sortW-sortSize.x)/2, sort.top+(sortH-sortSize.y)/2, 0});
        auto hintSize = m_editHint.Size();
        m_editHint.Offset({(m_size.x-hintSize.x)/2, toolbar.bottom + Px(10), 0});
        m_editHint.IsVisible(false);  // (how to edit is told in Settings > Desktop and Dock)
        // The actions light up and swell a little under the pointer.
        struct { wuc::SpriteVisual button, label; float* hot; float rest; } actions[] = {
            {m_editButton, m_editLabel, &m_actionHot[0], 0.55f}, {m_sortButton, m_sortLabel, &m_actionHot[1], 0.30f}, {m_addButton, m_addLabel, &m_actionHot[2], 0.30f}};
        for (auto& a : actions) {
            a.button.Opacity(a.rest + (1 - a.rest) * *a.hot);
            float swell = 1 + 0.05f * *a.hot;
            auto size = a.label.Size();
            a.label.CenterPoint({size.x / 2, size.y / 2, 0});
            a.label.Scale({swell, swell, 1});
        }

        float gridTop = GridTop(), gridH = GridHeight();
        m_foldersMoving = false;
        m_gridHost.Size({m_size.x, gridH});
        LayoutFolders(gridTop, gridH);
        // Pages sit side by side; the grid slides to the current one.
        m_grid.Offset({-std::round(m_page.value * m_size.x), 0, 0});
        auto es = m_empty.Size();
        m_empty.Offset({std::round(cx - es.x / 2), std::round(gridTop + Px(40)), 0});

        float left = GridLeft();
        auto onScreen = [&](int page) { return std::fabs(page - m_page.value) < 1.0f; };
        ++m_stamp;
        m_cellsMoving = false;
        float ease = m_dt > 0 ? 1 - std::exp(-m_dt * 20) : 0;
        auto approach = [&](float& value, float target) {
            if (value == target) return;
            value += (target - value) * ease;
            if (std::fabs(target - value) < 0.01f) value = target;
            else m_cellsMoving = true;
        };
        bool dragging = m_editDrag.active && m_editDrag.cell >= 0;
        for (size_t n = 0; n < m_placed.size(); n++) {
            auto const& p = m_placed[n];
            Cell& cell = CellOf(p);
            bool inView = onScreen(p.page);
            if (!inView) {
                if (cell.visual) cell.visual.IsVisible(false);
                Wobble(cell, false);
                continue;
            }
            EnsureCellContent(cell);
            cell.visual.IsVisible(true);
            // Its place: at once, or gliding there when something made room (only what was already on screen glides).
            cell.x.target = p.page * m_size.x + left + p.x;
            cell.y.target = p.y;
            if (!m_glide || cell.stamp + 1 != m_stamp) {
                cell.x.Snap();
                cell.y.Snap();
            } else {
                for (Spring* s : {&cell.x, &cell.y}) {
                    s->Step(m_dt, 300);
                    if (std::fabs(s->target - s->value) < 0.4f && std::fabs(s->velocity) < 8) s->Snap();
                    else m_cellsMoving = true;
                }
            }
            cell.stamp = m_stamp;
            cell.visual.Offset({std::round(cell.x.value + TabShift(left + p.x)), std::round(cell.y.value), 0});
            bool held = dragging && m_selectedCells.contains(p.cell);
            bool target = dragging && m_editDrag.mergeCell == static_cast<int>(p.cell);
            float glow = (m_editing && m_selectedCells.contains(p.cell)) || target ? 1.0f :
                m_cursor.on && !m_cursor.folder && m_cursor.index == static_cast<int>(n) ? 1.0f :
                static_cast<int>(n) == m_hoverIndex ? (m_editing ? 0.55f : 1.0f) : 0.0f;
            approach(cell.glow, held ? 0.0f : glow);
            cell.hover.Opacity(cell.glow);
            approach(cell.press, (!m_editing || m_adding) && m_pressed == &cell ? 1.0f : 0.0f);
            // Pressed in as a key is; an app being opened comes towards the eye; one about to receive another makes room.
            float s = 1 - 0.07f * cell.press;
            if (m_launching == &cell && !m_shown) s *= 1 + 0.55f * (1 - std::clamp(m_open.value, 0.0f, 1.0f));
            if (target) s *= 0.86f;
            cell.icon.Scale({s, s, 1});
            cell.visual.Opacity(held ? 0.0f : TabFade());
            Wobble(cell, m_editing && !m_adding && !held);
            ShowBadge(cell, Removable(p));
        }
    }

    // A control's glass: in the header, which moves and scales with the content.
    void PlaceLens(std::unique_ptr<LauncherLens> const& lens, D2D1_RECT_F const& r, bool shown) {
        if (!lens) return;
        shown = shown && m_glassEnabled;
        lens->Visual().IsVisible(shown);
        if (!shown) return;
        float scale = m_content.Scale().x;
        auto offset = m_content.Offset();
        lens->SetTone(m_appearance.lo, m_appearance.hi, m_appearance.shadow, m_appearance.depth);
        lens->Layout(r.left, r.top, r.right - r.left, r.bottom - r.top, {m_rect.left, m_rect.top}, scale,
                     m_rect.left + offset.x + r.left * scale, m_rect.top + offset.y + r.top * scale);
    }

    void WobbleFolder(Folder& f, bool on) {
        if (f.wobbling == on) return;
        if (on) {
            BOOL animations = TRUE;
            SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
            if (!animations) return;
            auto const& c = m_gpu.Compositor();
            auto a = c.CreateScalarKeyFrameAnimation();
            auto soft = c.CreateCubicBezierEasingFunction({0.42f, 0}, {0.58f, 1});
            float turn = (f.group & 1) ? 0.9f : -0.9f;
            a.InsertKeyFrame(0.0f, 0.0f);
            a.InsertKeyFrame(0.25f, turn, soft);
            a.InsertKeyFrame(0.75f, -turn, soft);
            a.InsertKeyFrame(1.0f, 0.0f, soft);
            a.Duration(std::chrono::milliseconds(310 + (f.group * 37) % 80));
            a.IterationBehavior(wuc::AnimationIterationBehavior::Forever);
            f.visual.CenterPoint({Px((kFolderCellW - kFolder + f.width) / 2), Px(kFolderTop + f.height / 2), 0});
            f.visual.StartAnimation(L"RotationAngleInDegrees", a);
        } else {
            f.visual.StopAnimation(L"RotationAngleInDegrees");
            f.visual.RotationAngleInDegrees(0);
        }
        f.wobbling = on;
    }

    // Editing: the icons tremble, as on a phone (drawn by the compositor; off with Windows' animations).
    void Wobble(Cell& cell, bool on) {
        if (!cell.icon || cell.wobbling == on) return;
        if (on) {
            BOOL animations = TRUE;
            SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
            if (!animations) return;
            auto const& c = m_gpu.Compositor();
            unsigned seed = static_cast<unsigned>(reinterpret_cast<uintptr_t>(&cell) >> 4) * 2654435761u;
            float turn = (seed & 1) ? 1.3f : -1.3f;
            auto a = c.CreateScalarKeyFrameAnimation();
            auto soft = c.CreateCubicBezierEasingFunction({0.42f, 0}, {0.58f, 1});
            a.InsertKeyFrame(0.0f, 0.0f);
            a.InsertKeyFrame(0.25f, turn, soft);
            a.InsertKeyFrame(0.75f, -turn, soft);
            a.InsertKeyFrame(1.0f, 0.0f, soft);
            a.Duration(std::chrono::milliseconds(300 + (seed >> 8) % 90));
            a.IterationBehavior(wuc::AnimationIterationBehavior::Forever);
            cell.icon.StartAnimation(L"RotationAngleInDegrees", a);
        } else {
            cell.icon.StopAnimation(L"RotationAngleInDegrees");
            cell.icon.RotationAngleInDegrees(0);
        }
        cell.wobbling = on;
    }

    // Folder tiles, and the open folder growing out of its tile: the grid host
    // (the panel and the items in it) is scaled and moved from the tile's
    // place to the panel's, on the folder spring, and clipped to the panel.
    void LayoutFolders(float gridTop, float gridH) {
        bool folders = FolderMode();
        float fo = std::clamp(m_folderOpen.value, 0.0f, 1.0f);
        bool open = folders && m_openFolder >= 0;
        float contentScale = m_content.Scale().x;
        auto contentOffset = m_content.Offset();
        float shrink = 1 - 0.05f * fo;
        m_folderLayer.IsVisible(folders);
        if (folders) {
            ++m_folderStamp;
            for (size_t i = 0; i < m_folderCount; i++) {
                auto& f = m_folders[i];
                // To its place at once, or gliding there when something else made room.
                auto& glide = m_folderGlide[f.group];
                glide.x.target = f.x + f.page * m_size.x;
                glide.y.target = f.y;
                if (!m_glide || open || glide.stamp + 1 != m_folderStamp) {
                    glide.x.Snap();
                    glide.y.Snap();
                } else for (Spring* s : {&glide.x, &glide.y}) {
                    s->Step(m_dt, 300);
                    if (std::fabs(s->target - s->value) < 0.4f && std::fabs(s->velocity) < 8) s->Snap();
                    else m_foldersMoving = true;
                }
                glide.stamp = m_folderStamp;
                float drawX = glide.x.value + TabShift(f.x) - (open ? f.page : m_page.value) * m_size.x;
                f.visual.IsVisible(open ? f.page == m_parentPage : std::fabs(f.page - m_page.value) < 1.0f);
                bool held = m_editDrag.active && m_editDrag.folder == f.group;
                WobbleFolder(f, m_editing && !open && !held && f.visual.IsVisible());
                if(!f.visual.IsVisible() || (open && fo>0.99f)) continue;
                f.visual.Offset({std::round(drawX), std::round(glide.y.value), 0});
                f.hover.IsVisible(!open && !held && (static_cast<int>(i) == m_folderHover ||
                    (m_cursor.on && m_cursor.folder && m_cursor.index == static_cast<int>(i))));
                float gx = (Px(kFolderCellW) - Px(kFolder)) / 2, gy = Px(kFolderTop);
                // (Its glass does not follow the short glide of a tab change: redrawing every lens every frame made that stutter.)
                float sx = (drawX - TabShift(f.x) + gx - m_size.x / 2) * shrink + m_size.x / 2;
                float sy = (glide.y.value + gy - m_size.y / 2) * shrink + m_size.y / 2;
                f.lens->Visual().IsVisible(m_glassEnabled);
                f.rim.IsVisible(!m_glassEnabled);  // (琉璃: the same glass, shade and edge as when it is open)
                if (m_glassEnabled) {
                    ToneCollection(*f.lens, f.clear);
                    float scale = contentScale * shrink, lx = m_rect.left + contentOffset.x + sx * contentScale, ly = m_rect.top + contentOffset.y + sy * contentScale;
                    // (琉璃 too: exactly the piece of the wallpaper it lies on, at its own size; user, 2026-12-01.)
                    f.lens->Layout(gx, gy, Px(f.width), Px(f.height), {m_rect.left, m_rect.top}, scale, lx, ly);
                }
                // The open folder's own tile gives way to the panel.
                f.visual.Opacity(held ? 0.0f : (open && static_cast<int>(i) == m_openFolder ? 1 - fo : 1.0f) * TabFade());
            }
            float dim = 1 - 0.92f * fo;
            m_folderLayer.Opacity(dim);
            m_folderLayer.CenterPoint({m_size.x / 2, m_size.y / 2, 0});
            m_folderLayer.Scale({shrink, shrink, 1});
        }
        m_scrim.Opacity(open ? 0.16f * fo * std::clamp(m_open.value, 0.0f, 1.0f) : 0.0f);
        m_panel.IsVisible(open);
        m_panelRim.IsVisible(open && !m_glassEnabled);
        m_panelLens->Visual().IsVisible(open && m_glassEnabled);
        if (!open) {
            m_gridHost.Opacity(1);
            m_gridHost.Scale({1, 1, 1});
            m_gridHost.Offset({0, gridTop, 0});
            m_gridClip.LeftInset(0);
            m_gridClip.TopInset(0);
            m_gridClip.RightInset(0);
            m_gridClip.BottomInset(0);
            m_panelTitle.Opacity(0);
            return;
        }
        auto const& r = m_panelRect;
        float pw = r.right - r.left, ph = r.bottom - r.top;
        float localTop = r.top - gridTop;
        m_panel.Offset({r.left, localTop, 0});
        m_panel.Size({pw, ph});
        m_panelShape.Size({pw, ph});
        m_panelShape.CornerRadius({Px(kPanelRadius), Px(kPanelRadius)});
        PlaceRim(m_panelRim, m_panelRimShape, r.left, localTop, pw, ph, Px(kPanelRadius));
        m_gridClip.LeftInset(r.left);
        m_gridClip.TopInset(localTop);
        m_gridClip.RightInset(m_size.x - r.right);
        m_gridClip.BottomInset(std::max(0.0f, gridH - (localTop + ph)));
        // From the tile (its glass square) to the panel.
        auto const& f = m_folders[m_openFolder];
        float tileX = f.x + Px((kFolderCellW-kFolder+f.width)/2), tileY = f.y + Px(kFolderTop+f.height/2);
        float panelX = (r.left + r.right) / 2, panelY = (r.top + r.bottom) / 2;
        float from = std::min(Px(f.width)/pw,Px(f.height)/ph);
        float scale = from + (1 - from) * fo;
        m_gridHost.CenterPoint({panelX, panelY - gridTop, 0});
        m_gridHost.Scale({scale, scale, 1});
        m_gridHost.Offset({(tileX - panelX) * (1 - fo), gridTop + (tileY - panelY) * (1 - fo), 0});
        if (m_glassEnabled) {
            float sx = panelX + (r.left - panelX) * scale + (tileX - panelX) * (1 - fo);
            float sy = panelY + (r.top - panelY) * scale + (tileY - panelY) * (1 - fo);
            ToneCollection(*m_panelLens, m_panelClear);
            m_panelLens->Layout(r.left, localTop, pw, ph, {m_rect.left, m_rect.top}, contentScale * scale,
                m_rect.left + contentOffset.x + sx * contentScale, m_rect.top + contentOffset.y + sy * contentScale);
        }
        m_gridHost.Opacity(std::clamp(fo * 1.4f, 0.0f, 1.0f));
        auto ts = m_panelTitle.Size();
        m_panelTitle.Offset({std::round((m_size.x - ts.x) / 2), std::round(r.top - ts.y - Px(18) + Px(16) * (1 - fo)), 0});
        m_panelTitle.Opacity(fo);
    }

    void EnsureCellContent(Cell& cell) {
        EnsureCellVisual(cell);  // Drag can request content before the next layout frame.
        auto const& c = m_gpu.Compositor();
        if (!cell.labelMade) {
            auto label = m_gpu.MakeLabel(cell.item.name, Px(kLabelSize), Px(kCellW - 8), D2D1::ColorF(1, 1, 1, 0.97f));
            if (label.surface) {
                cell.label.Brush(c.CreateSurfaceBrush(label.surface));
                cell.label.Size({label.width, label.height});
                cell.label.Offset({std::round(Px(4)), std::round(Px(kLabelY)), 0});
                SetTextHalo(cell.label, kLabelHalo, Px(4));
            }
            cell.labelMade = true;
        }
        RequestIcon(&cell);
    }

    void EnsureCellVisual(Cell& cell) {
        if (cell.visual) return;
        auto const& c = m_gpu.Compositor();
        cell.visual = c.CreateContainerVisual();
        cell.visual.Size({Px(kCellW), Px(kCellH)});
        cell.visual.IsVisible(false);
        cell.hover = c.CreateSpriteVisual();
        cell.hover.Brush(m_selectionBrush);
        auto hoverShape = c.CreateRoundedRectangleGeometry();
        constexpr float highlightWidth = 136, highlightHeight = 150;
        hoverShape.Size({Px(highlightWidth), Px(highlightHeight)});
        hoverShape.CornerRadius({Px(20), Px(20)});
        cell.hover.Clip(c.CreateGeometricClip(hoverShape));
        cell.hover.Size({Px(highlightWidth), Px(highlightHeight)});
        cell.hover.Offset({Px((kCellW - highlightWidth) / 2), 0, 0});
        cell.hover.Opacity(0);
        cell.visual.Children().InsertAtTop(cell.hover);
        cell.icon = c.CreateSpriteVisual();
        SizeIcon(cell);
        cell.visual.Children().InsertAtTop(cell.icon);
        cell.label = c.CreateSpriteVisual();
        cell.visual.Children().InsertAtTop(cell.label);
        m_grid.Children().InsertAtTop(cell.visual);
        ApplyIcon(cell);
    }

    // ---- background loading -------------------------------------------------
    struct IconJob {
        Cell* cell;
        std::wstring source;
        unsigned revision;
        bool canFrame;
        std::wstring plateChoice, launch;
        bool firstOpenPage = false;
    };
    struct IconResult {
        unsigned revision;
        HBITMAP bitmap;
        bool nativeTile = false, frame = false, pale = false, round = false, art = false;
        RECT square{};
        ~IconResult() { if (bitmap) DeleteObject(bitmap); }
    };
    using Catalog = MenuCatalog;

    void StartWorker(std::shared_future<Catalog> initial) {
        HWND hwnd = m_hwnd;
        m_worker = std::thread([this, hwnd, initial = std::move(initial)]() mutable {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            auto catalog = TakeInitialMenuCatalog(std::move(initial));
            if (catalog) {
                RememberApps(catalog->first);
                SortByName(catalog->first);
                SortByName(catalog->second);
                m_lastScan = GetTickCount64();
            }
            if (PostMessageW(hwnd, kCatalogMessage, 0, reinterpret_cast<LPARAM>(catalog.get()))) catalog.release();
            ProcessIconJobs(hwnd);
            winrt::uninit_apartment();
        });
        m_iconWorker = std::thread([this,hwnd] {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
            ProcessIconJobs(hwnd);
            winrt::uninit_apartment();
        });
    }
    void StartFirstOpenIconWorkers() {
        if (!m_shown || !m_catalogReady || m_firstOpenIconWorkersChecked) return;
        m_firstOpenIconWorkersChecked = true;
        {
            std::lock_guard lock(m_mutex);
            size_t visiblePending = 0;
            for (auto& job : m_jobs) {
                job.firstOpenPage = IsCurrentPageCell(job.cell);
                visiblePending += job.firstOpenPage;
            }
            if (visiblePending < 4) return;
            m_firstOpenIconWorkersAllowed = true;
        }
        // Long Shell decodes can occupy both regular workers. Two temporary
        // workers help only with queued first-page icons, never hidden pages.
        for (auto& worker : m_firstOpenIconWorkers) {
            try {
                worker = std::thread([this, hwnd = m_hwnd] {
                    winrt::init_apartment(winrt::apartment_type::single_threaded);
                    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                    ProcessIconJobs(hwnd, true);
                    winrt::uninit_apartment();
                });
            } catch (std::system_error const&) {
                break; // The two regular workers continue to service the queue.
            }
        }
    }

    void StopFirstOpenIconWorkers() {
        std::lock_guard lock(m_mutex);
        m_firstOpenIconWorkersAllowed = false;
    }

    void ProcessIconJobs(HWND hwnd, bool firstOpenOnly = false) {
            while (true) {
                IconJob job;
                {
                    std::unique_lock lock(m_mutex);
                    if (!firstOpenOnly) m_wake.wait(lock, [&] { return m_stop || !m_jobs.empty(); });
                    if (m_stop || (firstOpenOnly && !m_firstOpenIconWorkersAllowed)) break;
                    auto next = m_jobs.begin();
                    if (firstOpenOnly)
                        next = std::find_if(next, m_jobs.end(), [](IconJob const& queued) { return queued.firstOpenPage; });
                    if (next == m_jobs.end()) break;
                    job = std::move(*next);
                    m_jobs.erase(next);
                }
                auto result = std::make_unique<IconResult>();
                result->revision = job.revision;
                result->bitmap = LoadLauncherIcon(job.source, kIconSource);
                if (result->bitmap) {
                    auto pixels = ReadIconPixels(result->bitmap);
                    result->round = job.canFrame && SquareTile(pixels, result->square);
                    result->art = result->round || (job.canFrame && ArtBounds(pixels, result->square));
                    result->nativeTile = result->round || IsPlatedIcon(pixels);
                    auto plate = ChooseIconPlate(pixels, job.canFrame ? job.plateChoice : L"none",
                        AnyOwnIconPlates() ? OwnIconPlate(LaunchPlateIdentity(job.launch)) : L"auto");
                    result->frame = plate != IconPlate::None;
                    result->pale = plate == IconPlate::Dark;
                }
                if (PostMessageW(hwnd, kIconMessage, reinterpret_cast<WPARAM>(job.cell),
                    reinterpret_cast<LPARAM>(result.get()))) result.release();
            }
    }

    void RequestIcon(Cell* cell) {
        // Retry a failed shell decode on the next opening, never every animation frame.
        if (cell->iconRequested || cell->iconFailedOpening == m_opening) return;
        {
            std::lock_guard lock(m_mutex);
            auto where = m_jobs.end();
            if (IsCurrentPageCell(cell)) {
                where = std::find_if(m_jobs.begin(), m_jobs.end(), [&](IconJob const& job) {
                    return !IsCurrentPageCell(job.cell);
                });
            }
            bool canFrame = cell->item.launch.starts_with(L"shell:AppsFolder\\") || cell->item.launch.starts_with(L"steam://") || cell->item.group == kShortcuts;
            m_jobs.insert(where, {cell, cell->item.iconSource, cell->iconRevision, canFrame, m_iconPlateChoice, cell->item.launch});
            cell->iconRequested = true;
        }
        m_wake.notify_one();
    }

    void OnCatalog(Catalog* catalog) {
        std::vector<CatalogItem>* lists[2] = {&catalog->first, &catalog->second};
        for (int tab = 0; tab < 2; tab++) {
            for (auto& item : *lists[tab]) m_cells[tab].push_back(Cell{std::move(item)});
        }
        m_catalogReady = true;
        m_desktopWatch = std::make_unique<DesktopWatch>(
            DesktopFolders(), [this, hwnd = m_hwnd] {
                auto generation = AppSync::Get().Generation();
                auto* items = new std::vector<CatalogItem>(LoadDesktopItems());
                AppSync::Get().Merge(*items, KnownApps());
                SortByName(*items);
                if (!PostMessageW(hwnd, kDesktopMessage, generation, reinterpret_cast<LPARAM>(items))) delete items;
            });
        // Apps follow the installed software: the Start menu's folders (an installer adds its shortcut there) are watched;
        // Store apps leave no file there, so opening Apps also rescans when the last scan is old.
        m_appsWatch = std::make_unique<DesktopWatch>(StartMenuFolders(), [this] { Rescan(); }, true, false);
        Log(L"Apps: %u apps, %u desktop items", static_cast<unsigned>(m_cells[0].size()), static_cast<unsigned>(m_cells[1].size()));
        ApplyFilter();
        WarmCurrentPageIcons();
        StartFirstOpenIconWorkers();
        Wake();
    }

    void WarmCurrentPageIcons() {
        // Other pages request their icons through EnsureCellContent on entry.
        for (auto const& placed : m_placed) if (placed.page == CurrentPage()) RequestIcon(&CellOf(placed));
    }

    wuc::CompositionSurfaceBrush IconBrush(Cell const& cell) const {
        return cell.framedIcon ? cell.framedIcon : cell.rawIcon;
    }

    void SizeIcon(Cell& cell) {
        float box = std::round(Px(kIcon)), side = cell.framedIcon ? box : std::round(Px(kIcon * kArt));
        cell.icon.Size({side, side});
        cell.icon.CenterPoint({side / 2, side / 2, 0});
        cell.icon.Offset({std::round((Px(kCellW) - side) / 2), std::round(Px(kIconTop) + (box - side) / 2), 0});
    }

    void ApplyIcon(Cell& cell) {
        auto brush = IconBrush(cell);
        if (!brush) return;
        auto const& c = m_gpu.Compositor();
        bool frame = static_cast<bool>(cell.framedIcon);
        cell.plated = cell.nativeTile || frame;
        if (!cell.icon) return;  // Folder previews only need artwork, not a full grid tile.
        cell.icon.Brush(brush);
        SizeIcon(cell);
        if (cell.nativeTile && !frame) {
            auto shape = c.CreateRoundedRectangleGeometry();
            auto side = cell.icon.Size().x;
            shape.Size({side, side});
            shape.CornerRadius({side * kSquircle, side * kSquircle});
            cell.icon.Clip(c.CreateGeometricClip(shape));
        } else cell.icon.Clip(nullptr);
        auto shadow = c.CreateDropShadow();
        shadow.BlurRadius(Px(13));
        shadow.Offset({0, Px(5), 0});
        shadow.Color(Argb(0x40000000));
        shadow.Mask(brush);
        cell.icon.Shadow(shadow);
    }

    void SetIconPlates(bool show) {
        if (!WritePrivateProfileStringW(L"apps", L"icon_plate", show ? L"auto" : L"none", SettingsPath().c_str())) {
            MessageBoxW(m_hwnd, LauncherText().saveFailed, L"YDesk", MB_OK | MB_ICONERROR);
            return;
        }
        ReloadIconPreferences();
    }

    void OnIcon(Cell* cell, std::unique_ptr<IconResult> result) {
        if (!result || (!cell->present && !cell->shelved) || cell->iconRevision != result->revision) return;
        if (!result->bitmap) {
            cell->iconRequested = false;
            cell->iconFailedOpening = m_opening;
            return;
        }
        HBITMAP bitmap = result->bitmap;
        auto const& c = m_gpu.Compositor();
        // Each size is drawn for itself: a full-size picture shown at a quarter in a collection would sparkle.
        auto makeBrush = [&](bool framed, float dips) {
            auto surface = m_gpu.SurfaceFromBitmap(bitmap, std::max(1, static_cast<int>(std::round(Px(dips)))), framed,
                framed && result->pale, 0.68f, result->art ? &result->square : nullptr, dips == kMini ? 0.04f : 0.0f, result->round);
            auto brush = c.CreateSurfaceBrush(surface);
            brush.Stretch(wuc::CompositionStretch::Uniform);
            brush.BitmapInterpolationMode(wuc::CompositionBitmapInterpolationMode::Linear);
            return brush;
        };
        cell->nativeTile = result->nativeTile;
        // A framed tile never uses the raw surface. Preference changes reload the icon.
        cell->rawIcon = result->frame ? nullptr : makeBrush(false, kIcon * kArt);
        cell->framedIcon = result->frame ? makeBrush(true, kIcon) : nullptr;
        cell->miniIcon = makeBrush(result->frame, kMini);
        ApplyIcon(*cell);
        if (FolderMode()) RefreshFolderPreviews(cell);
    }

    void ResetIcon(Cell& cell) {
        ++cell.iconRevision;
        cell.iconRequested = false;
        cell.iconFailedOpening = 0;
        cell.plated = cell.nativeTile = false;
        cell.rawIcon = cell.framedIcon = cell.miniIcon = nullptr;
        if (!cell.icon) return;
        cell.icon.Brush(nullptr);
        cell.icon.Clip(nullptr);
        cell.icon.Shadow(nullptr);
    }

    bool RefreshCell(Cell& cell, CatalogItem& item) {
        bool sourceChanged = cell.item.iconSource != item.iconSource;
        if (cell.present && !sourceChanged && cell.item.name == item.name &&
            cell.item.group == item.group && cell.item.addedAt == item.addedAt) return false;
        if (sourceChanged || cell.item.group != item.group) ResetIcon(cell);
        cell.item = std::move(item);
        cell.present = true;
        cell.labelMade = false;
        return true;
    }

    // ---- input ----------------------------------------------------------------
    static std::vector<std::wstring> StartMenuFolders() {
        std::vector<std::wstring> folders;
        for (auto id : {FOLDERID_CommonPrograms, FOLDERID_Programs}) {
            PWSTR path = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path))) folders.push_back(path);
            CoTaskMemFree(path);
        }
        return folders;
    }
    // The scan of installed apps as of the last catalog (the desktop watch merges the synced apps from it).
    void RememberApps(std::vector<CatalogItem> const& apps) { std::lock_guard lock(m_appsMutex); m_apps = apps; }
    std::vector<CatalogItem> KnownApps() { std::lock_guard lock(m_appsMutex); return m_apps; }
    // A fresh scan on a worker thread (never on the UI thread): Apps, and the Desktop with the apps that came after.
    void Rescan() {
        if (m_rescanning.exchange(true)) return;
        if (m_rescan.joinable()) m_rescan.join();
        HWND hwnd = m_hwnd;
        m_rescan = std::thread([this, hwnd] {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            try {
                auto generation = AppSync::Get().Generation();
                auto scan = std::make_unique<Catalog>(LoadInstalledApps(), LoadDesktopItems());
                int fresh = AppSync::Get().Merge(scan->second, scan->first);
                if (fresh) Log(L"Apps: %d new app(s) found; they are on the Desktop", fresh);
                RememberApps(scan->first);
                SortByName(scan->first);
                SortByName(scan->second);
                m_lastScan = GetTickCount64();
                if (PostMessageW(hwnd, kAppsMessage, generation, reinterpret_cast<LPARAM>(scan.get()))) scan.release();
            } catch (...) { Log(L"Apps: rescan failed; keeping the previous catalog"); }
            winrt::uninit_apartment();
            m_rescanning = false;
        });
    }
    void ReconcileApps() {
        if (!m_pendingApps) return;
        if (m_editing || m_swipe.down || m_contextMenu || m_openFolder >= 0 || m_renameFolder >= 0) { SetTimer(m_hwnd, kDesktopTimer, 400, nullptr); return; }
        auto items = std::move(m_pendingApps);
        auto& cells = m_cells[0];
        std::map<std::wstring, size_t> existing;
        for (size_t i = 0; i < cells.size(); ++i) existing[Lower(cells[i].item.launch)] = i;
        std::vector<bool> seen(cells.size());
        bool changed = false;
        for (auto& item : *items) {
            auto found = existing.find(Lower(item.launch));
            if (found == existing.end()) { cells.push_back(Cell{std::move(item)}); changed = true; continue; }
            size_t i = found->second;
            seen[i] = true;
            auto& cell = cells[i];
            changed |= RefreshCell(cell, item);
        }
        for (size_t i = 0; i < seen.size(); ++i) if (!seen[i] && cells[i].present) {  // uninstalled
            cells[i].present = false;
            if (cells[i].visual) cells[i].visual.IsVisible(false);
            ResetIcon(cells[i]);
            if (cells[i].label) cells[i].label.Brush(nullptr);
            cells[i].labelMade = false; changed = true;
        }
        if (changed) Log(L"Apps: catalog now %u apps", static_cast<unsigned>(cells.size()));
        if (changed && (m_tab == 0 || !FolderMode())) {
            int page = CurrentPage();
            ApplyFilter();
            m_page.target = static_cast<float>(std::clamp(page, 0, m_pageCount - 1));
            m_page.Snap();
            Layout();
            if (m_shown) Wake();
        }
    }

    void ReconcileDesktop() {
        if (!m_pendingDesktop) return;
        // Do not move a target underneath a drag, menu, or open collection.
        if (m_editing || m_swipe.down || m_contextMenu || m_openFolder >= 0 || m_renameFolder >= 0) {
            SetTimer(m_hwnd, kDesktopTimer, 400, nullptr);
            return;
        }
        KillTimer(m_hwnd, kDesktopTimer);
        // Read before the user added or removed something: not what the Desktop is now. Read it again.
        if (m_pendingGeneration != AppSync::Get().Generation()) {
            m_pendingDesktop.reset();
            m_rescanWanted = true;
            SetTimer(m_hwnd, kDesktopTimer, 300, nullptr);
            return;
        }
        auto items = std::move(m_pendingDesktop);
        auto& cells = m_cells[1];
        for (auto& cell : cells) cell.shelved = false;  // (marked again, from what is really there, when apps are added)
        std::map<std::wstring, size_t> existing;
        for (size_t i = 0; i < cells.size(); ++i) existing[Lower(cells[i].item.launch)] = i;
        std::vector<bool> seen(cells.size());
        bool changed = false;
        for (auto& item : *items) {
            auto found = existing.find(Lower(item.launch));
            if (found == existing.end()) { cells.push_back(Cell{std::move(item)}); changed = true; continue; }
            size_t i = found->second;
            seen[i] = true;
            auto& cell = cells[i];
            changed |= RefreshCell(cell, item);
        }
        for (size_t i = 0; i < seen.size(); ++i) if (!seen[i] && cells[i].present) {
            cells[i].present = false;
            if (cells[i].visual) cells[i].visual.IsVisible(false);
            ResetIcon(cells[i]);
            if (cells[i].label) cells[i].label.Brush(nullptr);
            cells[i].labelMade = false; changed = true;
        }
        if (changed && (m_tab == 1 || !FolderMode())) {
            int page = CurrentPage();
            ApplyFilter();
            m_page.target = static_cast<float>(std::clamp(page, 0, m_pageCount - 1));
            m_page.Snap();
            Layout();
            if (m_shown) Wake();
        }
    }

    int CellAt(float x, float y) const {
        float gridTop = GridTop();
        if (y < gridTop || y > gridTop + GridHeight()) return -1;
        int page = CurrentPage();
        float gx = x - GridLeft() + (m_page.value - page) * m_size.x, gy = y - gridTop;
        for (size_t n = 0; n < m_placed.size(); n++) {
            auto const& p = m_placed[n];
            if (p.page == page && gx >= p.x && gx < p.x + Px(kCellW) && gy >= p.y && gy < p.y + Px(kCellH)) return static_cast<int>(n);
        }
        return -1;
    }

    static void TraceVisibility(wchar_t const* what) {
        static bool const trace = GetEnvironmentVariableW(L"YDESK_TRACE", nullptr, 0) > 0;
        if (!trace) return;
        wchar_t cls[64]{};
        GetClassNameW(GetForegroundWindow(), cls, 64);
        Log(L"%ls (foreground %ls)", what, cls);
    }

    // One page per wheel notch (or per burst of a smooth wheel / touchpad).
    void OnWheel(int delta) {
        static bool const trace = GetEnvironmentVariableW(L"YDESK_TRACE", nullptr, 0) > 0;
        if (trace) Log(L"apps: wheel %d (page %d of %d)", delta, CurrentPage(), m_pageCount);
        auto now = std::chrono::steady_clock::now();
        if (now - m_lastWheel > std::chrono::milliseconds(300)) m_wheelSum = 0;
        m_lastWheel = now;
        m_wheelSum += delta;
        if (std::abs(m_wheelSum) < 100 || now - m_lastFlip < std::chrono::milliseconds(260)) return;
        FlipTo(CurrentPage() + (m_wheelSum < 0 ? 1 : -1));
        m_wheelSum = 0;
        m_lastFlip = now;
    }

    int TabAt(float x, float y) const {
        auto tabs = ToolbarBounds().tabs;
        if (!Contains(tabs, x, y)) return -1;
        return x < (tabs.left + tabs.right) / 2 ? 1 : 0;
    }

    bool InSearch(float x, float y) const {
        return Contains(ToolbarBounds().search, x, y);
    }

    bool InAdd(float x, float y) const { return CanAdd() && Contains(ToolbarBounds().add, x, y); }
    bool InClear(float x, float y) const {
        auto box = ToolbarBounds().search;
        return !m_query.empty() && m_renameFolder < 0 && Contains(box, x, y) && x >= box.right - Px(44);
    }

    void SwitchTab(int tab) {
        if (tab == m_tab) return;
        ResetGesture();
        if (GetCapture() == m_hwnd) ReleaseCapture();
        m_selectedCells.clear();
        if (m_renameFolder >= 0) { m_renameFolder = -1; m_query.clear(); }
        m_adding = false;
        m_glide = m_editing;
        m_tabFrom = tab == 0 ? 1.0f : -1.0f;
        BOOL animations = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
        m_tab = tab;
        m_pillLeft.target = static_cast<float>(1 - tab);
        m_pillRight.target = m_pillLeft.target + 1;
        if (animations) {
            m_tabSlide = {};
            m_tabSlide.value = 1;
        } else SettleTabs();
        m_openFolder = -1;
        m_folderOpen = {};
        m_folderHover = -1;
        RenderTabs();
        if (m_editing) { m_query.clear(); RenderEdit(); }
        ApplyFilter();
        Layout();  // before the next frame: nothing new is shown at full strength first
        Wake();
    }

    void Launch(int n) {
        if (m_editing) return;
        if (n < 0 || n >= static_cast<int>(m_placed.size())) return;
        Cell& cell = CellOf(m_placed[n]);
        OpenCatalogItem(cell.item);
        m_launching = &cell;
        Hide();
    }

    void SaveLayout() {
        if (!m_layout.Save(YDeskDataDir() / L"launcher-layout.tsv"))
            MessageBoxW(m_hwnd, LauncherText().saveFailed, L"YDesk", MB_OK | MB_ICONERROR);
    }
    void RenameFolder(int id) {
        if (!m_layout.Find(m_tab, id)) return;
        m_renameFolder = id;
        m_query.clear();
        UpdateQueryText();
        TakeFocus();
    }
    void CommitRename() {
        int page = CurrentPage(), folderId = m_renameFolder;
        if (auto folder = m_layout.Find(m_tab, m_renameFolder); folder && !m_query.empty()) {
            folder->name = m_query.substr(0, 64);
            SaveLayout();
        }
        m_renameFolder = -1; m_query.clear();
        ApplyFilter();
        if (m_openFolder < 0) RestoreOverviewPage(page, folderId);
    }
    void SortByLayout(std::vector<size_t>& indices) const {
        auto const& cells = m_cells[m_tab];
        std::stable_sort(indices.begin(), indices.end(), [&](size_t a, size_t b) {
            int left = m_layout.Order(m_tab, cells[a].item.launch), right = m_layout.Order(m_tab, cells[b].item.launch);
            return left != right ? left < right : Lower(cells[a].item.name) < Lower(cells[b].item.name);
        });
    }
    enum class AppSort { NameAscending, NameDescending, Newest, Oldest };

    void SortApps(AppSort mode) {
        if (m_renameFolder >= 0 || !m_catalogReady) return;
        auto const& cells = m_cells[m_tab];
        int page = CurrentPage();
        int openGroup = m_openFolder >= 0 ? m_folders[m_openFolder].group : -1;
        std::map<int, std::vector<size_t>> groups;
        for (size_t index = 0; index < cells.size(); ++index) {
            auto const& cell = cells[index];
            if (!cell.present) continue;
            int group = m_layout.FolderFor(m_tab, cell.item.launch, cell.item.group);
            if (openGroup < 0 || group == openGroup) groups[group].push_back(index);
        }
        auto isApp = [&](size_t index) { return m_tab == 0 || cells[index].item.group == kShortcuts; };
        auto less = [&](size_t a, size_t b) {
            auto const& left = cells[a].item;
            auto const& right = cells[b].item;
            if (mode == AppSort::Newest || mode == AppSort::Oldest) {
                if (left.addedAt != right.addedAt) {
                    if (!left.addedAt || !right.addedAt) return left.addedAt != 0;
                    return mode == AppSort::Newest ? left.addedAt > right.addedAt : left.addedAt < right.addedAt;
                }
            }
            int order = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS,
                left.name.c_str(), -1, right.name.c_str(), -1, nullptr, nullptr, 0);
            return order == (mode == AppSort::NameDescending ? CSTR_GREATER_THAN : CSTR_LESS_THAN);
        };
        for (auto& [group, order] : groups) {
            SortByLayout(order);
            std::vector<size_t> apps;
            std::copy_if(order.begin(), order.end(), std::back_inserter(apps), isApp);
            if (apps.size() < 2) continue;
            std::stable_sort(apps.begin(), apps.end(), less);
            auto next = apps.begin();
            for (auto& index : order) if (isApp(index)) index = *next++;
            StoreGroupOrder(group, order);
        }
        SaveLayout();
        ApplyFilter();
        RestoreOverviewPage(page, -1);
        Wake();
    }

    void ShowSortMenu() {
        if (m_renameFolder >= 0) return;
        auto box = ToolbarBounds().sort;
        POINT anchor{static_cast<LONG>((box.left + box.right)/2), static_cast<LONG>(box.bottom + Px(6))};
        ClientToScreen(m_hwnd, &anchor);
        auto const& text = LauncherText();
        std::vector<MenuItem> menu{
            MenuItem::Command(text.nameAscending, 1), MenuItem::Command(text.nameDescending, 2),
            MenuItem::Command(text.newest, 3), MenuItem::Command(text.oldest, 4),
            MenuItem::Command(text.iconPlates, 5, m_iconPlateChoice != L"none")
        };
        m_contextMenu = true;
        m_menu->ShowAbove(std::move(menu), anchor, [this](int command) {
            if (command == 5) SetIconPlates(m_iconPlateChoice == L"none");
            else if (command >= 1 && command <= 4) SortApps(static_cast<AppSort>(command - 1));
        }, false, true);
        m_contextMenu = m_menu->Visible();
        m_menu->OnClosed([this] { m_contextMenu = false; });
    }
    std::vector<size_t> GroupOrder(int group) {
        auto& cells = m_cells[m_tab];
        std::vector<size_t> indices;
        for (size_t i = 0; i < cells.size(); ++i)
            if (cells[i].present && m_layout.FolderFor(m_tab, cells[i].item.launch, cells[i].item.group) == group) indices.push_back(i);
        SortByLayout(indices);
        return indices;
    }
    void StoreGroupOrder(int group, std::vector<size_t> const& indices) {
        for (size_t i = 0; i < indices.size(); ++i) {
            auto const& item = m_cells[m_tab][indices[i]].item;
            m_layout.Assign(m_tab, item.launch, group);
            m_layout.items[{m_tab, item.launch}].order = static_cast<int>(i);
        }
    }
    void MoveItem(size_t cellIndex, int direction) {
        auto const& item = m_cells[m_tab][cellIndex].item;
        int group = m_layout.FolderFor(m_tab, item.launch, item.group);
        auto indices = GroupOrder(group);
        auto it = std::find(indices.begin(), indices.end(), cellIndex);
        int pos = static_cast<int>(it - indices.begin()), next = pos + direction;
        if (it == indices.end() || next < 0 || next >= static_cast<int>(indices.size())) return;
        std::swap(indices[pos], indices[next]);
        StoreGroupOrder(group,indices);
    }
    std::vector<size_t> SelectedFor(size_t cell) {
        if (!m_selectedCells.contains(cell) || m_selectedCells.size() < 2) return {cell};
        std::vector<size_t> selected(m_selectedCells.begin(), m_selectedCells.end());
        SortByLayout(selected);
        return selected;
    }

    // What was dragged is put down where the pointer is, and goes from there to its place.
    void SettleFrom(int cell, float x, float y) {
        Cell& dropped = m_cells[m_tab][cell];
        dropped.x.value = x + m_page.value * m_size.x - Px(kCellW / 2);
        dropped.y.value = y - GridTop() - Px(kIconTop + kIcon / 2);
        dropped.x.velocity = dropped.y.velocity = 0;
        dropped.stamp = m_stamp;
    }
    void KeepFolderMove(int id, std::vector<Entry> sequence, float x, float y) {
        m_editDrag.folder = id;  // (for what lies beside it and for the move)
        int side = 0;
        Entry beside = Beside(x, y, side);
        bool inside = x >= 0 && x < m_size.x && y >= GridTop() && y < m_size.y;
        // Let go beside something before it made room: that place counts.
        if (inside && beside.id >= 0) MoveInSequence(sequence, beside, side);
        m_editDrag = {};
        if (inside && sequence != m_sequence) StoreSequence(sequence);
        Replace();
        auto& glide = m_folderGlide[id];
        glide.x.value = x + m_page.value * m_size.x - Px(kFolderCellW / 2);
        glide.y.value = y - Px(kFolderTop + kFolder / 2);
        glide.x.velocity = glide.y.velocity = 0;
        Wake();
    }
    bool KeepSequence(std::vector<Entry> sequence, int cell, int mergeCell, float x, float y) {
        bool inside = m_openFolder < 0 && x >= 0 && x < m_size.x && y >= GridTop() && y < m_size.y;
        m_editDrag.cell = cell;
        int side = 0;
        Entry beside = Beside(x, y, side);
        int hit = CellAt(x, y), folder = FolderAt(x, y);
        bool gap = hit >= 0 && m_selectedCells.contains(m_placed[hit].cell);
        // In the gap, beside something, or on nothing at all; not on a collection, nor on another app's middle.
        if (!inside || mergeCell >= 0 || (!gap && beside.id < 0 && (folder >= 0 || hit >= 0))) {
            m_editDrag = {};
            Replace();
            return false;
        }
        if (!gap && beside.id >= 0) MoveInSequence(sequence, beside, side);
        StoreSequence(sequence);
        m_editDrag = {};
        Replace();
        SettleFrom(cell, x, y);
        m_selectedCells.clear();
        Wake();
        return true;
    }
    void DropEditedItem(int cell, float x, float y, int mergeCell = -1) {
        int page = CurrentPage();
        int newCollection = -1;
        int targetFolder = m_openFolder < 0 ? FolderAt(x,y) : -1;
        int target = CellAt(x,y);
        if (cell >= 0) {
            auto& cells = m_cells[m_tab];
            auto selection = SelectedFor(static_cast<size_t>(cell));
            auto selected = [&](size_t i) { return std::find(selection.begin(), selection.end(), i) != selection.end(); };
            bool merge = mergeCell >= 0 && m_openFolder < 0 && !selected(static_cast<size_t>(mergeCell));
            if (!merge && target >= 0 && selected(m_placed[target].cell)) return;
            int group = m_layout.FolderFor(m_tab,cells[cell].item.launch,cells[cell].item.group);
            if (merge) {
                target = -1;  // (what was under the pointer may have gone back to its place)
                group = newCollection = m_layout.Create(m_tab, LauncherText().newFolder);
                selection.insert(selection.begin(), static_cast<size_t>(mergeCell));
            } else if (targetFolder >= 0) group = m_folders[targetFolder].group;
            else if (m_openFolder >= 0 && !InPanel(x,y) && x >= 0 && x < m_size.x && y >= GridTop() && y < m_size.y) {
                group = -1; m_openFolder = -1; m_folderOpen = {}; page = m_parentPage;
            } else if (x < 0 || x >= m_size.x || y < GridTop() || y >= m_size.y ||
                       (m_openFolder >= 0 && !InPanel(x,y))) return;
            else group = m_openFolder >= 0 ? m_folders[m_openFolder].group : -1;  // (wherever it came from: into what it lies in)
            auto order = GroupOrder(group);
            auto to = target >= 0 && targetFolder < 0 ? std::find(order.begin(), order.end(), m_placed[target].cell) : order.end();
            auto source = std::find(order.begin(), order.end(), static_cast<size_t>(cell));
            if (to != order.end() && source != order.end() && source < to) ++to;
            auto destination = std::count_if(order.begin(), to, [&](size_t i) { return !selected(i); });
            std::erase_if(order, selected);
            order.insert(order.begin() + destination, selection.begin(), selection.end());
            StoreGroupOrder(group, order);
        } else return;
        SaveLayout(); ApplyFilter();
        RestoreOverviewPage(page, newCollection);
        m_selectedCells.clear();
        if (newCollection >= 0) RenameFolder(newCollection);
        Wake();
    }
    // Dropped where room was made: the order shown is the order kept. False: dropped on something else, and everything is
    // back in its place for DropEditedItem to decide.
    bool KeepReflow(int group, std::vector<size_t> order, int cell, int mergeCell, float x, float y) {
        bool inside = m_openFolder >= 0 ? InPanel(x, y) :
            x >= 0 && x < m_size.x && y >= GridTop() && y < GridTop() + GridHeight() && FolderAt(x, y) < 0;
        int hit = CellAt(x, y);
        if (!inside || mergeCell >= 0 || cell < 0 || hit < 0) {
            Replace();
            return false;
        }
        // Not the gap itself but an app beside it: the place it was let go at counts, not the gap opened earlier.
        auto selection = SelectedFor(static_cast<size_t>(cell));
        auto chosen = [&](size_t i) { return std::find(selection.begin(), selection.end(), i) != selection.end(); };
        if (auto const& p = m_placed[hit]; !chosen(p.cell)) {
            float center = GridLeft() + p.x + Px(kCellW / 2) + (p.page - m_page.value) * m_size.x;
            std::erase_if(order, chosen);
            auto to = std::find(order.begin(), order.end(), p.cell);
            if (to == order.end()) {
                Replace();
                return false;
            }
            order.insert(x < center ? to : to + 1, selection.begin(), selection.end());
        }
        StoreGroupOrder(group, order);
        SaveLayout();
        Replace();
        SettleFrom(cell, x, y);  // from the pointer into the gap
        m_selectedCells.clear();
        Wake();
        return true;
    }
    void SetFolderSize(int id, int columns, int rows) {
        if(auto* folder=m_layout.Find(m_tab,id)) {
            int page=CurrentPage();
            folder->columns=std::clamp(columns,1,2); folder->rows=std::clamp(rows,1,2);
            SaveLayout(); ApplyFilter();
            if(m_openFolder<0) RestoreOverviewPage(page,id);
            else { m_page.target=static_cast<float>(std::clamp(page,0,m_pageCount-1)); m_page.Snap(); RenderDots(); }
            Wake();
        }
    }
    void OpenItem(Cell& cell, bool elevated, bool location) {
        auto const& launch = cell.item.launch;
        if (location) {
            PIDLIST_ABSOLUTE item = nullptr;
            if (SUCCEEDED(SHParseDisplayName(launch.c_str(), nullptr, &item, 0, nullptr))) {
                SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
                CoTaskMemFree(item);
            }
        } else if (elevated) {
            SHELLEXECUTEINFOW info{sizeof(info)};
            info.fMask = SEE_MASK_ASYNCOK | SEE_MASK_FLAG_NO_UI;
            info.lpVerb = L"runas";
            info.lpFile = launch.c_str();
            info.nShow = SW_SHOWNORMAL;
            ShellExecuteExW(&info);
        } else {
            OpenCatalogItem(cell.item);
            m_launching = &cell;
        }
        Hide();
    }
    static AppEntry IconAppOf(Cell const& cell) {
        AppEntry app;
        if (Lower(std::filesystem::path(cell.item.launch).extension().wstring()) == L".lnk") app = PinFromShortcut(cell.item.launch);
        else app.launchPath = cell.item.launch;
        return ResolveIconApp(app);
    }
    // A second menu where the first was, once that one has closed.
    void Then(std::function<void()> next) {
        m_next = std::move(next);
        PostMessageW(m_hwnd, kNextMenuMessage, 0, 0);
    }
    void ShowNext(std::vector<MenuItem> menu, POINT at, std::function<void(int)> run) {
        m_contextMenu = true;
        m_menu->ShowAbove(std::move(menu), at, std::move(run), false);
        m_menu->OnClosed([this] { m_contextMenu = false; });
    }
    void PlateMenu(POINT at, int tab, int cell) {
        auto identity = LaunchPlateIdentity(m_cells[tab][cell].item.launch);
        auto now = OwnIconPlate(identity);
        std::vector<MenuItem> menu{MenuItem::Header(m_cells[tab][cell].item.name)};
        for (int i = 0; i < 4; ++i) menu.push_back(MenuItem::Command(IconPlateName(i), i + 1, now == kIconPlates[i]));
        ShowNext(std::move(menu), at, [this, identity](int command) {
            if (command < 1 || command > 4 || !SetOwnIconPlate(m_hwnd, identity, kIconPlates[command - 1])) return;
            ReloadIconPreferences();
            if (onAppIconChanged) onAppIconChanged();
        });
    }
    void MoveMenu(POINT at, int cell, std::vector<int> const& destinations, int parentPage) {
        auto const& item = m_cells[m_tab][cell].item;
        int now = m_layout.FolderFor(m_tab, item.launch, item.group);
        std::vector<MenuItem> menu{MenuItem::Header(LauncherText().moveInto)};
        for (size_t i = 0; i < destinations.size(); ++i)
            if (auto* f = m_layout.Find(m_tab, destinations[i])) menu.push_back(MenuItem::Command(f->name, static_cast<int>(i) + 1, f->id == now));
        ShowNext(std::move(menu), at, [this, tab = m_tab, launch = item.launch, destinations, parentPage](int command) {
            if (command < 1 || command > static_cast<int>(destinations.size()) || tab != m_tab) return;
            m_layout.Assign(tab, launch, destinations[command - 1]);
            SaveLayout();
            m_openFolder = -1; m_folderOpen = {};
            ApplyFilter();
            RestoreOverviewPage(parentPage, destinations[command - 1]);
        });
    }
    void MaterialMenu(POINT at, int id) {
        bool clear = ClearCollection(m_tab, id);
        auto misty = ToolText(L"Misty", L"缥缈"), liuli = ToolText(L"Clear glass", L"琉璃");
        std::vector<MenuItem> menu{MenuItem::Header(ToolText(L"This collection", L"这个收纳盒")), MenuItem::Command(misty, 1, !clear), MenuItem::Command(liuli, 2, clear),
            MenuItem::Separator(), MenuItem::Header(ToolText(L"All collections", L"全部收纳盒")), MenuItem::Command(misty, 3), MenuItem::Command(liuli, 4)};
        ShowNext(std::move(menu), at, [this, id](int command) {
            if (command >= 1 && command <= 4) SetCollectionMaterial(id, command == 2 || command == 4, command > 2);
        });
    }
    void ContextMenu(POINT at) {
        if (m_renameFolder >= 0 || m_adding) return;
        POINT local = at; ScreenToClient(m_hwnd, &local);
        int placed = CellAt(static_cast<float>(local.x), static_cast<float>(local.y));
        int folder = m_openFolder >= 0 ? m_openFolder : FolderAt(static_cast<float>(local.x), static_cast<float>(local.y));
        int folderId = folder >= 0 ? m_folders[folder].group : -1;
        int cell = placed >= 0 ? static_cast<int>(m_placed[placed].cell) : -1;
        int tab = placed >= 0 ? m_placed[placed].tab : m_tab;
        bool searching = !FolderMode();
        enum { Create = 1, Rename, Dissolve, Out, Earlier, Later, Open, Square, Wide, Tall, Large, ChooseIcon, ResetArtwork,
               RunAsAdmin, Location, EditLayout, Plates, Moves, Material };
        std::vector<MenuItem> menu;
        if (cell >= 0) {
            auto const& launch = m_cells[tab][cell].item.launch;
            auto kind = Lower(std::filesystem::path(launch).extension().wstring());
            bool file = !launch.starts_with(L"shell:");
            menu.push_back(MenuItem::Command(Ui().open, Open));
            if (file && (kind == L".lnk" || kind == L".exe")) menu.push_back(MenuItem::Command(LauncherText().runAsAdmin, RunAsAdmin));
            if (file) menu.push_back(MenuItem::Command(LauncherText().openLocation, Location));
        } else if (searching) return;
        if (!searching) {
            menu.push_back(MenuItem::Command(LauncherText().newFolder, Create));
            if (!m_editing && cell < 0 && folderId < 0) menu.push_back(MenuItem::Command(LauncherText().editLayout, EditLayout));
        }
        std::vector<int> destinations;
        if (cell >= 0) {
            if (tab == 0 || Lower(std::filesystem::path(m_cells[tab][cell].item.launch).extension().wstring()) == L".lnk") {
                menu.push_back(MenuItem::Command(ToolText(L"Choose icon…", L"选择图标…"), ChooseIcon));
                // Only when there is a picked icon to take back.
                if (!AppIconOverride(IconAppOf(m_cells[tab][cell])).empty())
                    menu.push_back(MenuItem::Command(ToolText(L"Undo the chosen icon", L"撤销自选图标"), ResetArtwork));
            }
            menu.push_back(MenuItem::Command(ToolText(L"Icon plate ›", L"图标底板 ›"), Plates));
        }
        if (cell >= 0 && !searching) {
            menu.push_back(MenuItem::Command(LauncherText().moveOut, Out));
            menu.push_back(MenuItem::Command(LauncherText().moveEarlier, Earlier));
            menu.push_back(MenuItem::Command(LauncherText().moveLater, Later));
            for (auto const& f : m_layout.folders) if (f.tab == m_tab && f.enabled) destinations.push_back(f.id);
            if (!destinations.empty()) menu.push_back(MenuItem::Command(std::wstring(LauncherText().moveInto) + L" ›", Moves));
        } else if (folderId >= 0) {
            if (m_openFolder < 0) menu.push_back(MenuItem::Command(Ui().open, Open));
            menu.push_back(MenuItem::Command(LauncherText().renameFolder, Rename));
            menu.push_back(MenuItem::Command(ToolText(L"Material ›", L"收纳盒材质 ›"), Material));
            menu.push_back(MenuItem::Command(LauncherText().dissolveFolder, Dissolve));
            menu.push_back(MenuItem::Command(LauncherText().moveEarlier, Earlier));
            menu.push_back(MenuItem::Command(LauncherText().moveLater, Later));
            if(m_editing) {
                auto* f=m_layout.Find(m_tab,folderId);
                menu.push_back(MenuItem::Header(LauncherText().sizeShape));
                menu.push_back(MenuItem::Command(LauncherText().square,Square,f && f->columns==1 && f->rows==1));
                menu.push_back(MenuItem::Command(LauncherText().wide,Wide,f && f->columns==2 && f->rows==1));
                menu.push_back(MenuItem::Command(LauncherText().tall,Tall,f && f->columns==1 && f->rows==2));
                menu.push_back(MenuItem::Command(LauncherText().large,Large,f && f->columns==2 && f->rows==2));
            }
        }
        m_contextMenu = true;
        int parentPage = m_openFolder >= 0 ? m_parentPage : CurrentPage();
        m_menu->ShowAbove(std::move(menu), at, [this, at, cell, tab, folderId, destinations, parentPage](int command) {
            if (command == Plates) return Then([this, at, cell, tab] { PlateMenu(at, tab, cell); });
            if (command == Moves) return Then([this, at, cell, destinations, parentPage] { MoveMenu(at, cell, destinations, parentPage); });
            if (command == Material) return Then([this, at, folderId] { MaterialMenu(at, folderId); });
            if (command == EditLayout) {
                SetEditing(true);
                return;
            }
            if (cell >= 0 && (command == Open || command == RunAsAdmin || command == Location)) {
                OpenItem(m_cells[tab][cell], command == RunAsAdmin, command == Location);
                return;
            }
            if (cell >= 0 && (command == ChooseIcon || command == ResetArtwork)) {
                if (PickAppIcon(m_hwnd, IconAppOf(m_cells[tab][cell]), command == ResetArtwork)) {
                    ReloadIconPreferences();
                    if (onAppIconChanged) onAppIconChanged();
                }
                return;
            }
            if(command>=Square && command<=Large) {
                SetFolderSize(folderId,command==Wide || command==Large ? 2:1,command==Tall || command==Large ? 2:1);
                return;
            }
            if (command == Open) {
                for (size_t i=0;i<m_folderCount;++i) if (m_folders[i].group==folderId) { OpenFolder(static_cast<int>(i)); break; }
                return;
            }
            int rename = -1;
            if (command == Create) {
                rename = m_layout.Create(m_tab, LauncherText().newFolder);
                if (cell >= 0) m_layout.Assign(m_tab, m_cells[m_tab][cell].item.launch, rename);
            } else if (command == Rename) rename = folderId;
            else if (command == Dissolve) { m_layout.Dissolve(m_tab, folderId); m_openFolder = -1; m_folderOpen = {}; }
            else if (cell >= 0) {
                auto const& item = m_cells[m_tab][cell].item;
                if (command == Out) m_layout.Assign(m_tab, item.launch, -1);
                else if (command == Earlier || command == Later) MoveItem(cell, command == Earlier ? -1 : 1);
            } else if (command == Earlier || command == Later) {
                auto sequence = m_sequence;
                auto at = std::find(sequence.begin(), sequence.end(), Entry{true, folderId});
                if (at != sequence.end() && (command == Earlier ? at != sequence.begin() : at + 1 != sequence.end())) {
                    std::iter_swap(at, command == Earlier ? at - 1 : at + 1);
                    StoreSequence(sequence);
                }
            }
            SaveLayout();
            m_openFolder = -1; m_folderOpen = {};
            ApplyFilter();
            RestoreOverviewPage(parentPage, rename >= 0 ? rename : folderId);
            if (rename >= 0) RenameFolder(rename);
        }, false);
        m_menu->OnClosed([this] { m_contextMenu = false; });
    }

    void OnChar(wchar_t ch) {
        if (m_editing && !m_adding && m_renameFolder < 0) return;
        if (ch == 0x08) {
            if (m_query.size() > 1 && IS_LOW_SURROGATE(m_query.back()) && IS_HIGH_SURROGATE(m_query[m_query.size() - 2])) m_query.pop_back();
            if (!m_query.empty()) m_query.pop_back();
        } else if (ch == 0x7F) {  // Ctrl+Backspace: the last word
            while (!m_query.empty() && iswspace(m_query.back())) m_query.pop_back();
            while (!m_query.empty() && !iswspace(m_query.back())) m_query.pop_back();
        } else if (ch == L' ' && m_query.empty()) {
            return;
        } else if (ch >= 0x20) {
            m_query.push_back(ch);
        } else {
            return;
        }
        ApplyFilter();
    }

    void Paste() {
        if (m_editing && !m_adding && m_renameFolder < 0) return;  // (as OnChar: nothing is typed while editing)
        if (!OpenClipboard(m_hwnd)) return;
        if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
            if (auto text = static_cast<wchar_t const*>(GlobalLock(data))) {
                for (wchar_t const* p = text; *p && *p != L'\r' && *p != L'\n'; p++) m_query.push_back(*p);
                GlobalUnlock(data);
            }
        }
        CloseClipboard();
        ApplyFilter();
    }

    void PlaceComposition() {
        HIMC imc = ImmGetContext(m_hwnd);
        if (!imc) return;
        COMPOSITIONFORM form{CFS_POINT, {static_cast<LONG>(m_caretPos.x), static_cast<LONG>(m_caretPos.y)}, {}};
        ImmSetCompositionWindow(imc, &form);
        CANDIDATEFORM candidate{0, CFS_CANDIDATEPOS, {static_cast<LONG>(m_caretPos.x), static_cast<LONG>(m_caretPos.y + Px(26))}, {}};
        ImmSetCandidateWindow(imc, &candidate);
        ImmReleaseContext(m_hwnd, imc);
    }

    // Windows may refuse a background process the foreground; sharing the
    // foreground thread's input for a moment makes the hand-over reliable.
    void TakeFocus() {
        HWND fg = GetForegroundWindow();
        DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0, self = GetCurrentThreadId();
        bool attached = fgThread && fgThread != self && AttachThreadInput(self, fgThread, TRUE);
        SetForegroundWindow(m_hwnd);
        BringWindowToTop(m_hwnd);
        SetActiveWindow(m_hwnd);
        SetFocus(m_hwnd);
        if (attached) AttachThreadInput(self, fgThread, FALSE);
    }

    // Never linger: closes as soon as another window is in front, even if
    // Windows refused us the focus in the first place.
    void CheckFocus() {
        if (!m_shown || m_focusing || m_contextMenu) return;
        HWND fg = GetForegroundWindow();
        if (fg == m_hwnd) {
            m_hadFocus = true;
            return;
        }
        if (fg && GetAncestor(fg, GA_ROOTOWNER) == m_hwnd) return;
        wchar_t cls[32]{};
        GetClassNameW(fg, cls, 32);
        if (wcscmp(cls, L"YDeskDock") == 0) return;
        if (m_editing && (!fg || fg == GetShellWindow() || wcscmp(cls, L"WorkerW") == 0 ||
                          wcscmp(cls, L"Shell_TrayWnd") == 0)) return;
        // The activating click can deliver a stale WA_INACTIVE before the handover settles.
        if (!m_hadFocus && GetTickCount64() - m_shownAt < 350) return;
        if (m_hadFocus || fg != m_previousForeground) Hide();
    }

    void Wake() {
        if (!m_animating) m_last = std::chrono::steady_clock::now();
        m_animating = true;
    }

    void ResetGesture() {
        KillTimer(m_hwnd, kHoldTimer);
        KillTimer(m_hwnd, kDragPageTimer);
        KillTimer(m_hwnd, kReflowTimer);
        KillTimer(m_hwnd, kSpringTimer);
        KillTimer(m_hwnd, kLeaveTimer);
        KillTimer(m_hwnd, kMergeTimer);
        m_springFolder = -1;
        m_badgePressed = -1;
        m_editDrag = {};
        m_swipe = {};
        m_pressed = nullptr;
        if (m_dragPreview) m_dragPreview.IsVisible(false);
        if (m_reflow.active) {  // not dropped: everything back to its place
            m_reflow = {};
            Replace();
        }
        m_reflow = {};
        Wake();
    }

    void CancelGesture() {
        int restorePage = m_swipe.active ? static_cast<int>(std::lround(m_swipe.page)) : -1;
        ResetGesture();
        if (!m_dropping) FinishAuto();
        if (restorePage >= 0) FlipTo(restorePage);
        if (GetCapture() == m_hwnd) ReleaseCapture();
    }

    void BeginEditPress(float x, float y, bool fromHold, bool extend = false) {
        if (!FolderMode()) return;  // search results come from both tabs: nothing is arranged there
        int placed = CellAt(x, y);
        int folder = m_openFolder < 0 ? FolderAt(x, y) : -1;
        m_editDrag = {true, false, placed >= 0 ? static_cast<int>(m_placed[placed].cell) : -1, placed < 0 && folder >= 0 ? m_folders[folder].group : -1, x, y};
        m_editDrag.fromHold = fromHold;
        m_editDrag.extend = extend && placed >= 0;
        if (!m_editDrag.extend) {
            if (placed < 0 || !m_selectedCells.contains(m_placed[placed].cell)) m_selectedCells.clear();
            if (placed >= 0) m_selectedCells.insert(m_placed[placed].cell);
        }
        SetCapture(m_hwnd);
        Wake();
    }

    void TrackPageEdge(float x, float y) {
        float left = m_openFolder >= 0 ? m_panelRect.left : 0;
        float right = m_openFolder >= 0 ? m_panelRect.right : m_size.x;
        int direction = 0;
        if (y >= GridTop() && y < GridTop() + GridHeight() && x >= left && x < right &&
            (m_openFolder < 0 || InPanel(x, y)) && !Closing()) {
            if (x < left + Px(44) && CurrentPage() > 0) direction = -1;
            else if (x >= right - Px(44) && CurrentPage() + 1 < m_pageCount) direction = 1;
        }
        if (direction == m_editDrag.pageDirection) return;
        m_editDrag.pageDirection = direction;
        if (direction) SetTimer(m_hwnd, kDragPageTimer, kDragPageMs, nullptr);
        else KillTimer(m_hwnd, kDragPageTimer);
    }

    void TrackCollectionTarget(float x, float y) {
        int target = -1;
        if (m_editDrag.cell >= 0 && m_openFolder < 0 && m_hoverIndex >= 0) {
            auto const& placed = m_placed[m_hoverIndex];
            float center = GridLeft() + placed.x + Px(kCellW / 2) + (placed.page - m_page.value) * m_size.x;
            float iconCenter = GridTop() + placed.y + Px(kIconTop + kIcon / 2);
            if (!m_selectedCells.contains(placed.cell) &&
                std::hypot(x - center, y - iconCenter) < Px(24)) target = static_cast<int>(placed.cell);
        }
        if (m_editDrag.mergeCell != target) {
            m_editDrag.mergeCell = target;
            m_editDrag.mergeSince = GetTickCount64();
            if (target >= 0) SetTimer(m_hwnd, kMergeTimer, kSpringMs, nullptr);
            else KillTimer(m_hwnd, kMergeTimer);
        }
    }

    // As on a phone, the others make room while something is dragged: resting beside an app (not on it, that is where a
    // collection is made) opens a gap there. Dropping in the gap keeps the order shown.
    bool Closing() const { return m_openFolder >= 0 && m_folderOpen.target == 0; }
    // What lies beside the pointer, if anything that can make room does. A collection makes none for an app resting on it
    // (it opens), only for one at its edge; for another collection it always does.
    Entry Beside(float x, float y, int& side) const {
        if (Closing()) return {false, -1};
        if (int n = CellAt(x, y); n >= 0) {
            auto const& p = m_placed[n];
            float center = GridLeft() + p.x + Px(kCellW / 2) + (p.page - m_page.value) * m_size.x;
            bool beside = m_openFolder >= 0 || m_editDrag.folder >= 0 || std::fabs(x - center) > Px(26);
            if (!beside || (m_editDrag.cell >= 0 && m_selectedCells.contains(p.cell))) return {false, -1};
            side = x < center ? 0 : 1;
            return {false, static_cast<int>(p.cell)};
        }
        if (m_openFolder < 0) for (size_t i = 0; i < m_folderCount; ++i) {
            auto const& f = m_folders[i];
            if (f.page != CurrentPage() || f.group == m_editDrag.folder) continue;
            float x0 = f.x + (f.page - m_page.value) * m_size.x, wide = Px(kFolderCellW - kFolder + f.width), high = f.rows * PitchY();
            if (x < x0 || x >= x0 + wide || y < f.y || y >= f.y + high) continue;
            float center = x0 + wide / 2;
            if (m_editDrag.cell >= 0 && std::fabs(x - center) < Px(f.width / 2)) return {false, -1};
            side = x < center ? 0 : 1;
            return {true, f.group};
        }
        return {false, -1};
    }
    void TrackReflow(float x, float y) {
        int side = 0;
        Entry target = Beside(x, y, side);
        if (target == m_reflow.target && side == m_reflow.side) return;
        m_reflow.target = target;
        m_reflow.side = side;
        if (target.id >= 0) SetTimer(m_hwnd, kReflowTimer, 140, nullptr);
        else KillTimer(m_hwnd, kReflowTimer);
    }
    // An app resting on a collection opens it; one held outside the open collection closes it. The drag goes on all the while.
    void TrackCollections(float x, float y) {
        if (m_editDrag.cell < 0) return;
        int spring = m_openFolder < 0 && m_folderHover >= 0 && m_folderHover < static_cast<int>(m_folderCount) ? m_folders[m_folderHover].group : -1;
        if (spring >= 0) {
            auto const& f = m_folders[m_folderHover];
            float center = f.x + Px((kFolderCellW - kFolder + f.width) / 2) + (f.page - m_page.value) * m_size.x;
            if (std::fabs(x - center) >= Px(f.width / 2)) spring = -1;
        }
        if (spring != m_springFolder) {
            m_springFolder = spring;
            if (spring >= 0) SetTimer(m_hwnd, kSpringTimer, kSpringMs, nullptr);
            else KillTimer(m_hwnd, kSpringTimer);
        }
        bool outside = m_openFolder >= 0 && !Closing() && !InPanel(x, y);
        if (outside != m_editDrag.outside) {
            m_editDrag.outside = outside;
            if (outside) SetTimer(m_hwnd, kLeaveTimer, kLeaveMs, nullptr);
            else KillTimer(m_hwnd, kLeaveTimer);
        }
    }
    void DropPreviewOfRoom() {
        KillTimer(m_hwnd, kReflowTimer);
        bool shown = m_reflow.active;
        m_reflow = {};
        if (shown) Replace();
    }
    void SpringOpen() {
        KillTimer(m_hwnd, kSpringTimer);
        int id = m_springFolder;
        m_springFolder = -1;
        if (!m_editDrag.active || m_editDrag.cell < 0 || m_openFolder >= 0 || id < 0) return;
        m_editDrag.mergeCell = -1;
        DropPreviewOfRoom();
        for (size_t i = 0; i < m_folderCount; ++i) if (m_folders[i].group == id) {
            auto selected = m_selectedCells;
            m_editDrag.pageDirection = 0;
            KillTimer(m_hwnd, kDragPageTimer);
            OpenFolder(static_cast<int>(i));
            m_selectedCells = std::move(selected);
            m_editDrag.outside = false;
            break;
        }
    }
    // An app resting on another makes a collection of the two and opens it, as on a phone; the first is still in the hand.
    void SpringMerge() {
        KillTimer(m_hwnd, kMergeTimer);
        int partner = m_editDrag.mergeCell;
        if (!m_editDrag.active || m_editDrag.cell < 0 || partner < 0 || m_openFolder >= 0 || m_autoFolder >= 0) return;
        DropPreviewOfRoom();
        auto sequence = m_sequence;
        auto at = std::find(sequence.begin(), sequence.end(), Entry{false, partner});
        if (at == sequence.end()) return;
        m_autoFolder = m_layout.Create(m_tab, LauncherText().newFolder);
        m_autoPartner = partner;
        m_autoTab = m_tab;
        *at = {true, m_autoFolder};
        m_layout.Assign(m_tab, m_cells[m_tab][partner].item.launch, m_autoFolder);
        StoreSequence(sequence);
        Replace();
        m_springFolder = m_autoFolder;
        SpringOpen();
    }
    // The drag is over: a collection made on the way that holds one app only was not wanted after all.
    void FinishAuto() {
        int id = std::exchange(m_autoFolder, -1);
        if (id < 0 || m_autoTab != m_tab || GroupOrder(id).size() > 1) return;
        auto left = GroupOrder(id);
        bool inside = m_openFolder >= 0 && m_folders[m_openFolder].group == id;
        auto sequence = m_sequence;
        auto at = std::find(sequence.begin(), sequence.end(), Entry{true, id});
        if (at != sequence.end()) {
            if (left.empty()) sequence.erase(at);
            else *at = {false, static_cast<int>(left.front())};
        }
        m_layout.Dissolve(m_tab, id);
        if (inside) { m_openFolder = -1; m_folderOpen = {}; }
        StoreSequence(sequence);
        Replace();
        Wake();
    }
    void SpringClose() {
        KillTimer(m_hwnd, kLeaveTimer);
        if (!m_editDrag.active || m_editDrag.cell < 0 || m_openFolder < 0 || Closing()) return;
        DropPreviewOfRoom();
        m_editDrag.pageDirection = 0;
        KillTimer(m_hwnd, kDragPageTimer);
        m_editDrag.mergeCell = -1;
        auto selected = m_selectedCells;
        CloseFolder();
        m_selectedCells = std::move(selected);
    }
    // The dragged collection, or the dragged apps, beside \`target\`.
    bool MoveInSequence(std::vector<Entry>& sequence, Entry target, int side) {
        std::vector<Entry> moved;
        if (m_editDrag.folder >= 0) moved.push_back({true, m_editDrag.folder});
        else for (size_t i : SelectedFor(static_cast<size_t>(m_editDrag.cell))) moved.push_back({false, static_cast<int>(i)});
        std::erase_if(sequence, [&](Entry const& e) { return std::find(moved.begin(), moved.end(), e) != moved.end(); });
        auto at = std::find(sequence.begin(), sequence.end(), target);
        if (at == sequence.end()) return false;
        sequence.insert(at + side, moved.begin(), moved.end());
        return true;
    }
    // The overview as it is shown is the overview that is kept.
    void StoreSequence(std::vector<Entry> const& sequence) {
        std::vector<size_t> loose;
        std::vector<LauncherFolder> placed;
        bool leading = true;
        for (size_t i = 0; i < sequence.size(); ++i) {
            if (!sequence[i].folder) {
                leading = false;
                loose.push_back(static_cast<size_t>(sequence[i].id));
            } else if (auto* f = m_layout.Find(m_tab, sequence[i].id)) {
                f->place = leading ? -1 : static_cast<int>(i);
                placed.push_back(*f);
            }
        }
        // (The collections of this tab that are shown change places among themselves; hidden ones and the other tab's stay.)
        auto next = placed.begin();
        for (auto& f : m_layout.folders)
            if (f.tab == m_tab && std::find(sequence.begin(), sequence.end(), Entry{true, f.id}) != sequence.end() && f.enabled && next != placed.end()) f = *next++;
        StoreGroupOrder(-1, loose);
        SaveLayout();
    }
    void ApplyReflow() {
        if (!m_editDrag.active || m_reflow.target.id < 0 || Closing() || (m_editDrag.cell < 0 && m_editDrag.folder < 0)) return;
        if (m_openFolder < 0) {
            auto sequence = m_reflow.active ? m_reflow.sequence : m_sequence;
            if (!MoveInSequence(sequence, m_reflow.target, m_reflow.side)) return;
            m_reflow.target = {false, -1};
            if (sequence == (m_reflow.active ? m_reflow.sequence : m_sequence)) return;
            m_reflow.active = true;
            m_reflow.group = -1;
            m_reflow.sequence = std::move(sequence);
            Replace();
            Wake();
            return;
        }
        if (m_editDrag.cell < 0 || m_reflow.target.folder) return;
        int group = m_folders[m_openFolder].group;
        auto selection = SelectedFor(static_cast<size_t>(m_editDrag.cell));
        auto chosen = [&](size_t i) { return std::find(selection.begin(), selection.end(), i) != selection.end(); };
        auto order = m_reflow.active ? m_reflow.order : GroupOrder(group);
        auto before = order;
        std::erase_if(order, chosen);
        auto at = std::find(order.begin(), order.end(), static_cast<size_t>(m_reflow.target.id));
        if (at == order.end()) return;
        order.insert(at + m_reflow.side, selection.begin(), selection.end());
        m_reflow.target = {false, -1};
        if (order == before) return;
        m_reflow.active = true;
        m_reflow.group = group;
        m_reflow.order = std::move(order);
        Replace();
        Wake();
    }

    LRESULT Proc(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case kMaterialMessage: {
                if (m_frameTarget) m_frameTarget->queued = false;
                // Wallpaper Engine can send 60 frames a second, and each one redraws
                // every lens on this thread: keep to ~30, and none while closing.
                auto now = std::chrono::steady_clock::now();
                if (now - m_lastMaterial < std::chrono::milliseconds(kMaterialFrameMs)) {
                    SetTimer(m_hwnd, kMaterialTimer, kMaterialFrameMs, nullptr);
                    return 0;
                }
                m_lastMaterial = now;
                if (m_shown && m_glassEnabled) {
                    DrawBackdrop();
                    RedrawGlass();
                }
                return 0;
            }
            case kCatalogMessage: {
                std::unique_ptr<Catalog> catalog(reinterpret_cast<Catalog*>(lp));
                m_initialScanFailed = !catalog;
                if (catalog) OnCatalog(catalog.get());
                else if (m_shown) Rescan();
                return 0;
            }
            case kDesktopMessage:
                m_pendingGeneration = static_cast<unsigned>(wp);
                m_pendingDesktop.reset(reinterpret_cast<std::vector<CatalogItem>*>(lp));
                ReconcileDesktop();
                return 0;
            case kAppsMessage: {
                std::unique_ptr<Catalog> scan(reinterpret_cast<Catalog*>(lp));
                if (m_initialScanFailed) {
                    m_initialScanFailed = false;
                    OnCatalog(scan.get());
                    return 0;
                }
                m_pendingApps = std::make_unique<std::vector<CatalogItem>>(std::move(scan->first));
                m_pendingGeneration = static_cast<unsigned>(wp);
                m_pendingDesktop = std::make_unique<std::vector<CatalogItem>>(std::move(scan->second));
                ReconcileApps();
                ReconcileDesktop();
                return 0;
            }
            case kNextMenuMessage: {
                auto next = std::exchange(m_next, {});
                if (next && m_shown) next();
                return 0;
            }
            case kIconMessage:
                OnIcon(reinterpret_cast<Cell*>(wp), std::unique_ptr<IconResult>(reinterpret_cast<IconResult*>(lp)));
                return 0;
            case WM_ACTIVATE:
                if (LOWORD(wp) == WA_INACTIVE) {
                    // Hiding the window can itself deliver WA_INACTIVE.
                    if (m_shown && !m_focusing && !m_contextMenu) SetTimer(m_hwnd, kFocusTimer, 50, nullptr);
                } else {
                    m_hadFocus = true;
                    SetFocus(m_hwnd);
                }
                return 0;
            case WM_SYSKEYDOWN:
                if (wp == VK_ESCAPE) {
                    Hide();
                    return 0;
                }
                break;
            case WM_CONTEXTMENU: {
                POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                if (at.x == -1 && at.y == -1) { at = {static_cast<LONG>(m_size.x / 2), static_cast<LONG>(GridTop())}; ClientToScreen(m_hwnd, &at); }
                ContextMenu(at);
                return 0;
            }
            case WM_MOUSEMOVE: {
                float x = static_cast<float>(GET_X_LPARAM(lp)), y = static_cast<float>(GET_Y_LPARAM(lp));
                bool moved = m_pointer.x != GET_X_LPARAM(lp) || m_pointer.y != GET_Y_LPARAM(lp);
                m_pointer = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                if (m_editDrag.down && (wp & MK_LBUTTON)) {
                    if (m_editDrag.extend) return 0;
                    if (m_editDrag.cell < 0 && m_editDrag.folder < 0) return 0;
                    if (std::hypot(x-m_editDrag.x,y-m_editDrag.y)>Px(8)) m_editDrag.active=true;
                    if (m_editDrag.active) {
                        TrackPageEdge(x,y);
                        if (!m_dragPreview) { m_dragPreview=m_gpu.Compositor().CreateSpriteVisual(); m_content.Children().InsertAtTop(m_dragPreview); }
                        // Lifted off the page, under the pointer.
                        float side = Px(kFolder);
                        for (auto const& mini : m_dragMinis) mini.IsVisible(false);
                        if (m_editDrag.cell>=0) {
                            auto& cell=m_cells[m_tab][m_editDrag.cell]; EnsureCellContent(cell);
                            m_dragPreview.Brush(IconBrush(cell));
                            m_dragPreview.Clip(cell.icon.Clip());
                            m_dragPreview.Shadow(cell.icon.Shadow());
                            side = cell.icon.Size().x;
                        } else {
                            m_dragPreview.Brush(m_folderHoverBrush);
                            m_dragPreview.Shadow(nullptr);
                            auto shape = m_gpu.Compositor().CreateRoundedRectangleGeometry();
                            shape.Size({side, side});
                            shape.CornerRadius({Px(kFolderRadius), Px(kFolderRadius)});
                            m_dragPreview.Clip(m_gpu.Compositor().CreateGeometricClip(shape));
                            // With what it holds, as it lay on the page.
                            for (size_t i = 0; i < m_folderCount; ++i) if (m_folders[i].group == m_editDrag.folder) {
                                auto const& f = m_folders[i];
                                while (m_dragMinis.size() < 9) {
                                    m_dragMinis.push_back(m_gpu.Compositor().CreateSpriteVisual());
                                    m_dragPreview.Children().InsertAtTop(m_dragMinis.back());
                                }
                                float inset = (side - 3 * Px(kMini) - 2 * Px(kMiniGap)) / 2;
                                for (size_t k = 0; k < 9; ++k) {
                                    m_dragMinis[k].IsVisible(k < f.items.size());
                                    m_dragMinis[k].Brush(f.minis[k].Brush());
                                    m_dragMinis[k].Size(f.minis[k].Size());
                                    m_dragMinis[k].Clip(f.minis[k].Clip());
                                    m_dragMinis[k].Offset({inset + (k % 3) * Px(kMini + kMiniGap), inset + (k / 3) * Px(kMini + kMiniGap), 0});
                                }
                            }
                        }
                        m_dragPreview.Size({side, side});
                        m_dragPreview.CenterPoint({side / 2, side / 2, 0});
                        // Smaller in the hand: what it is held over stays in view.
                        float small = m_editDrag.cell >= 0 ? 0.68f : 0.8f;
                        m_dragPreview.Scale({small, small, 1});
                        m_dragPreview.Offset({x - side / 2, y - side / 2, 0});
                        m_dragPreview.Opacity(0.95f); m_dragPreview.IsVisible(true);
                        m_hoverIndex=CellAt(x,y); m_folderHover=m_openFolder<0?FolderAt(x,y):-1;
                        TrackCollectionTarget(x, y);
                        TrackReflow(x, y);
                        TrackCollections(x, y);
                        Wake();
                    }
                    return 0;
                }
                if (m_swipe.down && (wp & MK_LBUTTON)) {
                    if (std::hypot(x - m_swipe.x, y - m_swipe.y) > Px(8)) {
                        KillTimer(m_hwnd, kHoldTimer);
                        m_swipe.holdArmed = false;
                        m_pressed = nullptr;
                    }
                    // Dragging sideways moves the pages with the pointer.
                    if (!m_swipe.active && std::fabs(x - m_swipe.x) > Px(8)) m_swipe.active = true;
                    if (m_swipe.active) {
                        // With the finger, and past the first or last page more and more against it.
                        float at = m_swipe.page - (x - m_swipe.x) / m_size.x, last = static_cast<float>(m_pageCount - 1);
                        if (at < 0) at *= 0.3f;
                        else if (at > last) at = last + (at - last) * 0.3f;
                        auto now = std::chrono::steady_clock::now();
                        float seconds = std::chrono::duration<float>(now - m_swipe.at).count();
                        if (seconds > 0.004f) {
                            float speed = (m_swipe.lastX - x) / m_size.x / seconds;
                            m_swipe.speed = seconds > 0.1f ? 0 : m_swipe.speed * 0.4f + speed * 0.6f;
                            m_swipe.lastX = x;
                            m_swipe.at = now;
                        }
                        m_page.value = m_page.target = at;
                        m_page.velocity = 0;
                        m_hoverIndex = -1;
                        Wake();
                        return 0;
                    }
                }
                if (int hover = !m_editing ? -1 : InEditButton(x, y) ? 0 : Contains(ToolbarBounds().sort, x, y) ? 1 : InAdd(x, y) ? 2 : -1; hover != m_actionHover) {
                    m_actionHover = hover;
                    Wake();
                }
                if (int hover = TabAt(x, y); hover != m_tabHover) {
                    m_tabHover = hover;
                    Wake();
                }
                int n = CellAt(x, y);
                if (n != m_hoverIndex) {
                    m_hoverIndex = n;
                    Wake();
                }
                int folder = FolderMode() && m_openFolder < 0 ? FolderAt(x, y) : -1;
                if (moved && m_cursor.on && (n >= 0 || folder >= 0)) {  // the pointer takes over from the keys
                    m_cursor = {};
                    Wake();
                }
                if (folder != m_folderHover) {
                    m_folderHover = folder;
                    Wake();
                }
                return 0;
            }
            case WM_LBUTTONDOWN: {
                float x=static_cast<float>(GET_X_LPARAM(lp)), y=static_cast<float>(GET_Y_LPARAM(lp));
                bool inGrid = y >= GridTop() && y < GridTop() + GridHeight() &&
                              !InEditButton(x,y) && !InSearch(x,y) && TabAt(x,y) < 0 && DotAt(x,y) < 0;
                // A name being typed is taken as it is: what is pressed next is seen as it will be kept.
                if (inGrid && m_editing && m_renameFolder >= 0) CommitRename();
                if (inGrid && BadgeAt(x, y) >= 0) {
                    m_badgePressed = static_cast<int>(m_placed[BadgeAt(x, y)].cell);
                    SetCapture(m_hwnd);
                    return 0;
                }
                if (m_editing && !m_adding && inGrid && (CellAt(x,y) >= 0 || (m_openFolder < 0 && FolderAt(x,y) >= 0))) {
                    BeginEditPress(x, y, false, (wp & MK_SHIFT) != 0);
                    return 0;
                }
                if (int n = inGrid ? CellAt(x, y) : -1; n >= 0 && (!m_editing || m_adding)) {
                    m_pressed = &CellOf(m_placed[n]);
                    Wake();
                }
                m_swipe = {true, false, x, m_page.value, y};
                if (!m_editing && inGrid && m_query.empty() && m_renameFolder < 0) {
                    m_swipe.holdArmed = SetTimer(m_hwnd, kHoldTimer, kHoldMs, nullptr) != 0;
                }
                SetCapture(m_hwnd);
                return 0;
            }
            case WM_CANCELMODE:
            case WM_CAPTURECHANGED:
                CancelGesture();
                return 0;
            case WM_LBUTTONUP: {
                float x = static_cast<float>(GET_X_LPARAM(lp)), y = static_cast<float>(GET_Y_LPARAM(lp));
                m_pressed = nullptr;
                Wake();
                if (int cell = std::exchange(m_badgePressed, -1); cell >= 0) {
                    if (GetCapture() == m_hwnd) ReleaseCapture();
                    int n = BadgeAt(x, y);
                    if (n >= 0 && static_cast<int>(m_placed[n].cell) == cell) RemoveFromDesktop(static_cast<size_t>(cell));
                    return 0;
                }
                if(m_editDrag.down) {
                    // A collection still closing under the drag is closed first: what is seen next is what is dropped on.
                    if (m_editDrag.active && Closing()) {
                        ReturnToCollection();
                        Layout();
                    }
                    auto drag=m_editDrag;
                    auto reflow = std::exchange(m_reflow, {});
                    m_dropping = true;
                    ResetGesture();
                    if(GetCapture()==m_hwnd) ReleaseCapture();
                    m_dropping = false;
                    if (drag.extend) {
                        int placed = CellAt(x, y);
                        if (placed >= 0 && m_placed[placed].cell == static_cast<size_t>(drag.cell)) {
                            if (!m_selectedCells.erase(drag.cell)) m_selectedCells.insert(drag.cell);
                            Wake();
                        }
                    } else if (drag.active && drag.folder >= 0) {
                        KeepFolderMove(drag.folder, reflow.active ? reflow.sequence : m_sequence, x, y);
                    } else if (drag.active && reflow.active && reflow.group < 0 && KeepSequence(reflow.sequence, drag.cell,
                                   GetTickCount64() - drag.mergeSince >= 580 ? drag.mergeCell : -1, x, y)) {
                    } else if (drag.active && reflow.active && reflow.group >= 0 && KeepReflow(reflow.group, reflow.order, drag.cell,
                                   GetTickCount64() - drag.mergeSince >= 580 ? drag.mergeCell : -1, x, y)) {
                    } else if(drag.active) DropEditedItem(drag.cell,x,y,
                        GetTickCount64() - drag.mergeSince >= 580 ? drag.mergeCell : -1);
                    else if (!drag.fromHold && drag.folder >= 0 && FolderAt(x,y) >= 0 && m_folders[FolderAt(x,y)].group == drag.folder) OpenFolder(FolderAt(x,y));
                    FinishAuto();
                    return 0;
                }
                if (!m_swipe.down) return 0; // ignore the opening click's unmatched mouse-up
                bool swiped = m_swipe.active;
                float moved = (x - m_swipe.x) / m_size.x;
                bool quick = std::chrono::steady_clock::now() - m_swipe.at < std::chrono::milliseconds(90);
                float speed = quick ? std::clamp(m_swipe.speed, -6.0f, 6.0f) : 0.0f;
                int began = static_cast<int>(std::lround(m_swipe.page));
                m_swipe = {};
                if (GetCapture() == m_hwnd) ReleaseCapture();
                if (swiped) {
                    // A short flick turns the page too.
                    if (std::fabs(speed) > 0.35f) FlipTo(began + (speed > 0 ? 1 : -1));
                    else FlipTo(moved < -0.08f ? began + 1 : moved > 0.08f ? began - 1 : began);
                    m_page.velocity = speed;  // it goes on as it was let go
                    return 0;
                }
                if (InEditButton(x,y)) { if (m_adding) SetAdding(false); else SetEditing(false); return 0; }
                if (InAdd(x, y)) { SetAdding(true); return 0; }
                if (InPick(x, y)) { PickFiles(); return 0; }
                if (m_editing && !m_adding && Contains(ToolbarBounds().sort, x, y)) {
                    ShowSortMenu();
                    return 0;
                }
                int tab = TabAt(x, y);
                if (tab >= 0) {
                    SwitchTab(tab);
                    return 0;
                }
                if (InClear(x, y)) {
                    m_query.clear();
                    ApplyFilter();
                    return 0;
                }
                if (InSearch(x, y)) return 0;
                int dot = DotAt(x, y);
                if (dot >= 0) {
                    FlipTo(dot);
                    return 0;
                }
                if (m_adding) {
                    AddOffer(CellAt(x, y));
                    return 0;
                }
                if (FolderMode() && m_openFolder >= 0) {
                    // An open folder: its items, or a click outside closes it.
                    int n = CellAt(x, y);
                    if (n >= 0) {
                        Launch(n);
                    } else if (!InPanel(x, y)) {
                        CloseFolder();
                    }
                    return 0;
                }
                if (FolderMode()) {
                    int folder = FolderAt(x, y);
                    if (folder >= 0) {
                        OpenFolder(folder);
                    } else if (int n = CellAt(x, y); n >= 0) {
                        Launch(n);
                    } else {
                        if (!m_editing) Hide();
                        else { m_selectedCells.clear(); Wake(); }
                    }
                    return 0;
                }
                int n = CellAt(x, y);
                if (n >= 0) {
                    Launch(n);
                } else if (!m_editing) {
                    Hide();
                } else {
                    m_selectedCells.clear();
                    Wake();
                }
                return 0;
            }
            case WM_MOUSEWHEEL: OnWheel(GET_WHEEL_DELTA_WPARAM(wp)); return 0;
            case WM_MOUSEHWHEEL: OnWheel(-GET_WHEEL_DELTA_WPARAM(wp)); return 0;
            case WM_KEYDOWN:
                if (m_renameFolder >= 0) {
                    if (wp == VK_RETURN) CommitRename();
                    else if (wp == VK_ESCAPE) { m_renameFolder = -1; m_query.clear(); ApplyFilter(); }
                    else if (wp == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) Paste();
                    return 0;
                }
                if (wp == 'E' && (GetKeyState(VK_CONTROL)&0x8000)) { SetEditing(!m_editing); return 0; }
                if (wp == VK_ESCAPE && m_adding) {
                    if (m_query.empty()) SetAdding(false);
                    else { m_query.clear(); ApplyFilter(); }
                    return 0;
                }
                if (wp == VK_RETURN && m_adding) {
                    if (m_cursor.on && !m_cursor.folder && m_cursor.index >= 0 && m_cursor.index < static_cast<int>(m_placed.size()) &&
                        m_placed[m_cursor.index].page == CurrentPage()) AddOffer(m_cursor.index);
                    return 0;
                }
                if (wp == VK_ESCAPE && m_editing) { SetEditing(false); return 0; }
                if (wp == VK_ESCAPE) {
                    if (!m_query.empty()) {
                        m_query.clear();
                        ApplyFilter();
                    } else if (m_openFolder >= 0 && m_folderOpen.target > 0) {
                        CloseFolder();
                    } else {
                        Hide();
                    }
                } else if (wp == VK_RETURN && !m_editing && OpenCursor()) {
                    return 0;
                } else if (wp == VK_RETURN) {
                    auto first = std::find_if(m_placed.begin(), m_placed.end(), [this](auto const& p) { return p.page == CurrentPage(); });
                    if (first != m_placed.end()) Launch(static_cast<int>(first - m_placed.begin()));
                    else if (FolderMode() && m_openFolder < 0) {
                        for (size_t i = 0; i < m_folderCount; ++i) if (m_folders[i].page == CurrentPage()) { OpenFolder(static_cast<int>(i)); break; }
                    }
                } else if (wp == VK_TAB) {
                    SwitchTab(1 - m_tab);
                } else if (wp == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                    Paste();
                } else if (wp == VK_NEXT) {
                    FlipTo(CurrentPage() + 1);
                } else if (wp == VK_PRIOR) {
                    FlipTo(CurrentPage() - 1);
                } else if (wp == VK_HOME) {
                    FlipTo(0);
                } else if (wp == VK_END) {
                    FlipTo(m_pageCount - 1);
                } else if (wp == VK_LEFT || wp == VK_RIGHT) {
                    int step = wp == VK_RIGHT ? 1 : -1;
                    if ((m_editing && !m_adding) || (GetKeyState(VK_CONTROL) & 0x8000)) FlipTo(CurrentPage() + step);
                    else MoveCursor(step, 0);
                } else if (wp == VK_UP || wp == VK_DOWN) {
                    if (!m_editing || m_adding) MoveCursor(0, wp == VK_DOWN ? 1 : -1);
                }
                return 0;
            case WM_CHAR: OnChar(static_cast<wchar_t>(wp)); return 0;
            case WM_IME_STARTCOMPOSITION: PlaceComposition(); break;
            case WM_TIMER:
                if (wp == kHoldTimer) {
                    KillTimer(m_hwnd, kHoldTimer);
                    if (m_shown && m_swipe.holdArmed && !m_swipe.active && GetCapture() == m_hwnd) {
                        float x = m_swipe.x, y = m_swipe.y;
                        m_pressed = nullptr;
                        SetEditing(true);
                        BeginEditPress(x, y, true);
                    }
                    return 0;
                }
                if (wp == kReleaseTimer) {
                    KillTimer(m_hwnd, kReleaseTimer);
                    if (!m_shown) m_backdrop->Release();
                    return 0;
                }
                if (wp == kSpringTimer) { SpringOpen(); return 0; }
                if (wp == kMergeTimer) { SpringMerge(); return 0; }
                if (wp == kLeaveTimer) { SpringClose(); return 0; }
                if (wp == kReflowTimer) {
                    KillTimer(m_hwnd, kReflowTimer);
                    ApplyReflow();
                    return 0;
                }
                if (wp == kDragPageTimer) {
                    if (m_editDrag.active && m_editDrag.pageDirection) {
                        int page = CurrentPage() + m_editDrag.pageDirection;
                        if (page >= 0 && page < m_pageCount) {
                            m_editDrag.mergeCell = -1;
                            KillTimer(m_hwnd, kReflowTimer);
                            m_reflow.target = {false, -1};
                            FlipTo(page);
                        }
                        else { KillTimer(m_hwnd, kDragPageTimer); m_editDrag.pageDirection = 0; }
                    }
                    return 0;
                }
                if (wp == kDesktopTimer) { KillTimer(m_hwnd,kDesktopTimer); ReconcileApps(); ReconcileDesktop();
                    if (m_rescanWanted) {
                        if (m_rescanning) SetTimer(m_hwnd, kDesktopTimer, 300, nullptr);
                        else { m_rescanWanted = false; Rescan(); }
                    }
                }
                if (wp == kFocusTimer) {
                    if (!m_shown) {
                        KillTimer(m_hwnd, kFocusTimer);
                        return 0;
                    }
                    if (m_glassEnabled && CurrentGlassMode() != m_appearanceMode) {
                        ApplyAppearance();
                        DrawBackdrop();
                        Layout();
                        RedrawGlass();
                    }
#ifndef YDESK_PREVIEW
                    CheckFocus();
#endif
                    return 0;
                }
                if (wp == kHideTimer) {
                    if (!m_shown) FinishHiding();
                    KillTimer(m_hwnd, kHideTimer);
                }
                if (wp == kMaterialTimer) {
                    KillTimer(m_hwnd, kMaterialTimer);
                    if (m_shown) PostMessageW(m_hwnd, kMaterialMessage, 0, 0);
                }
                if (wp == kCaretTimer) {
                    if (m_catalogReady && GetTickCount64() - m_lastScan > 60000) Rescan();
                    m_caretOn = !m_caretOn;
                    m_caret.Opacity(m_caretOn ? 1.0f : 0.0f);
                }
                return 0;
            case WM_DPICHANGED:
                if (m_placing) return 0;
                [[fallthrough]];
            case WM_DISPLAYCHANGE:
            case WM_SETTINGCHANGE: {
                CancelGesture();
                int page = CurrentPage();
                RefreshMaterialPolicy();
                Place();
                if (m_shown) {
                    if (m_glassEnabled) m_openBackdrop = m_backdropProbe.Read(m_gpu, *m_wallpaper, nullptr, m_rect);
                    ApplyAppearance();
                    DrawBackdrop();
                }
                ApplyFilter();
                RestoreOverviewPage(page, -1);
                Wake();
                return 0;
            }
            case WM_CLOSE: Hide(); return 0;
        }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto self = static_cast<Launchpad*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto self = reinterpret_cast<Launchpad*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->m_target) return DefWindowProcW(hwnd, msg, wp, lp);
        return Guarded(L"Apps", hwnd, msg, wp, lp, [&] { return self->Proc(msg, wp, lp); });
    }

    Gpu const& m_gpu;
    WallpaperSource const* m_wallpaper;
    HWND m_hwnd = nullptr;
    float m_scale = 1;
    RECT m_rect{};
    winrt::Windows::Foundation::Numerics::float2 m_size{};
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr}, m_content{nullptr}, m_header{nullptr}, m_gridHost{nullptr}, m_grid{nullptr}, m_folderLayer{nullptr};
    std::vector<Folder> m_folders;  // a pool; the first m_folderCount are shown
    size_t m_folderCount = 0;
    int m_openFolder = -1, m_folderHover = -1;
    Spring m_folderOpen{};
    wuc::CompositionColorBrush m_folderBrush{nullptr}, m_folderHoverBrush{nullptr};
    wuc::CompositionLinearGradientBrush m_selectionBrush{nullptr};
    wuc::SpriteVisual m_panel{nullptr}, m_panelTitle{nullptr};
    wuc::ShapeVisual m_panelRim{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_panelShape{nullptr}, m_panelRimShape{nullptr};
    D2D1_RECT_F m_panelRect{};
    wuc::InsetClip m_gridClip{nullptr};
    std::unique_ptr<GlassPanel> m_glass;
    std::unique_ptr<AppsBackdrop> m_backdrop;  // (before everything that bends its picture)
    wuc::SpriteVisual m_scrim{nullptr}, m_clear{nullptr};
    std::unique_ptr<LauncherLens> m_panelLens, m_searchLens, m_tabLens, m_editLens, m_sortLens, m_addLens;
    wuc::SpriteVisual m_addButton{nullptr}, m_addLabel{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_addShape{nullptr};
    wuc::CompositionSurfaceBrush m_badgeBrush{nullptr};
    bool m_adding = false;
    GlassLook m_plainAppearance{};
    std::function<void()> m_next;
    bool m_panelClear = false;
    Spring m_pillLeft{}, m_pillRight{1, 0, 1}, m_tabSlide{};
    float m_tabFrom = 1, m_tabHot[2]{};
    int m_tabHover = -1, m_actionHover = -1;
    float m_actionHot[3]{};
    float m_dt = 0;
    unsigned m_stamp = 0;
    bool m_cellsMoving = false, m_foldersMoving = false, m_glide = false;
    unsigned m_folderStamp = 0;
    Cursor m_cursor{};
    Cell* m_pressed = nullptr;    // held down, not yet let go
    Cell* m_launching = nullptr;  // opened: it comes forward as Apps closes
    POINT m_pointer{-1, -1};
    struct {
        bool active = false;
        int group = -1;                    // -1: the overview (sequence); else the open collection (order)
        std::vector<size_t> order;
        std::vector<Entry> sequence;
        Entry target{false, -1};           // what the pointer rests beside, and which side of it
        int side = 0;
    } m_reflow;
    std::vector<Entry> m_sequence;         // the overview as it is kept
    struct FolderGlide { Spring x{}, y{}; unsigned stamp = 0; };
    std::map<int, FolderGlide> m_folderGlide;  // by collection
    unsigned m_pendingGeneration = 0;
    bool m_rescanWanted = false;
    int m_autoFolder = -1, m_autoPartner = -1, m_autoTab = 1;  // a collection made by the drag going on
    bool m_dropping = false;
    int m_badgePressed = -1;               // the app whose minus is held down
    int m_springFolder = -1;               // the collection a dragged app rests on
    std::vector<wuc::SpriteVisual> m_dragMinis;
    std::shared_ptr<MaterialTarget> m_frameTarget;
    bool m_glassEnabled = true;
    bool m_placing = false;
    Backdrop m_openBackdrop{};
    SceneBackdrop m_backdropProbe;
    GlassLook m_appearance{};
    GlassMode m_appearanceMode = GlassMode::Automatic;
    bool m_hadFocus = false, m_focusing = false, m_contextMenu = false;
    ULONGLONG m_shownAt = 0;
    ULONGLONG m_opening = 1;
    LauncherLayout m_layout;
    std::unique_ptr<GlassMenu> m_menu;
    int m_renameFolder = -1;
    bool m_editing = false;
    bool m_coverVisible = false;
    std::set<size_t> m_selectedCells;
    std::wstring m_iconPlateChoice = IconPlateChoice(false);
    struct {
        bool down = false, active = false;
        int cell = -1, folder = -1;  // (folder: its id)
        float x = 0, y = 0;
        bool fromHold = false, extend = false, outside = false;
        int pageDirection = 0, mergeCell = -1;
        ULONGLONG mergeSince = 0;
    } m_editDrag;
    wuc::SpriteVisual m_editButton{nullptr}, m_editLabel{nullptr}, m_editHint{nullptr}, m_dragPreview{nullptr};
    wuc::SpriteVisual m_sortButton{nullptr}, m_sortLabel{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_sortShape{nullptr};
    HWND m_previousForeground = nullptr;
    wuc::SpriteVisual m_search{nullptr}, m_glyph{nullptr}, m_queryText{nullptr}, m_caret{nullptr}, m_tabRail{nullptr}, m_tabPill{nullptr}, m_empty{nullptr};
    wuc::SpriteVisual m_tabs[2]{nullptr, nullptr};
    wuc::InsetClip m_queryClip{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_searchGeometry{nullptr}, m_searchRim{nullptr}, m_tabRailShape{nullptr}, m_tabPillGeometry{nullptr}, m_editShape{nullptr};
    wuc::ShapeVisual m_searchRimVisual{nullptr};
    // Stable addresses: icon workers may still hold a cell while new shortcuts arrive.
    std::deque<Cell> m_cells[2];
    std::unique_ptr<DesktopWatch> m_desktopWatch, m_appsWatch;
    std::unique_ptr<std::vector<CatalogItem>> m_pendingDesktop, m_pendingApps;
    std::thread m_rescan;
    std::atomic<bool> m_rescanning{false};
    std::atomic<ULONGLONG> m_lastScan{0};
    std::mutex m_appsMutex;
    std::vector<CatalogItem> m_apps;  // the last scan of installed apps
    std::vector<wuc::SpriteVisual> m_dots;
    std::vector<Placed> m_placed;
    int m_pageCount = 1;
    int m_parentPage = 0, m_parentFolder = -1;
    struct {
        bool down = false, active = false;
        float x = 0, page = 0, y = 0;
        bool holdArmed = false;
        float lastX = 0, speed = 0;  // pages a second, as the pointer last moved
        std::chrono::steady_clock::time_point at{};
    } m_swipe;
    int m_wheelSum = 0;
    std::chrono::steady_clock::time_point m_lastWheel{}, m_lastFlip{};
    std::wstring m_query;
    int m_tab = 1;
    int m_hoverIndex = -1;
    float m_queryWidth = 0;
    winrt::Windows::Foundation::Numerics::float2 m_caretPos{};
    bool m_caretOn = true;
    bool m_shown = false;
    bool m_animating = false;
    bool m_catalogReady = false, m_initialScanFailed = false;
    Spring m_open{}, m_page{};
    std::chrono::steady_clock::time_point m_last{};
    std::chrono::steady_clock::time_point m_lastMaterial{};
    std::thread m_worker, m_iconWorker;
    std::array<std::thread, 2> m_firstOpenIconWorkers;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<IconJob> m_jobs;
    bool m_stop = false;
    bool m_firstOpenIconWorkersChecked = false; // UI thread only
    bool m_firstOpenIconWorkersAllowed = false; // protected by m_mutex
};

}  // namespace ydesk
