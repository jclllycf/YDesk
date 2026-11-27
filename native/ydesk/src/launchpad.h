// Apps: a full-screen glass collection, like macOS Launchpad. The Apps tab
// holds every installed app (as Start knows them), the Desktop tab everything
// on the Desktop, both in titled sections (what an app is for; what kind of
// item it is), laid out in pages that flip sideways (wheel, arrow keys, a
// drag, or the page dots). Opens from the dock, filters as you type (IME
// included), closes with Esc, a click on empty space or after launching.
#pragma once

#include "app_sync.h"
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

    Launchpad(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance) : m_gpu(gpu), m_wallpaper(&wallpaper) {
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
        m_glass = std::make_unique<GlassPanel>(gpu, wallpaper, LauncherMaterial::Backdrop(m_glassEnabled), m_scale);
        m_root.Children().InsertAtTop(m_glass->Visual());
        m_content = c.CreateContainerVisual();
        m_root.Children().InsertAtTop(m_content);
        m_header = c.CreateContainerVisual();
        m_content.Children().InsertAtTop(m_header);
        BuildHeader();
        m_folderLayer = c.CreateContainerVisual();
        m_content.Children().InsertAtTop(m_folderLayer);
        m_folderBrush = c.CreateColorBrush(Argb(m_glassEnabled ? LauncherMaterial::tileTint : LauncherMaterial::fallback));
        m_folderHoverBrush = c.CreateColorBrush(Argb(m_glassEnabled ? LauncherMaterial::tileHoverTint : 0xFF344152));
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
        m_menu = std::make_unique<GlassMenu>(gpu, wallpaper, instance, Material::Dock, true, m_hwnd);
        StartWorker();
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
    void Show(HWND anchor = nullptr) {
        if (m_shown) return;
        if (m_catalogReady && GetTickCount64() - m_lastScan > 60000) Rescan();  // (Store apps change no file)
        TraceVisibility(L"apps: show");
        KillTimer(m_hwnd, kHideTimer);
        m_focusing = true;
        m_shownAt = GetTickCount64();
        m_shown = true;
        m_hadFocus = false;
        m_wallpaper->NeedSurface(this, true);
        m_query.clear();
        m_tab = 1;
        m_page = {};
        m_openFolder = -1;
        m_folderOpen = {};
        RefreshMaterialPolicy();
        POINT pointer{};
        Place(anchor ? MonitorFromWindow(anchor, MONITOR_DEFAULTTONEAREST) :
            GetCursorPos(&pointer) ? MonitorFromPoint(pointer, MONITOR_DEFAULTTONEAREST) : nullptr);
        m_openBackdrop = m_glassEnabled ? m_backdropProbe.Read(m_gpu, *m_wallpaper, nullptr, m_rect) : Backdrop{};
        ApplyAppearance();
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
    }

    void Hide() {
        if (!m_shown) return;
        SetEditing(false);
        TraceVisibility(L"apps: hide");
        m_renameFolder = -1;
        if (m_menu) m_menu->Close();
        m_shown = false;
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
        m_animating = false;
        NotifyCoverHidden();
    }

    void DismissForAppSwitch() { Hide(); FinishHiding(); }

    void ShowForEditing(HWND anchor = nullptr) { Show(anchor); SetEditing(true); }

    void Tick() try {
        auto now = std::chrono::steady_clock::now();
        float dt = std::clamp(std::chrono::duration<float>(now - m_last).count(), 1.0f / 240.0f, 0.05f);
        m_last = now;
        m_open.Step(dt, m_shown ? 260.0f : 420.0f);
        if (!m_swipe.active) m_page.Step(dt, 240);
        m_folderOpen.Step(dt, m_folderOpen.target > 0 ? 300.0f : 380.0f);
        // A folder that has finished closing gives its apps back.
        if (m_openFolder >= 0 && m_folderOpen.target == 0 && m_folderOpen.value < 0.01f) {
            m_folderOpen.Snap();
            ReturnToCollection();
        }
        float open = std::clamp(m_open.value, 0.0f, 1.0f);
        m_content.Opacity(open);
        // Settles in from slightly larger, like Launchpad.
        float s = 1.06f - 0.06f * open;
        m_content.Scale({s, s, 1});
        m_content.Offset({m_size.x / 2 * (1 - s), m_size.y / 2 * (1 - s), 0});
        Layout();
        m_animating = !m_open.Settled() || !m_page.Settled() || !m_folderOpen.Settled() || m_swipe.active;
        if (!m_shown && m_open.value < 0.01f) {
            FinishHiding();
        }
    } catch (winrt::hresult_error const& error) {
        Log(L"Apps: animation stopped (%08X)", static_cast<unsigned>(error.code()));
        m_shown = m_animating = m_focusing = m_editing = false;
        m_open = {};
        ShowWindow(m_hwnd, SW_HIDE);
        KillTimer(m_hwnd, kCaretTimer);
        KillTimer(m_hwnd, kFocusTimer);
        KillTimer(m_hwnd, kHideTimer);
        KillTimer(m_hwnd, kHoldTimer);
        KillTimer(m_hwnd, kDragPageTimer);
        if (GetCapture() == m_hwnd) ReleaseCapture();
        m_wallpaper->NeedSurface(this, false);
        NotifyCoverHidden();
    }

private:
    void NotifyCoverHidden() {
        if (std::exchange(m_coverVisible, false) && onVisibility) onVisibility(false);
    }
    struct MaterialTarget { HWND hwnd; bool queued = false; };
    static constexpr UINT kCatalogMessage = WM_APP + 10, kIconMessage = WM_APP + 11,
                          kMaterialMessage = WM_APP + 13, kDesktopMessage = WM_APP + 14, kAppsMessage = WM_APP + 15;
    static constexpr UINT_PTR kCaretTimer = 1, kFocusTimer = 2, kHideTimer = 3, kMaterialTimer = 4, kDesktopTimer = 5;
    static constexpr UINT_PTR kHoldTimer = 6, kDragPageTimer = 7;
    static constexpr UINT kHoldMs = 450, kDragPageMs = 550;
    static constexpr int kMaterialFrameMs = 33;  // the lenses follow the wallpaper at most ~30 times a second
    // Layout in dips.
    static constexpr float kIcon = 74, kCellW = 132, kCellH = 132, kSearchW = 370, kSearchH = 42,
                           kTabW = 96, kTabH = 36, kEditW = 98, kLabelSize = 13, kHeaderH = 46, kSectionGap = 14, kDot = 7,
                           kDotGap = 16, kDotsBelow = 28;
    static constexpr int kIconSource = 256;  // preserve the shared jumbo-frame fallback and original detail
    // Folders (iPhone-like): the glass tile with a 3x3 preview, and the open panel.
    static constexpr float kFolder = 104, kFolderCellW = 188, kFolderCellH = 188, kMini = 22, kMiniGap = 7, kFolderRadius = 20,
                           kFolderTop = (kFolder-kIcon)/2+2, kPanelPad = 32, kPanelRadius = 32, kPanelCols = 3, kPanelCellW = 156, kPanelCellH = 154;
    static constexpr float kSquircle = 0.235f;  // corner radius of a plated icon, as a share of its size

    struct Cell {
        CatalogItem item;
        wuc::ContainerVisual visual{nullptr};
        wuc::SpriteVisual hover{nullptr}, icon{nullptr}, label{nullptr};
        bool iconRequested = false, labelMade = false;
        bool plated = false, nativeTile = false;
        wuc::CompositionSurfaceBrush rawIcon{nullptr}, framedIcon{nullptr};
        unsigned iconRevision = 0;
        bool present = true;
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
    };
    struct Header {
        int group;
        int page;
        float y;
    };

    float Px(float d) const { return d * m_scale; }
    int GroupCount() const { return m_tab == 0 ? kAppGroupCount : kDesktopGroupCount; }

    void RefreshMaterialPolicy(bool force = false) {
        bool enabled = LauncherGlassAllowed();
        if (enabled == m_glassEnabled && !force) return;
        auto replacement = std::make_unique<GlassPanel>(m_gpu, *m_wallpaper, LauncherMaterial::Backdrop(enabled), m_scale);
        m_root.Children().Remove(m_glass->Visual());
        m_glass = std::move(replacement);
        m_root.Children().InsertAtBottom(m_glass->Visual());
        m_glassEnabled = enabled;
        m_folderBrush.Color(Argb(enabled ? LauncherMaterial::tileTint : LauncherMaterial::fallback));
        m_folderHoverBrush.Color(Argb(enabled ? LauncherMaterial::tileHoverTint : 0xFF344152));
        m_panel.Brush(m_gpu.Compositor().CreateColorBrush(Argb(enabled ? LauncherMaterial::panelTint : LauncherMaterial::fallback)));
    }

    void ApplyAppearance() {
        if (!m_glassEnabled) return;
        m_appearanceMode = CurrentGlassMode();
        m_appearance = SolveGlass(Glass::Tinted, m_openBackdrop, m_appearanceMode);
        auto tint = LauncherMaterial::Backdrop(true).tint;
        auto alpha = static_cast<unsigned>(std::lround(m_appearance.depth * 42.0f));
        m_glass->SetTint((tint & 0x00FFFFFF) | (((tint >> 24) + alpha) << 24));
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
        m_glass->Layout(0, 0, m_size.x, m_size.y, {m_rect.left, m_rect.top});
    }

    void RebuildForDpi(float scale) {
        m_scale = scale;
        RefreshMaterialPolicy(true);
        m_header.Children().RemoveAll();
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
        for (auto& brushes : m_titleBrushes) brushes.clear();
        // Icon workers hold Cell addresses. Rebuild their visuals in place.
        for (auto& tab : m_cells) for (auto& cell : tab) {
            m_grid.Children().Remove(cell.visual);
            auto raw = cell.rawIcon;
            auto framed = cell.framedIcon;
            bool nativeTile = cell.nativeTile;
            bool present = cell.present;
            bool requested = cell.iconRequested;
            unsigned revision = cell.iconRevision;
            cell = MakeCell(std::move(cell.item));
            cell.present = present;
            cell.iconRequested = requested;
            cell.iconRevision = revision;
            cell.rawIcon = raw;
            cell.framedIcon = framed;
            cell.nativeTile = nativeTile;
            ApplyIcon(cell);
        }
    }

    float CollectionWidth() const {
        float margin = std::clamp(m_size.x * 0.055f, Px(18), Px(92));
        return std::max(Px(1), std::min(m_size.x - 2 * margin, Px(8 * kFolderCellW)));
    }
    struct Toolbar {
        D2D1_RECT_F search, tabs, edit, sort;
        float bottom;
    };
    static bool Contains(D2D1_RECT_F const& box, float x, float y) {
        return x >= box.left && x < box.right && y >= box.top && y < box.bottom;
    }
    Toolbar ToolbarBounds() const {
        float width = CollectionWidth(), left = (m_size.x - width) / 2, right = left + width;
        float top = std::clamp(m_size.y * 0.078f, Px(16), Px(84));
        float tabW = std::min(Px(2*kTabW), width), editW = std::min(Px(kEditW), width * 0.26f);
        float gap = Px(12), h = Px(kSearchH);
        bool singleRow = width >= Px(860);
        float actionsW = m_editing ? 2*editW + gap : 0;
        float searchW = std::clamp(singleRow ? width - 2*(std::max(tabW, actionsW)+gap) :
            width - (m_editing ? actionsW + gap : 0), Px(1), Px(kSearchW));
        float searchX = singleRow || !m_editing ? (m_size.x - searchW)/2 : left;
        float tabsX = singleRow ? left : (m_size.x - tabW)/2;
        float tabsY = singleRow ? top + (h-Px(kTabH))/2 : top+h+Px(10);
        float editX = right-editW, sortX = editX-gap-editW;
        return {{searchX,top,searchX+searchW,top+h}, {tabsX,tabsY,tabsX+tabW,tabsY+Px(kTabH)},
                {editX,top,right,top+h}, {sortX,top,sortX+editW,top+h}, std::max(top+h,tabsY+Px(kTabH))};
    }

    void BuildHeader() {
        auto const& c = m_gpu.Compositor();
        m_search = c.CreateSpriteVisual();
        m_search.Brush(c.CreateColorBrush(Argb(0x26FFFFFF)));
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
        m_tabRail.Brush(c.CreateColorBrush(Argb(0x27000714)));
        m_tabRailShape = c.CreateRoundedRectangleGeometry();
        m_tabRail.Clip(c.CreateGeometricClip(m_tabRailShape));
        m_header.Children().InsertAtTop(m_tabRail);
        m_queryText = c.CreateSpriteVisual();
        m_queryClip = c.CreateInsetClip();
        m_queryText.Clip(m_queryClip);
        m_header.Children().InsertAtTop(m_queryText);
        m_caret = c.CreateSpriteVisual();
        m_caret.Brush(c.CreateColorBrush(Argb(0xE6FFFFFF)));
        m_header.Children().InsertAtTop(m_caret);
        m_tabPill = c.CreateSpriteVisual();
        m_tabPill.Brush(c.CreateColorBrush(Argb(0x30FFFFFF)));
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
        m_sortButton.Brush(TopLit(c, 0x42FFFFFF, 0x23FFFFFF));
        m_sortShape = c.CreateRoundedRectangleGeometry();
        m_sortButton.Clip(c.CreateGeometricClip(m_sortShape));
        m_sortLabel = c.CreateSpriteVisual();
        auto sort = m_gpu.MakeText(LauncherText().sortApps, Px(13), D2D1::ColorF(1,1,1), DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (sort.surface) {
            m_sortLabel.Brush(c.CreateSurfaceBrush(sort.surface));
            m_sortLabel.Size({sort.width, sort.height});
        }
        SetTextHalo(m_sortLabel, 0.7f, Px(5));
        m_header.Children().InsertAtTop(m_sortButton);
        m_header.Children().InsertAtTop(m_sortLabel);
        RenderEdit();
    }

    void RenderTabs() {
        auto const& c = m_gpu.Compositor();
        wchar_t const* names[2] = {LauncherText().installedApps, LauncherText().desktopApps};
        for (int i = 0; i < 2; i++) {
            auto t = m_gpu.MakeText(names[i], Px(13.5f), D2D1::ColorF(1, 1, 1, m_tab == i ? 1.0f : 0.68f), DWRITE_FONT_WEIGHT_SEMI_BOLD);
            if (!t.surface) continue;
            m_tabs[i].Brush(c.CreateSurfaceBrush(t.surface));
            m_tabs[i].Size({t.width, t.height});
        }
    }

    void RenderEdit() {
        auto const& c = m_gpu.Compositor();
        m_editButton.Brush(TopLit(c, 0x66FFFFFF, 0x32FFFFFF));
        for (auto const& action : {m_editButton, m_editLabel, m_sortButton, m_sortLabel}) action.IsVisible(m_editing);
        auto label = m_gpu.MakeText(LauncherText().done, Px(13), D2D1::ColorF(1,1,1), DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (label.surface) { m_editLabel.Brush(c.CreateSurfaceBrush(label.surface)); m_editLabel.Size({label.width,label.height}); }
        auto hint = m_gpu.MakeText(LauncherText().editHint, Px(12), D2D1::ColorF(1,1,1), DWRITE_FONT_WEIGHT_NORMAL);
        if (hint.surface) { m_editHint.Brush(c.CreateSurfaceBrush(hint.surface)); m_editHint.Size({hint.width,hint.height}); }
        SetTextHalo(m_editLabel, 0.7f, Px(5));
        SetTextHalo(m_editHint, 0.7f, Px(5));
        m_editHint.IsVisible(m_editing);
    }
    bool InEditButton(float x, float y) const {
        return m_editing && Contains(ToolbarBounds().edit, x, y);
    }
    void SetEditing(bool editing) {
        CancelGesture();
        m_editing = editing;
        m_selectedCells.clear();
        if (!editing && m_renameFolder >= 0) CommitRename();
        if (editing && !m_query.empty()) { m_query.clear(); ApplyFilter(); }
        RenderEdit(); Wake();
    }

    void UpdateQueryText() {
        auto const& c = m_gpu.Compositor();
        bool empty = m_query.empty();
        auto t = m_gpu.MakeText(empty ? std::wstring(m_renameFolder >= 0 ? LauncherText().renameHint : Ui().search) : m_query, Px(15),
                                D2D1::ColorF(1, 1, 1, empty ? 0.55f : 0.98f), DWRITE_FONT_WEIGHT_NORMAL);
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

    // A section's title text (one per tab and section; pages that continue a
    // section repeat its title).
    wuc::CompositionSurfaceBrush TitleBrush(int tab, int group, winrt::Windows::Foundation::Numerics::float2& size) {
        auto& brushes = m_titleBrushes[tab];
        auto& sizes = m_titleSizes[tab];
        if (brushes.empty()) {
            brushes.resize(tab == 0 ? kAppGroupCount : kDesktopGroupCount, nullptr);
            sizes.resize(brushes.size());
        }
        if (!brushes[group]) {
            auto t = m_gpu.MakeText(tab == 0 ? Ui().appGroups[group] : Ui().desktopGroups[group], Px(15), D2D1::ColorF(1, 1, 1, 0.9f),
                                    DWRITE_FONT_WEIGHT_SEMI_BOLD);
            if (t.surface) {
                brushes[group] = m_gpu.Compositor().CreateSurfaceBrush(t.surface);
                sizes[group] = {t.width, t.height};
            }
        }
        size = sizes[group];
        return brushes[group];
    }

    // ---- folders ----------------------------------------------------------
    // Without a search, each section is a glass folder (iPhone-like): a tile
    // with a 3x3 preview of its first items and its name; a click springs it
    // open into a large glass panel, its name above, the items inside.
    bool FolderMode() const { return m_query.empty() || m_renameFolder >= 0; }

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
        m_panelLens = std::make_unique<LauncherLens>(m_gpu, *m_wallpaper, kPanelRadius, m_scale);
        m_panelLens->Visual().IsVisible(false);
        m_gridHost.Children().InsertAtTop(m_panelLens->Visual());
        m_panel = c.CreateSpriteVisual();
        m_panel.Brush(c.CreateColorBrush(Argb(m_glassEnabled ? LauncherMaterial::panelTint : LauncherMaterial::fallback)));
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
            f.lens = std::make_unique<LauncherLens>(m_gpu, *m_wallpaper, kFolderRadius, m_scale);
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
        f.height = kFolder + (rows-1)*kFolderCellH;
        float gx=Px((kFolderCellW-kFolder)/2), gy=Px(kFolderTop);
        f.visual.Size({Px(columns*kFolderCellW),Px(rows*kFolderCellH)});
        f.glass.Size({Px(f.width),Px(f.height)});
        auto shape=m_gpu.Compositor().CreateRoundedRectangleGeometry();
        shape.Size(f.glass.Size()); shape.CornerRadius({Px(kFolderRadius),Px(kFolderRadius)});
        f.glass.Clip(m_gpu.Compositor().CreateGeometricClip(shape));
        f.hover.Size(f.glass.Size());
        f.hover.Clip(m_gpu.Compositor().CreateGeometricClip(shape));
        PlaceRim(f.rim,f.rimShape,gx,gy,Px(f.width),Px(f.height),Px(kFolderRadius));
        float pitchX=Px((f.width-24)/3), pitchY=Px((f.height-24)/3);
        for(size_t k=0;k<f.minis.size();++k)
            f.minis[k].Offset({gx+Px(12)+(k%3)*pitchX+(pitchX-Px(kMini))/2,
                              gy+Px(12)+(k/3)*pitchY+(pitchY-Px(kMini))/2,0});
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
                f.minis[k].IsVisible(has);
                if (!has) continue;
                Cell& cell = cells[f.items[k]];
                if(changed && changed!=&cell) continue;
                if (!cell.iconRequested) { cell.iconRequested = true; RequestIcon(&cell); }
                f.minis[k].Brush(cell.icon.Brush());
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
        int cols = FolderColumns();
        int rows = std::max(1, static_cast<int>(GridHeight() / Px(kFolderCellH)));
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
            return std::pair{left + (at % cols) * Px(kFolderCellW), GridTop() + (at / cols) * Px(kFolderCellH)};
        };
        size_t count = 0;
        int nextFolderSlot = 0;
        for (auto const& definition : m_layout.folders) {
            if (definition.tab != m_tab || !definition.enabled) continue;
            auto& members = grouped[definition.id];
            if (members.empty() && definition.id < 100) continue;
            Folder& f = FolderAtIndex(count++);
            f.group = definition.id;
            f.name = definition.name;
            f.items = members;
            int w=std::min(cols,definition.columns), h=std::min(rows,definition.rows);
            int slot=allocate(w,h,nextFolderSlot); lastSlot=std::max(lastSlot,slot+(h-1)*cols+w);
            nextFolderSlot = slot + 1;
            f.page = slot / perPage;
            auto [x,y] = position(slot); f.x = x; f.y = y;
            ResizeFolderVisual(f,w,h);
            auto t = m_gpu.MakeLabel(f.name, Px(kLabelSize), Px(f.width), D2D1::ColorF(1,1,1,0.95f));
            if (t.surface) {
                f.label.Brush(m_gpu.Compositor().CreateSurfaceBrush(t.surface)); f.label.Size({t.width,t.height});
                f.label.Offset({std::round((Px(w*kFolderCellW)-t.width)/2), Px(kFolderTop+f.height+10), 0});
                SetTextHalo(f.label,0.7f,Px(5));
            }
        }
        // Collections precede loose apps on both tabs. Their custom order stays intact.
        for (size_t i : loose) {
            int slot=allocate(1,1); lastSlot=std::max(lastSlot,slot+1);
            auto [x,y] = position(slot);
            if(m_openFolder<0) m_placed.push_back({i, slot / perPage, x - GridLeft() + Px((kFolderCellW-kCellW)/2),
                               y - GridTop() + Px((kFolder-kIcon)/2)});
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
        Folder const& f = m_folders[m_openFolder];
        int n = static_cast<int>(f.items.size());
        int cols = std::clamp(static_cast<int>((m_size.x-Px(2*kPanelPad+48))/Px(kPanelCellW)),1,static_cast<int>(kPanelCols));
        int rows = std::clamp(static_cast<int>((GridHeight() - Px(2 * kPanelPad + 70)) / Px(kPanelCellH)),1,3);
        float pw = cols * Px(kPanelCellW) + 2 * Px(kPanelPad), ph = rows * Px(kPanelCellH) + 2 * Px(kPanelPad);
        float px = std::round((m_size.x - pw) / 2), py = std::round(GridTop() + (GridHeight() - ph) / 2 + Px(24));
        m_panelRect = {px, py, px + pw, py + ph};
        int perPage = cols * rows;
        for (int k = 0; k < n; k++) {
            int page = k / perPage, at = k % perPage;
            m_placed.push_back({f.items[k], page, px + Px(kPanelPad+(kPanelCellW-kCellW)/2) + (at % cols) * Px(kPanelCellW) - GridLeft(),
                                py - GridTop() + Px(kPanelPad+(kPanelCellH-kCellH)/2) + (at / cols) * Px(kPanelCellH)});
        }
        m_pageCount = std::max(1, (n + perPage - 1) / perPage);
        auto t = m_gpu.MakeText(f.name, Px(30), D2D1::ColorF(1, 1, 1, 0.98f),
                                DWRITE_FONT_WEIGHT_BOLD);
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
        m_openFolder = i;
        m_folderOpen.target = 1;
        m_folderHover = -1;
        ApplyFilter();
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
        m_openFolder = -1;
        m_folderOpen = {};
        ApplyFilter();
        RestoreOverviewPage(m_parentPage, m_parentFolder);
    }

    bool InPanel(float x, float y) const {
        return m_openFolder >= 0 && x >= m_panelRect.left && x < m_panelRect.right && y >= m_panelRect.top && y < m_panelRect.bottom;
    }

    // Lays the matching items out (positions only; the visuals follow in
    // Layout): as folders, the open folder's items, or, while searching, in
    // titled sections, page by page. A section that does not fit goes on to
    // the next page under its title again.
    void ApplyFilter() {
        if (m_renameFolder >= 0) { UpdateQueryText(); return; }
        for (auto& cells : m_cells) {
            for (auto& cell : cells) cell.visual.IsVisible(false);
        }
        m_placed.clear();
        m_headers.clear();
        if (FolderMode()) {
            m_pageCount = 1;
            PlaceFolders();
            m_page = {};
            m_hoverIndex = -1;
            UpdateQueryText();
            RenderDots();
            return;
        }
        m_openFolder = -1;
        m_folderOpen = {};
        m_folderCount = 0;
        for (auto& f : m_folders) f.visual.IsVisible(false);
        auto& cells = m_cells[m_tab];
        int columns = Columns();
        float pageH = GridHeight(), rowH = Px(kCellH), headerH = Px(kHeaderH);
        int page = 0;
        float y = 0;
        for (int group = 0; group < GroupCount(); group++) {
            std::vector<size_t> items;
            for (size_t i = 0; i < cells.size(); i++) {
                if (cells[i].present && cells[i].item.group == group && NameMatches(cells[i].item.name, m_query)) items.push_back(i);
            }
            size_t n = 0;
            while (n < items.size()) {
                if (y > 0 && y + headerH + rowH > pageH) {
                    page++;
                    y = 0;
                }
                m_headers.push_back({group, page, y});
                y += headerH;
                do {
                    for (int c = 0; c < columns && n < items.size(); c++, n++) m_placed.push_back({items[n], page, c * Px(kCellW), y});
                    y += rowH;
                } while (n < items.size() && y + rowH <= pageH);
                if (n < items.size()) {
                    page++;
                    y = 0;
                }
            }
            if (!items.empty()) y += Px(kSectionGap);
        }
        m_pageCount = m_placed.empty() ? 1 : page + 1;
        m_page = {};
        m_hoverIndex = -1;
        UpdateQueryText();
        RenderDots();
    }

    int Columns() const { return std::clamp(static_cast<int>(CollectionWidth() / Px(kCellW)), 1, 10); }
    int FolderColumns() const { return std::clamp(static_cast<int>(CollectionWidth() / Px(kFolderCellW)), 1, 8); }
    float GridTop() const { return ToolbarBounds().bottom + Px(42); }
    float GridHeight() const { return std::max(Px(1), m_size.y - GridTop() - Px(68)); }
    float GridLeft() const { return (m_size.x - Columns() * Px(kCellW)) / 2; }
    int CurrentPage() const { return std::clamp(static_cast<int>(std::lround(m_page.target)), 0, m_pageCount - 1); }
    bool IsCurrentPageCell(Cell const* cell) const {
        for (auto const& p : m_placed)
            if (p.page == CurrentPage() && &m_cells[m_tab][p.cell] == cell) return true;
        return false;
    }

    void FlipTo(int page) {
        m_page.target = static_cast<float>(std::clamp(page, 0, m_pageCount - 1));
        m_hoverIndex = -1;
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
        auto glyphSize = m_glyph.Size();
        m_glyph.Offset({searchX + Px(16), searchY + (Px(kSearchH) - glyphSize.y) / 2, 0});
        auto qs = m_queryText.Size();
        float textX = searchX + Px(44);
        float textWidth = std::max(0.0f, toolbar.search.right - textX - Px(14));
        float textScroll = std::max(0.0f, m_queryWidth - textWidth);
        m_queryText.Offset({textX - textScroll, searchY + (Px(kSearchH) - qs.y) / 2, 0});
        m_queryClip.LeftInset(textScroll);
        m_queryClip.RightInset(std::max(0.0f, qs.x - textWidth - textScroll));
        m_caretPos = {textX + std::min(m_queryWidth, textWidth) + Px(1), searchY + Px(11)};
        m_caret.Offset({m_caretPos.x, m_caretPos.y, 0});
        m_caret.Size({m_editing && m_renameFolder < 0 ? 0 : Px(1.5f), Px(18)});

        float tabW = (toolbar.tabs.right-toolbar.tabs.left)/2, tabH = Px(kTabH);
        float tabsX = toolbar.tabs.left, tabsY = toolbar.tabs.top;
        m_tabRail.Offset({tabsX, tabsY, 0});
        m_tabRail.Size({2*tabW, tabH});
        m_tabRailShape.Size({2*tabW, tabH});
        m_tabRailShape.CornerRadius({tabH / 2, tabH / 2});
        float inset = Px(2);
        m_tabPill.Offset({tabsX + (1-m_tab)*tabW + inset, tabsY + inset, 0});
        m_tabPill.Size({tabW - 2*inset, tabH - 2*inset});
        m_tabPillGeometry.Size({tabW - 2*inset, tabH - 2*inset});
        m_tabPillGeometry.CornerRadius({tabH / 2, tabH / 2});
        for (int i = 0; i < 2; i++) {
            auto s = m_tabs[i].Size();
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
        m_editHint.IsVisible(m_editing && hintSize.x <= m_size.x - Px(24));

        float gridTop = GridTop(), gridH = GridHeight();
        m_gridHost.Size({m_size.x, gridH});
        LayoutFolders(gridTop, gridH);
        // Pages sit side by side; the grid slides to the current one.
        m_grid.Offset({-std::round(m_page.value * m_size.x), 0, 0});
        auto es = m_empty.Size();
        m_empty.Offset({std::round(cx - es.x / 2), std::round(gridTop + Px(40)), 0});

        float left = GridLeft();
        auto onScreen = [&](int page) { return std::fabs(page - m_page.value) < 1.0f; };
        auto const& c = m_gpu.Compositor();
        for (size_t i = 0; i < m_headers.size(); i++) {
            auto const& header = m_headers[i];
            if (i >= m_headerVisuals.size()) {
                m_headerVisuals.push_back(c.CreateSpriteVisual());
                m_grid.Children().InsertAtTop(m_headerVisuals.back());
            }
            auto& title = m_headerVisuals[i];
            winrt::Windows::Foundation::Numerics::float2 size{};
            title.Brush(TitleBrush(m_tab, header.group, size));
            title.Size(size);
            title.IsVisible(onScreen(header.page));
            title.Offset({std::round(header.page * m_size.x + left + Px(14)), std::round(header.y + Px(kHeaderH) - size.y - Px(10)), 0});
        }
        for (size_t i = m_headers.size(); i < m_headerVisuals.size(); i++) m_headerVisuals[i].IsVisible(false);
        auto& cells = m_cells[m_tab];
        for (size_t n = 0; n < m_placed.size(); n++) {
            auto const& p = m_placed[n];
            Cell& cell = cells[p.cell];
            bool inView = onScreen(p.page);
            cell.visual.IsVisible(inView);
            if (!inView) continue;
            cell.visual.Offset({p.page * m_size.x + left + p.x, p.y, 0});
            EnsureCellContent(cell);
            cell.hover.Opacity((m_editing && m_selectedCells.contains(p.cell)) ? 1.0f :
                static_cast<int>(n) == m_hoverIndex ? (m_editing ? 0.55f : 1.0f) : 0.0f);
        }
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
            for (size_t i = 0; i < m_folderCount; i++) {
                auto& f = m_folders[i];
                float drawX = f.x + (open ? 0 : (f.page - m_page.value) * m_size.x);
                f.visual.IsVisible(open || std::fabs(f.page - m_page.value) < 1.0f);
                if(!f.visual.IsVisible() || (open && fo>0.99f)) continue;
                f.visual.Offset({std::round(drawX), std::round(f.y), 0});
                f.hover.IsVisible(static_cast<int>(i) == m_folderHover && !open);
                float gx = (Px(kFolderCellW) - Px(kFolder)) / 2, gy = Px(kFolderTop);
                float sx = (drawX + gx - m_size.x / 2) * shrink + m_size.x / 2;
                float sy = (f.y + gy - m_size.y / 2) * shrink + m_size.y / 2;
                f.lens->Visual().IsVisible(m_glassEnabled);
                f.rim.IsVisible(!m_glassEnabled);
                if (m_glassEnabled) {
                    f.lens->SetTone(m_appearance.lo, m_appearance.hi, m_appearance.shadow, m_appearance.depth);
                    f.lens->Layout(gx, gy, Px(f.width), Px(f.height), {m_rect.left, m_rect.top},
                        contentScale * shrink, m_rect.left + contentOffset.x + sx * contentScale,
                        m_rect.top + contentOffset.y + sy * contentScale);
                }
                // The open folder's own tile gives way to the panel.
                f.visual.Opacity(open && static_cast<int>(i) == m_openFolder ? 1 - fo : 1.0f);
            }
            float dim = 1 - 0.92f * fo;
            m_folderLayer.Opacity(dim);
            m_folderLayer.CenterPoint({m_size.x / 2, m_size.y / 2, 0});
            m_folderLayer.Scale({shrink, shrink, 1});
        }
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
            m_panelLens->SetTone(m_appearance.lo, m_appearance.hi, m_appearance.shadow, m_appearance.depth);
            m_panelLens->Layout(r.left, localTop, pw, ph, {m_rect.left, m_rect.top}, contentScale * scale,
                m_rect.left + contentOffset.x + sx * contentScale, m_rect.top + contentOffset.y + sy * contentScale);
        }
        m_gridHost.Opacity(std::clamp(fo * 1.4f, 0.0f, 1.0f));
        auto ts = m_panelTitle.Size();
        m_panelTitle.Offset({std::round((m_size.x - ts.x) / 2), std::round(r.top - ts.y - Px(18) + Px(16) * (1 - fo)), 0});
        m_panelTitle.Opacity(fo);
    }

    void EnsureCellContent(Cell& cell) {
        auto const& c = m_gpu.Compositor();
        if (!cell.labelMade) {
            auto label = m_gpu.MakeLabel(cell.item.name, Px(kLabelSize), Px(kCellW - 12), D2D1::ColorF(1, 1, 1, 0.95f));
            if (label.surface) {
                cell.label.Brush(c.CreateSurfaceBrush(label.surface));
                cell.label.Size({label.width, label.height});
                cell.label.Offset({Px(6), Px(12 + kIcon + 6), 0});
            }
            cell.labelMade = true;
        }
        if (!cell.iconRequested) {
            cell.iconRequested = true;
            RequestIcon(&cell);
        }
    }

    Cell MakeCell(CatalogItem item) {
        auto const& c = m_gpu.Compositor();
        Cell cell;
        cell.item = std::move(item);
        cell.visual = c.CreateContainerVisual();
        cell.visual.Size({Px(kCellW), Px(kCellH)});
        cell.visual.IsVisible(false);
        cell.hover = c.CreateSpriteVisual();
        cell.hover.Brush(m_selectionBrush);
        auto hoverShape = c.CreateRoundedRectangleGeometry();
        constexpr float highlightWidth = 116, highlightHeight = 122;
        hoverShape.Size({Px(highlightWidth), Px(highlightHeight)});
        hoverShape.CornerRadius({Px(16), Px(16)});
        cell.hover.Clip(c.CreateGeometricClip(hoverShape));
        cell.hover.Size({Px(highlightWidth), Px(highlightHeight)});
        cell.hover.Offset({Px((kCellW - highlightWidth) / 2), Px(2), 0});
        cell.hover.Opacity(0);
        cell.visual.Children().InsertAtTop(cell.hover);
        cell.icon = c.CreateSpriteVisual();
        cell.icon.Size({Px(kIcon), Px(kIcon)});
        cell.icon.Offset({(Px(kCellW) - Px(kIcon)) / 2, Px(10), 0});
        cell.visual.Children().InsertAtTop(cell.icon);
        cell.label = c.CreateSpriteVisual();
        cell.visual.Children().InsertAtTop(cell.label);
        m_grid.Children().InsertAtTop(cell.visual);
        return cell;
    }

    // ---- background loading -------------------------------------------------
    struct IconJob {
        Cell* cell;
        std::wstring source;
        unsigned revision;
    };
    struct IconResult {
        unsigned revision;
        HBITMAP bitmap;
        ~IconResult() { if (bitmap) DeleteObject(bitmap); }
    };
    using Catalog = std::pair<std::vector<CatalogItem>, std::vector<CatalogItem>>;

    void StartWorker() {
        HWND hwnd = m_hwnd;
        m_worker = std::thread([this, hwnd] {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            auto* catalog = new Catalog(LoadInstalledApps(), LoadDesktopItems());
            AppSync::Get().Merge(catalog->second, catalog->first);
            RememberApps(catalog->first);
            SortByName(catalog->first);
            SortByName(catalog->second);
            if (!PostMessageW(hwnd, kCatalogMessage, 0, reinterpret_cast<LPARAM>(catalog))) delete catalog;
            m_lastScan = GetTickCount64();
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
    void ProcessIconJobs(HWND hwnd) {
            while (true) {
                IconJob job;
                {
                    std::unique_lock lock(m_mutex);
                    m_wake.wait(lock, [&] { return m_stop || !m_jobs.empty(); });
                    if (m_stop) break;
                    job = std::move(m_jobs.front());
                    m_jobs.pop_front();
                }
                auto result = std::make_unique<IconResult>();
                result->revision = job.revision;
                result->bitmap = LoadLauncherIcon(job.source, kIconSource);
                if (PostMessageW(hwnd, kIconMessage, reinterpret_cast<WPARAM>(job.cell),
                    reinterpret_cast<LPARAM>(result.get()))) result.release();
            }
    }

    void RequestIcon(Cell* cell) {
        {
            std::lock_guard lock(m_mutex);
            auto where = m_jobs.end();
            if (IsCurrentPageCell(cell)) {
                where = std::find_if(m_jobs.begin(), m_jobs.end(), [&](IconJob const& job) {
                    return !IsCurrentPageCell(job.cell);
                });
            }
            m_jobs.insert(where, {cell, cell->item.iconSource, cell->iconRevision});
        }
        m_wake.notify_one();
    }

    void OnCatalog(Catalog* catalog) {
        std::vector<CatalogItem>* lists[2] = {&catalog->first, &catalog->second};
        for (int tab = 0; tab < 2; tab++) {
            for (auto& item : *lists[tab]) m_cells[tab].push_back(MakeCell(std::move(item)));
        }
        m_catalogReady = true;
        m_desktopWatch = std::make_unique<DesktopWatch>(
            DesktopFolders(), [this, hwnd = m_hwnd] {
                auto* items = new std::vector<CatalogItem>(LoadDesktopItems());
                AppSync::Get().Merge(*items, KnownApps());
                SortByName(*items);
                if (!PostMessageW(hwnd, kDesktopMessage, 0, reinterpret_cast<LPARAM>(items))) delete items;
            });
        // Apps follow the installed software: the Start menu's folders (an installer adds its shortcut there) are watched;
        // Store apps leave no file there, so opening Apps also rescans when the last scan is old.
        m_appsWatch = std::make_unique<DesktopWatch>(StartMenuFolders(), [this] { Rescan(); }, true, false);
        Log(L"Apps: %u apps, %u desktop items", static_cast<unsigned>(m_cells[0].size()), static_cast<unsigned>(m_cells[1].size()));
        ApplyFilter();
        // Warm the current page, not hundreds of hidden apps on both tabs.
        // Other pages request their icons through EnsureCellContent on entry.
        for (auto const& placed : m_placed) if (placed.page == CurrentPage()) {
            auto& cell = m_cells[m_tab][placed.cell];
            if (!cell.iconRequested) { cell.iconRequested = true; RequestIcon(&cell); }
        }
        Wake();
    }

    void ApplyIcon(Cell& cell) {
        if (!cell.rawIcon) return;
        auto const& c = m_gpu.Compositor();
        bool frame = m_iconPlates && cell.framedIcon;
        auto brush = frame ? cell.framedIcon : cell.rawIcon;
        cell.plated = cell.nativeTile || frame;
        cell.icon.Brush(brush);
        if (cell.nativeTile && !frame) {
            auto shape = c.CreateRoundedRectangleGeometry();
            shape.Size({Px(kIcon), Px(kIcon)});
            shape.CornerRadius({Px(kIcon) * kSquircle, Px(kIcon) * kSquircle});
            cell.icon.Clip(c.CreateGeometricClip(shape));
        } else cell.icon.Clip(nullptr);
        auto shadow = c.CreateDropShadow();
        shadow.BlurRadius(Px(9));
        shadow.Offset({0, Px(3), 0});
        shadow.Color(Argb(0x38000000));
        shadow.Mask(brush);
        cell.icon.Shadow(shadow);
    }

    void SetIconPlates(bool show) {
        if (!WritePrivateProfileStringW(L"apps", L"icon_frames", show ? L"1" : L"0", SettingsPath().c_str())) {
            MessageBoxW(m_hwnd, LauncherText().saveFailed, L"YDesk", MB_OK | MB_ICONERROR);
            return;
        }
        m_iconPlates = show;
        for (auto& tab : m_cells) for (auto& cell : tab) if (cell.present) ApplyIcon(cell);
        if (FolderMode()) RefreshFolderPreviews();
        Wake();
    }

    void OnIcon(Cell* cell, std::unique_ptr<IconResult> result) {
        if (!result || !result->bitmap || !cell->present || cell->iconRevision != result->revision) return;
        HBITMAP bitmap = result->bitmap;
        auto const& c = m_gpu.Compositor();
        auto makeBrush = [&](bool framed) {
            auto surface = m_gpu.SurfaceFromBitmap(bitmap, static_cast<int>(std::ceil(Px(kIcon))), framed,
                framed && IsPaleGlyph(bitmap), 0.68f);
            auto brush = c.CreateSurfaceBrush(surface);
            brush.Stretch(wuc::CompositionStretch::Uniform);
            return brush;
        };
        cell->nativeTile = IsPlatedIcon(bitmap);
        cell->rawIcon = makeBrush(false);
        bool app = cell->item.launch.starts_with(L"shell:AppsFolder\\") || cell->item.group == kShortcuts;
        cell->framedIcon = app && !IsTileIcon(bitmap)
            ? makeBrush(true) : nullptr;
        ApplyIcon(*cell);
        if (FolderMode()) RefreshFolderPreviews(cell);
    }

    void ResetIcon(Cell& cell) {
        ++cell.iconRevision;
        cell.iconRequested = false;
        cell.plated = cell.nativeTile = false;
        cell.rawIcon = cell.framedIcon = nullptr;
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
                auto* scan = new Catalog(LoadInstalledApps(), LoadDesktopItems());
                int fresh = AppSync::Get().Merge(scan->second, scan->first);
                if (fresh) Log(L"Apps: %d new app(s) found; they are on the Desktop", fresh);
                RememberApps(scan->first);
                SortByName(scan->first);
                SortByName(scan->second);
                m_lastScan = GetTickCount64();
                if (!PostMessageW(hwnd, kAppsMessage, 0, reinterpret_cast<LPARAM>(scan))) delete scan;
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
            if (found == existing.end()) { cells.push_back(MakeCell(std::move(item))); changed = true; continue; }
            size_t i = found->second;
            seen[i] = true;
            auto& cell = cells[i];
            changed |= RefreshCell(cell, item);
        }
        for (size_t i = 0; i < seen.size(); ++i) if (!seen[i] && cells[i].present) {  // uninstalled
            cells[i].present = false; cells[i].visual.IsVisible(false);
            ResetIcon(cells[i]);
            cells[i].label.Brush(nullptr); cells[i].labelMade = false; changed = true;
        }
        if (changed) Log(L"Apps: catalog now %u apps", static_cast<unsigned>(cells.size()));
        if (changed && m_tab == 0) {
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
        auto items = std::move(m_pendingDesktop);
        auto& cells = m_cells[1];
        std::map<std::wstring, size_t> existing;
        for (size_t i = 0; i < cells.size(); ++i) existing[Lower(cells[i].item.launch)] = i;
        std::vector<bool> seen(cells.size());
        bool changed = false;
        for (auto& item : *items) {
            auto found = existing.find(Lower(item.launch));
            if (found == existing.end()) { cells.push_back(MakeCell(std::move(item))); changed = true; continue; }
            size_t i = found->second;
            seen[i] = true;
            auto& cell = cells[i];
            changed |= RefreshCell(cell, item);
        }
        for (size_t i = 0; i < seen.size(); ++i) if (!seen[i] && cells[i].present) {
            cells[i].present = false; cells[i].visual.IsVisible(false);
            ResetIcon(cells[i]);
            cells[i].label.Brush(nullptr); cells[i].labelMade = false; changed = true;
        }
        if (changed && m_tab == 1) {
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

    void SwitchTab(int tab) {
        if (tab == m_tab) return;
        ResetGesture();
        if (GetCapture() == m_hwnd) ReleaseCapture();
        m_selectedCells.clear();
        if (m_renameFolder >= 0) { m_renameFolder = -1; m_query.clear(); }
        m_tab = tab;
        m_openFolder = -1;
        m_folderOpen = {};
        m_folderHover = -1;
        RenderTabs();
        ApplyFilter();
    }

    void Launch(int n) {
        if (m_editing) return;
        if (n < 0 || n >= static_cast<int>(m_placed.size())) return;
        OpenCatalogItem(m_cells[m_tab][m_placed[n].cell].item);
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
            MenuItem::Command(text.iconPlates, 5, m_iconPlates)
        };
        m_contextMenu = true;
        m_menu->ShowAbove(std::move(menu), anchor, [this](int command) {
            if (command == 5) SetIconPlates(!m_iconPlates);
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

    void DropEditedItem(int cell, int folder, float x, float y, int mergeCell = -1) {
        int page = CurrentPage();
        int newCollection = -1;
        int targetFolder = m_openFolder < 0 ? FolderAt(x,y) : -1;
        int target = CellAt(x,y);
        if (folder >= 0) {
            if (targetFolder < 0 || targetFolder == folder) return;
            int sourceId = m_folders[folder].group, targetId = m_folders[targetFolder].group;
            auto& list = m_layout.folders;
            auto source = std::find_if(list.begin(),list.end(),[&](auto const& f){return f.tab==m_tab && f.id==sourceId;});
            auto to = std::find_if(list.begin(),list.end(),[&](auto const& f){return f.tab==m_tab && f.id==targetId;});
            if (source == list.end() || to == list.end()) return;
            if (source < to) std::rotate(source, source+1, to+1);
            else std::rotate(to, source, source+1);
        } else if (cell >= 0) {
            auto& cells = m_cells[m_tab];
            auto selection = SelectedFor(static_cast<size_t>(cell));
            auto selected = [&](size_t i) { return std::find(selection.begin(), selection.end(), i) != selection.end(); };
            if (target >= 0 && selected(m_placed[target].cell)) return;
            int group = m_layout.FolderFor(m_tab,cells[cell].item.launch,cells[cell].item.group);
            if (mergeCell >= 0 && target >= 0 && mergeCell == static_cast<int>(m_placed[target].cell) && m_openFolder < 0) {
                group = newCollection = m_layout.Create(m_tab, LauncherText().newFolder);
                selection.insert(selection.begin(), static_cast<size_t>(mergeCell));
            } else if (targetFolder >= 0) group = m_folders[targetFolder].group;
            else if (m_openFolder >= 0 && !InPanel(x,y) && x >= 0 && x < m_size.x && y >= GridTop() && y < GridTop()+GridHeight()) {
                group = -1; m_openFolder = -1; m_folderOpen = {}; page = m_parentPage;
            } else if (x < 0 || x >= m_size.x || y < GridTop() || y >= GridTop()+GridHeight() ||
                       (m_openFolder >= 0 && !InPanel(x,y))) return;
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
    void ContextMenu(POINT at) {
        if (m_renameFolder >= 0) return;
        POINT local = at; ScreenToClient(m_hwnd, &local);
        int placed = CellAt(static_cast<float>(local.x), static_cast<float>(local.y));
        int folder = m_openFolder >= 0 ? m_openFolder : FolderAt(static_cast<float>(local.x), static_cast<float>(local.y));
        int folderId = folder >= 0 ? m_folders[folder].group : -1;
        int cell = placed >= 0 ? static_cast<int>(m_placed[placed].cell) : -1;
        enum { Create = 1, Rename, Dissolve, Out, Earlier, Later, Open, Square, Wide, Tall, Large, Into = 100 };
        std::vector<MenuItem> menu;
        menu.push_back(MenuItem::Command(LauncherText().newFolder, Create));
        std::vector<int> destinations;
        if (cell >= 0) {
            menu.push_back(MenuItem::Command(LauncherText().moveOut, Out));
            menu.push_back(MenuItem::Command(LauncherText().moveEarlier, Earlier));
            menu.push_back(MenuItem::Command(LauncherText().moveLater, Later));
            menu.push_back(MenuItem::Header(LauncherText().moveInto));
            for (auto const& f : m_layout.folders) if (f.tab == m_tab && f.enabled) {
                destinations.push_back(f.id);
                menu.push_back(MenuItem::Command(f.name, Into + static_cast<int>(destinations.size()) - 1));
            }
        } else if (folderId >= 0) {
            if (m_openFolder < 0) menu.push_back(MenuItem::Command(Ui().open, Open));
            menu.push_back(MenuItem::Command(LauncherText().renameFolder, Rename));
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
        m_menu->ShowAbove(std::move(menu), at, [this, cell, folderId, destinations, parentPage](int command) {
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
                else if (command >= Into && static_cast<size_t>(command - Into) < destinations.size())
                    m_layout.Assign(m_tab, item.launch, destinations[command - Into]);
            } else if (command == Earlier || command == Later) m_layout.MoveFolder(m_tab, folderId, command == Earlier ? -1 : 1);
            SaveLayout();
            m_openFolder = -1; m_folderOpen = {};
            ApplyFilter();
            RestoreOverviewPage(parentPage, rename >= 0 ? rename : folderId);
            if (rename >= 0) RenameFolder(rename);
        }, false);
        m_menu->OnClosed([this] { m_contextMenu = false; });
    }

    void OnChar(wchar_t ch) {
        if (m_editing && m_renameFolder < 0) return;
        if (ch == 0x08) {
            if (!m_query.empty()) m_query.pop_back();
        } else if (ch >= 0x20 && ch != 0x7F) {
            m_query.push_back(ch);
        } else {
            return;
        }
        ApplyFilter();
    }

    void Paste() {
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
        m_editDrag = {};
        m_swipe = {};
        if (m_dragPreview) m_dragPreview.IsVisible(false);
    }

    void CancelGesture() {
        int restorePage = m_swipe.active ? static_cast<int>(std::lround(m_swipe.page)) : -1;
        ResetGesture();
        if (restorePage >= 0) FlipTo(restorePage);
        if (GetCapture() == m_hwnd) ReleaseCapture();
    }

    void BeginEditPress(float x, float y, bool fromHold, bool extend = false) {
        int placed = CellAt(x, y);
        int folder = m_openFolder < 0 ? FolderAt(x, y) : -1;
        m_editDrag = {true, false, placed >= 0 ? static_cast<int>(m_placed[placed].cell) : -1, folder, x, y};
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
            (m_openFolder < 0 || InPanel(x, y))) {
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
            float iconCenter = GridTop() + placed.y + Px(12 + kIcon / 2);
            if (!m_selectedCells.contains(placed.cell) &&
                std::hypot(x - center, y - iconCenter) < Px(20)) target = static_cast<int>(placed.cell);
        }
        if (m_editDrag.mergeCell != target) {
            m_editDrag.mergeCell = target;
            m_editDrag.mergeSince = GetTickCount64();
        }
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
                    if (FolderMode()) for (size_t i = 0; i < m_folderCount; ++i) {
                        if (m_openFolder<0 && m_folders[i].visual.IsVisible() && m_folders[i].visual.Opacity() > 0.01f) m_folders[i].lens->Redraw();
                    }
                    if (m_panelLens->Visual().IsVisible()) m_panelLens->Redraw();
                }
                return 0;
            }
            case kCatalogMessage: {
                std::unique_ptr<Catalog> catalog(reinterpret_cast<Catalog*>(lp));
                OnCatalog(catalog.get());
                return 0;
            }
            case kDesktopMessage:
                m_pendingDesktop.reset(reinterpret_cast<std::vector<CatalogItem>*>(lp));
                ReconcileDesktop();
                return 0;
            case kAppsMessage: {
                std::unique_ptr<Catalog> scan(reinterpret_cast<Catalog*>(lp));
                m_pendingApps = std::make_unique<std::vector<CatalogItem>>(std::move(scan->first));
                m_pendingDesktop = std::make_unique<std::vector<CatalogItem>>(std::move(scan->second));
                ReconcileApps();
                ReconcileDesktop();
                return 0;
            }
            case kIconMessage:
                OnIcon(reinterpret_cast<Cell*>(wp), std::unique_ptr<IconResult>(reinterpret_cast<IconResult*>(lp)));
                return 0;
            case WM_ACTIVATE:
                if (LOWORD(wp) == WA_INACTIVE) {
                    if (!m_focusing && !m_contextMenu) SetTimer(m_hwnd, kFocusTimer, 50, nullptr);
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
                if (m_editDrag.down && (wp & MK_LBUTTON)) {
                    if (m_editDrag.extend) return 0;
                    if (m_editDrag.cell < 0 && m_editDrag.folder < 0) return 0;
                    if (std::hypot(x-m_editDrag.x,y-m_editDrag.y)>Px(8)) m_editDrag.active=true;
                    if (m_editDrag.active) {
                        TrackPageEdge(x,y);
                        if (!m_dragPreview) { m_dragPreview=m_gpu.Compositor().CreateSpriteVisual(); m_content.Children().InsertAtTop(m_dragPreview); }
                        if (m_editDrag.cell>=0) {
                            auto& cell=m_cells[m_tab][m_editDrag.cell]; EnsureCellContent(cell);
                            m_dragPreview.Brush(cell.icon.Brush());
                        } else m_dragPreview.Brush(m_folderHoverBrush);
                        m_dragPreview.Size({Px(kIcon),Px(kIcon)});
                        m_dragPreview.Offset({x-Px(kIcon/2),y-Px(kIcon/2),0});
                        m_dragPreview.Opacity(0.85f); m_dragPreview.IsVisible(true);
                        m_hoverIndex=CellAt(x,y); m_folderHover=m_openFolder<0?FolderAt(x,y):-1;
                        TrackCollectionTarget(x, y);
                        Wake();
                    }
                    return 0;
                }
                if (m_swipe.down && (wp & MK_LBUTTON)) {
                    if (std::hypot(x - m_swipe.x, y - m_swipe.y) > Px(8)) {
                        KillTimer(m_hwnd, kHoldTimer);
                        m_swipe.holdArmed = false;
                    }
                    // Dragging sideways moves the pages with the pointer.
                    if (!m_swipe.active && std::fabs(x - m_swipe.x) > Px(8)) m_swipe.active = true;
                    if (m_swipe.active) {
                        m_page.value = std::clamp(m_swipe.page - (x - m_swipe.x) / m_size.x, -0.15f, m_pageCount - 0.85f);
                        m_page.target = m_page.value;
                        m_hoverIndex = -1;
                        Wake();
                        return 0;
                    }
                }
                int n = CellAt(x, y);
                if (n != m_hoverIndex) {
                    m_hoverIndex = n;
                    Wake();
                }
                int folder = FolderMode() && m_openFolder < 0 ? FolderAt(x, y) : -1;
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
                if (m_editing && inGrid && (CellAt(x,y) >= 0 || (m_openFolder < 0 && FolderAt(x,y) >= 0))) {
                    BeginEditPress(x, y, false, (wp & MK_SHIFT) != 0);
                    return 0;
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
                if(m_editDrag.down) {
                    auto drag=m_editDrag;
                    ResetGesture();
                    if(GetCapture()==m_hwnd) ReleaseCapture();
                    if (drag.extend) {
                        int placed = CellAt(x, y);
                        if (placed >= 0 && m_placed[placed].cell == static_cast<size_t>(drag.cell)) {
                            if (!m_selectedCells.erase(drag.cell)) m_selectedCells.insert(drag.cell);
                            Wake();
                        }
                    } else if(drag.active) DropEditedItem(drag.cell,drag.folder,x,y,
                        GetTickCount64() - drag.mergeSince >= 580 ? drag.mergeCell : -1);
                    else if (!drag.fromHold && drag.folder >= 0 && FolderAt(x,y) == drag.folder) OpenFolder(drag.folder);
                    return 0;
                }
                if (!m_swipe.down) return 0; // ignore the opening click's unmatched mouse-up
                bool swiped = m_swipe.active;
                float moved = (x - m_swipe.x) / m_size.x;
                m_swipe = {};
                if (GetCapture() == m_hwnd) ReleaseCapture();
                if (swiped) {
                    // A short flick turns the page too.
                    int from = static_cast<int>(std::lround(m_page.value + moved));
                    FlipTo(moved < -0.08f ? from + 1 : moved > 0.08f ? from - 1 : static_cast<int>(std::lround(m_page.value)));
                    return 0;
                }
                if (InEditButton(x,y)) { SetEditing(false); return 0; }
                if (m_editing && Contains(ToolbarBounds().sort, x, y)) {
                    ShowSortMenu();
                    return 0;
                }
                int tab = TabAt(x, y);
                if (tab >= 0) {
                    SwitchTab(tab);
                    return 0;
                }
                if (InSearch(x, y)) return 0;
                int dot = DotAt(x, y);
                if (dot >= 0) {
                    FlipTo(dot);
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
                } else if (wp == VK_NEXT || wp == VK_RIGHT || wp == VK_DOWN) {
                    FlipTo(CurrentPage() + 1);
                } else if (wp == VK_PRIOR || wp == VK_LEFT || wp == VK_UP) {
                    FlipTo(CurrentPage() - 1);
                }
                return 0;
            case WM_CHAR: OnChar(static_cast<wchar_t>(wp)); return 0;
            case WM_IME_STARTCOMPOSITION: PlaceComposition(); break;
            case WM_TIMER:
                if (wp == kHoldTimer) {
                    KillTimer(m_hwnd, kHoldTimer);
                    if (m_shown && m_swipe.holdArmed && !m_swipe.active && GetCapture() == m_hwnd) {
                        float x = m_swipe.x, y = m_swipe.y;
                        SetEditing(true);
                        BeginEditPress(x, y, true);
                    }
                    return 0;
                }
                if (wp == kDragPageTimer) {
                    if (m_editDrag.active && m_editDrag.pageDirection) {
                        int page = CurrentPage() + m_editDrag.pageDirection;
                        if (page >= 0 && page < m_pageCount) {
                            m_editDrag.mergeCell = -1;
                            FlipTo(page);
                        }
                        else { KillTimer(m_hwnd, kDragPageTimer); m_editDrag.pageDirection = 0; }
                    }
                    return 0;
                }
                if (wp == kDesktopTimer) { KillTimer(m_hwnd,kDesktopTimer); ReconcileApps(); ReconcileDesktop(); }
                if (wp == kFocusTimer && m_shown && m_glassEnabled && CurrentGlassMode() != m_appearanceMode) {
                    ApplyAppearance();
                    LayoutFolders(GridTop(), GridHeight());
                    for (size_t i = 0; i < m_folderCount; ++i)
                        if (m_folders[i].lens->Visual().IsVisible()) m_folders[i].lens->Redraw();
                    if (m_panelLens->Visual().IsVisible()) m_panelLens->Redraw();
                }
                if (wp == kHideTimer) {
                    if (!m_shown) FinishHiding();
                    KillTimer(m_hwnd, kHideTimer);
                }
                if (wp == kMaterialTimer) {
                    KillTimer(m_hwnd, kMaterialTimer);
                    if (m_shown) PostMessageW(m_hwnd, kMaterialMessage, 0, 0);
                }
#ifndef YDESK_PREVIEW
                if (wp == kFocusTimer) CheckFocus();
#endif
                if (wp == kCaretTimer) {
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
    std::unique_ptr<LauncherLens> m_panelLens;
    std::shared_ptr<MaterialTarget> m_frameTarget;
    bool m_glassEnabled = true;
    bool m_placing = false;
    Backdrop m_openBackdrop{};
    SceneBackdrop m_backdropProbe;
    GlassLook m_appearance{};
    GlassMode m_appearanceMode = GlassMode::Automatic;
    bool m_hadFocus = false, m_focusing = false, m_contextMenu = false;
    ULONGLONG m_shownAt = 0;
    LauncherLayout m_layout;
    std::unique_ptr<GlassMenu> m_menu;
    int m_renameFolder = -1;
    bool m_editing = false;
    bool m_coverVisible = false;
    std::set<size_t> m_selectedCells;
    bool m_iconPlates = GetPrivateProfileIntW(L"apps", L"icon_frames", DockUnifyIcons() ? 1 : 0, SettingsPath().c_str()) != 0;
    struct {
        bool down = false, active = false;
        int cell = -1, folder = -1;
        float x = 0, y = 0;
        bool fromHold = false, extend = false;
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
    std::vector<wuc::CompositionSurfaceBrush> m_titleBrushes[2];
    std::vector<winrt::Windows::Foundation::Numerics::float2> m_titleSizes[2];
    std::vector<wuc::SpriteVisual> m_headerVisuals, m_dots;
    std::vector<Placed> m_placed;
    std::vector<Header> m_headers;
    int m_pageCount = 1;
    int m_parentPage = 0, m_parentFolder = -1;
    struct { bool down = false, active = false; float x = 0, page = 0, y = 0; bool holdArmed = false; } m_swipe;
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
    bool m_catalogReady = false;
    Spring m_open{}, m_page{};
    std::chrono::steady_clock::time_point m_last{};
    std::chrono::steady_clock::time_point m_lastMaterial{};
    std::thread m_worker, m_iconWorker;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<IconJob> m_jobs;
    bool m_stop = false;
};

}  // namespace ydesk
