// The menu bar's Desktop folder: what is on the desktop (folders first, then
// files, as the Apps collection sorts them) in a box of the dock's liquid
// glass that opens under the folder icon, like a folder opened in Apps. Click
// opens an item; the wheel scrolls a long desktop; Esc or a click elsewhere
// closes it. Icons are read on a worker thread.
#pragma once

#include "apps_catalog.h"
#include "desktop_files.h"
#include "desktop_watch.h"
#include "behind_windows.h"
#include "glass.h"
#include "glass_menu.h"
#include "adaptive_material.h"
#include "glass_opening.h"
#include "hidden_capture.h"
#include "launchpad_material.h"
#include "liquid_glass.h"
#include "log.h"
#include "text_frost.h"

#include <windowsx.h>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <thread>

namespace ydesk {

class DesktopStack {
public:
    static constexpr wchar_t kClassName[] = L"YDeskDesktopStack";

    DesktopStack(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance) : m_gpu(gpu) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &DesktopStack::StaticProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClassName, L"YDesk Desktop", WS_POPUP, 0, 0, 1, 1,
                                 nullptr, nullptr, instance, this);
        m_icons->window = m_hwnd;
        DWORD corner = 1;  // DWMWCP_DONOTROUND: the glass draws its own shape
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        m_scale = GetDpiForWindow(m_hwnd) / 96.0f;
        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)));
        m_root = c.CreateContainerVisual();
        m_target.Root(m_root);
        // The Apps folders' material: the Desktop box belongs to the menu bar.
        LiquidStyle style = PanelStyle(kRadius);
        m_behind = std::make_unique<BehindWindows>(gpu);
        m_glass = std::make_unique<LiquidGlass>(gpu, wallpaper, m_behind.get(), style, m_scale);
        m_root.Children().InsertAtTop(m_glass->Visual());
        m_veil = c.CreateSpriteVisual();
        m_veilShape = c.CreateRoundedRectangleGeometry();
        m_veil.Clip(c.CreateGeometricClip(m_veilShape));
        m_root.Children().InsertAtTop(m_veil);
        if (!m_glass->OwnsRim()) {  // (the glass field draws its own edge)
            m_rim.Make(c, Px(1.2f));
            m_root.Children().InsertAtTop(m_rim.visual);
        }
        m_viewport = c.CreateContainerVisual();
        m_viewport.Clip(c.CreateInsetClip());
        m_root.Children().InsertAtTop(m_viewport);
        m_content = c.CreateContainerVisual();
        m_viewport.Children().InsertAtTop(m_content);
        // The frost under the names, beneath the hover plate and the icons.
        m_frost = std::make_unique<TextFrost>(gpu, m_scale);
        m_frostLayer = c.CreateContainerVisual();
        m_content.Children().InsertAtTop(m_frostLayer);
        m_hoverPlate = c.CreateSpriteVisual();
        m_hoverPlate.Brush(SelectionHighlight(c));
        m_hoverShape = c.CreateRoundedRectangleGeometry();
        m_hoverPlate.Clip(c.CreateGeometricClip(m_hoverShape));
        m_hoverPlate.Opacity(0);
        m_content.Children().InsertAtTop(m_hoverPlate);
        wallpaper.Listen([this] { Queue(); });
        m_behind->onChange = [this] { Queue(); };
    }

    ~DesktopStack() {
        if (m_drop) RevokeDragDrop(m_hwnd);
        m_watch.reset();
        {
            std::lock_guard lock(m_icons->post);
            ++m_icons->generation;
            m_icons->window = nullptr;
        }
        MSG pending{};
        while (PeekMessageW(&pending, m_hwnd, kIconMessage, kIconMessage, PM_REMOVE))
            delete reinterpret_cast<IconDone*>(pending.lParam);
        DestroyWindow(m_hwnd);
    }

    bool Visible() const { return m_shown; }

    void EnableDesktopDrop() {
        auto drop = winrt::make_self<DesktopFileDrop>(m_hwnd,
            [this](POINT at) {
                ScreenToClient(m_hwnd, &at);
                float margin = Px(kMargin);
                return m_shown && at.x >= margin && at.x < margin + m_w && at.y >= margin && at.y < margin + m_h;
            },
            [this](POINT, bool over) { SetDropHighlight(over); },
            [this] { PostMessageW(m_hwnd, kFilesChanged, 0, 0); });
        if (SUCCEEDED(RegisterDragDrop(m_hwnd, drop.get()))) m_drop = std::move(drop);
    }

    void RefreshFiles() {
        if (!m_shown) return;
        WatchFiles();
        Load();
        m_contentH = Px(kPad + kTitleH) + std::max<size_t>(1, (m_cells.size() + Columns() - 1) / Columns()) * Px(kCellH) + Px(kPad);
        m_scroll = std::min(m_scroll, std::max(0.0f, m_contentH - m_h));
        m_hover = -1;
        UpdateFrost();
        Layout();
    }

    // Another folder in the same box (the dock's Downloads): its items, newest first or as `source`
    // returns them, under `title`. Without it: the desktop.
    void UseSource(std::function<std::vector<CatalogItem>()> source, std::wstring title) {
        m_source = std::move(source);
        m_titleText = std::move(title);
        m_cells.clear();
    }

    // Opens above `anchor` (the dock: its bottom edge over the point, centred on it).
    void ToggleAbove(POINT anchor) {
        m_above = true;
        Toggle(anchor);
        m_above = false;
    }

    // Opens with its top edge under `anchor` (screen px), its left edge at
    // the anchor's x, kept on the screen.
    void Toggle(POINT anchor) {
        if (m_shown || GetTickCount64() - m_closedAt < 250) {  // the click that just closed it
            Close();
            return;
        }
        // Move the hidden popup onto the anchor's monitor before sizing its icons.
        SetWindowPos(m_hwnd, nullptr, anchor.x, anchor.y, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER);
        m_scale = std::max(96u, GetDpiForWindow(m_hwnd)) / 96.0f;
        Load();
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST), &mi);
        RECT const& work = mi.rcWork;
        int columns = std::clamp(static_cast<int>(m_cells.size()), 3, kColumns);
        int rows = std::max(1, (static_cast<int>(m_cells.size()) + columns - 1) / columns);
        m_w = std::round(Px(2 * kPad + columns * kCellW));
        m_contentH = Px(kPad + kTitleH) + rows * Px(kCellH) + Px(kPad);
        m_h = std::round(std::min(m_contentH, (work.bottom - work.top) * 0.72f));
        m_scroll = 0;
        float margin = Px(kMargin);
        LONG wantLeft = m_above ? anchor.x - static_cast<LONG>(m_w / 2) : anchor.x;
        LONG left = std::clamp<LONG>(wantLeft, work.left + static_cast<LONG>(Px(8)), work.right - static_cast<LONG>(Px(8) + m_w));
        LONG top = m_above ? std::max<LONG>(anchor.y - static_cast<LONG>(m_h), work.top + static_cast<LONG>(Px(6)))
                           : std::max<LONG>(anchor.y, work.top + static_cast<LONG>(Px(6)));
        m_panel = {left, top};
        RECT window{left - static_cast<LONG>(margin), top - static_cast<LONG>(margin), left + static_cast<LONG>(m_w + margin),
                    top + static_cast<LONG>(m_h + margin)};
        int ww = window.right - window.left, wh = window.bottom - window.top;
        m_window = {window.left, window.top};
        m_windowW = ww;
        SetWindowPos(m_hwnd, HWND_TOPMOST, window.left, window.top, ww, wh, SWP_NOACTIVATE);
        m_root.Size({static_cast<float>(ww), static_cast<float>(wh)});
        m_hiddenCapture.Resume(m_hwnd, *m_behind);
        m_behind->Update(m_hwnd, {left - 8, top - 8, left + static_cast<LONG>(m_w) + 8, top + static_cast<LONG>(m_h) + 8});
        m_glass->Layout(margin, margin, m_w, m_h, m_window, static_cast<float>(ww), 1.0f, static_cast<float>(left), static_cast<float>(top));
        m_glass->Redraw();
        bool light = LightTheme();
        // Its veil deepens over light things under it (sampled before it shows).
        if (m_shown) ShowWindow(m_hwnd, SW_HIDE);
        auto look = SolveGlass(Glass::Regular, ReadBackdrop({left, top, left + static_cast<LONG>(m_w), top + static_cast<LONG>(m_h)}));
        m_veil.Brush(m_gpu.Compositor().CreateColorBrush(Argb(look.veil)));
        m_glass->SetAdaptive(look.lo, look.hi, look.shadow);
        m_glass->SetDepth(look.depth);
        m_glass->Redraw();
        m_halo = look.halo;
        m_frost->SetAmount(Px(look.frost));
        if (m_rim.visual) m_rim.Place(margin, margin, m_w, m_h, Px(kRadius));
        float rimIn = 0;
        m_veil.Offset({margin + rimIn, margin + rimIn, 0});
        m_veil.Size({m_w - 2 * rimIn, m_h - 2 * rimIn});
        m_veilShape.Size({m_w - 2 * rimIn, m_h - 2 * rimIn});
        m_veilShape.CornerRadius({Px(kRadius) - rimIn, Px(kRadius) - rimIn});
        m_viewport.Offset({margin, margin, 0});
        m_viewport.Size({m_w, m_h});
        if (light != m_light || !m_title) BuildTexts(light);
        UpdateFrost();
        m_hover = -1;
        Layout();
        m_previous = GetForegroundWindow();
        ShowWindow(m_hwnd, SW_SHOW);
        m_shown = true;
        WatchFiles();
        TakeFocus();
        OutsideClick::Watch(m_hwnd, kCloseMessage);
        Animate(margin + Px(24), margin);
    }

    void Close() {
        if (!m_shown) return;
        m_shown = false;
        m_watch.reset();
        m_dropActive = false;
        m_closedAt = GetTickCount64();
        OutsideClick::Stop(m_hwnd);
        HandBack(m_hwnd, m_previous);
        m_opening.Stop();
        ShowWindow(m_hwnd, SW_HIDE);
        KillTimer(m_hwnd, kRedrawTimer);
        m_hiddenCapture.Hide(m_hwnd, *m_behind, 3500);
    }

private:
    friend struct BehindWindowsLifecycleTest;
    static constexpr float kRadius = 34, kMargin = 28, kPad = 16, kTitleH = 30, kCellW = 92, kCellH = 90, kIcon = 46, kLabel = 11.5f;
    static constexpr int kColumns = 6;
    static constexpr UINT kRedrawMessage = WM_APP + 1, kIconMessage = WM_APP + 2, kCloseMessage = WM_APP + 3, kFilesChanged = WM_APP + 4;
    static constexpr UINT_PTR kRedrawTimer = 2;

    struct Cell {
        CatalogItem item;
        wuc::SpriteVisual icon{nullptr}, label{nullptr};
    };
    struct IconDone {
        unsigned generation;
        size_t index;
        HBITMAP bitmap;
        ~IconDone() { DeleteObject(bitmap); }
    };
    struct IconMailbox {
        std::atomic<unsigned> generation{0};
        std::mutex post;
        HWND window = nullptr;
    };

    float Px(float d) const { return d * m_scale; }
    int IconPx() const { return static_cast<int>(std::ceil(Px(kIcon))); }

    void WatchFiles() {
        if (m_source) return;
        bool shelf = GetFileAttributesW(DesktopStackFolder().c_str()) != INVALID_FILE_ATTRIBUTES;
        if (m_watch && m_watchingShelf == shelf) return;
        m_watch.reset();
        auto folders = DesktopFolders();
        if (shelf) folders.push_back(DesktopStackFolder().wstring());
        m_watchingShelf = shelf;
        m_watch = std::make_unique<DesktopWatch>(folders, [hwnd = m_hwnd] { PostMessageW(hwnd, kFilesChanged, 0, 0); }, false, false);
    }

    void SetDropHighlight(bool over) {
        if (!m_shown || m_dropActive == over) return;
        m_dropActive = over;
        m_hover = -1;
        Layout();
    }

    // Follows the Windows app theme (light: dark text on light frosted glass).
    static bool LightTheme() {
        DWORD light = 1, size = sizeof(light);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD,
                     nullptr, &light, &size);
        return light != 0;
    }

    // Reads the desktop again each time it opens (it changes); icons come
    // from the worker as they are ready.
    void Load() {
        if (m_source) {
            LoadItems(m_source());
            return;
        }
        LoadItems(LoadDesktopStackItems());
    }
    void LoadItems(std::vector<CatalogItem> items) {
        int px = IconPx();
        bool same = px == m_iconSize && items.size() == m_cells.size();
        for (size_t i = 0; same && i < items.size(); i++)
            same = items[i].launch == m_cells[i].item.launch && items[i].name == m_cells[i].item.name;
        if (same) return;
        std::map<std::wstring, wuc::CompositionBrush> ready;
        if (px == m_iconSize) for (auto const& cell : m_cells) {
            if (cell.icon && cell.icon.Brush()) ready.emplace(cell.item.launch, cell.icon.Brush());
        }
        m_iconSize = px;
        for (auto& cell : m_cells) {
            if (cell.icon) m_content.Children().Remove(cell.icon);
            if (cell.label) m_content.Children().Remove(cell.label);
        }
        m_cells.clear();
        auto const& c = m_gpu.Compositor();
        std::vector<std::pair<size_t, std::wstring>> sources;
        for (auto& item : items) {
            Cell cell;
            cell.item = std::move(item);
            cell.icon = c.CreateSpriteVisual();
            cell.icon.Size({static_cast<float>(px), static_cast<float>(px)});
            if (auto brush = ready.find(cell.item.launch); brush != ready.end()) cell.icon.Brush(brush->second);
            else sources.emplace_back(m_cells.size(), cell.item.iconSource);
            m_content.Children().InsertAtTop(cell.icon);
            m_cells.push_back(std::move(cell));
        }
        BuildTexts(LightTheme());
        unsigned generation = ++m_icons->generation;
        if (sources.empty()) return;
        std::thread([generation, sources = std::move(sources), px, mailbox = m_icons] {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            for (auto const& [index, source] : sources) {
                if (mailbox->generation != generation) break;
                HBITMAP bitmap = LoadStackIcon(source, std::max(px, 64));
                if (!bitmap) continue;
                auto done = std::unique_ptr<IconDone>(new IconDone{generation, index, bitmap});
                std::lock_guard lock(mailbox->post);
                if (mailbox->generation == generation && mailbox->window &&
                    PostMessageW(mailbox->window, kIconMessage, 0, reinterpret_cast<LPARAM>(done.get()))) done.release();
            }
            winrt::uninit_apartment();
        }).detach();
    }

    // A name that fits under its icon, cut with an ellipsis when it would not.
    wuc::SpriteVisual Label(std::wstring const& text, D2D1_COLOR_F ink, float room = 0) {
        auto const& c = m_gpu.Compositor();
        if (room <= 0) room = Px(kCellW - 10);
        auto t = m_gpu.MakeText(text, Px(kLabel), ink, DWRITE_FONT_WEIGHT_NORMAL);
        if (t.surface && t.width > room && text.size() > 2) {
            size_t keep = std::max<size_t>(1, static_cast<size_t>(text.size() * room / t.width) - 1);
            t = m_gpu.MakeText(text.substr(0, keep) + L"…", Px(kLabel), ink, DWRITE_FONT_WEIGHT_NORMAL);
        }
        auto visual = c.CreateSpriteVisual();
        if (t.surface) {
            visual.Brush(c.CreateSurfaceBrush(t.surface));
            visual.Size({t.width, t.height});
        }
        return visual;
    }

    void BuildTexts(bool light) {
        m_light = light;
        float ink = 0.99f;  // white text everywhere
        if (m_title) m_content.Children().Remove(m_title);
        auto title = m_titleText.empty() ? std::wstring(Ui().tabDesktop) : m_titleText;
        if (m_drop && m_cells.empty()) title = ToolText(L"Drop desktop files here", L"将桌面文件拖到此处");
        m_title = Label(title, D2D1::ColorF(ink, ink, ink, 0.64f), Px(kCellW * 3 - 12));
        m_content.Children().InsertAtTop(m_title);
        for (auto& cell : m_cells) {
            if (cell.label) m_content.Children().Remove(cell.label);
            cell.label = Label(cell.item.name, D2D1::ColorF(ink, ink, ink, 0.92f));
            m_content.Children().InsertAtTop(cell.label);
        }
    }

    void UpdateFrost() {
        SetTextHalo(m_title, m_halo, Px(5));
        m_frost->Prune();
        m_frost->Under(m_title, m_frostLayer);
        for (auto& cell : m_cells) {
            SetTextHalo(cell.label, m_halo, Px(5));
            m_frost->Under(cell.label, m_frostLayer);
        }
    }

    int Columns() const { return std::max(1, static_cast<int>(std::lround((m_w - Px(2 * kPad)) / Px(kCellW)))); }

    D2D1_RECT_F CellBox(size_t i) const {
        int columns = Columns();
        float x = Px(kPad) + (i % columns) * Px(kCellW), y = Px(kPad + kTitleH) + (i / columns) * Px(kCellH);
        return {x, y, x + Px(kCellW), y + Px(kCellH)};
    }

    void Layout() {
        if (m_title) m_title.Offset({Px(kPad + 6), std::round(Px(kPad + 4)), 0});
        for (size_t i = 0; i < m_cells.size(); i++) {
            auto b = CellBox(i);
            auto& cell = m_cells[i];
            float cx = (b.left + b.right) / 2;
            cell.icon.Offset({std::round(cx - IconPx() / 2.0f), std::round(b.top + Px(8)), 0});
            if (cell.label) cell.label.Offset({std::round(cx - cell.label.Size().x / 2), std::round(b.top + Px(8 + kIcon + 6)), 0});
        }
        if (m_hover >= 0 || m_dropActive) {
            auto b = m_dropActive ? D2D1::RectF(Px(kPad - 8), Px(kPad - 4), m_w - Px(kPad - 8), Px(kPad + kTitleH))
                                  : CellBox(m_hover);
            m_hoverPlate.Offset({b.left + Px(3), b.top + Px(2), 0});
            m_hoverPlate.Size({b.right - b.left - Px(6), b.bottom - b.top - Px(4)});
            m_hoverShape.Size({b.right - b.left - Px(6), b.bottom - b.top - Px(4)});
            m_hoverShape.CornerRadius({Px(16), Px(16)});
        }
        m_hoverPlate.Opacity(m_hover >= 0 || m_dropActive ? 1.0f : 0.0f);
        m_content.Offset({0, -m_scroll, 0});
    }

    int CellAt(float x, float y) const {
        float margin = Px(kMargin);
        x -= margin;
        y -= margin;
        if (x < 0 || y < 0 || x > m_w || y > m_h) return -1;
        y += m_scroll;
        for (size_t i = 0; i < m_cells.size(); i++) {
            auto b = CellBox(i);
            if (x >= b.left && x < b.right && y >= b.top && y < b.bottom) return static_cast<int>(i);
        }
        return -1;
    }

    void OnIcon(IconDone* done) {
        std::unique_ptr<IconDone> owned(done);
        if (done->generation == m_icons->generation && done->index < m_cells.size()) {
            auto surface = m_gpu.SurfaceFromBitmap(done->bitmap, IconPx());
            auto brush = m_gpu.Compositor().CreateSurfaceBrush(surface);
            brush.Stretch(wuc::CompositionStretch::Uniform);
            brush.BitmapInterpolationMode(wuc::CompositionBitmapInterpolationMode::Linear);
            m_cells[done->index].icon.Brush(brush);
        }
    }

    void ContextMenu(POINT at) {
        if (!m_drop) return;
        POINT local = at;
        ScreenToClient(m_hwnd, &local);
        int index = CellAt(static_cast<float>(local.x), static_cast<float>(local.y));
        std::wstring path = index >= 0 ? m_cells[index].item.launch : L"";
        auto shelf = DesktopStackFolder();
        HMENU menu = CreatePopupMenu();
        if (!menu) return;
        if (DirectChildOf(path, shelf))
            AppendMenuW(menu, MF_STRING, 1, ToolText(L"Move back to desktop", L"移回桌面"));
        if (GetFileAttributesW(shelf.c_str()) != INVALID_FILE_ATTRIBUTES)
            AppendMenuW(menu, MF_STRING, 2, ToolText(L"Open stored files in File Explorer", L"在文件资源管理器中打开收纳文件"));
        m_inMenu = true;
        UINT cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, m_hwnd, nullptr);
        DestroyMenu(menu);
        if (cmd == 1) {
            if (!MoveDesktopStackFiles(m_hwnd, {path}, false))
                MessageBoxW(m_hwnd, ToolText(L"The item could not be moved back to the desktop.", L"无法将此项目移回桌面。"),
                    L"YDesk", MB_OK | MB_ICONWARNING);
            RefreshFiles();
        } else if (cmd == 2) {
            m_previous = nullptr;
            Close();
            OpenCatalogItem({{}, shelf.wstring(), {}, kFolders});
        }
        m_inMenu = false;
    }

    // Opens with a little spring out of the folder icon.
    void Animate(float x, float y) {
        auto const& c = m_gpu.Compositor();
        if (m_glass->LiveShape()) {
            // The glass takes its shape each frame (what is behind stays put); the content scales as one.
            m_root.StopAnimation(L"Scale");
            m_root.StopAnimation(L"Opacity");
            m_root.Scale({1, 1, 1});
            float margin = Px(kMargin);
            m_openAnchor = {x, y};
            m_opening.Open(D2D1::RectF(margin, margin, margin + m_w, margin + m_h), {x, y}, 0.88f, MenuTuning(), [this](OpeningFrame const& f) {
                m_root.Opacity(f.opacity);
                m_viewport.CenterPoint({m_openAnchor.x - Px(kMargin), m_openAnchor.y - Px(kMargin), 0});
                m_viewport.Scale({f.contentScale, f.contentScale, 1});
                m_veil.Offset({f.x, f.y, 0});
                m_veil.Size({f.w, f.h});
                m_veilShape.Size({f.w, f.h});
                m_glass->Layout(f.x, f.y, f.w, f.h, m_window, static_cast<float>(m_windowW), 1.0f, m_window.x + f.x, m_window.y + f.y);
            });
            return;
        }
        m_root.CenterPoint({x, y, 0});
        auto ease = c.CreateCubicBezierEasingFunction({0.2f, 0.9f}, {0.3f, 1.12f});
        auto scale = c.CreateVector3KeyFrameAnimation();
        scale.InsertKeyFrame(0.0f, {0.86f, 0.86f, 1});
        scale.InsertKeyFrame(1.0f, {1, 1, 1}, ease);
        scale.Duration(std::chrono::milliseconds(260));
        auto fade = c.CreateScalarKeyFrameAnimation();
        fade.InsertKeyFrame(0.0f, 0.0f);
        fade.InsertKeyFrame(1.0f, 1.0f);
        fade.Duration(std::chrono::milliseconds(140));
        m_root.StartAnimation(L"Scale", scale);
        m_root.StartAnimation(L"Opacity", fade);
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

    // The glass follows what is behind it, at most ~30 times a second.
    void Queue() {
        if (m_shown && !m_queued) m_queued = PostMessageW(m_hwnd, kRedrawMessage, 0, 0) != FALSE;
    }

    LRESULT Proc(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case kRedrawMessage: {
                m_queued = false;
                if (!m_shown) return 0;
                ULONGLONG now = GetTickCount64();
                if (now - m_drawnAt < 33) {
                    SetTimer(m_hwnd, kRedrawTimer, 33, nullptr);
                    return 0;
                }
                m_drawnAt = now;
                if (m_shown) m_glass->Redraw();
                return 0;
            }
            case kIconMessage: OnIcon(reinterpret_cast<IconDone*>(lp)); return 0;
            case kFilesChanged: RefreshFiles(); return 0;
            case WM_CONTEXTMENU: ContextMenu({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}); return 0;
            case WM_MOUSEMOVE: {
                if (!m_tracking) {
                    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, m_hwnd, 0};
                    m_tracking = TrackMouseEvent(&track) != FALSE;
                }
                int i = CellAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
                if (i != m_hover) {
                    m_hover = i;
                    Layout();
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                m_tracking = false;
                m_hover = -1;
                Layout();
                return 0;
            case WM_MOUSEWHEEL: {
                float most = std::max(0.0f, m_contentH - m_h);
                m_scroll = std::clamp(m_scroll - GET_WHEEL_DELTA_WPARAM(wp) / 120.0f * Px(kCellH * 0.7f), 0.0f, most);
                m_hover = -1;
                Layout();
                return 0;
            }
            case WM_LBUTTONUP: {
                int i = CellAt(static_cast<float>(GET_X_LPARAM(lp)), static_cast<float>(GET_Y_LPARAM(lp)));
                float x = static_cast<float>(GET_X_LPARAM(lp)), y = static_cast<float>(GET_Y_LPARAM(lp)), margin = Px(kMargin);
                if (i >= 0) {
                    CatalogItem item = m_cells[i].item;
                    m_previous = nullptr;  // the item opened comes to the front
                    Close();
                    OpenCatalogItem(item);
                } else if (x < margin || x > margin + m_w || y < margin || y > margin + m_h) {
                    Close();  // the transparent margin around the glass
                }
                return 0;
            }
            case WM_KEYDOWN:
                if (wp == VK_ESCAPE) Close();
                return 0;
            case kCloseMessage:
                if (!m_inMenu) Close();
                return 0;
            case WM_ACTIVATE:
                if (LOWORD(wp) == WA_INACTIVE && !m_inMenu) Close();
                return 0;
            case WM_TIMER:
                if (wp == HiddenCapture::kReleaseTimer) m_hiddenCapture.OnTimer(m_hwnd, *m_behind);
                if (wp == kRedrawTimer) {
                    KillTimer(m_hwnd, kRedrawTimer);
                    Queue();
                }
                return 0;
        }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto self = static_cast<DesktopStack*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto self = reinterpret_cast<DesktopStack*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->m_target) return DefWindowProcW(hwnd, msg, wp, lp);
        return Guarded(L"Desktop", hwnd, msg, wp, lp, [&] { return self->Proc(msg, wp, lp); });
    }

    Gpu const& m_gpu;
    HWND m_hwnd = nullptr;
    float m_scale = 1, m_w = 0, m_h = 0, m_contentH = 0, m_scroll = 0;
    FolderRim m_rim;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr}, m_viewport{nullptr}, m_content{nullptr}, m_frostLayer{nullptr};
    std::unique_ptr<TextFrost> m_frost;
    wuc::SpriteVisual m_veil{nullptr}, m_hoverPlate{nullptr}, m_title{nullptr};
    std::function<std::vector<CatalogItem>()> m_source;  // (UseSource: another folder than the desktop)
    std::wstring m_titleText;
    bool m_above = false;
    float m_halo = 0.22f;  // the labels' soft halo, from the backdrop
    wuc::CompositionRoundedRectangleGeometry m_veilShape{nullptr}, m_hoverShape{nullptr};
    std::unique_ptr<BehindWindows> m_behind;
    HiddenCapture m_hiddenCapture;
    std::unique_ptr<LiquidGlass> m_glass;
    std::vector<Cell> m_cells;
    std::shared_ptr<IconMailbox> m_icons = std::make_shared<IconMailbox>();
    winrt::com_ptr<DesktopFileDrop> m_drop;
    std::unique_ptr<DesktopWatch> m_watch;
    int m_iconSize = 0;
    bool m_watchingShelf = false, m_dropActive = false, m_inMenu = false;
    HWND m_previous = nullptr;  // in front before it opened
    POINT m_window{}, m_panel{};
    int m_windowW = 0;
    GlassOpening m_opening;
    D2D1_POINT_2F m_openAnchor{};
    ULONGLONG m_closedAt = 0, m_drawnAt = 0;
    int m_hover = -1;
    bool m_shown = false, m_queued = false, m_tracking = false, m_light = true;
};

}  // namespace ydesk
