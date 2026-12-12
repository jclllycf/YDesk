// YDesk's own Start: one liquid-glass panel above the dock, in place of
// Windows Start (which hands typing off to Windows Search, a separate window).
// A search box at the top that filters in place as you type (IME included);
// pinned apps; the apps in category folders that open, inside the panel, into
// a frosted pane; the user's picture and name; power. Icons grow under the
// pointer as the dock's do, the neighbours a little. Opens from the Windows
// key and the dock's Windows tile; closes on Esc, a click elsewhere, another
// window coming forward, or after launching. Windows Start is untouched: with
// [start] own=0 in YDesk's settings (or YDesk not running) it is back.
#pragma once

#include "adaptive_material.h"
#include "app_sync.h"
#include "apps_catalog.h"
#include "behind_windows.h"
#include "effects.h"
#include "glass.h"
#include "glass_menu.h"
#include "glass_opening.h"
#include "launchpad_material.h"
#include "liquid_glass.h"
#include "log.h"
#include "motion.h"
#include "session.h"
#include "strings.h"
#include "text_frost.h"

#include <imm.h>
#include <sddl.h>
#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <security.h>
#include <windowsx.h>

#include <condition_variable>
#include <deque>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace ydesk {

class StartPanel {
public:
    static constexpr wchar_t kClassName[] = L"YDeskStart";

    StartPanel(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance,
             std::shared_future<MenuCatalog> initial = InitialMenuCatalog()) : m_gpu(gpu), m_wallpaper(&wallpaper) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &StartPanel::StaticProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClassName, L"YDesk Start", WS_POPUP, 0, 0, 1, 1,
                                 nullptr, nullptr, instance, this);
        DWORD corner = 1;  // DWMWCP_DONOTROUND: the glass draws its own shape
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        m_scale = GetDpiForWindow(m_hwnd) / 96.0f;
        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)));
        m_root = c.CreateContainerVisual();
        m_root.Opacity(0);
        m_target.Root(m_root);
        // The Apps folders' glass: the lens, its faint grey-black veil (deeper
        // over light things behind), and the bright top rim.
        m_behind = std::make_unique<BehindWindows>(gpu, false, true);
        m_glass = std::make_unique<LiquidGlass>(gpu, wallpaper, m_behind.get(), PanelStyle(kRadius), m_scale);
        if (!m_glass->LiveShape()) {
            // The classic glass opens as it always did: critically damped (300 / 520), no jelly.
            ElasticTuning classic;
            classic.openOmega = std::sqrt(300.0f);
            classic.openZeta = 1;
            classic.closeOmega = std::sqrt(520.0f);
            classic.closeZeta = 1;
            m_motion = ElasticMotion(classic);
        }
        m_root.Children().InsertAtTop(m_glass->Visual());
        m_veil = c.CreateSpriteVisual();
        m_veilShape = c.CreateRoundedRectangleGeometry();
        m_veil.Clip(c.CreateGeometricClip(m_veilShape));
        m_root.Children().InsertAtTop(m_veil);
        if (!m_glass->OwnsRim()) {  // (the glass field draws its own edge: no second rim over it)
            m_rim.Make(c, Px(1.2f));
            m_root.Children().InsertAtTop(m_rim.visual);
        }
        m_content = c.CreateContainerVisual();
        m_root.Children().InsertAtTop(m_content);
        // The glass is clear; it frosts only under the words.
        m_textFrost = std::make_unique<TextFrost>(gpu, m_scale);
        BuildSearch();
        // Everything between the search box and the footer scrolls as one:
        // Pinned, All and its folders (or the search results).
        m_scrollHost = c.CreateContainerVisual();
        m_scrollClip = c.CreateInsetClip();
        m_scrollHost.Clip(m_scrollClip);
        m_content.Children().InsertAtTop(m_scrollHost);
        m_scrollLayer = c.CreateContainerVisual();
        m_scrollHost.Children().InsertAtTop(m_scrollLayer);
        m_pinnedTitle = Text(L"Pinned", 14, 0.95f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        m_allTitle = Text(L"All", 14, 0.95f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        m_resultsTitle = Text(L"Apps", 14, 0.95f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        for (auto const& v : {m_pinnedTitle, m_allTitle, m_resultsTitle}) m_scrollLayer.Children().InsertAtTop(v);
        m_pinnedLayer = c.CreateContainerVisual();
        m_scrollLayer.Children().InsertAtTop(m_pinnedLayer);
        m_empty = Text(Ui().noMatches, 13.5f, 0.65f);
        m_content.Children().InsertAtTop(m_empty);
        BuildFooter();
        BuildFolderPane();
        m_menu = std::make_unique<GlassMenu>(gpu, wallpaper, instance, Material::Folder);
        wallpaper.Listen([this] { Queue(); });
        m_behind->onChange = [this] { Queue(); };
        StartWorker(std::move(initial));
    }

    ~StartPanel() {
        OutsideClick::Stop(m_hwnd);
        {
            std::lock_guard lock(m_mutex);
            m_stop = true;
        }
        m_wake.notify_all();
        if (m_worker.joinable()) m_worker.join();
        if (m_rescan.joinable()) m_rescan.join();
        MSG pending{};
        while (PeekMessageW(&pending, m_hwnd, kCatalogMessage, kCatalogMessage, PM_REMOVE))
            delete reinterpret_cast<Catalog*>(pending.lParam);
        while (PeekMessageW(&pending, m_hwnd, kIconMessage, kSmallIconMessage, PM_REMOVE))
            DeleteObject(reinterpret_cast<HBITMAP>(pending.lParam));
        while (PeekMessageW(&pending, m_hwnd, kAvatarMessage, kAvatarMessage, PM_REMOVE))
            DeleteObject(reinterpret_cast<HBITMAP>(pending.lParam));
        while (PeekMessageW(&pending, m_hwnd, kRescanMessage, kRescanMessage, PM_REMOVE))
            delete reinterpret_cast<Catalog*>(pending.lParam);
        DestroyWindow(m_hwnd);
    }

    HWND Hwnd() const { return m_hwnd; }
    bool Visible() const { return m_shown; }
    bool Animating() const { return m_animating; }
    std::function<void(bool)> onVisibility;
    std::function<bool(POINT)> keepDockStartClick;

    void Toggle(bool fromWindowsKey = false) {
        // The native handoff may be followed by the original Win key's event.
        // A subsequent Dock click is always a separate toggle.
        auto handoff = std::exchange(m_nativeHandoffUntil, 0);
        if (fromWindowsKey && m_shown && GetTickCount64() < handoff) return;
        if (m_shown) Hide(L"line 117");
        else Show();
    }

    // In front, whatever else just opened (Windows' own Start): shown, or
    // already shown and given the keyboard again.
    void ShowOrFocus(bool replacingNative = false) {
        if (replacingNative) m_nativeHandoffUntil = GetTickCount64() + 600;
        if (!m_shown) {
            Show();
            return;
        }
        m_shownAt = GetTickCount64();
        TakeFocus();
    }

    // Start also learns of apps installed since it started (a scan on a worker thread, at most once a minute).
    void Rescan(bool force = false) {
        if (!m_initialScanFailed && (!m_catalogReady || (!force && GetTickCount64() - m_lastScan < 60000))) return;
        if (m_rescanning.exchange(true)) return;
        if (m_rescan.joinable()) m_rescan.join();
        HWND hwnd = m_hwnd;
        m_rescan = std::thread([this, hwnd] {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            try {
                auto scan = std::make_unique<Catalog>(LoadInstalledApps(), LoadDesktopItems());
                AppSync::Get().Merge(scan->second, scan->first);
                SortByName(scan->first);
                SortByName(scan->second);
                m_lastScan = GetTickCount64();
                if (PostMessageW(hwnd, kRescanMessage, 0, reinterpret_cast<LPARAM>(scan.get()))) scan.release();
            } catch (...) {}
            winrt::uninit_apartment();
            m_rescanning = false;
        });
    }
    void Show() {
        if (m_shown) return;
        Rescan();
        KillTimer(m_hwnd, kReleaseCaptureTimer);
        m_behind->SetSuspended(false);
        // Reveal the Dock before Place reads its top edge, even over a game.
        if (onVisibility) onVisibility(true);
        m_query.clear();
        m_scroll = {};
        m_openFolder = -1;
        m_folderOpen = {};
        Place();
        // Adaptive material, tinted glass (a large panel full of text): read
        // once as it opens and kept while open. Over dark things it stays near
        // the light 22% shade; over light things it deepens until white text
        // reaches 4.5:1.
        if (IsWindowVisible(m_hwnd)) ShowWindow(m_hwnd, SW_HIDE);
        auto look = SolveGlass(Glass::Tinted, ReadBackdrop(m_panelScreen));
        m_veil.Brush(m_gpu.Compositor().CreateColorBrush(Argb(look.veil)));
        m_glass->SetAdaptive(look.lo, look.hi, look.shadow);
        m_glass->SetDepth(look.depth);
        m_textFrost->SetAmount(Px(look.frost));
        m_halo = look.halo;
        ApplyHalo();
        m_glass->Redraw();
        Rebuild();
        m_previous = GetForegroundWindow();
        if (IsWindowsStart(m_previous)) m_previous = nullptr;  // never hand the keyboard back to Windows Start
        m_shown = true;
        m_shownAt = GetTickCount64();
        KillTimer(m_hwnd, kHideTimer);
        ShowWindow(m_hwnd, SW_SHOW);
        TakeFocus();
        // Windows may still be settling who is in front: try again shortly.
        m_focusTries = 2;
        SetTimer(m_hwnd, kFocusTimer, 60, nullptr);
        OutsideClick::Watch(m_hwnd, kCloseMessage, keepDockStartClick);
        SetTimer(m_hwnd, kCaretTimer, 530, nullptr);
        m_motion.Aim(1);
        Wake();
    }

    void Hide(wchar_t const* why = L"") {
        if (!m_shown) return;
        Log(L"Start: closing (%ls)", why);
        m_shown = false;
        // Keep the last composited frame during the close animation, and keep
        // the captures warm briefly for immediate reopens without copying.
        m_behind->SetSuspended(true);
        if (!SetTimer(m_hwnd, kReleaseCaptureTimer, 1800, nullptr)) m_behind->Clear();
        OutsideClick::Stop(m_hwnd);
        KillTimer(m_hwnd, kCaretTimer);
        HandBack(m_hwnd, m_previous);
        if (onVisibility) onVisibility(false);
        m_motion.Aim(0);
        Wake();
        SetTimer(m_hwnd, kHideTimer, 320, nullptr);  // gone soon, however slow the frames
    }

    void DismissForAppSwitch() { Hide(L"Dock application switch"); FinishHiding(); }

    void Tick() {
        auto now = std::chrono::steady_clock::now();
        float dt = std::clamp(std::chrono::duration<float>(now - m_last).count(), 1.0f / 240.0f, 0.05f);
        m_last = now;
        m_motion.Step(dt);
        m_scroll.Step(dt, 260);
        m_folderOpen.Step(dt, m_folderOpen.target > 0 ? 320.0f : 420.0f);
        bool moving = !m_motion.Settled() || !m_scroll.Settled() || !m_folderOpen.Settled();
        for (auto* cells : {&m_pinnedCells, &m_scrollCells, &m_folderCells}) {
            for (auto* cell : *cells) {
                cell->grow.Step(dt, 420);
                moving |= !cell->grow.Settled();
            }
        }
        for (size_t i = 0; i < m_folderCount; i++) {
            m_folders[i]->grow.Step(dt, 420);
            moving |= !m_folders[i]->grow.Settled();
        }
        if (m_openFolder >= 0 && m_folderOpen.target == 0 && m_folderOpen.value < 0.01f) {
            m_folderOpen.Snap();
            m_openFolder = -1;
        }
        Layout();
        m_animating = moving;
        if (!m_shown && m_motion.OpenClamped() < 0.01f) FinishHiding();
    }

private:
    static constexpr UINT kCatalogMessage = WM_APP + 20, kIconMessage = WM_APP + 21, kSmallIconMessage = WM_APP + 22,
                          kRedrawMessage = WM_APP + 23, kCloseMessage = WM_APP + 24, kAvatarMessage = WM_APP + 25, kRescanMessage = WM_APP + 26;
    static constexpr UINT_PTR kCaretTimer = 1, kHideTimer = 2, kFocusTimer = 3;
    static constexpr UINT_PTR kReleaseCaptureTimer = 4;
    // Layout in dips: Down Aero's Start, 640 x 600.
    static constexpr float kW = 640, kH = 600, kMargin = 30, kRadius = 30, kPad = 26, kSearchY = 22, kSearchH = 40, kCellW = 98, kCellH = 92,
                           kIcon = 44, kLabel = 11.5f, kPinnedTitleY = 82, kTitleY = 6, kListY = 32, kFooterH = 58, kFolder = 112, kFolderCellW = 146,
                           kFolderCellH = 148, kMini = 34, kMiniGap = 10, kFolderRadius = 30, kSquircle = 0.235f;
    static constexpr int kPinnedCols = 6, kPinnedRows = 2, kIconSource = 256;

    struct Cell {
        CatalogItem item;
        wuc::ContainerVisual visual{nullptr};
        wuc::SpriteVisual plate{nullptr}, icon{nullptr}, label{nullptr};
        bool iconRequested = false, labelMade = false, plated = false;
        ULONGLONG iconFailedAt = 0;
        Cell* source = nullptr;  // for a copy: the app it shows
        Spring grow{1, 0, 1};
        float x = 0, y = 0;
        int row = 0, col = 0;
    };
    struct Folder {
        int group = 0;
        std::vector<Cell*> items;
        wuc::ContainerVisual visual{nullptr};
        wuc::SpriteVisual tint{nullptr}, label{nullptr};
        FolderRim rim;
        std::vector<wuc::SpriteVisual> minis;
        Spring grow{1, 0, 1};
        float x = 0, y = 0;
    };
    using Catalog = MenuCatalog;
    struct IconJob {
        Cell* cell;
        std::wstring source;
    };

    float Px(float d) const { return d * m_scale; }

    wuc::SpriteVisual Text(std::wstring const& text, float size, float alpha, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL,
                           wchar_t const* family = L"Segoe UI Variable Display") {
        auto const& c = m_gpu.Compositor();
        auto visual = c.CreateSpriteVisual();
        SetText(visual, text, size, alpha, weight, family);
        return visual;
    }
    void SetText(wuc::SpriteVisual const& visual, std::wstring const& text, float size, float alpha,
                 DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL, wchar_t const* family = L"Segoe UI Variable Display") {
        auto t = m_gpu.MakeText(text, Px(size), D2D1::ColorF(1, 1, 1, alpha), weight, family);
        if (!t.surface) return;
        visual.Brush(m_gpu.Compositor().CreateSurfaceBrush(t.surface));
        visual.Size({t.width, t.height});
        SetTextHalo(visual, m_halo, Px(5));
    }

    // The text's soft halo, after the backdrop has been read, and the frost
    // under the words that sit on the clear glass (the search field and the
    // account button are frosted whole; the open folder is frosted already).
    void ApplyHalo() {
        for (auto const& v : {m_glyph, m_queryText, m_pinnedTitle, m_allTitle, m_resultsTitle, m_empty, m_userName, m_powerGlyph, m_folderTitle})
            SetTextHalo(v, m_halo, Px(5));
        for (auto const& v : {m_pinnedTitle, m_allTitle, m_resultsTitle, m_empty}) m_textFrost->Under(v);
        for (auto const& cell : m_cells) {
            if (!cell->labelMade) continue;
            SetTextHalo(cell->label, m_halo, Px(5));
            FrostLabel(cell.get());
        }
        for (auto const& f : m_folders) {
            SetTextHalo(f->label, m_halo, Px(5));
            m_textFrost->Under(f->label);
        }
    }

    // A tile's name on the clear glass gets its frost, under the hover plate
    // and the icon; inside the open folder (frosted already) it needs none.
    void FrostLabel(Cell* cell) {
        if (cell->visual.Parent() == m_folderLayer) return;
        m_textFrost->Under(cell->label, cell->visual);
    }

    // ---- building ---------------------------------------------------------------
    void BuildSearch() {
        auto const& c = m_gpu.Compositor();
        m_searchShape = c.CreateRoundedRectangleGeometry();
        // A field for words: frosted inside, under its light plate.
        m_searchFrost = c.CreateSpriteVisual();
        m_searchFrost.Brush(m_textFrost->Fill());
        m_searchFrost.Clip(c.CreateGeometricClip(m_searchShape));
        m_content.Children().InsertAtTop(m_searchFrost);
        m_search = c.CreateSpriteVisual();
        m_search.Brush(TopLit(c, 0x2EFFFFFF, 0x14FFFFFF));
        m_search.Clip(c.CreateGeometricClip(m_searchShape));
        m_content.Children().InsertAtTop(m_search);
        m_searchRim.Make(c, Px(1));
        m_content.Children().InsertAtTop(m_searchRim.visual);
        // Segoe Fluent Icons E721: the magnifier.
        m_glyph = Text(L"\xE721", 15, 0.8f, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
        m_content.Children().InsertAtTop(m_glyph);
        m_queryText = c.CreateSpriteVisual();
        m_content.Children().InsertAtTop(m_queryText);
        m_caret = c.CreateSpriteVisual();
        m_caret.Brush(c.CreateColorBrush(Argb(BlackInk() ? 0xE6000000 : 0xE6FFFFFF)));
        m_content.Children().InsertAtTop(m_caret);
    }

    void BuildFooter() {
        auto const& c = m_gpu.Compositor();
        m_userPlateShape = c.CreateRoundedRectangleGeometry();
        m_userFrost = c.CreateSpriteVisual();
        m_userFrost.Brush(m_textFrost->Fill());
        m_userFrost.Clip(c.CreateGeometricClip(m_userPlateShape));
        m_content.Children().InsertAtTop(m_userFrost);
        m_userPlate = c.CreateSpriteVisual();
        m_userPlate.Brush(TopLit(c, 0x29FFFFFF, 0x12FFFFFF));
        m_userPlate.Clip(c.CreateGeometricClip(m_userPlateShape));
        m_content.Children().InsertAtTop(m_userPlate);
        m_avatar = c.CreateSpriteVisual();
        auto circle = c.CreateEllipseGeometry();
        circle.Center({Px(16), Px(16)});
        circle.Radius({Px(16), Px(16)});
        m_avatar.Clip(c.CreateGeometricClip(circle));
        m_avatar.Size({Px(32), Px(32)});
        m_avatar.Brush(c.CreateColorBrush(Argb(0x40FFFFFF)));
        m_content.Children().InsertAtTop(m_avatar);
        m_userName = Text(UserDisplayName(), 13, 0.95f);
        m_content.Children().InsertAtTop(m_userName);
        m_powerPlate = c.CreateSpriteVisual();
        m_powerPlate.Brush(TopLit(c, 0x29FFFFFF, 0x12FFFFFF));
        auto ring = c.CreateEllipseGeometry();
        ring.Center({Px(20), Px(20)});
        ring.Radius({Px(20), Px(20)});
        m_powerPlate.Clip(c.CreateGeometricClip(ring));
        m_powerPlate.Size({Px(40), Px(40)});
        m_content.Children().InsertAtTop(m_powerPlate);
        // Segoe Fluent Icons E7E8: power.
        m_powerGlyph = Text(L"\xE7E8", 15, 0.95f, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
        m_content.Children().InsertAtTop(m_powerGlyph);
    }

    // The open folder: a frosted pane (the panel behind it blurs once it has
    // opened, not while it grows), its name, its apps.
    void BuildFolderPane() {
        auto const& c = m_gpu.Compositor();
        m_folderPane = c.CreateContainerVisual();
        m_folderPane.IsVisible(false);
        m_content.Children().InsertAtTop(m_folderPane);
        m_frost = c.CreateSpriteVisual();
        auto blur = c.CreateEffectFactory(MakeGlassEffect(Px(22), 1.1f)).CreateBrush();
        blur.SetSourceParameter(L"source", c.CreateBackdropBrush());
        m_frost.Brush(blur);
        m_frostShape = c.CreateRoundedRectangleGeometry();
        m_frost.Clip(c.CreateGeometricClip(m_frostShape));
        m_folderPane.Children().InsertAtTop(m_frost);
        m_frostTint = c.CreateSpriteVisual();
        m_frostTint.Brush(c.CreateColorBrush(Argb(0x0FFFFFFF)));
        m_frostTint.Clip(c.CreateGeometricClip(m_frostShape));
        m_folderPane.Children().InsertAtTop(m_frostTint);
        m_frostRim.Make(c, Px(1.2f));
        m_folderPane.Children().InsertAtTop(m_frostRim.visual);
        m_folderTitle = c.CreateSpriteVisual();
        m_folderPane.Children().InsertAtTop(m_folderTitle);
        m_folderLayer = c.CreateContainerVisual();
        m_folderPane.Children().InsertAtTop(m_folderLayer);
    }

    Cell* MakeCell(CatalogItem item) {
        auto cell = std::make_unique<Cell>();
        cell->item = std::move(item);
        auto* raw = cell.get();
        m_cells.push_back(std::move(cell));
        return raw;
    }

    void EnsureCellVisual(Cell* cell) {
        if (cell->visual) return;
        auto const& c = m_gpu.Compositor();
        cell->visual = c.CreateContainerVisual();
        cell->visual.Size({Px(kCellW), Px(kCellH)});
        cell->visual.IsVisible(false);
        cell->plate = c.CreateSpriteVisual();
        cell->plate.Brush(SelectionHighlight(c));
        auto plateShape = c.CreateRoundedRectangleGeometry();
        plateShape.Size({Px(kCellW - 6), Px(kCellH - 4)});
        plateShape.CornerRadius({Px(16), Px(16)});
        cell->plate.Clip(c.CreateGeometricClip(plateShape));
        cell->plate.Size({Px(kCellW - 6), Px(kCellH - 4)});
        cell->plate.Offset({Px(3), Px(2), 0});
        cell->plate.Opacity(0);
        cell->visual.Children().InsertAtTop(cell->plate);
        if (!cell->icon) cell->icon = c.CreateSpriteVisual();
        cell->icon.Size({Px(kIcon), Px(kIcon)});
        cell->icon.Offset({(Px(kCellW) - Px(kIcon)) / 2, Px(10), 0});
        cell->icon.CenterPoint({Px(kIcon) / 2, Px(kIcon), 0});  // grows up from its base, as on the dock
        cell->visual.Children().InsertAtTop(cell->icon);
        cell->label = c.CreateSpriteVisual();
        cell->visual.Children().InsertAtTop(cell->label);
        if (cell->source && cell->source->icon) CopyIcon(cell->source, cell);
    }

    void EnsureCellContent(Cell* cell) {
        if (!cell->labelMade) {
            auto label = m_gpu.MakeLabel(cell->item.name, Px(kLabel), Px(kCellW - 8), D2D1::ColorF(1, 1, 1, 0.95f));
            if (label.surface) {
                cell->label.Brush(m_gpu.Compositor().CreateSurfaceBrush(label.surface));
                SetTextHalo(cell->label, m_halo, Px(5));
                cell->label.Size({label.width, label.height});
                cell->label.Offset({Px(4), Px(10 + kIcon + 6), 0});
                FrostLabel(cell);
            }
            cell->labelMade = true;
        }
        RequestIcon(cell);
    }

    Folder& FolderAt(size_t i) {
        auto const& c = m_gpu.Compositor();
        while (m_folders.size() <= i) {
            auto f = std::make_unique<Folder>();
            f->visual = c.CreateContainerVisual();
            f->visual.Size({Px(kFolderCellW), Px(kFolderCellH)});
            f->visual.CenterPoint({Px(kFolderCellW) / 2, Px(8) + Px(kFolder), 0});
            float gx = (Px(kFolderCellW) - Px(kFolder)) / 2, gy = Px(8);
            f->tint = c.CreateSpriteVisual();
            f->tint.Brush(c.CreateColorBrush(Argb(LauncherMaterial::tileTint)));
            auto shape = c.CreateRoundedRectangleGeometry();
            shape.Size({Px(kFolder), Px(kFolder)});
            shape.CornerRadius({Px(kFolderRadius), Px(kFolderRadius)});
            f->tint.Clip(c.CreateGeometricClip(shape));
            f->tint.Size({Px(kFolder), Px(kFolder)});
            f->tint.Offset({gx, gy, 0});
            f->visual.Children().InsertAtTop(f->tint);
            f->rim.Make(c, Px(1.2f));
            f->rim.Place(gx, gy, Px(kFolder), Px(kFolder), Px(kFolderRadius));
            f->visual.Children().InsertAtTop(f->rim.visual);
            float inner = (Px(kFolder) - 2 * Px(kMini) - Px(kMiniGap)) / 2;
            for (int k = 0; k < 4; k++) {
                auto mini = c.CreateSpriteVisual();
                mini.Size({Px(kMini), Px(kMini)});
                mini.Offset({gx + inner + (k % 2) * (Px(kMini) + Px(kMiniGap)), gy + inner + (k / 2) * (Px(kMini) + Px(kMiniGap)), 0});
                f->visual.Children().InsertAtTop(mini);
                f->minis.push_back(mini);
            }
            f->label = c.CreateSpriteVisual();
            f->visual.Children().InsertAtTop(f->label);
            m_scrollLayer.Children().InsertAtTop(f->visual);
            m_folders.push_back(std::move(f));
        }
        return *m_folders[i];
    }

    // ---- what is shown ----------------------------------------------------------
    bool Searching() const { return !m_query.empty(); }

    // Pinned apps, the folders or the results, laid out (positions only).
    void Rebuild() {
        for (auto const& cell : m_cells) if (cell->visual) cell->visual.IsVisible(false);
        m_pinnedCells.clear();
        m_scrollCells.clear();
        for (auto const& f : m_folders) f->visual.IsVisible(false);
        m_folderCount = 0;
        float left = Px(kPad) + (Px(kW - 2 * kPad) - kPinnedCols * Px(kCellW)) / 2;
        if (!Searching()) {
            // Pinned: tiles of their own (an app can be pinned and in a folder at once).
            for (size_t i = 0; i < m_pins.size(); i++) {
                Cell* cell = CloneOf(m_pins[i], m_pinClones);
                EnsureCellVisual(cell);
                cell->row = static_cast<int>(i) / kPinnedCols;
                cell->col = static_cast<int>(i) % kPinnedCols;
                cell->x = left + cell->col * Px(kCellW);
                cell->y = Px(kListY) + cell->row * Px(kCellH);
                if (cell->visual.Parent() != m_pinnedLayer) {
                    if (auto parent = cell->visual.Parent()) parent.Children().Remove(cell->visual);
                    m_pinnedLayer.Children().InsertAtTop(cell->visual);
                }
                m_pinnedCells.push_back(cell);
            }
            // All: one folder per kind of app.
            std::vector<std::vector<Cell*>> byGroup(kAppGroupCount);
            for (Cell* cell : m_apps) byGroup[cell->item.group].push_back(cell);
            int pinnedRows = static_cast<int>((m_pins.size() + kPinnedCols - 1) / kPinnedCols);
            m_allTitleY = Px(kListY) + pinnedRows * Px(kCellH) + Px(14);
            float foldersTop = m_allTitleY + Px(30);
            int cols = std::max(1, static_cast<int>(Px(kW - 2 * kPad) / Px(kFolderCellW)));
            float fleft = Px(kPad) + (Px(kW - 2 * kPad) - cols * Px(kFolderCellW)) / 2;
            for (int group = 0; group < kAppGroupCount; group++) {
                if (byGroup[group].empty()) continue;
                Folder& f = FolderAt(m_folderCount);
                f.group = group;
                f.items = std::move(byGroup[group]);
                f.x = fleft + (m_folderCount % cols) * Px(kFolderCellW);
                f.y = foldersTop + (m_folderCount / cols) * Px(kFolderCellH);
                auto t = m_gpu.MakeText(Ui().appGroups[group], Px(12.5f), D2D1::ColorF(1, 1, 1, 0.95f), DWRITE_FONT_WEIGHT_NORMAL);
                if (t.surface) {
                    f.label.Brush(m_gpu.Compositor().CreateSurfaceBrush(t.surface));
                    SetTextHalo(f.label, m_halo, Px(5));
                    f.label.Size({t.width, t.height});
                    f.label.Offset({std::round((Px(kFolderCellW) - t.width) / 2), std::round(Px(8) + Px(kFolder) + Px(8)), 0});
                    m_textFrost->Under(f.label);
                }
                f.visual.IsVisible(true);
                m_folderCount++;
            }
            RefreshMinis();
            m_contentHeight = foldersTop + ((m_folderCount + cols - 1) / cols) * Px(kFolderCellH) + Px(8);
        } else {
            // Results: apps, then what is on the desktop, the names that start
            // with the query first.
            std::vector<Cell*> starts, contains;
            for (auto const* list : {&m_apps, &m_desktop}) {
                for (Cell* cell : *list) {
                    if (!NameMatches(cell->item.name, m_query)) continue;
                    bool prefix = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | NORM_IGNOREWIDTH, cell->item.name.c_str(),
                                                  static_cast<int>(std::min(cell->item.name.size(), m_query.size())), m_query.c_str(),
                                                  static_cast<int>(m_query.size()), nullptr, nullptr, 0) == CSTR_EQUAL;
                    (prefix ? starts : contains).push_back(cell);
                }
            }
            starts.insert(starts.end(), contains.begin(), contains.end());
            for (size_t i = 0; i < starts.size() && i < 60; i++) {
                Cell* cell = starts[i];
                EnsureCellVisual(cell);
                cell->row = static_cast<int>(i) / kPinnedCols;
                cell->col = static_cast<int>(i) % kPinnedCols;
                cell->x = left + cell->col * Px(kCellW);
                cell->y = Px(kListY) + cell->row * Px(kCellH);
                if (cell->visual.Parent() != m_scrollLayer) {
                    if (auto parent = cell->visual.Parent()) parent.Children().Remove(cell->visual);
                    m_scrollLayer.Children().InsertAtTop(cell->visual);
                }
                m_scrollCells.push_back(cell);
            }
            m_contentHeight = Px(kListY) + ((m_scrollCells.size() + kPinnedCols - 1) / kPinnedCols) * Px(kCellH) + Px(8);
        }
        m_hover = nullptr;
        m_folderHover = -1;
        m_scroll = {};
        m_empty.Opacity(Searching() && m_scrollCells.empty() && m_catalogReady ? 1.0f : 0.0f);
        UpdateQueryText();
        Wake();
    }

    void RefreshMinis(Cell* changed = nullptr) {
        auto const& c = m_gpu.Compositor();
        for (size_t i = 0; i < m_folderCount; i++) {
            auto& f = *m_folders[i];
            for (size_t k = 0; k < f.minis.size(); k++) {
                Cell* cell = k < f.items.size() ? f.items[k] : nullptr;
                if (changed && changed != cell) continue;
                if (cell) RequestIcon(cell);
                bool has = cell && cell->icon && cell->icon.Brush();
                f.minis[k].IsVisible(has);
                if (!has) continue;
                f.minis[k].Brush(f.items[k]->icon.Brush());
                if (f.items[k]->plated) {
                    auto shape = c.CreateRoundedRectangleGeometry();
                    shape.Size({Px(kMini), Px(kMini)});
                    shape.CornerRadius({Px(kMini) * kSquircle, Px(kMini) * kSquircle});
                    f.minis[k].Clip(c.CreateGeometricClip(shape));
                } else {
                    f.minis[k].Clip(nullptr);
                }
            }
        }
    }

    void UpdateQueryText() {
        bool empty = m_query.empty();
        // While the input method composes, it draws the text itself: no placeholder.
        auto t = m_gpu.MakeText(empty ? std::wstring(m_composing ? L" " : L"Type to search apps and files") : m_query, Px(14), D2D1::ColorF(1, 1, 1, empty ? 0.6f : 0.98f),
                                DWRITE_FONT_WEIGHT_NORMAL);
        if (t.surface) {
            m_queryText.Brush(m_gpu.Compositor().CreateSurfaceBrush(t.surface));
            SetTextHalo(m_queryText, m_halo, Px(5));
            m_queryText.Size({t.width, t.height});
            m_queryWidth = empty ? 0 : t.width;
        }
    }

    // ---- place and draw -----------------------------------------------------------
    // Centred above the dock, on the dock's screen, as Windows Start sits.
    void Place() {
        HWND dock = FindWindowW(L"YDeskDock", nullptr);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(dock ? MonitorFromWindow(dock, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
        RECT const& work = mi.rcWork;
        LONG dockTop = dock ? static_cast<LONG>(reinterpret_cast<INT_PTR>(GetPropW(dock, MAKEINTATOM(0x5944)))) : 0;
        if (dockTop <= work.top || dockTop > mi.rcMonitor.bottom) dockTop = work.bottom - static_cast<LONG>(Px(90));
        LONG w = static_cast<LONG>(Px(kW)), h = static_cast<LONG>(Px(kH)), margin = static_cast<LONG>(Px(kMargin));
        LONG left = (work.left + work.right) / 2 - w / 2;
        LONG top = std::max<LONG>(work.top + static_cast<LONG>(Px(8)), dockTop - static_cast<LONG>(Px(12)) - h);
        m_panelScreen = {left, top, left + w, top + h};
        m_window = {left - margin, top - margin, left + w + margin, top + h + margin};
        int ww = m_window.right - m_window.left, wh = m_window.bottom - m_window.top;
        SetWindowPos(m_hwnd, HWND_TOPMOST, m_window.left, m_window.top, ww, wh, SWP_NOACTIVATE);
        m_root.Size({static_cast<float>(ww), static_cast<float>(wh)});
        float mg = static_cast<float>(margin);
        m_content.Offset({mg, mg, 0});
        m_content.Size({static_cast<float>(w), static_cast<float>(h)});
        m_behind->Update(m_hwnd, {left - 8, top - 8, left + w + 8, top + h + 8});
        m_glass->Layout(mg, mg, static_cast<float>(w), static_cast<float>(h), {m_window.left, m_window.top}, static_cast<float>(ww), 1.0f,
                        static_cast<float>(left), static_cast<float>(top));
        m_veil.Offset({mg, mg, 0});
        m_veil.Size({static_cast<float>(w), static_cast<float>(h)});
        m_veilShape.Size({static_cast<float>(w), static_cast<float>(h)});
        m_veilShape.CornerRadius({Px(kRadius), Px(kRadius)});
        if (m_rim.visual) m_rim.Place(mg, mg, static_cast<float>(w), static_cast<float>(h), Px(kRadius));
        m_root.CenterPoint({mg + w / 2.0f, mg + static_cast<float>(h), 0});
    }

    float ScrollTop() const { return Px(kSearchY + kSearchH + 8); }
    float ScrollBottom() const { return Px(kH - kFooterH - 6); }
    float MaxScroll() const { return std::max(0.0f, m_contentHeight - (ScrollBottom() - ScrollTop())); }

    void Layout() {
        float W = Px(kW), H = Px(kH);
        if (m_glass->LiveShape()) {
            // The glass takes its true shape and place each frame, rising out of
            // the dock with a short jelly (what is behind stays put); the content
            // scales as one about the dock end (words never stretch).
            float mg = Px(kMargin);
            auto f = OpeningShape(D2D1::RectF(mg, mg, mg + W, mg + H), {mg + W / 2, mg + H}, 0.9f, m_motion);
            m_root.Opacity(f.opacity);
            m_content.CenterPoint({W / 2, H, 0});
            m_content.Scale({f.contentScale, f.contentScale, 1});
            m_veil.Offset({f.x, f.y, 0});
            m_veil.Size({f.w, f.h});
            m_veilShape.Size({f.w, f.h});
            float ww = static_cast<float>(m_window.right - m_window.left);
            m_glass->Layout(f.x, f.y, f.w, f.h, {m_window.left, m_window.top}, ww, 1.0f, m_window.left + f.x, m_window.top + f.y);
        } else {
            float open = m_motion.OpenClamped();
            m_root.Opacity(open);
            float s = 0.94f + 0.06f * open;
            m_root.Scale({s, s, 1});
        }
        // Search box.
        float sx = Px(kPad), sw = W - 2 * Px(kPad), sy = Px(kSearchY), sh = Px(kSearchH);
        m_search.Offset({sx, sy, 0});
        m_search.Size({sw, sh});
        m_searchFrost.Offset({sx, sy, 0});
        m_searchFrost.Size({sw, sh});
        m_searchShape.Size({sw, sh});
        m_searchShape.CornerRadius({sh / 2, sh / 2});
        m_searchRim.Place(sx, sy, sw, sh, sh / 2);
        auto gs = m_glyph.Size();
        m_glyph.Offset({std::round(sx + Px(16)), std::round(sy + (sh - gs.y) / 2), 0});
        auto qs = m_queryText.Size();
        float textX = sx + Px(44);
        m_queryText.Offset({std::round(textX), std::round(sy + (sh - qs.y) / 2), 0});
        m_caretPos = {textX + m_queryWidth + Px(1), sy + Px(11)};
        m_caret.Offset({m_caretPos.x, m_caretPos.y, 0});
        m_caret.Size({Px(1.5f), Px(18)});
        // Titles.
        // Shown and hidden by opacity, which their frost follows.
        bool searching = Searching();
        m_pinnedTitle.Offset({Px(kPad + 14), Px(kTitleY), 0});
        m_pinnedTitle.Opacity(searching ? 0.0f : 1.0f);
        m_resultsTitle.Offset({Px(kPad + 14), Px(kTitleY), 0});
        m_resultsTitle.Opacity(searching ? 1.0f : 0.0f);
        m_allTitle.Offset({Px(kPad + 14), m_allTitleY, 0});
        m_allTitle.Opacity(searching ? 0.0f : 1.0f);
        auto es = m_empty.Size();
        m_empty.Offset({std::round((W - es.x) / 2), std::round(ScrollTop() + Px(40)), 0});
        // Scrolling area.
        float top = ScrollTop(), bottom = ScrollBottom();
        m_scrollHost.Offset({0, top, 0});
        m_scrollHost.Size({W, bottom - top});
        m_scrollClip.BottomInset(0);
        m_scrollLayer.Offset({0, -std::round(m_scroll.value), 0});
        float fo = std::clamp(m_folderOpen.value, 0.0f, 1.0f);
        float behind = 1 - 0.85f * fo;  // what is behind the open folder recedes
        m_scrollLayer.Opacity(behind);
        for (Cell* cell : m_pinnedCells) PlaceCell(cell);
        for (Cell* cell : m_scrollCells) PlaceCell(cell);
        for (size_t i = 0; i < m_folderCount; i++) {
            auto& f = *m_folders[i];
            f.grow.target = static_cast<int>(i) == m_folderHover && m_openFolder < 0 ? 1.06f : 1.0f;
            f.visual.Offset({std::round(f.x), std::round(f.y), 0});
            f.visual.Scale({f.grow.value, f.grow.value, 1});
            f.visual.Opacity(static_cast<int>(i) == m_openFolder ? 1 - fo : 1.0f);
        }
        // Footer.
        float fy = H - Px(kFooterH) + Px(8);
        auto ns = m_userName.Size();
        float plateW = Px(32) + Px(10) + ns.x + Px(20), plateH = Px(42);
        m_userPlate.Offset({Px(kPad), fy, 0});
        m_userPlate.Size({plateW, plateH});
        m_userFrost.Offset({Px(kPad), fy, 0});
        m_userFrost.Size({plateW, plateH});
        m_userPlateShape.Size({plateW, plateH});
        m_userPlateShape.CornerRadius({plateH / 2, plateH / 2});
        m_avatar.Offset({Px(kPad) + Px(5), fy + (plateH - Px(32)) / 2, 0});
        m_userName.Offset({std::round(Px(kPad) + Px(5) + Px(32) + Px(10)), std::round(fy + (plateH - ns.y) / 2), 0});
        float px = W - Px(kPad) - Px(40);
        m_powerPlate.Offset({px, fy + Px(1), 0});
        auto ps = m_powerGlyph.Size();
        m_powerGlyph.Offset({std::round(px + (Px(40) - ps.x) / 2), std::round(fy + Px(1) + (Px(40) - ps.y) / 2), 0});
        LayoutFolderPane(fo);
    }

    // A cell where it belongs; the icon grows under the pointer, the
    // neighbours in its row a little, as on the dock.
    void PlaceCell(Cell* cell) {
        float scrollTop = ScrollTop(), bottom = ScrollBottom();
        bool inScroll = cell->visual.Parent() != m_folderLayer;
        if (inScroll) {
            float y = scrollTop + cell->y - m_scroll.value;
            bool inView = y + Px(kCellH) > scrollTop && y < bottom;
            cell->visual.IsVisible(inView);
            if (!inView) return;
        } else {
            cell->visual.IsVisible(true);
        }
        cell->visual.Offset({std::round(cell->x), std::round(cell->y), 0});
        EnsureCellContent(cell);
        float target = 1;
        if (m_hover && m_openFolder < 0) {
            auto const& h = *m_hover;
            bool sameList = (h.visual.Parent() == cell->visual.Parent());
            if (cell == m_hover) target = 1.22f;
            else if (sameList && h.row == cell->row && std::abs(h.col - cell->col) == 1) target = 1.08f;
        }
        if (cell->visual.Parent() == m_folderLayer && m_hover == cell) target = 1.22f;
        cell->grow.target = target;
        cell->icon.Scale({cell->grow.value, cell->grow.value, 1});
        cell->plate.Opacity(cell == m_hover ? 1.0f : 0.0f);
    }

    D2D1_RECT_F FolderPaneRect() const {
        float W = Px(kW);
        return {Px(36), Px(kPinnedTitleY - 6), W - Px(36), Px(kH - kFooterH - 10)};
    }

    void LayoutFolderPane(float fo) {
        bool open = m_openFolder >= 0;
        m_folderPane.IsVisible(open);
        if (!open) return;
        auto r = FolderPaneRect();
        float pw = r.right - r.left, ph = r.bottom - r.top;
        // Grows out of its folder tile.
        auto const& f = *m_folders[m_openFolder];
        float tileX = f.x + Px(kFolderCellW) / 2, tileY = ScrollTop() + f.y - m_scroll.value + Px(8) + Px(kFolder) / 2;
        float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        float from = Px(kFolder) / std::max(pw, ph), scale = from + (1 - from) * fo;
        m_folderPane.CenterPoint({cx, cy, 0});
        m_folderPane.Scale({scale, scale, 1});
        m_folderPane.Offset({(tileX - cx) * (1 - fo), (tileY - cy) * (1 - fo), 0});
        m_folderPane.Opacity(std::clamp(fo * 1.5f, 0.0f, 1.0f));
        for (auto const& v : {m_frost, m_frostTint}) {
            v.Offset({r.left, r.top, 0});
            v.Size({pw, ph});
        }
        m_frostShape.Size({pw, ph});
        m_frostShape.CornerRadius({Px(26), Px(26)});
        m_frostRim.Place(r.left, r.top, pw, ph, Px(26));
        // The blur comes in once the folder has finished opening.
        m_frost.Opacity(std::clamp((fo - 0.85f) / 0.15f, 0.0f, 1.0f));
        auto ts = m_folderTitle.Size();
        m_folderTitle.Offset({std::round(cx - ts.x / 2), std::round(r.top + Px(16)), 0});
        for (Cell* cell : m_folderCells) {
            cell->visual.IsVisible(true);
            cell->visual.Offset({std::round(cell->x), std::round(cell->y), 0});
            EnsureCellContent(cell);
            cell->grow.target = cell == m_hover ? 1.22f : 1.0f;
            cell->icon.Scale({cell->grow.value, cell->grow.value, 1});
            cell->plate.Opacity(cell == m_hover ? 1.0f : 0.0f);
        }
    }

    void OpenFolder(int i) {
        if (i < 0 || i >= static_cast<int>(m_folderCount)) return;
        // The cells it shows move into the pane for as long as it is open.
        for (Cell* cell : m_folderCells) {
            cell->visual.IsVisible(false);
        }
        m_folderCells.clear();
        m_openFolder = i;
        auto const& f = *m_folders[i];
        auto r = FolderPaneRect();
        int cols = 5;
        float left = r.left + ((r.right - r.left) - cols * Px(kCellW)) / 2, top = r.top + Px(56);
        int maxRows = std::max(1, static_cast<int>((r.bottom - top - Px(8)) / Px(kCellH)));
        for (size_t k = 0; k < f.items.size() && k < static_cast<size_t>(cols * maxRows); k++) {
            Cell* cell = CloneOf(f.items[k], m_folderClones);
            EnsureCellVisual(cell);
            cell->row = static_cast<int>(k) / cols;
            cell->col = static_cast<int>(k) % cols;
            cell->x = left + cell->col * Px(kCellW);
            cell->y = top + cell->row * Px(kCellH);
            if (cell->visual.Parent() != m_folderLayer) {
                if (auto parent = cell->visual.Parent()) parent.Children().Remove(cell->visual);
                m_folderLayer.Children().InsertAtTop(cell->visual);
            }
            m_folderCells.push_back(cell);
        }
        SetText(m_folderTitle, Ui().appGroups[f.group], 20, 0.98f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        m_folderOpen.target = 1;
        m_hover = nullptr;
        Wake();
    }

    void CloseFolder() {
        m_folderOpen.target = 0;
        m_hover = nullptr;
        Wake();
    }

    // ---- loading ------------------------------------------------------------------
    void StartWorker(std::shared_future<Catalog> initial) {
        HWND hwnd = m_hwnd;
        m_worker = std::thread([this, hwnd, initial = std::move(initial)]() mutable {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            auto catalog = TakeInitialMenuCatalog(std::move(initial));
            if (catalog) {
                SortByName(catalog->first);
                SortByName(catalog->second);
                m_lastScan = GetTickCount64();
            }
            if (PostMessageW(hwnd, kCatalogMessage, 0, reinterpret_cast<LPARAM>(catalog.get()))) catalog.release();
            if (HBITMAP avatar = LoadAvatar()) {
                if (!PostMessageW(hwnd, kAvatarMessage, 0, reinterpret_cast<LPARAM>(avatar))) DeleteObject(avatar);
            }
            int iconPx = static_cast<int>(std::ceil(Px(kIcon) * 1.25f));
            while (true) {
                IconJob job;
                {
                    std::unique_lock lock(m_mutex);
                    m_wake.wait(lock, [&] { return m_stop || !m_jobs.empty(); });
                    if (m_stop) break;
                    job = m_jobs.front();
                    m_jobs.pop_front();
                }
                HBITMAP bitmap = LoadShellIcon(job.source, std::max(iconPx, kIconSource));
                UINT message = kIconMessage;
                if (bitmap && IsFramedJumbo(bitmap)) {
                    if (HBITMAP small = LoadSmallShellIcon(job.source)) {
                        DeleteObject(bitmap);
                        bitmap = small;
                        message = kSmallIconMessage;
                    }
                }
                if (!PostMessageW(hwnd, message, reinterpret_cast<WPARAM>(job.cell), reinterpret_cast<LPARAM>(bitmap)) && bitmap) DeleteObject(bitmap);
            }
            winrt::uninit_apartment();
        });
    }

    void RequestIcon(Cell* cell) {
        cell = AppOf(cell);
        if (cell->iconRequested || (cell->iconFailedAt && (!m_shown || m_shownAt <= cell->iconFailedAt))) return;
        cell->iconRequested = true;
        {
            std::lock_guard lock(m_mutex);
            m_jobs.push_back({cell, cell->item.iconSource});
        }
        m_wake.notify_one();
    }

    void OnCatalog(Catalog* catalog) {
        for (auto& item : catalog->first) m_apps.push_back(MakeCell(std::move(item)));
        for (auto& item : catalog->second) m_desktop.push_back(MakeCell(std::move(item)));
        m_catalogReady = true;
        LoadPins();
        // Only the pinned opening view is needed at login. Search/folders load
        // their visible icons on demand through EnsureCellContent.
        for (Cell* cell : m_pins) RequestIcon(cell);
        Log(L"Start: %u apps, %u desktop items, %u pinned", static_cast<unsigned>(m_apps.size()), static_cast<unsigned>(m_desktop.size()),
            static_cast<unsigned>(m_pins.size()));
        if (m_shown) Rebuild();
    }

    static void CopyIcon(Cell* source, Cell* copy) {
        copy->plated = source->plated;
        copy->icon.Brush(source->icon.Brush());
        copy->icon.Clip(source->icon.Clip());
        copy->icon.Shadow(source->icon.Shadow());
    }

    void OnIcon(Cell* cell, HBITMAP bitmap, bool small) {
        if (!bitmap) {
            cell->iconRequested = false;
            cell->iconFailedAt = GetTickCount64();
            return;
        }
        auto const& c = m_gpu.Compositor();
        RECT square{};
        bool round = !small && SquareTile(ReadIconPixels(bitmap), square);
        cell->plated = small || round || IsPlatedIcon(bitmap);
        auto surface = m_gpu.SurfaceFromBitmap(bitmap, static_cast<int>(std::ceil(Px(kIcon) * 1.25f)), small, false, 0.6f,
            round || (!small && !cell->plated && ArtBounds(ReadIconPixels(bitmap), square)) ? &square : nullptr, round ? 0.0f : 0.04f, round);
        DeleteObject(bitmap);
        auto brush = c.CreateSurfaceBrush(surface);
        brush.Stretch(wuc::CompositionStretch::Uniform);
        if (!cell->icon) cell->icon = c.CreateSpriteVisual();
        cell->icon.Brush(brush);
        if (cell->plated) {
            auto shape = c.CreateRoundedRectangleGeometry();
            shape.Size({Px(kIcon), Px(kIcon)});
            shape.CornerRadius({Px(kIcon) * kSquircle, Px(kIcon) * kSquircle});
            cell->icon.Clip(c.CreateGeometricClip(shape));
        }
        auto shadow = c.CreateDropShadow();
        shadow.BlurRadius(Px(8));
        shadow.Offset({0, Px(3), 0});
        shadow.Color(Argb(0x38000000));
        shadow.Mask(brush);
        cell->icon.Shadow(shadow);
        for (auto const* clones : {&m_pinClones, &m_folderClones}) {
            auto it = clones->find(cell);
            if (it != clones->end() && it->second->icon) CopyIcon(cell, it->second);
        }
        if (m_shown && !Searching()) RefreshMinis(cell);
    }

    // ---- pins ---------------------------------------------------------------------
    static std::wstring PinsPath() {
        std::wstring path = SettingsPath();
        auto slash = path.find_last_of(L"\\/");
        return (slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1)) + L"start-pins.txt";
    }

    // The pinned apps: YDesk's own list (one launch name per line); at first
    // the apps pinned in Windows Start when YDesk's Start was made.
    void LoadPins() {
        m_pins.clear();
        std::vector<std::wstring> lines;
        if (FILE* f = _wfopen(PinsPath().c_str(), L"rt, ccs=UTF-8")) {
            wchar_t buffer[2048];
            while (fgetws(buffer, 2048, f)) {
                std::wstring line = buffer;
                while (!line.empty() && (line.back() == L'\n' || line.back() == L'\r')) line.pop_back();
                if (!line.empty()) lines.push_back(line);
            }
            fclose(f);
            for (auto const& launch : lines) {
                for (Cell* cell : m_apps) {
                    if (_wcsicmp(cell->item.launch.c_str(), launch.c_str()) == 0) {
                        m_pins.push_back(cell);
                        break;
                    }
                }
            }
            return;
        }
        for (wchar_t const* name : {L"Settings", L"Photos", L"Calculator", L"Notepad", L"File Explorer", L"SecretFlasherManaka", L"Everything",
                                    L"BongoCat", L"恢复桌面和浏览器"}) {
            for (Cell* cell : m_apps) {
                if (_wcsicmp(cell->item.name.c_str(), name) == 0) {
                    m_pins.push_back(cell);
                    break;
                }
            }
        }
        SavePins();
    }

    void SavePins() {
        if (FILE* f = _wfopen(PinsPath().c_str(), L"wt, ccs=UTF-8")) {
            for (Cell* cell : m_pins) fwprintf(f, L"%ls\n", cell->item.launch.c_str());
            fclose(f);
        }
    }

    // A tile of its own for a pinned app or an app in the open folder.
    Cell* CloneOf(Cell* source, std::unordered_map<Cell*, Cell*>& clones) {
        auto it = clones.find(source);
        if (it != clones.end()) return it->second;
        Cell* copy = MakeCell(source->item);
        copy->source = source;
        clones[source] = copy;
        return copy;
    }
    static Cell* AppOf(Cell* cell) { return cell->source ? cell->source : cell; }

    bool Pinned(Cell* cell) const { return std::find(m_pins.begin(), m_pins.end(), AppOf(cell)) != m_pins.end(); }

    void TogglePin(Cell* cell) {
        cell = AppOf(cell);
        auto it = std::find(m_pins.begin(), m_pins.end(), cell);
        if (it != m_pins.end()) m_pins.erase(it);
        else m_pins.push_back(cell);
        SavePins();
        CloseFolder();
        Rebuild();
    }

    // ---- the user ----------------------------------------------------------------
    static std::wstring UserDisplayName() {
        wchar_t name[256]{};
        ULONG size = 256;
        if (GetUserNameExW(NameDisplay, name, &size) && name[0]) return name;
        DWORD plain = 256;
        GetUserNameW(name, &plain);
        return name;
    }

    // The account picture Windows shows (the 96-pixel one).
    static HBITMAP LoadAvatar() {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return nullptr;
        BYTE buffer[256];
        DWORD size = 0;
        std::wstring sid;
        if (GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size)) {
            wchar_t* text = nullptr;
            if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &text)) {
                sid = text;
                LocalFree(text);
            }
        }
        CloseHandle(token);
        if (sid.empty()) return nullptr;
        std::wstring key = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AccountPicture\\Users\\" + sid;
        wchar_t path[MAX_PATH]{};
        DWORD bytes = sizeof(path);
        for (wchar_t const* value : {L"Image96", L"Image192", L"Image64"}) {
            bytes = sizeof(path);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), value, RRF_RT_REG_SZ, nullptr, path, &bytes) == ERROR_SUCCESS && path[0]) break;
            path[0] = 0;
        }
        if (!path[0]) return nullptr;
        winrt::com_ptr<IShellItemImageFactory> factory;
        if (FAILED(SHCreateItemFromParsingName(path, nullptr, IID_PPV_ARGS(factory.put())))) return nullptr;
        HBITMAP bitmap = nullptr;
        if (FAILED(factory->GetImage({96, 96}, SIIGBF_BIGGERSIZEOK, &bitmap))) return nullptr;
        return bitmap;
    }

    // ---- input ------------------------------------------------------------------
    winrt::Windows::Foundation::Numerics::float2 Local(LPARAM lp) const {
        float m = Px(kMargin);
        return {static_cast<float>(GET_X_LPARAM(lp)) - m, static_cast<float>(GET_Y_LPARAM(lp)) - m};
    }

    Cell* CellAt(float x, float y) const {
        if (m_openFolder >= 0) {
            for (Cell* cell : m_folderCells) {
                if (x >= cell->x && x < cell->x + Px(kCellW) && y >= cell->y && y < cell->y + Px(kCellH)) return cell;
            }
            return nullptr;
        }
        float top = ScrollTop();
        if (y < top || y > ScrollBottom()) return nullptr;
        float sy = y - top + m_scroll.value;
        for (Cell* cell : m_pinnedCells) {
            if (x >= cell->x && x < cell->x + Px(kCellW) && sy >= cell->y && sy < cell->y + Px(kCellH)) return cell;
        }
        for (Cell* cell : m_scrollCells) {
            if (x >= cell->x && x < cell->x + Px(kCellW) && sy >= cell->y && sy < cell->y + Px(kCellH)) return cell;
        }
        return nullptr;
    }

    int FolderIndexAt(float x, float y) const {
        if (Searching() || m_openFolder >= 0) return -1;
        float top = ScrollTop();
        if (y < top || y > ScrollBottom()) return -1;
        float sy = y - top + m_scroll.value;
        for (size_t i = 0; i < m_folderCount; i++) {
            auto const& f = *m_folders[i];
            float gx = f.x + (Px(kFolderCellW) - Px(kFolder)) / 2, gy = f.y + Px(8);
            if (x >= gx && x < gx + Px(kFolder) && sy >= gy && sy < gy + Px(kFolder) + Px(26)) return static_cast<int>(i);
        }
        return -1;
    }

    bool InPower(float x, float y) const {
        float px = Px(kW) - Px(kPad) - Px(40), py = Px(kH) - Px(kFooterH) + Px(9);
        return x >= px && x < px + Px(40) && y >= py && y < py + Px(40);
    }
    bool InUser(float x, float y) const {
        float fy = Px(kH) - Px(kFooterH) + Px(8);
        return x >= Px(kPad) && x < Px(kPad) + Px(200) && y >= fy && y < fy + Px(42);
    }

    void Launch(Cell* cell) {
        if (!cell) return;
        m_previous = nullptr;  // what opens comes to the front
        AllowSetForegroundWindow(ASFW_ANY);
        OpenCatalogItem(cell->item);
        Hide(L"line 954");
    }

    void ShowPowerMenu() {
        enum { kSleep = 1, kShutDown, kRestart, kSignOut, kLock };
        std::vector<MenuItem> items{MenuItem::Command(Ui().lock, kLock), MenuItem::Command(Ui().sleep, kSleep),
                                    MenuItem::Command(Ui().signOut, kSignOut), MenuItem::Separator(),
                                    MenuItem::Command(Ui().shutDown, kShutDown), MenuItem::Command(Ui().restart, kRestart)};
        POINT anchor{m_panelScreen.right - static_cast<LONG>(Px(kPad + 20)), m_panelScreen.bottom - static_cast<LONG>(Px(kFooterH))};
        m_menuOpen = true;
        m_menu->ShowAbove(std::move(items), anchor, [this](int id) {
            m_menuOpen = false;
            Hide(L"line 966");
            switch (id) {
                case kLock: RunPowerAction(PowerAction::Lock); break;
                case kSleep: RunPowerAction(PowerAction::Sleep); break;
                case kSignOut: RunPowerAction(PowerAction::SignOut); break;
                case kShutDown: RunPowerAction(PowerAction::ShutDown); break;
                case kRestart: RunPowerAction(PowerAction::Restart); break;
            }
        }, false);
    }

    void ShowCellMenu(Cell* cell, POINT screen) {
        enum { kOpen = 1, kPin };
        std::vector<MenuItem> items{MenuItem::Header(cell->item.name), MenuItem::Command(Ui().open, kOpen),
                                    MenuItem::Command(Pinned(cell) ? L"Unpin from Start" : L"Pin to Start", kPin)};
        m_menuOpen = true;
        m_menu->ShowAbove(std::move(items), screen, [this, cell](int id) {
            m_menuOpen = false;
            if (id == kOpen) Launch(cell);
            if (id == kPin) {
                TogglePin(cell);
                TakeFocus();
                OutsideClick::Watch(m_hwnd, kCloseMessage, keepDockStartClick);
            }
        }, false);
    }

    void OnChar(wchar_t ch) {
        if (ch == 0x08) {
            if (m_query.empty()) return;
            m_query.pop_back();
        } else if (ch >= 0x20 && ch != 0x7F) {
            m_query.push_back(ch);
        } else {
            return;
        }
        if (m_openFolder >= 0) {
            m_folderOpen = {};
            m_openFolder = -1;
            for (Cell* cell : m_folderCells) cell->visual.IsVisible(false);
            m_folderCells.clear();
        }
        Rebuild();
    }

    void PlaceComposition() {
        HIMC imc = ImmGetContext(m_hwnd);
        if (!imc) return;
        float m = Px(kMargin);
        COMPOSITIONFORM form{CFS_POINT, {static_cast<LONG>(m + m_caretPos.x), static_cast<LONG>(m + m_caretPos.y)}, {}};
        ImmSetCompositionWindow(imc, &form);
        CANDIDATEFORM candidate{0, CFS_CANDIDATEPOS, {static_cast<LONG>(m + m_caretPos.x), static_cast<LONG>(m + m_caretPos.y + Px(26))}, {}};
        ImmSetCandidateWindow(imc, &candidate);
        ImmReleaseContext(m_hwnd, imc);
    }

    // Takes the keyboard. Windows lets a process come to the front only when
    // it has the user's latest input, and a Windows key press goes to the
    // keyboard hook, not to YDesk: so a zero mouse input first (no movement,
    // no click; as PowerToys does), then the request; joining the front
    // window's input only if that is still refused.
    void TakeFocus() {
        m_focusing = true;
        if (!SetForegroundWindow(m_hwnd) || GetForegroundWindow() != m_hwnd) {
            INPUT nudge{};
            nudge.type = INPUT_MOUSE;
            SendInput(1, &nudge, sizeof(nudge));
            SetForegroundWindow(m_hwnd);
        }
        if (GetForegroundWindow() != m_hwnd) {
            HWND fg = GetForegroundWindow();
            DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0, self = GetCurrentThreadId();
            bool attached = fgThread && fgThread != self && AttachThreadInput(self, fgThread, TRUE);
            SetForegroundWindow(m_hwnd);
            BringWindowToTop(m_hwnd);
            SetActiveWindow(m_hwnd);
            if (attached) AttachThreadInput(self, fgThread, FALSE);
        }
        SetFocus(m_hwnd);
        m_focusing = false;
    }

    // Windows' own Start or search (their CoreWindows), never a window to go back to.
    static bool IsWindowsStart(HWND hwnd) {
        if (!hwnd) return false;
        wchar_t cls[64]{};
        GetClassNameW(hwnd, cls, 64);
        return wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0;
    }

    // Just opened: Windows may deactivate the panel once while it settles who
    // is in front. That is not the user going elsewhere.
    bool Settling() const { return m_focusing || GetTickCount64() - m_shownAt < 350; }

    void FinishHiding() {
        KillTimer(m_hwnd, kHideTimer);
        m_motion.Reset(0);
        m_root.Opacity(0);
        ShowWindow(m_hwnd, SW_HIDE);
        m_animating = false;
    }

    void Wake() {
        if (!m_animating) m_last = std::chrono::steady_clock::now();
        m_animating = true;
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
                if (m_shown && Settling()) {
                    Log(L"Start: kept open (another window came forward while it was opening)");
                    return 0;
                }
                if (!m_menuOpen) Hide(L"line 1057");
                return 0;
            case kCatalogMessage: {
                std::unique_ptr<Catalog> catalog(reinterpret_cast<Catalog*>(lp));
                m_initialScanFailed = !catalog;
                if (catalog) OnCatalog(catalog.get());
                else if (m_shown) Rescan();
                return 0;
            }
            case kRescanMessage: {  // a later scan: the apps (and synced Desktop entries) that were not there before
                std::unique_ptr<Catalog> scan(reinterpret_cast<Catalog*>(lp));
                if (m_initialScanFailed) {
                    m_initialScanFailed = false;
                    OnCatalog(scan.get());
                    return 0;
                }
                bool added = false;
                auto absorb = [&](std::vector<CatalogItem>& items, std::vector<Cell*>& cells) {
                    std::unordered_set<std::wstring> known;
                    known.reserve(cells.size() + items.size());
                    for (Cell const* cell : cells) known.insert(Lower(cell->item.launch));
                    for (auto& item : items) {
                        if (known.insert(Lower(item.launch)).second) { cells.push_back(MakeCell(std::move(item))); added = true; }
                    }
                };
                absorb(scan->first, m_apps);
                absorb(scan->second, m_desktop);
                if (added && m_shown) Rebuild();
                return 0;
            }
            case kAvatarMessage: {
                auto bitmap = reinterpret_cast<HBITMAP>(lp);
                auto surface = m_gpu.SurfaceFromBitmap(bitmap, static_cast<int>(Px(32)));
                DeleteObject(bitmap);
                auto brush = m_gpu.Compositor().CreateSurfaceBrush(surface);
                brush.Stretch(wuc::CompositionStretch::UniformToFill);
                m_avatar.Brush(brush);
                return 0;
            }
            case kIconMessage: OnIcon(reinterpret_cast<Cell*>(wp), reinterpret_cast<HBITMAP>(lp), false); return 0;
            case kSmallIconMessage: OnIcon(reinterpret_cast<Cell*>(wp), reinterpret_cast<HBITMAP>(lp), true); return 0;
            case WM_ACTIVATE:
                if (LOWORD(wp) == WA_INACTIVE) {
                    if (m_shown && Settling()) {
                        Log(L"Start: kept open (deactivated while opening)");
                        return 0;
                    }
                    if (reinterpret_cast<HWND>(lp) != m_menu->Hwnd()) Hide(L"line 1077");
                } else {
                    SetFocus(m_hwnd);
                }
                return 0;
            case WM_MOUSEACTIVATE: return MA_ACTIVATE;
            case WM_MOUSEMOVE: {
                if (!m_shown) return 0;
                if (!m_tracking) {
                    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, m_hwnd, 0};
                    m_tracking = TrackMouseEvent(&track) != FALSE;
                }
                auto p = Local(lp);
                Cell* cell = CellAt(p.x, p.y);
                int folder = FolderIndexAt(p.x, p.y);
                if (cell != m_hover || folder != m_folderHover) {
                    m_hover = cell;
                    m_folderHover = folder;
                    Wake();
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                m_tracking = false;
                m_hover = nullptr;
                m_folderHover = -1;
                Wake();
                return 0;
            case WM_LBUTTONUP: {
                if (!m_shown) return 0;
                auto p = Local(lp);
                if (p.x < 0 || p.y < 0 || p.x > Px(kW) || p.y > Px(kH)) {
                    Hide(L"line 1109");  // the transparent margin around the glass
                    return 0;
                }
                if (InPower(p.x, p.y)) {
                    ShowPowerMenu();
                    return 0;
                }
                if (InUser(p.x, p.y)) {
                    m_previous = nullptr;
                    SHELLEXECUTEINFOW info{sizeof(info)};
                    info.lpFile = L"ms-settings:accounts";
                    info.nShow = SW_SHOWNORMAL;
                    ShellExecuteExW(&info);
                    Hide(L"line 1122");
                    return 0;
                }
                if (m_openFolder >= 0) {
                    auto r = FolderPaneRect();
                    if (Cell* cell = CellAt(p.x, p.y)) Launch(cell);
                    else if (p.x < r.left || p.x > r.right || p.y < r.top || p.y > r.bottom) CloseFolder();
                    return 0;
                }
                if (Cell* cell = CellAt(p.x, p.y)) {
                    Launch(cell);
                    return 0;
                }
                int folder = FolderIndexAt(p.x, p.y);
                if (folder >= 0) OpenFolder(folder);
                return 0;
            }
            case WM_RBUTTONUP: {
                if (!m_shown) return 0;
                auto p = Local(lp);
                if (Cell* cell = CellAt(p.x, p.y)) {
                    POINT screen{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                    ClientToScreen(m_hwnd, &screen);
                    ShowCellMenu(cell, screen);
                }
                return 0;
            }
            case WM_MOUSEWHEEL: {
                if (m_openFolder >= 0) return 0;
                m_scroll.target = std::clamp(m_scroll.target - GET_WHEEL_DELTA_WPARAM(wp) / 120.0f * Px(kCellH), 0.0f, MaxScroll());
                m_hover = nullptr;
                Wake();
                return 0;
            }
            case WM_KEYDOWN:
                if (!m_shown) return 0;
                if (wp == VK_ESCAPE) {
                    if (m_openFolder >= 0 && m_folderOpen.target > 0) CloseFolder();
                    else if (!m_query.empty()) {
                        m_query.clear();
                        Rebuild();
                    } else Hide(L"line 1163");
                } else if (wp == VK_RETURN) {
                    if (Searching() && !m_scrollCells.empty()) Launch(m_scrollCells.front());
                } else if (wp == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                    if (OpenClipboard(m_hwnd)) {
                        if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
                            if (auto text = static_cast<wchar_t const*>(GlobalLock(data))) {
                                for (wchar_t const* p = text; *p && *p != L'\r' && *p != L'\n'; p++) m_query.push_back(*p);
                                GlobalUnlock(data);
                            }
                        }
                        CloseClipboard();
                        Rebuild();
                    }
                }
                return 0;
            case WM_CHAR:
                if (m_shown) OnChar(static_cast<wchar_t>(wp));
                return 0;
            case WM_IME_STARTCOMPOSITION:
                PlaceComposition();
                m_composing = true;
                UpdateQueryText();
                break;
            case WM_IME_ENDCOMPOSITION:
                m_composing = false;
                UpdateQueryText();
                break;
            case WM_TIMER:
                if (wp == kReleaseCaptureTimer) {
                    KillTimer(m_hwnd, kReleaseCaptureTimer);
                    if (!m_shown) m_behind->Clear();
                    return 0;
                }
                if (wp == kFocusTimer) {
                    if (!m_shown || m_menuOpen || GetForegroundWindow() == m_hwnd || --m_focusTries < 0) {
                        KillTimer(m_hwnd, kFocusTimer);
                    } else {
                        TakeFocus();
                        m_shownAt = GetTickCount64();  // its own settling, too
                    }
                    return 0;
                }
                if (wp == kHideTimer) {
                    KillTimer(m_hwnd, kHideTimer);
                    if (!m_shown) FinishHiding();
                }
                if (wp == kCaretTimer) {
                    m_caretOn = !m_caretOn;
                    m_caret.Opacity(m_caretOn ? 1.0f : 0.0f);
                }
                return 0;
            case WM_CLOSE: Hide(L"line 1201"); return 0;
        }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto self = static_cast<StartPanel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto self = reinterpret_cast<StartPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->m_target) return DefWindowProcW(hwnd, msg, wp, lp);
        return Guarded(L"Start", hwnd, msg, wp, lp, [&] { return self->Proc(msg, wp, lp); });
    }

    Gpu const& m_gpu;
    WallpaperSource* m_wallpaper;
    HWND m_hwnd = nullptr;
    float m_scale = 1;
    RECT m_window{}, m_panelScreen{};
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr}, m_content{nullptr}, m_pinnedLayer{nullptr}, m_scrollHost{nullptr}, m_scrollLayer{nullptr},
        m_folderPane{nullptr}, m_folderLayer{nullptr};
    wuc::InsetClip m_scrollClip{nullptr};
    std::unique_ptr<BehindWindows> m_behind;
    std::unique_ptr<LiquidGlass> m_glass;
    std::unique_ptr<TextFrost> m_textFrost;
    wuc::SpriteVisual m_searchFrost{nullptr}, m_userFrost{nullptr};
    wuc::SpriteVisual m_veil{nullptr}, m_search{nullptr}, m_glyph{nullptr}, m_queryText{nullptr}, m_caret{nullptr}, m_pinnedTitle{nullptr},
        m_allTitle{nullptr}, m_resultsTitle{nullptr}, m_empty{nullptr}, m_userPlate{nullptr}, m_avatar{nullptr}, m_userName{nullptr},
        m_powerPlate{nullptr}, m_powerGlyph{nullptr}, m_frost{nullptr}, m_frostTint{nullptr}, m_folderTitle{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_veilShape{nullptr}, m_searchShape{nullptr}, m_userPlateShape{nullptr}, m_frostShape{nullptr};
    FolderRim m_rim, m_searchRim, m_frostRim;
    std::unique_ptr<GlassMenu> m_menu;
    bool m_menuOpen = false;
    bool m_focusing = false;
    int m_focusTries = 0;
    ULONGLONG m_shownAt = 0;
    ULONGLONG m_nativeHandoffUntil = 0;
    std::vector<std::unique_ptr<Cell>> m_cells;
    std::vector<Cell*> m_apps, m_desktop, m_pins, m_pinnedCells, m_scrollCells, m_folderCells;
    std::vector<std::unique_ptr<Folder>> m_folders;
    size_t m_folderCount = 0;
    int m_openFolder = -1, m_folderHover = -1;
    Cell* m_hover = nullptr;
    float m_contentHeight = 0, m_queryWidth = 0, m_allTitleY = 0;
    float m_halo = 0.22f;  // the text's soft halo, from the backdrop
    std::unordered_map<Cell*, Cell*> m_pinClones, m_folderClones;
    winrt::Windows::Foundation::Numerics::float2 m_caretPos{};
    std::wstring m_query;
    bool m_initialScanFailed = false;
    bool m_shown = false, m_animating = false, m_catalogReady = false, m_queued = false, m_tracking = false, m_caretOn = true, m_composing = false;
    HWND m_previous = nullptr;
    Spring m_scroll{}, m_folderOpen{};
    ElasticMotion m_motion{StartTuning()};  // opening and closing (elastic_motion.h)
    std::chrono::steady_clock::time_point m_last{};
    std::thread m_worker, m_rescan;
    std::atomic<bool> m_rescanning{false};
    std::atomic<ULONGLONG> m_lastScan{0};
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<IconJob> m_jobs;
    bool m_stop = false;
};

}  // namespace ydesk
