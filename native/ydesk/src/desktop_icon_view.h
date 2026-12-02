#pragma once

#include "desktop_files.h"
#include "desktop_watch.h"
#include "gpu.h"

#include <windowsx.h>

namespace ydesk {

// Only the icon cells receive input. Explorer still owns the wallpaper, empty
// desktop context menu, and all file storage.
class DesktopIconView {
public:
    explicit DesktopIconView(Gpu const& gpu, std::vector<std::wstring> folders = DesktopFolders())
        : m_gpu(gpu), m_folders(std::move(folders)) {}
    ~DesktopIconView() { Close(); }

    bool Apply(HWND desktop, bool apps, bool files) {
        if (!desktop || (!apps && !files)) { Close(); return false; }
        if (desktop != m_desktop || !IsWindow(m_hwnd)) {
            Close();
            WNDCLASSEXW wc{sizeof(wc)};
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpfnWndProc = Proc;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = L"YDeskDesktopIconView";
            wc.style = CS_DBLCLKS;
            RegisterClassExW(&wc);
            m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOPARENTNOTIFY, wc.lpszClassName,
                L"YDesk Desktop Icons", WS_CHILD, 0, 0, 1, 1, desktop, nullptr, wc.hInstance, this);
            if (!m_hwnd) return false;
            winrt::com_ptr<interop::ICompositorDesktopInterop> compositor;
            if (FAILED(winrt::get_unknown(m_gpu.Compositor())->QueryInterface(interop::IID_ICompositorDesktopInterop, compositor.put_void())) ||
                FAILED(compositor->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)))) {
                Close();
                return false;
            }
            m_root = m_gpu.Compositor().CreateContainerVisual();
            m_target.Root(m_root);
            m_desktop = desktop;
        }
        if (apps != m_apps || files != m_files || !m_watch) {
            m_apps = apps;
            m_files = files;
            m_watch.reset();
            auto hwnd = m_hwnd;
            m_watch = std::make_unique<DesktopWatch>(m_folders, [hwnd] { PostMessageW(hwnd, kRefresh, 0, 0); }, false, false);
            Refresh();
        } else {
            Reflow();
        }
        return m_hwnd != nullptr;
    }

    void Show(bool visible) {
        if (m_hwnd && (IsWindowVisible(m_hwnd) != FALSE) != visible)
            ShowWindow(m_hwnd, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    }

    void Close() {
        m_watch.reset();
        if (m_hwnd && IsWindow(m_hwnd)) DestroyWindow(m_hwnd);
        m_hwnd = m_desktop = nullptr;
        m_root = nullptr;
        m_target = nullptr;
        m_icons.clear();
        m_items.clear();
        m_work = {};
        m_selected = m_pressed = -1;
    }

private:
    static constexpr UINT kRefresh = WM_APP + 1, kIcons = WM_APP + 2;
    static constexpr UINT_PTR kLoadMore = 1;
    struct Cell { RECT rect; wuc::SpriteVisual icon{nullptr}; wuc::SpriteVisual highlight{nullptr}; };

    void Refresh() {
        auto next = SelectDesktopIcons(LoadDesktopItems(m_folders, false), m_apps, m_files);
        if (next.size() == m_items.size() && std::equal(next.begin(), next.end(), m_items.begin(), [](auto const& a, auto const& b) {
            return a.launch == b.launch && a.name == b.name;
        })) {
            Reflow();
            return;
        }
        m_items = std::move(next);
        Reflow(true);
    }

    void Reflow(bool force = false) {
        MONITORINFO monitor{sizeof(monitor)};
        POINT primary{};
        if (!GetMonitorInfoW(MonitorFromPoint(primary, MONITOR_DEFAULTTOPRIMARY), &monitor)) return;
        RECT work = monitor.rcWork;
        MapWindowPoints(nullptr, m_desktop, reinterpret_cast<POINT*>(&work), 2);
        auto dpi = std::max(96u, GetDpiForWindow(m_hwnd));
        if (!force && dpi == m_dpi && EqualRect(&work, &m_work)) return;
        m_work = work;
        m_dpi = dpi;
        m_pressed = m_selected = -1;
        auto px = [&](int dip) { return MulDiv(dip, dpi, 96); };
        int w = work.right - work.left, h = work.bottom - work.top, cellW = px(92), cellH = px(86);
        int rows = std::max(1, (h - px(12)) / cellH);
        int columns = std::max(1, (w - px(12)) / cellW);
        m_iconPx = px(48);
        m_root.Children().RemoveAll();
        m_icons.clear();
        m_next = 0;
        KillTimer(m_hwnd, kLoadMore);
        auto const& c = m_gpu.Compositor();
        HRGN region = CreateRectRgn(0, 0, 0, 0);
        size_t count = std::min(m_items.size(), static_cast<size_t>(rows) * columns);
        for (size_t i = 0; i < count; ++i) {
            int x = px(6) + static_cast<int>(i / rows) * cellW;
            int y = px(6) + static_cast<int>(i % rows) * cellH;
            auto piece = CreateRectRgn(x + px(3), y, x + cellW - px(3), y + cellH - px(4));
            CombineRgn(region, region, piece, RGN_OR);
            DeleteObject(piece);
            Cell cell{{x + px(3), y, x + cellW - px(3), y + cellH - px(4)}};
            cell.highlight = c.CreateSpriteVisual();
            cell.highlight.Offset({static_cast<float>(cell.rect.left), static_cast<float>(y), 0});
            cell.highlight.Size({static_cast<float>(cell.rect.right - cell.rect.left), static_cast<float>(cell.rect.bottom - y)});
            cell.highlight.Brush(c.CreateColorBrush(Argb(0x447DADDC)));
            cell.highlight.IsVisible(false);
            m_root.Children().InsertAtTop(cell.highlight);
            cell.icon = c.CreateSpriteVisual();
            cell.icon.Size({static_cast<float>(m_iconPx), static_cast<float>(m_iconPx)});
            cell.icon.Offset({static_cast<float>(x + (cellW - m_iconPx) / 2), static_cast<float>(y + px(3)), 0});
            m_root.Children().InsertAtTop(cell.icon);
            auto text = m_gpu.MakeLabel(m_items[i].name, px(12), cellW - px(8), D2D1::ColorF(1, 1, 1));
            if (text.surface) {
                auto caption = c.CreateSpriteVisual();
                auto brush = c.CreateSurfaceBrush(text.surface);
                caption.Brush(brush);
                caption.Size({text.width, text.height});
                caption.Offset({std::round(x + (cellW - text.width) / 2), static_cast<float>(y + px(53)), 0});
                auto shadow = c.CreateDropShadow();
                shadow.Mask(brush);
                shadow.Color(Argb(0xEE000000));
                shadow.BlurRadius(px(5));
                shadow.Offset({0, static_cast<float>(px(1)), 0});
                caption.Shadow(shadow);
                m_root.Children().InsertAtTop(caption);
            }
            m_icons.push_back(std::move(cell));
        }
        if (!SetWindowRgn(m_hwnd, region, TRUE)) DeleteObject(region);
        SetWindowPos(m_hwnd, HWND_TOP, work.left, work.top, w, h, SWP_NOACTIVATE);
        if (count) PostMessageW(m_hwnd, kIcons, 0, 0);
    }

    void LoadIcons() {
        for (unsigned batch = 0; batch < 4 && m_next < m_icons.size(); ++batch, ++m_next) {
            auto const& item = m_items[m_next];
            HBITMAP bitmap = IsDesktopApplication(item) ? LoadLauncherIcon(item.iconSource, 128) : LoadStackIcon(item.iconSource, 96);
            if (!bitmap) continue;
            auto surface = m_gpu.SurfaceFromBitmap(bitmap, m_iconPx);
            DeleteObject(bitmap);
            auto brush = m_gpu.Compositor().CreateSurfaceBrush(surface);
            brush.BitmapInterpolationMode(wuc::CompositionBitmapInterpolationMode::Linear);
            m_icons[m_next].icon.Brush(brush);
        }
        if (m_next < m_icons.size()) SetTimer(m_hwnd, kLoadMore, 20, nullptr);
    }

    int At(POINT at) const {
        auto item = std::find_if(m_icons.begin(), m_icons.end(), [&](Cell const& cell) { return PtInRect(&cell.rect, at); });
        return item == m_icons.end() ? -1 : static_cast<int>(item - m_icons.begin());
    }

    void Drag(std::wstring const& path) {
        PIDLIST_ABSOLUTE id = nullptr;
        if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &id, 0, nullptr))) return;
        PCIDLIST_ABSOLUTE ids[]{id};
        winrt::com_ptr<IShellItemArray> items;
        auto result = SHCreateShellItemArrayFromIDLists(1, ids, items.put());
        CoTaskMemFree(id);
        winrt::com_ptr<IDataObject> data;
        if (SUCCEEDED(result) && SUCCEEDED(items->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(data.put())))) {
            DWORD effect = 0;
            SHDoDragDrop(m_hwnd, data.get(), nullptr, DROPEFFECT_MOVE | DROPEFFECT_COPY | DROPEFFECT_LINK, &effect);
        }
    }

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE)
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto self = reinterpret_cast<DesktopIconView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        return Guarded(L"Desktop icons", hwnd, msg, wp, lp, [&]() -> LRESULT {
            POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            switch (msg) {
            case kRefresh: self->Refresh(); return 0;
            case kIcons: self->LoadIcons(); return 0;
            case WM_TIMER:
                if (wp == kLoadMore) { KillTimer(hwnd, wp); self->LoadIcons(); return 0; }
                break;
            case WM_LBUTTONDOWN:
                self->m_pressed = self->At(at);
                self->m_press = at;
                if (self->m_selected >= 0) self->m_icons[self->m_selected].highlight.IsVisible(false);
                self->m_selected = self->m_pressed;
                if (self->m_selected >= 0) self->m_icons[self->m_selected].highlight.IsVisible(true);
                if (self->m_pressed >= 0) SetCapture(hwnd);
                return 0;
            case WM_LBUTTONDBLCLK:
                if (int item = self->At(at); item >= 0) OpenCatalogItem(self->m_items[item]);
                return 0;
            case WM_MOUSEMOVE:
                if (self->m_pressed >= 0 && (wp & MK_LBUTTON) &&
                    (std::abs(at.x - self->m_press.x) >= GetSystemMetrics(SM_CXDRAG) ||
                     std::abs(at.y - self->m_press.y) >= GetSystemMetrics(SM_CYDRAG))) {
                    auto path = self->m_items[self->m_pressed].launch;
                    self->m_pressed = -1;
                    ReleaseCapture();
                    self->Drag(path);
                }
                return 0;
            case WM_LBUTTONUP: if (GetCapture() == hwnd) ReleaseCapture(); return 0;
            case WM_CAPTURECHANGED: self->m_pressed = -1; return 0;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        });
    }

    Gpu const& m_gpu;
    std::vector<std::wstring> m_folders;
    HWND m_hwnd = nullptr, m_desktop = nullptr;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr};
    std::unique_ptr<DesktopWatch> m_watch;
    std::vector<CatalogItem> m_items;
    std::vector<Cell> m_icons;
    RECT m_work{};
    POINT m_press{};
    size_t m_next = 0;
    UINT m_dpi = 96;
    int m_iconPx = 48, m_selected = -1, m_pressed = -1;
    bool m_apps = false, m_files = false;
};

} // namespace ydesk
