// The left end of the menu bar (the Windows taskbar, moved to the top and
// reduced to its tray), like the menu extras of a Mac: Task Manager, the
// Desktop folder (what is on the desktop, in a glass box), then the tray
// apps the user put there. Clicking one of those opens the app's own tray
// menu, as a right-click on its tray icon does (through the y-tray-menu
// Windhawk mod in Explorer); an app that is not running is started instead.
// Right-click the strip to choose the apps (from those Windows lists in the
// tray settings). A small window laid over the empty left part of the bar;
// it is there only while the taskbar is at the top, in the bar's light or
// dark ink.
#pragma once

#include "desktop_stack.h"
#include "dock_pins.h"
#include "glass_menu.h"
#include "log.h"
#include "tray_bridge.h"
#include "strings.h"
#include "window_order.h"

#include <shellapi.h>
#include <tlhelp32.h>
#include <windowsx.h>

#include <fstream>

namespace ydesk {

// A program Windows has seen put an icon in the tray (Settings > Personalization
// > Taskbar > Other system tray icons), from its own record.
struct TrayProgram {
    std::wstring path, name;
};

// "{known folder id}\rest" as Windows writes it, as a real path.
inline std::wstring ExpandKnownFolder(std::wstring const& path) {
    if (path.size() < 39 || path[0] != L'{' || path[37] != L'}') return path;
    GUID id{};
    if (FAILED(CLSIDFromString(path.substr(0, 38).c_str(), &id))) return path;
    wchar_t* base = nullptr;
    std::wstring result = path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &base))) result = std::wstring(base) + path.substr(38);
    CoTaskMemFree(base);
    return result;
}

inline std::vector<TrayProgram> LoadTrayPrograms() {
    std::vector<TrayProgram> programs;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\NotifyIconSettings", 0, KEY_READ, &key) != ERROR_SUCCESS) return programs;
    wchar_t sub[64];
    for (DWORD i = 0;; i++) {
        DWORD length = 64;
        if (RegEnumKeyExW(key, i, sub, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        wchar_t path[MAX_PATH]{}, tip[256]{};
        DWORD size = sizeof(path);
        if (RegGetValueW(key, sub, L"ExecutablePath", RRF_RT_REG_SZ, nullptr, path, &size) != ERROR_SUCCESS) continue;
        size = sizeof(tip);
        RegGetValueW(key, sub, L"InitialTooltip", RRF_RT_REG_SZ, nullptr, tip, &size);
        std::wstring full = ExpandKnownFolder(path);
        std::error_code ec;
        if (!std::filesystem::exists(full, ec)) continue;
        if (std::any_of(programs.begin(), programs.end(), [&](TrayProgram const& p) { return _wcsicmp(p.path.c_str(), full.c_str()) == 0; })) continue;
        AppEntry app;
        app.targetPath = Lower(full);
        app.name = ProgramDescription(full);
        if (app.name.empty()) app.name = *tip ? std::wstring(tip) : std::filesystem::path(full).stem().wstring();
        programs.push_back({full, PreferredName(app)});
    }
    RegCloseKey(key);
    std::sort(programs.begin(), programs.end(), [](auto const& a, auto const& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
    return programs;
}

// The program file names of the running processes, lower case.
inline std::vector<std::wstring> RunningPrograms() {
    std::vector<std::wstring> names;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return names;
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) names.push_back(Lower(entry.szExeFile));
    CloseHandle(snapshot);
    return names;
}

inline bool ProgramRunning(std::wstring const& path, std::vector<std::wstring> const& running) {
    std::wstring file = Lower(std::filesystem::path(path).filename().wstring());
    return std::find(running.begin(), running.end(), file) != running.end();
}

inline bool ProgramRunning(std::wstring const& path) {
    auto running = RunningPrograms();
    return running.empty() || ProgramRunning(path, running);  // no list: let the tray decide
}

class MenuBarLeft {
public:
    static constexpr wchar_t kClassName[] = L"YDeskMenuBar";

    MenuBarLeft(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance) : m_gpu(gpu) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &MenuBarLeft::StaticProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kClassName, L"YDesk Menu Bar",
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
        m_hover = c.CreateSpriteVisual();
        m_hoverShape = c.CreateRoundedRectangleGeometry();
        m_hover.Clip(c.CreateGeometricClip(m_hoverShape));
        m_hover.Opacity(0);
        m_root.Children().InsertAtTop(m_hover);
        m_menu = std::make_unique<GlassMenu>(gpu, wallpaper, instance, Material::Folder);  // the Apps folders' material
        m_desktop = std::make_unique<DesktopStack>(gpu, wallpaper, instance);
        LoadPins();
        Rebuild();
        SetTimer(m_hwnd, kFollowTimer, 400, nullptr);
        Follow();
    }

    ~MenuBarLeft() { DestroyWindow(m_hwnd); }

    // Hidden with the dock while a full-screen app is in front.
    void SetFullscreen(bool fullscreen) {
        m_fullscreen = fullscreen;
        Follow();
    }

private:
    static constexpr UINT_PTR kFollowTimer = 1;
    static constexpr ULONG_PTR kTrayAsk = 0x5944544D;  // 'YDTM', read by the y-tray-menu mod
    static constexpr float kSlot = 30, kGlyph = 15, kAppIcon = 18;  // dips
    enum class Kind { TaskManager, Desktop, Glass, App };

    struct Item {
        Kind kind;
        std::wstring program;
        wuc::SpriteVisual icon{nullptr};
    };

    float Px(float d) const { return d * m_scale; }

    static bool LightTheme() {
        DWORD light = 1, size = sizeof(light);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"SystemUsesLightTheme",
                     RRF_RT_REG_DWORD, nullptr, &light, &size);
        return light != 0;
    }

    static std::filesystem::path PinsPath() { return YDeskDataDir() / L"menu-bar.tsv"; }

    void LoadPins() {
        m_pins.clear();
        std::ifstream file(PinsPath(), std::ios::binary);
        std::string line;
        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty() && line[0] != '#') m_pins.push_back(Wide(line));
        }
    }

    void SavePins() {
        std::ofstream file(PinsPath(), std::ios::binary | std::ios::trunc);
        file << "# YDesk menu bar: tray apps shown at its left, one program path per line\n";
        for (auto const& pin : m_pins) file << Utf8(pin) << "\n";
    }

    // Monochrome glyphs (Segoe Fluent Icons) for Task Manager and the
    // Desktop folder, in the bar's ink; the pinned apps' own icons.
    void Rebuild() {
        auto const& c = m_gpu.Compositor();
        for (auto& item : m_items) m_root.Children().Remove(item.icon);
        m_items.clear();
        m_light = LightTheme();
        float ink = 0.99f;  // white glyphs, like the bar
        auto glyph = [&](wchar_t const* text) {
            auto visual = c.CreateSpriteVisual();
            auto t = m_gpu.MakeText(text, Px(kGlyph), D2D1::ColorF(ink, ink, ink, 0.92f), DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons");
            if (t.surface) {
                visual.Brush(c.CreateSurfaceBrush(t.surface));
                visual.Size({t.width, t.height});
            }
            return visual;
        };
        m_items.push_back({Kind::TaskManager, L"", glyph(L"")});
        m_items.push_back({Kind::Desktop, L"", glyph(L"")});
        // The glass button, showing its mode: half-filled circle (automatic), sun (light), moon (dark).
        static wchar_t const* const kModeGlyphs[] = {L"\xE793", L"\xE706", L"\xE708"};
        m_items.push_back({Kind::Glass, L"", glyph(kModeGlyphs[static_cast<int>(CurrentGlassMode())])});
        int px = static_cast<int>(std::ceil(Px(kAppIcon)));
        for (auto const& pin : m_pins) {
            Item item{Kind::App, pin, c.CreateSpriteVisual()};
            if (HBITMAP bitmap = LoadShellIcon(pin, std::max(px, 32))) {
                auto brush = c.CreateSurfaceBrush(m_gpu.SurfaceFromBitmap(bitmap, px));
                brush.Stretch(wuc::CompositionStretch::Uniform);
                item.icon.Brush(brush);
                DeleteObject(bitmap);
            }
            item.icon.Size({static_cast<float>(px), static_cast<float>(px)});
            m_items.push_back(std::move(item));
        }
        for (auto& item : m_items) m_root.Children().InsertAtTop(item.icon);
        m_hover.Brush(c.CreateColorBrush(Argb(m_light ? 0x26000000 : 0x2EFFFFFF)));
        m_placed = {};
    }

    D2D1_RECT_F Box(int i) const { return {i * Px(kSlot), Px(3), (i + 1) * Px(kSlot), m_height - Px(3)}; }

    // Lies over the left end of the taskbar while it is at the top.
    void Follow() {
        APPBARDATA abd{sizeof(abd)};
        Busy busy(L"SHAppBarMessage(ABM_GETTASKBARPOS) in menu bar");
        bool atTop = SHAppBarMessage(ABM_GETTASKBARPOS, &abd) && abd.rc.top <= 0 && abd.rc.bottom - abd.rc.top < abd.rc.right - abd.rc.left;
        if (!atTop || m_fullscreen) {
            if (IsWindowVisible(m_hwnd)) ShowWindow(m_hwnd, SW_HIDE);
            return;
        }
        if (LightTheme() != m_light) Rebuild();
        m_height = static_cast<float>(abd.rc.bottom - abd.rc.top);
        RECT want{abd.rc.left + static_cast<LONG>(Px(6)), abd.rc.top,
                  abd.rc.left + static_cast<LONG>(Px(6) + m_items.size() * Px(kSlot)), abd.rc.bottom};
        bool covered = IsAbove(ExplorerTaskbar(), m_hwnd);  // the taskbar rises when clicked
        if (!EqualRect(&m_placed, &want) || !IsWindowVisible(m_hwnd) || covered) {
            SetWindowPos(m_hwnd, HWND_TOPMOST, want.left, want.top, want.right - want.left, want.bottom - want.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            m_placed = want;
        }
        Layout();
    }

    void Layout() {
        for (size_t i = 0; i < m_items.size(); i++) {
            auto b = Box(static_cast<int>(i));
            auto s = m_items[i].icon.Size();
            m_items[i].icon.Offset({std::round((b.left + b.right - s.x) / 2), std::round((m_height - s.y) / 2), 0});
        }
        if (m_hot >= 0) {
            auto b = Box(m_hot);
            m_hover.Offset({b.left, b.top, 0});
            m_hover.Size({b.right - b.left, b.bottom - b.top});
            m_hoverShape.Size({b.right - b.left, b.bottom - b.top});
            m_hoverShape.CornerRadius({Px(7), Px(7)});
        }
        m_hover.Opacity(m_hot >= 0 ? 1.0f : 0.0f);
    }

    int ItemAt(int x) const {
        int i = static_cast<int>(x / Px(kSlot));
        return i >= 0 && i < static_cast<int>(m_items.size()) ? i : -1;
    }

    POINT Below(int i) const {
        auto b = Box(i);
        return {m_placed.left + static_cast<LONG>(b.left), m_placed.bottom};
    }

    void Activate(int i) {
        Item const& item = m_items[i];
        if (item.kind == Kind::TaskManager) {
            ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL);
        } else if (item.kind == Kind::Desktop) {
            m_desktop->Toggle(Below(i));
        } else if (item.kind == Kind::Glass) {
            ShowGlassModes(Below(i));
        } else if (!ProgramRunning(item.program)) {
            ShellExecuteW(nullptr, L"open", item.program.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else {
            // We just had the click, so the app may take the foreground for its menu.
            AllowSetForegroundWindow(ASFW_ANY);
            struct { LONG x, y; wchar_t program[MAX_PATH]; } ask{};
            auto b = Box(i);
            ask.x = m_placed.left + static_cast<LONG>(b.left);
            ask.y = m_placed.bottom;
            wcsncpy_s(ask.program, item.program.c_str(), _TRUNCATE);
            COPYDATASTRUCT data{kTrayAsk, sizeof(ask), &ask};
            DWORD_PTR ignored = 0;
            SendMessageTimeoutW(ExplorerTaskbar(), WM_COPYDATA, reinterpret_cast<WPARAM>(m_hwnd), reinterpret_cast<LPARAM>(&data),
                                SMTO_ABORTIFHUNG, 1000, &ignored);
        }
    }

    bool Pinned(std::wstring const& path) const {
        return std::any_of(m_pins.begin(), m_pins.end(), [&](std::wstring const& p) { return _wcsicmp(p.c_str(), path.c_str()) == 0; });
    }

    // The glass button's menu: automatic (by what is behind), light or dark,
    // for every YDesk glass surface from its next opening on.
    void ShowGlassModes(POINT at) {
        int current = static_cast<int>(CurrentGlassMode());
        std::vector<MenuItem> items;
        items.push_back(MenuItem::Header(Ui().glassLook));
        for (int mode = 0; mode < 3; mode++) items.push_back(MenuItem::Command(Ui().glassModes[mode], mode + 1, mode == current));
        m_menu->ShowAbove(std::move(items), at, [this](int id) {
            if (id < 1 || id > 3) return;
            SetGlassMode(static_cast<GlassMode>(id - 1));
            Log(L"Glass mode set to %d by the menu bar button", id - 1);
            Rebuild();
            Follow();
        }, false, true);
    }

    // Which tray apps the strip shows: of those Windows has seen in the tray,
    // the ones running now (and any already shown), not Windows' own parts.
    void ShowChoices(POINT at) {
        wchar_t windows[MAX_PATH]{};
        GetWindowsDirectoryW(windows, MAX_PATH);
        std::wstring system = Lower(windows) + L"\\";
        auto running = RunningPrograms();
        m_choices.clear();
        for (auto& program : LoadTrayPrograms()) {
            bool shown = Pinned(program.path);
            if (!shown && (Lower(program.path).starts_with(system) || !ProgramRunning(program.path, running))) continue;
            auto same = std::find_if(m_choices.begin(), m_choices.end(), [&](TrayProgram const& c) { return c.name == program.name; });
            if (same != m_choices.end()) {
                if (shown) *same = std::move(program);  // one line per name: the one shown, else the first
                continue;
            }
            if (m_choices.size() < 24) m_choices.push_back(std::move(program));
        }
        std::vector<MenuItem> items;
        items.push_back(MenuItem::Header(Ui().menuBarItems));
        for (size_t i = 0; i < m_choices.size(); i++) items.push_back(MenuItem::Command(m_choices[i].name, static_cast<int>(i) + 1, Pinned(m_choices[i].path)));
        m_menu->ShowAbove(std::move(items), at, [this](int id) {
            if (id < 1 || id > static_cast<int>(m_choices.size())) return;
            auto const& path = m_choices[id - 1].path;
            auto it = std::find_if(m_pins.begin(), m_pins.end(), [&](std::wstring const& p) { return _wcsicmp(p.c_str(), path.c_str()) == 0; });
            if (it != m_pins.end()) {
                m_pins.erase(it);
            } else {
                m_pins.push_back(path);
            }
            SavePins();
            Rebuild();
            Follow();
        }, false, true);
    }

    LRESULT Proc(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
            case WM_MOUSEMOVE: {
                if (!m_tracking) {
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, m_hwnd, 0};
                    m_tracking = TrackMouseEvent(&tme) != FALSE;
                }
                int hot = ItemAt(GET_X_LPARAM(lp));
                if (hot != m_hot) {
                    m_hot = hot;
                    Layout();
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                m_tracking = false;
                m_hot = -1;
                Layout();
                return 0;
            case WM_LBUTTONUP: {
                int i = ItemAt(GET_X_LPARAM(lp));
                if (i >= 0) Activate(i);
                return 0;
            }
            case WM_RBUTTONUP: {
                POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ClientToScreen(m_hwnd, &at);
                ShowChoices({at.x, m_placed.bottom});
                return 0;
            }
            case WM_TIMER: Follow(); return 0;
            case WM_SETTINGCHANGE:
            case WM_DISPLAYCHANGE: Follow(); return 0;
        }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto self = static_cast<MenuBarLeft*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto self = reinterpret_cast<MenuBarLeft*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->m_target) return DefWindowProcW(hwnd, msg, wp, lp);
        return Guarded(L"MenuBar", hwnd, msg, wp, lp, [&] { return self->Proc(msg, wp, lp); });
    }

    Gpu const& m_gpu;
    HWND m_hwnd = nullptr;
    float m_scale = 1, m_height = 30;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr};
    wuc::SpriteVisual m_hover{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_hoverShape{nullptr};
    std::unique_ptr<GlassMenu> m_menu;
    std::unique_ptr<DesktopStack> m_desktop;
    std::vector<Item> m_items;
    std::vector<std::wstring> m_pins;
    std::vector<TrayProgram> m_choices;
    RECT m_placed{};
    int m_hot = -1;
    bool m_tracking = false, m_light = true, m_fullscreen = false;
};

}  // namespace ydesk
