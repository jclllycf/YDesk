// One lazily-created settings window, using Start's live window backdrop and
// tinted PanelStyle material. No resident polling or separate web runtime.
#pragma once
#include "settings_app.h"
#include "module_catalog.h"
#include "json_patch.h"
#include "tool_usage.h"
#include "package_module.h"
#include "adaptive_material.h"
#include "behind_windows.h"
#include "glass_menu.h"
#include "launchpad_material.h"
#include "liquid_glass.h"
#include "productivity_tools.h"
#include "provider_status.h"
#include "settings_model.h"
#include "text_frost.h"
#include <windowsx.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ydesk {
class SettingsPanel {
public:
    SettingsPanel(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance)
        : m_gpu(gpu), m_wallpaper(wallpaper), m_instance(instance), m_model(SettingsPath()) {}
    ~SettingsPanel() {
        *m_alive = false;
        if (m_behind) { m_behind->onChange = {}; m_behind->SetSuspended(true); m_behind->Clear(); }
        if (m_hwnd) DestroyWindow(m_hwnd);
    }
    SettingsPanel(SettingsPanel const&) = delete;
    SettingsPanel& operator=(SettingsPanel const&) = delete;
    std::function<void(std::wstring const&)> onChanged;
    std::function<void()> onRestart, onRestartAll, onEditApps, onArrangeTray, onHidden;
    HWND Hwnd() const { return m_hwnd; }
    bool Visible() const { return m_shown; }
    void Show(std::wstring page = L"") {
        if (!m_shown) { if (!m_model.Dirty()) m_model.Reload(); m_focus = -1; }
        if (!page.empty()) {
            static wchar_t const* pages[] = {L"general", L"appearance", L"dock", L"statusbar", L"tools"};
            for (int i = 0; i < 5; ++i) if (page == pages[i]) m_page = i;
            if (iswdigit(page[0])) { m_page = _wtoi(page.c_str()); m_scroll = 0; }  // a tool's page by number (100+)
        }
        EnsureWindow();
        m_previous = GetForegroundWindow() != m_hwnd ? GetForegroundWindow() : m_previous;
        RefreshProviders();
        try {
            Place();
            m_shown = true;
            Render();
            SetTimer(m_hwnd, kLiveTimer, 250, nullptr);
        } catch (...) {
            // A failed first frame must not leave hidden WGC sessions active.
            m_shown = false;
            ShowWindow(m_hwnd, SW_HIDE);
            if (m_behind) m_behind->SetSuspended(true);
            PostMessageW(m_hwnd, kReleaseBackdrop, 0, 0);
            throw;
        }
        ShowWindow(m_hwnd, SW_SHOWNORMAL);
        SetForegroundWindow(m_hwnd);
        SetFocus(m_hwnd);
    }
    // Another page, in the open window (a second launch to a page).
    void ShowPage(std::wstring page) {
        static wchar_t const* pages[] = {L"general", L"appearance", L"dock", L"statusbar", L"tools"};
        for (int i = 0; i < 5; ++i) if (page == pages[i]) { m_page = i; m_scroll = 0; m_focus = -1; }
        if (!page.empty() && iswdigit(page[0])) { m_page = _wtoi(page.c_str()); m_scroll = 0; m_focus = -1; }
        Render();
    }
    void Hide() {
        if (!m_shown) return;
        // Drafts survive programmatic hiding (for example opening a tool).
        HandBack(m_hwnd, m_previous);
        m_shown = false;
        KillTimer(m_hwnd, kLiveTimer);
        ShowWindow(m_hwnd, SW_HIDE);
        if (onHidden) onHidden();
        // Stop copying immediately. Release sessions on our next UI message,
        // outside any activation/capture callback that initiated Hide().
        if (m_behind) m_behind->SetSuspended(true);
        PostMessageW(m_hwnd, kReleaseBackdrop, 0, 0);
    }
private:
#ifdef YDESK_PREVIEW
    friend struct SettingsPanelLifecycleTest;
#endif
    enum class RowKind { Setting, Action, Group, Tool, Note, Module, Header };
    struct Row {
        RowKind kind = RowKind::Note;
        std::wstring id, title, detail;
        ProductivityTool const* tool = nullptr;
        std::function<void()> action;
        float height = 76;
    };
    struct Hit {
        D2D1_RECT_F rect{};
        std::function<void(int)> activate;
        float contentY = -1;
        bool adjustable = false;
        std::wstring sw;  // a switch: the setting it flips (its knob turns into a lens while held)
    };
    static constexpr UINT kRedraw = WM_APP + 61, kReleaseBackdrop = WM_APP + 62;
    static constexpr float kPad = 14;  // (the soft lift only: the window region below makes everything outside it not part of the window)
    Gpu const& m_gpu;
    WallpaperSource& m_wallpaper;
    HINSTANCE m_instance{};
    HWND m_hwnd{}, m_previous{};
    SettingsModel m_model;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::unique_ptr<BehindWindows> m_behind;
    std::unique_ptr<LiquidGlass> m_glass;
    std::unique_ptr<TextFrost> m_frost;
    winrt::Windows::UI::Composition::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr}, m_content{nullptr}, m_body{nullptr};
    wuc::SpriteVisual m_veil{nullptr};
    wuc::CompositionRoundedRectangleGeometry m_veilShape{nullptr};
    FolderRim m_rim;
    Backdrop m_backdrop;
    std::vector<Hit> m_hits;
    std::vector<Row> m_rows;
    RECT m_window{};
    float m_bodyTop = 120, m_bodyBottom = 600;
    float m_scale = 1, m_width = 800, m_height = 640, m_nav = 178, m_scroll = 0, m_contentHeight = 0, m_halo = 0.22f;
    int m_page = 0, m_focus = -1, m_pressed = -1, m_hover = -1;
    bool m_maximized = false;
    bool m_dragMoved = false;
    float m_animFromOffset = 0, m_dragStartX = 0, m_dragDX = 0, m_lensBaseX = 0, m_lensTop = 0, m_lensRest = 0;
    wuc::ContainerVisual m_lens{nullptr};  // the held knob (a lens), moved directly while dragged
    std::wstring m_animSwitch, m_pressedSwitch;  // the switch whose knob springs across now / is held
    std::wstring m_capturing;  // setting id whose shortcut is being captured
    int m_snapWant = -1; bool m_explorerPending = false;
    bool m_shown = false, m_restartPending = false, m_rendering = false, m_queued = false, m_placing = false;
    bool m_powerInstalled = false, m_powerRunning = false, m_windhawkRunning = false;
    std::wstring m_providerSummary;
    unsigned long long m_powerPrivate = 0, m_adapterPrivate = 0;
    size_t m_powerProcesses = 0, m_adapterProcesses = 0;
    int m_wheelState = -1, m_folderState = -1;
    std::wstring m_error, m_providerNotice;

    float Px(float n) const { return n * m_scale; }
    float BodyH() const { return m_bodyBottom - m_bodyTop; }
    void EnsureWindow() {
        if (m_hwnd) return;
        WNDCLASSEXW wc{sizeof(wc)};
        wc.hInstance = m_instance; wc.lpfnWndProc = StaticProc; wc.lpszClassName = L"YDeskSettings";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassExW(&wc);
        HWND created = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_APPWINDOW, wc.lpszClassName,
            ToolText(L"YDesk Settings", L"YDesk 设置"), WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_THICKFRAME /* (no frame is drawn; it makes the Dock treat this as a normal window) */, 0, 0, 1, 1, nullptr, nullptr, m_instance, this);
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
        auto const& c = m_gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::Windows::UI::Composition::Desktop::DesktopWindowTarget target{nullptr};
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(created, FALSE, winrt::put_abi(target)));
        auto root = c.CreateContainerVisual(); target.Root(root);
        auto content = c.CreateContainerVisual(), body = c.CreateContainerVisual();
        std::weak_ptr<bool> alive = m_alive;
        auto queue = [this, alive] {
            auto life = alive.lock();
            if (life && *life && m_shown && !m_queued) { m_queued = true; PostMessageW(m_hwnd, kRedraw, 0, 0); }
        };
        auto behind = std::make_unique<BehindWindows>(m_gpu);
        behind->SetSuspended(true);
        behind->onChange = queue;
        m_wallpaper.Listen(queue);
        m_target = std::move(target); m_root = std::move(root);
        m_content = std::move(content); m_body = std::move(body);
        m_behind = std::move(behind);
        m_hwnd = created;
        pending.hwnd = nullptr;
    }
    void Place() {
        if (m_placing) return;
        m_placing = true;
        struct Reset { bool& value; ~Reset() { value = false; } } reset{m_placing};
        bool wasVisible = IsWindowVisible(m_hwnd) != FALSE;
        if (wasVisible) ShowWindow(m_hwnd, SW_HIDE);
        POINT cursor{}; GetCursorPos(&cursor);
        MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &mi);
        // Put the HWND on the selected monitor before reading its actual DPI.
        SetWindowPos(m_hwnd, nullptr, mi.rcWork.left, mi.rcWork.top, 1, 1, SWP_NOACTIVATE | SWP_NOZORDER);
        m_scale = std::max(1.0f, GetDpiForWindow(m_hwnd) / 96.0f);
        m_width = std::min(900.0f, (mi.rcWork.right - mi.rcWork.left) / m_scale - 32);
        m_height = std::min(660.0f, (mi.rcWork.bottom - mi.rcWork.top) / m_scale - 32);
        m_nav = m_width < 650 ? 142 : 204;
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
        m_window = {x, y, x + w, y + h};
        SetWindowPos(m_hwnd, HWND_TOP, x, y, w, h, SWP_NOACTIVATE);
        if (m_maximized) SetWindowRgn(m_hwnd, nullptr, FALSE);
        else {  // only the glass and its lift take clicks: the rounded outline of the panel plus the margin
            int round = static_cast<int>(Px(30 + kPad) * 2);
            SetWindowRgn(m_hwnd, CreateRoundRectRgn(0, 0, w + 1, h + 1, round, round), FALSE);
        }
        m_root.Size({static_cast<float>(w), static_cast<float>(h)});
        m_root.Children().RemoveAll();
        // Match Start exactly: no Apps wallpaper-only override or extra blur.
        LiquidStyle style = PanelStyle(30);
        style.shadowOpacity = 0.14f;  // (a soft lift, never a dark ring)
        style.shadowBlur = 12;
        style.shadowOffset = 4;
        m_glass = std::make_unique<LiquidGlass>(m_gpu, m_wallpaper, m_behind.get(), style, m_scale);
        m_root.Children().InsertAtTop(m_glass->Visual());
        auto const& c = m_gpu.Compositor();
        m_veil = c.CreateSpriteVisual();
        m_veilShape = c.CreateRoundedRectangleGeometry();
        m_veil.Clip(c.CreateGeometricClip(m_veilShape));
        m_veil.Offset({Px(kPad), Px(kPad), 0});
        m_veil.Size({Px(m_width), Px(m_height)});
        m_veilShape.Size({Px(m_width), Px(m_height)});
        m_veilShape.CornerRadius({Px(30), Px(30)});
        m_root.Children().InsertAtTop(m_veil);
        m_rim = {};
        if (!m_glass->OwnsRim()) {
            m_rim.Make(c, Px(1.2f));
            m_rim.Place(Px(kPad), Px(kPad), Px(m_width), Px(m_height), Px(30));
            m_root.Children().InsertAtTop(m_rim.visual);
        }
        m_root.Children().InsertAtTop(m_content);
        m_frost = std::make_unique<TextFrost>(m_gpu, m_scale);
        m_content.Offset({Px(kPad), Px(kPad), 0});
        UpdateBackdrop();
        m_glass->Layout(Px(kPad), Px(kPad), Px(m_width), Px(m_height), {x, y}, static_cast<float>(w), 1,
            x + Px(kPad), y + Px(kPad));
        if (wasVisible && m_shown) ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    }
    static constexpr UINT_PTR kBehindTimer = 7, kLiveTimer = 8;
    size_t m_underSig = 0; ULONGLONG m_lastSample = 0; bool m_samplePending = false;
    // A fingerprint of the windows under the panel (which, where): it changes when focus moves another window in front or
    // anything under the panel is opened, closed, moved or resized.
    size_t UnderSignature() const {
        size_t h = 1469598103934665603ull; RECT panel = PanelScreen(); int n = 0;
        for (HWND w = GetWindow(m_hwnd, GW_HWNDNEXT); w && n < 60; w = GetWindow(w, GW_HWNDNEXT)) {
            RECT r{}, x{};
            if (!IsWindowVisible(w) || IsIconic(w) || !GetWindowRect(w, &r) || !IntersectRect(&x, &r, &panel)) continue;
            for (size_t v : {reinterpret_cast<size_t>(w), static_cast<size_t>(r.left), static_cast<size_t>(r.top), static_cast<size_t>(r.right), static_cast<size_t>(r.bottom)}) h = (h ^ v) * 1099511628211ull;
            ++n;
        }
        return h;
    }
    // Every 250 ms while open: when what is under the panel changed, the captures are collected again (so a window that
    // was in front and is no longer does not linger in the glass), and how light it is there is read again (at most about
    // once a second, with the panel itself left out of the reading), so the glass follows light and dark backgrounds.
    void LiveTick() {
        if (!m_shown || !m_glass || !m_behind || IsIconic(m_hwnd) || m_placing || m_rendering) return;
        size_t sig = UnderSignature(); ULONGLONG now = GetTickCount64();
        if (sig != m_underSig) { m_underSig = sig; m_samplePending = true; RefreshBehind(); }
        if (!m_samplePending && now - m_lastSample < 6000) return;
        if (now - m_lastSample < 1000) return;
        m_samplePending = false; m_lastSample = now;
        RECT panel = PanelScreen();
        SetWindowDisplayAffinity(m_hwnd, 0x11 /* WDA_EXCLUDEFROMCAPTURE */);
        DwmFlush();
        Backdrop b = ReadBackdrop(panel);
        SetWindowDisplayAffinity(m_hwnd, 0);
        if (!b.valid) return;
        if (std::fabs(b.mean - m_backdrop.mean) < 0.04f && std::fabs(b.bright - m_backdrop.bright) < 0.04f && std::fabs(b.busy - m_backdrop.busy) < 0.02f) return;
        m_backdrop = b;
        ApplyMaterial();
        m_glass->Redraw();
        Render();
    }
    ULONGLONG m_lastBehind = 0;
    void LayoutGlass() {
        m_glass->Layout(Px(kPad), Px(kPad), Px(m_width), Px(m_height), {m_window.left, m_window.top},
            static_cast<float>(m_window.right - m_window.left), 1, m_window.left + Px(kPad), m_window.top + Px(kPad));
        m_glass->Redraw();
    }
    void RefreshBehind() {
        RECT panel = PanelScreen();
        m_behind->Update(m_hwnd, {panel.left - 8, panel.top - 8, panel.right + 8, panel.bottom + 8});
        m_glass->Redraw();
    }
    RECT PanelScreen() const {
        return {m_window.left + static_cast<LONG>(Px(kPad)), m_window.top + static_cast<LONG>(Px(kPad)),
            m_window.right - static_cast<LONG>(Px(kPad)), m_window.bottom - static_cast<LONG>(Px(kPad))};
    }
    void ApplyMaterial() {
        // Same solve, veil and text protection as StartPanel::Show; keep the
        // sampled look stable until this panel is opened/moved again.
        auto look = SolveGlass(Glass::Tinted, m_backdrop);
        // A reading surface: whatever is behind (a busy window, bright wallpaper), the words stay legible. A dark
        // veil of at least this strength, more frost under the words and a firmer halo.
        constexpr unsigned kReadingVeil = 0x1E;
        if ((look.veil >> 24) < kReadingVeil) look.veil = (kReadingVeil << 24) | 0x0C1018;
        look.frost = std::max(look.frost, 3.5f);
        look.halo = std::max(look.halo, 0.32f);
        m_veil.Brush(m_gpu.Compositor().CreateColorBrush(Argb(look.veil)));
        m_glass->SetAdaptive(look.lo, look.hi, look.shadow);
        m_glass->SetDepth(look.depth);
        m_frost->SetAmount(Px(look.frost));
        m_halo = look.halo;
    }
    void UpdateBackdrop() {
        RECT panel = PanelScreen();
        // Read only while the settings window is not on the sampled pixels.
        DwmFlush();
        m_backdrop = ReadBackdrop(panel);
        ApplyMaterial();
        m_behind->SetSuspended(false);
        m_behind->Update(m_hwnd, {panel.left - 8, panel.top - 8, panel.right + 8, panel.bottom + 8});
    }
    void RefreshProviders() {
        // The read-only provider summary (provider_status.h): version, running, how many enabled.
        {
            bool zh = _wcsnicmp(ToolText(L"en", L"zh"), L"zh", 2) == 0;
            auto info = ReadProviders();
            int counts[4]{};
            for (auto const& tool : kProductivityTools) counts[ToolHealthState(tool, info, nullptr)]++;
            m_providerSummary = ProviderSummary(info, zh) + L"\n" +
                (zh ? L"YDesk 工具：" + std::to_wstring(counts[0]) + L" 个就绪，" + std::to_wstring(counts[1]) + L" 个在 PowerToys 中已关闭，" +
                          std::to_wstring(counts[2] + counts[3]) + L" 个需要先打开其模块"
                    : L"YDesk tools: " + std::to_wstring(counts[0]) + L" ready, " + std::to_wstring(counts[1]) + L" off in PowerToys, " +
                          std::to_wstring(counts[2] + counts[3]) + L" waiting for their module");
        }
        auto directory = PowerToysDirectory();
        m_powerInstalled = !directory.empty(); m_powerRunning = m_powerInstalled && ToolProcessRunning(directory + L"PowerToys.exe");
        m_wheelState = BrowserWheelState();
        DWORD disabled{}, size = sizeof(disabled);
        m_folderState = RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\Windhawk\\Engine\\Mods\\explorer-details-better-file-sizes",
            L"Disabled", RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, nullptr, &disabled, &size) == ERROR_SUCCESS ? !disabled : -1;
        if (!BundledAdapterDirectory().empty()) m_folderState = IntegratedAdapterState(L"explorer-details-better-file-sizes");
        m_powerPrivate = 0; m_adapterPrivate = 0;
        auto powers = RuntimeProcesses(directory), adapters = RuntimeProcesses(BundledAdapterDirectory());
        m_powerProcesses = powers.size(); m_adapterProcesses = adapters.size();
        for (auto const& p : powers) m_powerPrivate += p.privateBytes;
        for (auto const& p : adapters) m_adapterPrivate += p.privateBytes;
        m_windhawkRunning = false;
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W entry{sizeof(entry)};
            if (Process32FirstW(snapshot, &entry)) do {
                if (!_wcsicmp(entry.szExeFile, L"windhawk.exe")) { m_windhawkRunning = true; break; }
            } while (Process32NextW(snapshot, &entry));
            CloseHandle(snapshot);
        }
        if (!BundledAdapterDirectory().empty()) m_windhawkRunning = !RuntimeProcesses(BundledAdapterDirectory() + L"windhawk.exe", true).empty();
    }
    wuc::SpriteVisual Plate(wuc::ContainerVisual const& root, float x, float y, float w, float h, float r, unsigned color) {
        auto const& c = m_gpu.Compositor(); auto v = c.CreateSpriteVisual();
        v.Brush(c.CreateColorBrush(Argb(color)));
        auto shape = c.CreateRoundedRectangleGeometry(); shape.Size({Px(w), Px(h)}); shape.CornerRadius({Px(r), Px(r)});
        v.Clip(c.CreateGeometricClip(shape)); v.Offset({Px(x), Px(y), 0}); v.Size({Px(w), Px(h)});
        root.Children().InsertAtTop(v);
        return v;
    }
    // The faces: Latin in Segoe UI Variable (Display for titles, Text for body); Chinese in Microsoft YaHei UI, Light for body
    // and Semibold-weight for titles, so both read open and even.
    static bool HasCjk(std::wstring const& text) { for (wchar_t c : text) if (c >= 0x2E80) return true; return false; }
    static wchar_t const* FaceFor(std::wstring const& text, bool strong, wchar_t const* requested) {
        if (!wcscmp(requested, L"Segoe Fluent Icons")) return requested;
        if (HasCjk(text)) return strong ? L"Microsoft YaHei UI" : L"Microsoft YaHei UI Light";
        return strong ? L"Segoe UI Variable Display" : L"Segoe UI Variable Text";
    }
    void Text(wuc::ContainerVisual const& root, std::wstring const& text, float x, float y, float w, float h,
              float font = 13, float alpha = 1, bool strong = false, wchar_t const* family = L"Segoe UI Variable Text") {
        family = FaceFor(text, strong, family);
        if (text.empty() || w <= 0 || h <= 0) return;
        int width = static_cast<int>(std::ceil(Px(w))), height = static_cast<int>(std::ceil(Px(h)));
        auto surface = m_gpu.NewSurface(width, height);
        winrt::com_ptr<IDWriteTextFormat> format;
        if (FAILED(m_gpu.DWrite()->CreateTextFormat(family, nullptr,
            strong && !HasCjk(text) ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, Px(font), L"", format.put()))) return;
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        winrt::com_ptr<IDWriteTextLayout> layout;
        if (FAILED(m_gpu.DWrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.get(),
            static_cast<float>(width), static_cast<float>(height), layout.put()))) return;
        m_gpu.Paint(surface, [&](ID2D1DeviceContext* dc) {
            winrt::com_ptr<ID2D1SolidColorBrush> ink; dc->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, alpha), ink.put());
            dc->DrawTextLayout({0, 0}, layout.get(), ink.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        });
        DWRITE_TEXT_METRICS metrics{}; layout->GetMetrics(&metrics);
        Gpu::MarkInk(surface, 0, 0, std::min(Px(w), metrics.width), std::min(Px(h), metrics.height));
        auto v = m_gpu.Compositor().CreateSpriteVisual(); v.Brush(m_gpu.Compositor().CreateSurfaceBrush(surface));
        v.Size({static_cast<float>(width), static_cast<float>(height)}); v.Offset({Px(x), Px(y), 0});
        SetTextHalo(v, m_halo, Px(5));
        root.Children().InsertAtTop(v); m_frost->Under(v);
    }
    void Button(wuc::ContainerVisual const& root, std::wstring const& title, float x, float y, float w,
                std::function<void(int)> action, float hitY, float contentY = -1, bool selected = false, bool enabled = true, bool accent = false) {
        int index = static_cast<int>(m_hits.size());
        Plate(root, x, y, w, 32, 12, !enabled ? 0x12FFFFFF : index == m_focus ? 0x6AFFFFFF : accent ? 0xE03C9DEA : selected ? 0x46FFFFFF : 0x25FFFFFF);
        Text(root, title, x + 11, y + 7, w - 20, 24, 12.5f, enabled ? 1 : 0.55f, selected);
        if (enabled) m_hits.push_back({{x, hitY, x + w, hitY + 32}, std::move(action), contentY});
    }
    static wchar_t const* PageName(int page) {
        switch (page) {
        case 0: return ToolText(L"General", L"常规");
        case 1: return ToolText(L"Appearance", L"外观");
        case 2: return ToolText(L"Dock & Apps", L"Dock 与应用");
        case 3: return ToolText(L"Status bar", L"状态栏");
        case 4: return ToolText(L"Tools", L"工具");
        default: return ToolText(L"Runtime", L"运行管理");
        }
    }
    void Setting(wchar_t const* id, wchar_t const* en, wchar_t const* zh, wchar_t const* detailEn, wchar_t const* detailZh) {
        m_rows.push_back({RowKind::Setting, id, ToolText(en, zh), ToolText(detailEn, detailZh)});
    }
    void Action(std::wstring title, std::wstring detail, std::function<void()> action, float height = 76) {
        m_rows.push_back({RowKind::Action, L"", std::move(title), std::move(detail), nullptr, std::move(action), height});
    }
    // A tool as one card: its state, a switch (the module's own on/off) and Options, which opens its page.
    void Module(wchar_t const* id, std::wstring title, int page) {
        std::wstring detail = ModuleStatus(id);
        if (auto const* usage = FindToolUsage(id); usage && usage->chord[0]) detail += L"  ·  " + std::wstring(usage->chord);
        m_rows.push_back({RowKind::Module, id, std::move(title), std::move(detail), nullptr, [this, page] { m_page = page; m_scroll = 0; m_focus = -1; Render(); }, 72});
    }
    void Header(std::wstring title) { m_rows.push_back({RowKind::Header, L"", std::move(title), L"", nullptr, {}, 44}); }
    static void LaunchToolkit() {
        wchar_t exe[MAX_PATH]{}; GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring command = std::wstring(L"\"") + exe + L"\" --toolkit";
        STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
        if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    }
    void Note(std::wstring title, std::wstring detail, float height = 88) {
        m_rows.push_back({RowKind::Note, L"", std::move(title), std::move(detail), nullptr, {}, height});
    }
    std::wstring ProviderStatus(int enabled) const {
        if (enabled < 0) return ToolText(L"Module not installed", L"未安装模块");
        return std::wstring(enabled ? ToolText(L"Enabled", L"已启用") : ToolText(L"Disabled", L"已关闭")) + L" · " +
            (m_windhawkRunning ? ToolText(L"Adapter runtime running", L"适配运行组件正在运行") : ToolText(L"Adapter runtime stopped", L"适配运行组件已停止"));
    }
    void Rows() {
        m_rows.clear();
        switch (m_page) {
        case 0:
            Setting(L"ui.language", L"Language", L"语言", L"Changes interface language after restarting YDesk.", L"重启 YDesk 后更换界面语言。");
            Setting(L"start.own", L"YDesk Start menu", L"YDesk 开始菜单", L"Use YDesk's Start experience for the Windows key.", L"使用 YDesk 开始菜单响应 Win 键。");
            Setting(L"desktop.cover", L"Hide Windows taskbar", L"隐藏 Windows 任务栏", L"Use the YDesk Dock while YDesk runs. Restarts YDesk to apply; desktop files stay in place.", L"运行 YDesk 时使用其 Dock，重启 YDesk 后生效。桌面文件保留原位。");
            Note(ToolText(L"Changes stay under your control", L"设置由你掌握"), ToolText(L"Apply saves only your changed preferences. Options marked Restart take effect after YDesk restarts.", L"应用仅保存你修改的项目。标有“重启”的项目会在重启 YDesk 后生效。"));
            break;
        case 1:
            Setting(L"glass.mode", L"Glass tone", L"玻璃明暗", L"Automatic, light or dark. Updates the current YDesk material.", L"自动、浅色或深色，应用后更新 YDesk 材质。");
            Setting(L"glass.strength", L"Material strength", L"材质强度", L"0–200%. Use Left / Right to adjust in 5% steps.", L"0–200%，使用左右方向键每次调整 5%。");
            Setting(L"glass.adaptive", L"Adaptive contrast", L"自适应对比度", L"Adapt the existing jelly material to the background.", L"让现有果冻材质根据背景调整对比度。");
            Setting(L"glass.rainbow", L"Edge color", L"边缘色散", L"0–300%. Use Left / Right to adjust in 5% steps.", L"0–300%，使用左右方向键每次调整 5%。");
            Setting(L"skin.quicksettings", L"Quick Settings skin", L"快捷设置材质", L"Keep the current setting unless you want to change the native panel skin.", L"保留当前设置；仅在需要更换原生快捷面板材质时调整。");
            break;
        case 2:
            Setting(L"desktop.syncnew", L"Newly installed apps come to the Desktop", L"新安装的应用自动加入桌面", L"Apps is the scan of everything installed; the Desktop is what was on your desktop plus apps that arrive later. A new app is added to the Desktop view (your desktop folder is never touched).", L"Apps 是已安装应用的扫描汇总；桌面是原本在桌面的快捷方式加上之后新增的应用。新应用会加入桌面视图（不会改动你的桌面文件夹）。");
            Action(ToolText(L"Sync Apps and Desktop now", L"立即同步 Apps 与桌面"), ToolText(L"Rescan the installed apps and bring any new ones to the Desktop.", L"重新扫描已安装的应用，并把新应用加入桌面。"), [] { if (HWND dock = FindWindowW(kDockWindowClass, nullptr)) PostMessageW(dock, kDockSyncAppsMessage, 0, 0); });
            m_rows.back().id = L"button:" + std::wstring(ToolText(L"Sync", L"同步"));
            Setting(L"dock.maximized", L"When an app is maximized", L"应用最大化时", L"Keep the Dock size or use the compact Dock.", L"保持 Dock 大小，或使用紧凑尺寸。");
            Setting(L"dock.middleclose", L"Middle click closes the app", L"中键单击关闭应用", L"Middle-click an app icon to close its windows.", L"鼠标中键单击应用图标，关闭其窗口。");
            Setting(L"dock.middlekill", L"Ctrl + middle click ends the task", L"Ctrl + 中键强制结束任务", L"Ctrl + middle-click ends the app's process without asking. Explorer, Windows and YDesk are protected.", L"Ctrl + 中键单击将直接结束应用进程，不再询问。资源管理器、Windows 和 YDesk 受保护。");
            Setting(L"dock.volumewheel", L"Wheel over the Dock changes volume", L"在 Dock 上滚轮调节音量", L"Scroll over the Dock to change the system volume, 2% a notch.", L"在 Dock 上滚动鼠标滚轮调节系统音量，每格 2%。");
            Action(ToolText(L"Arrange Apps", L"整理 Apps"), ToolText(L"Open Apps to move items, edit collections and change collection size.", L"打开 Apps，移动应用、编辑收纳盒并调整收纳盒大小。"), [this] {
                if (!ConfirmDraft()) return; Hide(); if (onEditApps) onEditApps();
            });
            Note(ToolText(L"App windows", L"应用窗口"), ToolText(L"Dock keeps window restore size and cycles through an app's windows. Minimize to tray is available on running apps' right-click menus.", L"Dock 保留窗口恢复尺寸，并按顺序切换应用窗口。运行中应用的右键菜单提供“缩小到托盘”。"), 106);
            break;
            Setting(L"winkeys.space", L"Win+Space in YDesk style", L"Win+Space 使用 YDesk 样式", L"The input method list opens in YDesk glass under the input indicator. Space moves along, Shift+Space goes back, letting go of Windows chooses. Restart YDesk to apply.", L"输入法列表用 YDesk 玻璃样式显示在输入指示下方。空格切换下一个，Shift+空格返回，松开 Windows 键确认。重启 YDesk 后生效。");
            Setting(L"winkeys.v", L"Win+V in YDesk style", L"Win+V 使用 YDesk 样式", L"The clipboard history (the clipboard tab of Emoji and more) opens in YDesk glass beside the text caret. Restart YDesk to apply.", L"剪贴板历史（“表情符号和更多”的剪贴板页）用 YDesk 玻璃样式显示在文字光标旁。重启 YDesk 后生效。");
            Setting(L"winkeys.emoji", L"Win+. / Win+; in YDesk style", L"Win+. / Win+; 使用 YDesk 样式", L"Emoji, kaomoji and symbols open in YDesk glass beside the text caret. Restart YDesk to apply.", L"表情符号、颜文字和符号用 YDesk 玻璃样式显示在文字光标旁。重启 YDesk 后生效。");
            Setting(L"winkeys.h", L"Win+H in YDesk style", L"Win+H 使用 YDesk 样式", L"Voice typing opens in YDesk glass. Restart YDesk to apply.", L"语音输入用 YDesk 玻璃样式显示。重启 YDesk 后生效。");
            Setting(L"winkeys.space", L"Win+Space in YDesk style", L"Win+Space 使用 YDesk 样式", L"The input method list opens in YDesk glass under the input indicator. Space moves along, Shift+Space goes back, letting go of Windows chooses. Restart YDesk to apply.", L"输入法列表用 YDesk 玻璃样式显示在输入指示下方。空格切换下一个，Shift+空格返回，松开 Windows 键确认。重启 YDesk 后生效。");
            Setting(L"winkeys.v", L"Win+V in YDesk style", L"Win+V 使用 YDesk 样式", L"The clipboard history opens in YDesk glass. Restart YDesk to apply.", L"剪贴板历史用 YDesk 玻璃样式显示。重启 YDesk 后生效。");
            Setting(L"winkeys.h", L"Win+H in YDesk style", L"Win+H 使用 YDesk 样式", L"Voice typing opens in YDesk glass. Restart YDesk to apply.", L"语音输入用 YDesk 玻璃样式显示。重启 YDesk 后生效。");
        case 3:
            Setting(L"statusbar.enabled", L"Show status bar", L"显示状态栏", L"Show the bar at the top of the screen. When off, nothing is shown there; open Settings from Apps.", L"在屏幕顶部显示状态栏。关闭后顶部不显示任何内容；可从 Apps 打开设置。");
            Setting(L"statusbar.reserve", L"Reserve space for status bar", L"为状态栏预留空间", L"Keep maximized windows below the top bar.", L"让最大化窗口保持在顶部状态栏下方。");
            Setting(L"statusbar.tray", L"Show tray apps", L"显示托盘应用", L"Keep native application tray functions available in YDesk.", L"在 YDesk 中保留应用原有的托盘功能。");
            Action(ToolText(L"Arrange tray icons", L"整理托盘图标"), ToolText(L"Open the tray grid. Right-click icons to pin or unpin, and drag to reorder.", L"打开托盘网格，右键固定或取消固定图标，拖动调整顺序。"), [this] { if (onArrangeTray) onArrangeTray(); });
            break;
        case 4: BuildTools(); break;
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
    // Whether the running Explorer started before the layouts-bar setting was last written (so it has not read it yet).
    static bool ExplorerStale() {
        HKEY key{}; FILETIME written{};
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
        bool ok = RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &written) == ERROR_SUCCESS;
        RegCloseKey(key);
        DWORD pid = 0; GetWindowThreadProcessId(GetShellWindow(), &pid);
        HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
        if (!ok || !process) { if (process) CloseHandle(process); return false; }
        FILETIME created{}, a{}, b{}, d{}; bool timed = GetProcessTimes(process, &created, &a, &b, &d) != 0;
        CloseHandle(process);
        return timed && CompareFileTime(&written, &created) > 0;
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
    static int FancyZonesIndex() { for (size_t i = 0; i < std::size(kCatalog); ++i) if (!wcscmp(kCatalog[i].id, L"fancyzones")) return static_cast<int>(i); return 0; }
    void ModuleBack() {}  // (the way back is drawn in the header of a tool page)
    void ResetModule(std::wstring const& prefix) {
        Action(ToolText(L"Restore defaults", L"恢复默认设置"), ToolText(L"Resets this tool's options to the PowerToys defaults. Apply to keep.", L"将此工具的选项恢复为 PowerToys 默认值，点击应用后生效。"), [this, prefix] {
            for (auto const& s : kYDeskSettings) if (std::wstring(s.id).rfind(prefix, 0) == 0) m_model.Set(s.id, s.fallback);
            Render();
        }, 76);
        m_rows.back().id = L"button:" + std::wstring(ToolText(L"Reset", L"重置"));
    }
    void BuildCatalogPage(CatalogModule const& c) {
        ModuleBack();
        Note(ToolText(c.en, c.zh), ToolText(c.noteEn, c.noteZh), 96);
        Setting((std::wstring(c.id) + L".enabled").c_str(), c.en, c.zh, L"Runs the original module under YDesk. Nothing runs while this is off.", L"在 YDesk 下运行原版模块。关闭时不运行任何组件。");
        for (auto const& s : c.slots) if (s.slot) {
            m_rows.push_back({RowKind::Setting, std::wstring(c.id) + L".hotkey." + s.slot, ToolText(s.en, s.zh), ToolText(L"Press Enter, then the new keys. Left restores the module default. YDesk is the only owner; conflicts are reported.", L"按 Enter 后输入新按键，左键恢复模块默认值。快捷键只由 YDesk 持有，冲突会提示。")});
        }
        if (!wcscmp(c.id, L"fancyzones"))
            Setting(L"fancyzones.restoresize", L"Restore the original size", L"脱离分区时恢复原大小", L"A window dragged out of its zone goes back to the width and height it had before it was snapped. Apply to keep.", L"把窗口从分区里拖出来时，恢复到贴靠之前的宽度和高度。点击应用后生效。");
        if (*c.openEvent) {
            std::wstring eventName = c.openEvent;
            Action(ToolText(L"Open ", L"打开") + std::wstring(ToolText(c.en, c.zh)), ToolText(L"Opens the tool now (the original module's own trigger). Needs the tool to be enabled.", L"立即打开该工具（原版模块自己的触发方式），需先启用。"), [eventName] {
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
            Note(ToolText(en[i], zh[i]), ToolText(L"The original signed Command Palette package from PowerToys. Switching it on installs it for your account (no admin rights); switching it off removes it. The shortcut is owned by YDesk and opens the palette. Logged in package-journal.jsonl.", L"PowerToys 原版已签名的命令面板包。启用时为当前账户安装（无需管理员权限），关闭时移除。快捷键由 YDesk 持有并打开面板。变更记录在 package-journal.jsonl。"), 120);
            Setting(L"cmdpal.enabled", en[i], zh[i], L"Installs or removes the Command Palette package.", L"安装或移除命令面板包。");
            Setting(L"cmdpal.hotkey", L"Activation shortcut", L"激活快捷键", L"Press Enter, then the new keys. YDesk is the only owner; conflicts are reported.", L"按 Enter 后输入新按键。快捷键只由 YDesk 持有，冲突会提示。");
            Setting(L"cmdpal.autostart", L"Start with YDesk", L"随 YDesk 启动", L"Starts Command Palette hidden when YDesk starts, so the shortcut opens it at once.", L"YDesk 启动时在后台启动命令面板，按快捷键即可立即打开。");
            ResetModule(L"cmdpal.");
            return;
        }
        Note(ToolText(en[i], zh[i]), ToolText(L"An Explorer right-click tool. Switching it on registers its signed package for your account (no admin rights); switching it off removes it. Restarting YDesk leaves it as it is. Changes are logged in package-journal.jsonl.", L"资源管理器右键菜单工具。启用时为当前账户注册其已签名的包（无需管理员权限），关闭时移除。重启 YDesk 不会改变其状态。变更记录在 package-journal.jsonl。"), 130);
        Setting((std::wstring(kPackages[i].id) + L".enabled").c_str(), en[i], zh[i], L"Registers or removes the Explorer integration.", L"注册或移除资源管理器集成。");
        ResetModule(std::wstring(kPackages[i].id) + L".");
    }
    void BuildModulePage(int module) {
        if (module >= 440) {
            ModuleBack();
            Note(ToolText(L"Folder sizes in Explorer", L"资源管理器文件夹大小"), ToolText(L"Shows the total size of each folder in the Size column of Explorer's Details view. Sizes are computed in the background (never on Explorer's UI thread), so a cell fills in a moment after the folder appears; results are cached for two minutes. Junctions and symbolic links are not entered and network folders are skipped. It runs inside Explorer only, through YDesk's shell adapter, and needs Microsoft's symbols for your build of windows.storage.dll in %LOCALAPPDATA%\\YDesk\\inject\\symbols (the current build is installed). If Explorer ever crashes with it three starts in a row it switches itself off. Switching it off unloads it immediately.", L"在资源管理器详细信息视图的“大小”列显示每个文件夹的总大小。大小在后台计算（不占用资源管理器界面线程），所以文件夹出现后稍等片刻才会显示；结果缓存两分钟。不会进入联接点和符号链接，网络文件夹会被跳过。它只在资源管理器内通过 YDesk 的外壳适配器运行，并需要本机 windows.storage.dll 版本对应的微软符号文件（位于 %LOCALAPPDATA%\\YDesk\\inject\\symbols，当前版本已安装）。若资源管理器连续三次启动都崩溃，它会自动关闭。关闭后立即卸载。"), 240);
            Setting(L"filesizes.enabled", L"Folder sizes in Explorer", L"资源管理器文件夹大小", L"Loads the folder-size mod into Explorer.", L"将文件夹大小模块加载到资源管理器。");
            ResetModule(L"filesizes.");
            return;
        }
        if (module >= 430) {
            ModuleBack();
            Note(ToolText(L"Resource redirect", L"资源重定向"), ToolText(L"Icons and other resources that Explorer loads from system files (for example imageres.dll) come from an alternative file in a theme folder instead, without changing system files. It runs inside Explorer through YDesk's shell adapter. Set the theme folder in %LOCALAPPDATA%\\YDesk\\inject\\resource-redirect.ini ([theme] path=...); the folder holds a theme.ini with [redirections] lines such as %SystemRoot%\\System32\\imageres.dll=imageres.dll. With no theme nothing is changed. Switching it off unloads it.", L"资源重定向：资源管理器从系统文件（例如 imageres.dll）加载的图标等资源，改为从主题文件夹中的替代文件加载，不修改系统文件。该功能通过 YDesk 的外壳适配器在资源管理器内运行。主题文件夹在 %LOCALAPPDATA%\\YDesk\\inject\\resource-redirect.ini 中设置（[theme] path=...）；文件夹内的 theme.ini 用 [redirections] 列出如 %SystemRoot%\\System32\\imageres.dll=imageres.dll 的规则。没有主题时不会改变任何内容。关闭后立即卸载。"), 220);
            Setting(L"resredirect.enabled", L"Resource redirect", L"资源重定向", L"Loads the resource-redirect mod into Explorer.", L"将资源重定向模块加载到资源管理器。");
            ResetModule(L"resredirect.");
            return;
        }
        if (module >= 420) {
            ModuleBack();
            Note(ToolText(L"Modern folder picker", L"现代文件夹选择器"), ToolText(L"Programs that still show the old \"Browse For Folder\" tree get the modern folder picker instead. This runs inside those programs through YDesk's shell adapter (ydesk-inject.exe): only your own normal processes, never elevated or system hosts, games or anti-cheat. Switching it off unloads it everywhere. Process lists: %LOCALAPPDATA%\\YDesk\\inject\\mods.ini (include= / exclude=).", L"仍使用旧版“浏览文件夹”树形窗口的程序，会改用现代文件夹选择器。该功能通过 YDesk 的外壳适配器（ydesk-inject.exe）在这些程序内运行：仅限当前用户的普通进程，不包含管理员权限进程、系统组件、游戏和反作弊程序。关闭后会从所有进程中卸载。进程名单：%LOCALAPPDATA%\\YDesk\\inject\\mods.ini（include= / exclude=）。"), 170);
            Setting(L"folderpicker.enabled", L"Modern folder picker", L"现代文件夹选择器", L"Loads the folder-picker mod into allowed processes.", L"将文件夹选择器模块加载到允许的进程中。");
            ResetModule(L"folderpicker.");
            return;
        }
        if (module >= 410) {
            ModuleBack();
            Note(ToolText(L"Window arrangement", L"窗口排列"), ToolText(L"Drag a window as usual. Let go while moving and it keeps gliding a short way and slows to a stop (about a tenth of a second of travel); a screen edge within 25 px catches it and holds it there. Nothing is changed during the drag, so it never stutters. Hold Alt when you release to skip the edge catch. Works from outside the apps (no injection); elevated windows are left alone. Reference: the Windhawk mod Slick Window Arrangement (rewritten natively).", L"照常拖动窗口。边移动边松手，窗口会再滑行一小段并慢慢停下（约十分之一秒的行程）；25 像素内的屏幕边缘会把它吸住并停在那里。拖动过程中不做任何改动，所以不会卡顿。松手时按住 Alt 可跳过边缘吸附。由 YDesk 在应用外部完成（不注入进程），管理员权限的窗口不受影响。参考 Windhawk 的 Slick Window Arrangement（已用原生方式重写）。"), 150);
            Setting(L"windowarrange.enabled", L"Window arrangement", L"窗口排列", L"Glide and snap after dragging a window.", L"拖动窗口后滑行并吸附。");
            Setting(L"windowarrange.snap", L"Snap to edges", L"吸附边缘", L"A screen edge within 25 px catches the window when you let go; pushing a window out through a screen edge takes a little force. Hold Alt during the drag to move freely.", L"松手时，25 像素内的屏幕边缘会吸住窗口；把窗口拖出屏幕边缘需要用一点力。拖动中按住 Alt 可不受阻力自由移动。");
            Setting(L"windowarrange.center", L"Snap to the screen centre", L"吸附屏幕正中间", L"A window that is not maximized is also caught when its middle is on the middle of the screen (across, up and down separately, or both), as it is at the edges.", L"未最大化的窗口，中心靠近屏幕正中间时也会被吸住（水平、垂直分别判断，两者都接近则居中），和边缘吸附一样。");
            Setting(L"windowarrange.slide", L"Sliding animation", L"滑行动画", L"Keep sliding after release, then ease to a stop.", L"松手后继续滑行，然后缓慢停下。");
            Setting(L"windowarrange.slowdown", L"Glide after release", L"松手滑行距离", L"How far a window keeps sliding when you let go while moving it. Click to change.", L"边拖动边松手时，窗口继续滑行的距离。点击切换。");
            Setting(L"windowarrange.grab", L"Also for Grab And Move", L"同样用于抓取并移动", L"Windows moved with PowerToys Grab And Move (hold Alt before the drag) get the same edge resistance and edge catch. Needs Grab And Move switched on in Tools.", L"用 PowerToys 抓取并移动（拖动前按住 Alt）移动的窗口，同样有边缘阻力和边缘吸附。需要在工具里打开抓取并移动。");
            bool snapOn = SnapShown();
            Action(ToolText(L"Windows layouts bar when dragging to the top", L"拖到屏幕顶部时的 Windows 布局条"), snapOn ?
                ToolText(L"On: dragging a window to the top of the screen opens Windows' snap layouts. Turn it off, press Apply, then restart YDesk and Explorer together.", L"已开启：把窗口拖到屏幕顶部会出现 Windows 的贴靠布局。关闭后点击“应用”，再一起重启 YDesk 和资源管理器即可生效。") :
                ToolText(L"Off: nothing appears when you drag a window to the top (takes effect after Apply and restarting YDesk and Explorer).", L"已关闭：把窗口拖到顶部不会再出现布局条（应用并一起重启 YDesk 和资源管理器后生效）。"),
                [this] { bool want = !SnapShown(); m_snapWant = want == SnapBarOn() ? -1 : (want ? 1 : 0); Render(); }, 92);
            if (m_snapWant < 0 && ExplorerStale()) { m_restartPending = true; m_explorerPending = true; }  // saved, but the running Explorer read it before
            m_rows.back().id = L"button:" + std::wstring(snapOn ? ToolText(L"Turn off", L"关闭") : ToolText(L"Turn on", L"开启"));
            ResetModule(L"windowarrange.");
            return;
        }
        if (module >= 400) {
            ModuleBack();
            Note(ToolText(L"Classic context menu", L"经典右键菜单"), ToolText(L"Shows the full classic right-click menu in Explorer and the desktop, without \"Show more options\". YDesk sets one per-user Windows override (no injection); switching it off removes it. Explorer windows opened before the change need Explorer restarted. Logged in package-journal.jsonl.", L"在资源管理器和桌面直接显示完整的经典右键菜单，无需点击“显示更多选项”。YDesk 只设置一项当前用户的 Windows 覆盖（不注入任何进程），关闭时移除。变更前已打开的资源管理器窗口需重启资源管理器。变更记录在 package-journal.jsonl。"), 150);
            Setting(L"classicmenu.enabled", L"Classic context menu", L"经典右键菜单", L"Sets or removes the per-user override.", L"设置或移除当前用户的覆盖项。");
            ResetModule(L"classicmenu.");
            return;
        }
        if (module >= 300) {
            ModuleBack();
            Note(L"Peek", ToolText(L"The original PowerToys Peek: select a file in Explorer and press the shortcut for a quick preview. YDesk starts it on the shortcut and releases it when idle. A bare Space key is not offered, because it would take Space away from every app.", L"原版 PowerToys 预览（Peek）：在资源管理器中选中文件后按快捷键即可快速预览。由 YDesk 在快捷键触发时启动，空闲后释放。不提供单独的空格键，因为这会让所有应用失去空格键。"), 130);
            Setting(L"peek.enabled", L"Enable Peek", L"启用预览", L"Nothing runs until the shortcut is pressed.", L"按下快捷键前不运行任何进程。");
            Setting(L"peek.space", L"Activate with Space in Explorer", L"在资源管理器中按空格预览", L"Like the original: only when File Explorer or the desktop is in front and no text box has focus. Space is untouched everywhere else.", L"与原版一致：仅当资源管理器或桌面在前台且没有文本框获得焦点时有效，其他场景空格键不受影响。");
            Setting(L"peek.hotkey", L"Activation shortcut", L"激活快捷键", L"Press Enter, then the new keys. YDesk is the only owner; conflicts are reported.", L"按 Enter 后输入新按键。快捷键只由 YDesk 持有，冲突会提示。");
            ResetModule(L"peek.");
            return;
        }
        if (module >= 200) { BuildPackagePage(module - 200); return; }
        if (module >= 2) { BuildCatalogPage(kCatalog[module - 2]); return; }
        ModuleBack();
        if (module == 0) {
            Note(L"Awake", ToolText(L"Keep the PC awake. Passive holds nothing; Indefinite, Timed and Until time keep the system awake and release it when finished or switched off. While the screen is locked the display is not held.", L"保持电脑唤醒。被动模式不占用任何资源；长期、限时、直到指定时间会阻止系统睡眠，结束或关闭后释放。屏幕锁定时不保持显示器常亮。"), 110);
            Setting(L"awake.mode", L"Mode", L"模式", L"Passive, Indefinite, Timed or Until time.", L"被动、长期、限时或直到指定时间。");
            Setting(L"awake.display", L"Keep screen on", L"保持屏幕常亮", L"Also keep the display on while active.", L"唤醒期间同时保持屏幕常亮。");
            Setting(L"awake.minutes", L"Timed duration", L"限时时长", L"Minutes for Timed mode (15, 30, 60, 120, 240, 480).", L"限时模式分钟数（15、30、60、120、240、480）。");
            Setting(L"awake.until", L"Keep awake until", L"保持唤醒直到", L"For Until time mode. Left / Right moves the deadline by one hour.", L"用于“直到指定时间”模式，左右键每次调整一小时。");
            ResetModule(L"awake.");
        } else {
            Note(ToolText(L"Color Picker", L"取色器"), ToolText(L"The original PowerToys Color Picker, started by YDesk on its shortcut and released when idle. Pick a color anywhere on screen; the editor holds the history and formats.", L"原版 PowerToys 取色器，由 YDesk 在快捷键触发时启动，空闲后释放。可在屏幕任意位置取色，编辑器提供历史记录和格式。"), 110);
            Setting(L"colorpicker.enabled", L"Enable Color Picker", L"启用取色器", L"Nothing runs until the shortcut is pressed.", L"按下快捷键前不运行任何进程。");
            Setting(L"colorpicker.hotkey", L"Activation shortcut", L"激活快捷键", L"Press Enter, then the new keys. Left toggles the Windows key. YDesk is its only owner; conflicts are reported.", L"按 Enter 后输入新按键，左键切换 Windows 键。快捷键只由 YDesk 持有，冲突会提示。");
            Setting(L"colorpicker.activation", L"Activation behavior", L"激活行为", L"Open the picker directly, or open the editor first.", L"直接打开取色器，或先打开编辑器。");
            Setting(L"colorpicker.primary", L"Primary click", L"主要按钮单击", L"What a left click does while picking.", L"取色时左键单击的行为。");
            Setting(L"colorpicker.middle", L"Middle click", L"鼠标中键单击", L"What a middle click does while picking.", L"取色时中键单击的行为。");
            Setting(L"colorpicker.secondary", L"Secondary click", L"辅助按钮单击", L"What a right click does while picking.", L"取色时右键单击的行为。");
            Setting(L"colorpicker.format", L"Copied color format", L"复制的颜色格式", L"Format copied to the clipboard. Left / Right changes it.", L"复制到剪贴板的格式，左右键切换。");
            Setting(L"colorpicker.history", L"History size", L"历史记录数量", L"1–100 colors, in steps of 5.", L"1–100 种颜色，每次调整 5。");
            Setting(L"colorpicker.changecursor", L"Change cursor when picking", L"取色时更改光标", L"Shows a crosshair cursor while picking.", L"取色时显示十字光标。");
            Setting(L"colorpicker.showname", L"Show color name", L"显示颜色名称", L"Shows the nearest named color.", L"显示最接近的颜色名称。");
            ResetModule(L"colorpicker.");
        }
    }    void BuildTools() {
        Header(ToolText(L"PowerToys features", L"PowerToys 功能"));
        Module(L"awake", ToolText(L"Awake", L"保持唤醒"), 100);
        for (size_t i = 0; i < std::size(kCatalog); ++i) Module(kCatalog[i].id, ToolText(kCatalog[i].en, kCatalog[i].zh), 102 + static_cast<int>(i));
        Module(L"colorpicker", ToolText(L"Color Picker", L"取色器"), 101);
        Module(L"peek", L"Peek", 400);
        {
            wchar_t const* en[] = {L"File Locksmith", L"Image Resizer", L"PowerRename", L"New+", L"Command Palette"}; wchar_t const* zh[] = {L"文件锁定小工具", L"图像大小调整器", L"PowerRename 批量重命名", L"新建+", L"命令面板"};
            for (size_t i = 0; i < std::size(kPackages); ++i) Module(kPackages[i].id, ToolText(en[i], zh[i]), 200 + static_cast<int>(i));
        }
        Header(ToolText(L"Windows enhancements (Windhawk-style, built into YDesk)", L"Windows 增强（Windhawk 类功能，已内置于 YDesk）"));
        Module(L"classicmenu", ToolText(L"Classic context menu", L"经典右键菜单"), 500);
        Module(L"windowarrange", ToolText(L"Window arrangement", L"窗口排列"), 510);
        Module(L"folderpicker", ToolText(L"Modern folder picker", L"现代文件夹选择器"), 520);
        Module(L"resredirect", ToolText(L"Resource redirect", L"资源重定向"), 530);
        Module(L"filesizes", ToolText(L"Folder sizes in Explorer", L"资源管理器文件夹大小"), 540);
        Header(ToolText(L"Control", L"总控"));
        Action(L"YDesk Toolkit", ToolText(L"The safety panel that works even if YDesk's own UI is stuck: settings, loaded modules, safe mode, exit. Hotkey Ctrl+Win+Y.", L"即使 YDesk 界面卡住也能用的安全面板：设置、已加载模块、安全模式、退出。快捷键 Ctrl+Win+Y。"), [] { LaunchToolkit(); }, 88);
        m_rows.back().id = L"button:" + std::wstring(ToolText(L"Open", L"打开"));
        Header(ToolText(L"Other Windows add-ons", L"其他 Windows 附加功能"));
        Action(ToolText(L"Browser tab wheel", L"浏览器标签栏滚轮"), ProviderStatus(m_wheelState) + L"\n" + (m_providerNotice.empty() ?
            (BundledAdapterDirectory().empty() ? ToolText(L"Uses the separately installed module.", L"使用独立安装的模块。") : ToolText(L"Included adapter. Complete an action, then refresh status.", L"内置适配。操作完成后刷新状态。")) : m_providerNotice), [this] {
            RequestBrowserWheelEnabled(BrowserWheelState() != 1);
            m_providerNotice = ToolText(L"After any permission prompt, refresh status below.", L"若弹出权限提示，请处理后点击下方“刷新状态”。");
            RefreshProviders(); Render();
        }, 96);
        m_rows.back().id = L"browser-wheel";
    }
    void BuildRuntime() {
        bool bundled = !BundledPowerToysDirectory().empty();
        Note(ToolText(L"YDesk runtime control", L"YDesk 运行管理"), bundled ?
            ToolText(L"Original feature implementations are bundled. Start, stop and resource readings below use exact program paths.", L"原功能实现已放入 YDesk。以下启停与资源统计按实际程序路径识别。") :
            ToolText(L"Integrated runtime files are not present beside this YDesk executable.", L"当前 YDesk 程序目录还没有接入运行组件。"), 100);
        Setting(L"runtime.manage", L"Start and stop with YDesk", L"随 YDesk 启停", L"Starts the included productivity runner and enabled adapters; graceful shutdown on YDesk exit. Requires integrated runtime files.", L"启动内置效率组件与已启用适配；退出时正常停止组件。需要程序目录中的运行文件。");
        auto memory = [](unsigned long long bytes) { return std::to_wstring((bytes + 524288) / 1048576) + L" MB"; };
        Note(ToolText(L"Productivity runtime", L"效率运行组件"), std::wstring(m_powerRunning ? ToolText(L"Running", L"正在运行") : ToolText(L"Stopped", L"已停止")) +
            L" · " + std::to_wstring(m_powerProcesses) + ToolText(L" processes · private memory ", L" 个进程 · 专用内存 ") + memory(m_powerPrivate) +
            L"\n" + (bundled ? ToolText(L"Program location: YDesk/Runtimes/PowerToys", L"程序位置：YDesk/Runtimes/PowerToys") : ToolText(L"Program location: external installation", L"程序位置：独立安装目录")), 108);
        if (bundled) {
            Action(ToolText(L"Take over productivity runtime", L"接管效率运行组件"), ToolText(L"Gracefully stop the separately installed runner and start the included original runner. Tool settings are retained.", L"正常停止独立安装的运行组件，再启动 YDesk 内的原运行组件，保留功能设置。"), [] { LaunchIntegratedAction(L"takeover-power"); }, 96);
            m_rows.back().id = L"button:" + std::wstring(ToolText(L"Take over", L"接管"));
            Action(ToolText(L"Start productivity runtime", L"启动效率运行组件"), ToolText(L"Uses YDesk's included copy. A separate running copy must be taken over first.", L"使用 YDesk 内的组件；已有独立实例时先接管。"), [] { LaunchIntegratedAction(L"start-power"); });
            m_rows.back().id = L"button:" + std::wstring(ToolText(L"Start", L"启动"));
            Action(ToolText(L"Stop productivity runtime", L"停止效率运行组件"), ToolText(L"Uses the original runner's exit mechanism; does not terminate processes by name.", L"使用原运行组件的退出机制，不按程序名称强制结束进程。"), [] { LaunchIntegratedAction(L"stop-power"); });
            m_rows.back().id = L"button:" + std::wstring(ToolText(L"Stop", L"停止"));
        }
        Note(ToolText(L"Optional adapters", L"可选适配"), std::to_wstring(m_adapterProcesses) + ToolText(L" processes · private memory ", L" 个进程 · 专用内存 ") + memory(m_adapterPrivate) +
            L"\n" + ToolText(L"Browser and Explorer host memory is not included in this process reading.", L"此处的进程统计不包含浏览器和 Explorer 宿主本身的内存。"), 94);
        if (!BundledAdapterDirectory().empty()) {
            wchar_t const* namesEn[] = {L"Browser tab wheel", L"Explorer folder sizes", L"Control Center", L"Top taskbar positioning", L"Start menu styling", L"Taskbar styling"};
            wchar_t const* namesZh[] = {L"标签栏滚轮切换", L"资源管理器文件夹大小", L"控制中心", L"顶部任务栏定位", L"开始菜单样式", L"任务栏样式"};
            for (size_t i = 0; i < std::size(kIntegratedAdapterIds); ++i) {
                std::wstring id = kIntegratedAdapterIds[i];
                int state = IntegratedAdapterState(id);
                Action(ToolText(namesEn[i], namesZh[i]), ProviderStatus(state), [this, id] {
                    auto action = std::wstring(IntegratedAdapterState(id) == 1 ? L"disable:" : L"enable:") + id;
                    LaunchIntegratedAction(action.c_str());
                    m_providerNotice = ToolText(L"Action submitted. Refresh after completion.", L"操作已提交，完成后刷新状态。");
                });
                m_rows.back().id = L"button:" + std::wstring(state == 1 ? ToolText(L"Turn off", L"关闭") : ToolText(L"Turn on", L"启用"));
            }
            Action(ToolText(L"Start adapters", L"启动适配组件"), ToolText(L"Runs the portable engine with only the selected module files.", L"运行便携引擎，只携带选中的模块文件。"), [] { LaunchIntegratedAction(L"start-adapters"); });
            m_rows.back().id = L"button:" + std::wstring(ToolText(L"Start", L"启动"));
            Action(ToolText(L"Stop adapters", L"停止适配组件"), ToolText(L"Asks the included engine to exit and unload its own modules.", L"让内置引擎正常退出并卸载自己的模块。"), [] { LaunchIntegratedAction(L"stop-adapters"); });
            m_rows.back().id = L"button:" + std::wstring(ToolText(L"Stop", L"停止"));
        }
        Action(ToolText(L"Refresh runtime status", L"刷新运行状态"), ToolText(L"Read current processes and settings. No resident status polling.", L"读取当前进程和设置，不在后台持续轮询。"), [this] { if (!m_model.Dirty()) m_model.Reload(); RefreshProviders(); Render(); });
        m_rows.back().id = L"button:" + std::wstring(ToolText(L"Refresh", L"刷新"));
    }
    void OpenWindhawk() {
        // Launch only the already-installed application, never modify its
        // preferences from this settings page.
        wchar_t folder[MAX_PATH]{};
        if (!SHGetSpecialFolderPathW(nullptr, folder, CSIDL_PROGRAM_FILES, FALSE)) return;
        std::wstring exe = std::wstring(folder) + L"\\Windhawk\\windhawk.exe";
        if (!ToolFileExists(exe) || reinterpret_cast<INT_PTR>(ShellExecuteW(m_hwnd, L"open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
            ProductivityError(L"Open Windhawk from its installed shortcut to configure this module.", L"请从已安装的 Windhawk 快捷方式打开并配置此模块。");
    }
    std::wstring ValueLabel(std::wstring const& id) const {
        auto value = m_model.Value(id);
        if (id == L"glass.mode") return value == L"1" ? ToolText(L"Light", L"浅色") : value == L"2" ? ToolText(L"Dark", L"深色") : ToolText(L"Automatic", L"自动");
        if (id == L"ui.language") return value == L"zh-CN" ? L"简体中文" : L"English";
        if (id.find(L".hotkey") != std::wstring::npos) return m_capturing == id ? std::wstring(ToolText(L"Press keys…", L"请按下快捷键…")) : value.empty() ? std::wstring(ToolText(L"Default", L"默认")) : value;
        if (id == L"awake.mode") return value == L"indefinite" ? ToolText(L"Indefinite", L"长期") : value == L"timed" ? ToolText(L"Timed", L"限时") : value == L"expirable" ? ToolText(L"Until time", L"直到指定时间") : ToolText(L"Passive", L"被动");
        if (id == L"colorpicker.activation") return value == L"editor" ? ToolText(L"Open editor", L"打开编辑器") : ToolText(L"Open Color Picker", L"打开取色器");
        if (id == L"colorpicker.primary" || id == L"colorpicker.middle" || id == L"colorpicker.secondary") return value == L"copy" ? ToolText(L"Copy and close", L"复制并关闭") : value == L"close" ? ToolText(L"Close without copying", L"不复制直接关闭") : ToolText(L"Copy and open editor", L"复制并打开编辑器");
        if (id == L"colorpicker.format") return value;
        if (id == L"colorpicker.history") return value;
        if (id == L"awake.until") return value.empty() ? ToolText(L"Not set", L"未设置") : std::wstring(value).replace(10, 1, L" ");
        if (id == L"awake.minutes") return value + ToolText(L" min", L" 分钟");
        if (id == L"windowarrange.slowdown") return value == L"40" ? ToolText(L"Very short", L"很短") : value == L"28" ? ToolText(L"Short", L"短") : value == L"14" ? ToolText(L"Long", L"长") : value == L"9" ? ToolText(L"Very long", L"很长") : ToolText(L"Medium", L"中");
        if (id == L"dock.maximized") return value == L"keep" ? ToolText(L"Keep size", L"保持大小") : ToolText(L"Compact", L"紧凑");
        if (id == L"glass.strength" || id == L"glass.rainbow") return value + L" %";
        return value == L"0" ? ToolText(L"Off", L"关") : ToolText(L"On", L"开");
    }
    // A plain on/off setting (drawn as a switch); everything else keeps its labelled value button.
    bool IsToggle(std::wstring const& id) const {
        auto label = ValueLabel(id);
        return label == ToolText(L"Off", L"关") || label == ToolText(L"On", L"开");
    }
    void Change(std::wstring const& id, int direction) {
        auto value = m_model.Value(id);
        if (id == L"glass.mode") value = std::to_wstring(((_wtoi(value.c_str()) % 3) + (direction < 0 ? 2 : 1)) % 3);
        else if (id == L"ui.language") value = value == L"zh-CN" ? L"en-US" : L"zh-CN";
        else if (id == L"awake.mode") {
            int at = value == L"indefinite" ? 1 : value == L"timed" ? 2 : value == L"expirable" ? 3 : 0;
            at = (at + (direction < 0 ? 3 : 1)) % 4;
            value = at == 1 ? L"indefinite" : at == 2 ? L"timed" : at == 3 ? L"expirable" : L"passive";
        } else if (id == L"colorpicker.activation") { value = value == L"editor" ? L"picker" : L"editor";
        } else if (id == L"colorpicker.primary" || id == L"colorpicker.middle" || id == L"colorpicker.secondary") {
            static std::vector<std::wstring> const kinds{L"editor", L"copy", L"close"};
            size_t at = std::find(kinds.begin(), kinds.end(), value) - kinds.begin();
            value = kinds[(at + (direction < 0 ? 2 : 1)) % 3];
        } else if (id == L"colorpicker.format") {
            auto const& list = ColorFormats();
            size_t at = std::find(list.begin(), list.end(), value) - list.begin();
            value = list[(at + (direction < 0 ? list.size() - 1 : 1)) % list.size()];
        } else if (id == L"windowarrange.slowdown") {  // how far a released window glides: more slowdown per frame = shorter
            static std::vector<std::wstring> const steps{L"40", L"28", L"20", L"14", L"9"};
            size_t at = std::find(steps.begin(), steps.end(), value) - steps.begin(); if (at >= steps.size()) at = 2;
            value = steps[(at + (direction < 0 ? steps.size() - 1 : 1)) % steps.size()];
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
        } else if (id.find(L".hotkey") != std::wstring::npos) {
            if (direction >= 0) { m_capturing = id; Render(); return; }  // Enter / Right: capture the next shortcut
            if (id.find(L".hotkey.") != std::wstring::npos) value.clear();  // Left on a module shortcut: back to the module's own default
            else { auto chord = ParseChordText(value); chord.modifiers ^= MOD_WIN; if (chord.Valid()) value = FormatChord(chord); }  // Left: toggle the Windows key
        } else if (id == L"awake.minutes") {
            static constexpr int steps[] = {15, 30, 60, 120, 240, 480};
            int now = _wtoi(value.c_str()), at = 2;
            for (int i = 0; i < 6; ++i) if (steps[i] <= now) at = i;
            at = std::clamp(at + (direction < 0 ? -1 : 1), 0, 5);
            value = std::to_wstring(steps[at]);
        }
        else if (id == L"dock.maximized") value = value == L"shrink" ? L"keep" : L"shrink";
        else if (id == L"glass.strength" || id == L"glass.rainbow") value = std::to_wstring(std::clamp(_wtoi(value.c_str()) + (direction < 0 ? -5 : 5), 0, id == L"glass.strength" ? 200 : 300));
        else value = value == L"0" ? L"1" : L"0";
        m_model.Set(id, value); m_error.clear(); Render();
    }
    // ---- drawing --------------------------------------------------------------------------------------------------
    // As macOS System Settings (user, 2026-11-19, with a reference video): dark, calm panes; each section a rounded
    // plate whose rows are split by hairlines; the coloured tile of every pane. The glass is YDesk's jelly glass: the
    // window's own edge, the sidebar floating as a pane of glass, and the controls, whose knob turns into a clear lens
    // while it is held and springs across when let go. The window buttons are Windows' (top right), as every app's.
    static constexpr float kSide = 220, kContentX = 252, kContentR = 26;
    float ContentW() const { return m_width - kContentX - kContentR; }
    wuc::CompositionBrush m_groupFrost{nullptr};
    wuc::CompositionBrush GroupFrost() {
        if (m_groupFrost) return m_groupFrost;
        auto const& c = m_gpu.Compositor();
        try {
            auto brush = c.CreateEffectFactory(MakeGlassEffect(Px(18), 1.15f)).CreateBrush();
            brush.SetSourceParameter(L"source", c.CreateBackdropBrush());
            m_groupFrost = brush;
        } catch (winrt::hresult_error const&) { m_groupFrost = c.CreateColorBrush(Argb(0)); }
        return m_groupFrost;
    }
    // Frost under a card of words (the panel itself stays clear jelly glass).
    void Frosted(wuc::ContainerVisual const& root, float x, float y, float w, float h, float r) {
        auto const& c = m_gpu.Compositor();
        auto v = c.CreateSpriteVisual(); v.Brush(GroupFrost());
        auto shape = c.CreateRoundedRectangleGeometry(); shape.Size({Px(w), Px(h)}); shape.CornerRadius({Px(r), Px(r)});
        v.Clip(c.CreateGeometricClip(shape)); v.Offset({Px(x), Px(y), 0}); v.Size({Px(w), Px(h)});
        root.Children().InsertAtTop(v);
    }
    wuc::SpriteVisual Raised(wuc::ContainerVisual const& root, float x, float y, float w, float h, float r, unsigned top, unsigned bottom, bool rim = true, float rimOpacity = 0.85f) {
        auto const& c = m_gpu.Compositor();
        auto v = c.CreateSpriteVisual();
        v.Brush(TopLit(c, top, bottom));
        auto shape = c.CreateRoundedRectangleGeometry(); shape.Size({Px(w), Px(h)}); shape.CornerRadius({Px(r), Px(r)});
        v.Clip(c.CreateGeometricClip(shape)); v.Offset({Px(x), Px(y), 0}); v.Size({Px(w), Px(h)});
        root.Children().InsertAtTop(v);
        if (rim) {
            FolderRim edge; edge.Make(c, Px(1));
            edge.Place(Px(x), Px(y), Px(w), Px(h), Px(r));
            edge.visual.Opacity(rimOpacity);
            root.Children().InsertAtTop(edge.visual);
        }
        return v;
    }
    D2D1_SIZE_F Measure(std::wstring const& text, float maxW, float font, bool strong = false) const {
        if (text.empty()) return {0, 0};
        winrt::com_ptr<IDWriteTextFormat> format;
        if (FAILED(m_gpu.DWrite()->CreateTextFormat(FaceFor(text, strong, L"Segoe UI Variable Text"), nullptr, strong && !HasCjk(text) ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, font, L"", format.put()))) return {0, font * 1.4f};
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        winrt::com_ptr<IDWriteTextLayout> layout;
        if (FAILED(m_gpu.DWrite()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.get(), maxW, 4096, layout.put()))) return {0, font * 1.4f};
        DWRITE_TEXT_METRICS m{}; layout->GetMetrics(&m);
        return {std::ceil(m.widthIncludingTrailingWhitespace), std::ceil(m.height)};
    }
    static wchar_t const* PageIntro(int page) {
        switch (page) {
        case 0: return ToolText(L"How YDesk starts and which parts of Windows it takes over.", L"YDesk 的启动方式，以及它接管的 Windows 部件。");
        case 1: return ToolText(L"The jelly glass every YDesk surface is made of.", L"所有 YDesk 界面共用的果冻玻璃材质。");
        case 2: return ToolText(L"The Dock, its gestures and the Apps collection.", L"Dock、它的手势，以及 Apps 收纳。");
        case 3: return ToolText(L"The bar at the top of the screen.", L"屏幕顶部的状态栏。");
        case 4: return ToolText(L"PowerToys features and Windows enhancements, all built into YDesk. Switch them here; open one for all of its options.", L"PowerToys 功能与 Windows 增强，全部内置于 YDesk。在这里开关，点开查看全部选项。");
        default: return L"";
        }
    }
    void AddHit(float l, float t, float r, float b, std::function<void(int)> action, float contentY = -1, bool adjustable = false, std::wstring sw = L"") {
        m_hits.push_back({{l, t, r, b}, std::move(action), contentY, adjustable, std::move(sw)});
    }
    // Windows' accent colour (as macOS uses the system accent), opaque.
    static constexpr unsigned kAccent = 0xF00A84FF, kTile = 0x24FFFFFF, kCard = 0x1CFFFFFF;
    static unsigned Accent() {
        // The accent the user picked in Windows (HKCU DWM AccentColor, stored as ABGR); else macOS orange.
        DWORD abgr = 0, size = sizeof(abgr);
        if (RegGetValueW(HKEY_CURRENT_USER, L"SoftwareMicrosoftWindowsDWM", L"AccentColor", RRF_RT_REG_DWORD, nullptr, &abgr, &size) == ERROR_SUCCESS)
            return 0xFF000000 | ((abgr & 0xFF) << 16) | (abgr & 0xFF00) | ((abgr >> 16) & 0xFF);
        return 0xFFFF9F0A;
    }
    static unsigned Lighter(unsigned argb, float t) {
        auto ch = [&](int shift) { unsigned v = (argb >> shift) & 0xFF; return static_cast<unsigned>(v + (255 - v) * t) << shift; };
        return (argb & 0xFF000000) | ch(16) | ch(8) | ch(0);
    }
    static unsigned Darker(unsigned argb, float t) {
        auto ch = [&](int shift) { unsigned v = (argb >> shift) & 0xFF; return static_cast<unsigned>(v * (1 - t)) << shift; };
        return (argb & 0xFF000000) | ch(16) | ch(8) | ch(0);
    }
    // A glyph centred in a box (dips): measured, so every icon sits in the middle whatever its own metrics.
    wuc::SpriteVisual Icon(wuc::ContainerVisual const& root, wchar_t const* glyph, float size, float x, float y, float w, float h, float alpha = 0.96f) {
        auto const& c = m_gpu.Compositor();
        auto v = c.CreateSpriteVisual();
        auto t = m_gpu.MakeText(glyph, Px(size), D2D1::ColorF(1, 1, 1, alpha), DWRITE_FONT_WEIGHT_NORMAL, L"Segoe Fluent Icons", 0);
        if (!t.surface) return v;
        v.Brush(c.CreateSurfaceBrush(t.surface));
        v.Size({t.width, t.height});
        v.Offset({std::round(Px(x) + (Px(w) - t.width) / 2), std::round(Px(y) + (Px(h) - t.height) / 2), 0});
        SetTextHalo(v, m_halo, Px(4));
        root.Children().InsertAtTop(v);
        return v;
    }
    // The switch, as macOS's: a 52 x 28 track (YDesk blue when on) and a wide white pill of a knob. Held, the knob
    // becomes a clear glass lens a size larger, which can be dragged along the track; let go, it springs to the side
    // it is nearer to (a plain click flips it), squashing as it lands.
    static constexpr float kTrackW = 52, kTrackH = 28, kKnobW = 32, kKnobH = 24, kTravel = kTrackW - 4 - kKnobW;
    void Switch(wuc::ContainerVisual const& root, std::wstring const& id, float x, float y, bool on, bool focused, bool hot) {
        auto const& c = m_gpu.Compositor();
        if (focused) Plate(root, x - 4, y - 4, kTrackW + 8, kTrackH + 8, (kTrackH + 8) / 2, 0x40FFFFFF);
        Plate(root, x, y, kTrackW, kTrackH, kTrackH / 2, on ? kAccent : (hot ? 0x48FFFFFF : 0x38FFFFFF));
        float rest = on ? kTravel : 0, kx = x + 2 + rest, ky = y + 2;
        if (m_pressedSwitch == id) {
            // The lens, in a layer of its own so a drag moves it without drawing the page again.
            float lw = kKnobW + 12, lh = kKnobH + 12;
            auto lens = c.CreateContainerVisual();
            lens.Offset({Px(kx + kKnobW / 2 - lw / 2), Px(ky + kKnobH / 2 - lh / 2), 0});
            Plate(lens, 0, 0, lw, lh, lh / 2, 0x2CFFFFFF);
            Plate(lens, 5, 3, lw - 10, lh * 0.38f, lh * 0.19f, 0x2EFFFFFF);  // the light caught along its top
            FolderRim edge; edge.Make(c, Px(1.3f));
            edge.Place(0, 0, Px(lw), Px(lh), Px(lh / 2));
            lens.Children().InsertAtTop(edge.visual);
            root.Children().InsertAtTop(lens);
            m_lens = lens;
            m_lensBaseX = kx + kKnobW / 2 - lw / 2;
            m_lensTop = ky + kKnobH / 2 - lh / 2;
            m_lensRest = rest;
            return;
        }
        Plate(root, kx, ky + 1.5f, kKnobW, kKnobH, kKnobH / 2, 0x30000000);  // the knob's shadow
        auto knob = Plate(root, kx, ky, kKnobW, kKnobH, kKnobH / 2, 0xFAFFFFFF);
        if (m_animSwitch == id) {
            float fromX = x + 2 + std::clamp(m_animFromOffset, 0.0f, kTravel);
            knob.Offset({Px(fromX), Px(ky), 0});
            auto spring = c.CreateSpringVector3Animation();
            spring.FinalValue(winrt::box_value(winrt::Windows::Foundation::Numerics::float3{Px(kx), Px(ky), 0}).as<winrt::Windows::Foundation::IReference<winrt::Windows::Foundation::Numerics::float3>>());
            spring.DampingRatio(0.55f);
            spring.Period(std::chrono::milliseconds(40));
            knob.StartAnimation(L"Offset", spring);
            auto squash = c.CreateVector3KeyFrameAnimation();
            squash.InsertKeyFrame(0.0f, {1.18f, 1.18f, 1});
            squash.InsertKeyFrame(0.4f, {1.16f, 0.86f, 1});
            squash.InsertKeyFrame(1.0f, {1, 1, 1});
            squash.Duration(std::chrono::milliseconds(320));
            knob.CenterPoint({Px(kKnobW / 2), Px(kKnobH / 2), 0});
            knob.StartAnimation(L"Scale", squash);
        }
    }
    // A button: the control centre's tile (translucent white) with its words (and a centred glyph); YDesk blue for the main one.
    void Chip(wuc::ContainerVisual const& root, std::wstring const& text, float x, float y, float w, bool focused, wchar_t const* glyph = nullptr, bool accent = false) {
        bool hot = static_cast<int>(m_hits.size()) == m_hover;
        if (focused) Plate(root, x - 3, y - 3, w + 6, 34, 17, 0x40FFFFFF);
        Plate(root, x, y, w, 28, 14, accent ? kAccent : hot ? 0x36FFFFFF : kTile);
        auto ts = Measure(text, 400, 12.5f, accent);
        float glyphW = glyph ? 14.0f : 0.0f, tx = x + (w - ts.width - glyphW) / 2;
        Text(root, text, tx, y + (28 - ts.height) / 2 - 1, ts.width + 4, ts.height + 2, 12.5f, 0.96f, accent);
        if (glyph) Icon(root, glyph, 9, tx + ts.width + 1, y, 14, 28, 0.8f);
    }
    // Minimize, maximize / restore, close: Windows' buttons, Windows' glyphs, top right as in every app.
    void CaptionButtons() {
        float W = m_width;
        struct Button { wchar_t const* glyph; std::function<void(int)> action; bool close; };
        Button buttons[3] = {{L"\xE921", [this](int) { ShowWindow(m_hwnd, SW_MINIMIZE); }, false},
                             {m_maximized ? L"\xE923" : L"\xE922", [this](int) { ToggleMaximized(); }, false},
                             {L"\xE8BB", [this](int) { RequestClose(); }, true}};
        float bw = 46, bh = 34, x0 = W - 16 - 3 * bw, y0 = 10;
        for (int i = 0; i < 3; ++i) {
            float x = x0 + i * bw;
            int index = static_cast<int>(m_hits.size());
            bool hot = index == m_hover || index == m_focus;
            if (hot) {
                Plate(m_content, x + 2, y0, bw - 4, bh, 10, buttons[i].close ? 0xF0C42B1C : 0x24FFFFFF);
            }
            Icon(m_content, buttons[i].glyph, 10, x + 2, y0, bw - 4, bh, hot ? 1.0f : 0.85f);
            AddHit(x + 2, y0, x + bw - 2, y0 + bh, buttons[i].action);
        }
    }
    void ToggleMaximized() { m_maximized = !m_maximized; Place(); Render(); }

    void Render() {
        if (!m_hwnd || !m_glass || m_rendering) return;
        m_rendering = true;
        struct Reset { bool& value; ~Reset() { value = false; } } reset{m_rendering};
        m_frost->Reset(); m_content.Children().RemoveAll(); m_body.Children().RemoveAll(); m_hits.clear();
        float W = m_width, H = m_height, cx = kContentX, cw = ContentW();
        int navPage = m_page >= 100 ? 4 : std::min(m_page, 4);


        // ---- the sidebar: a pane of glass floating inside the window.
        Text(m_content, L"YDesk", 30, 26, kSide - 40, 28, 20, 1, true);
        Text(m_content, ToolText(L"Settings", L"设置"), 30, 54, kSide - 40, 20, 12, 0.6f);
        static wchar_t const* const kGlyph[5] = {L"\xE713", L"\xE790", L"\xE71D", L"\xE7F4", L"\xE90F"};
        for (int i = 0; i < 5; ++i) {
            float y = 92.0f + i * 40;
            bool current = i == navPage;
            int index = static_cast<int>(m_hits.size());
            if (current) Plate(m_content, 18, y, kSide - 16, 36, 14, 0x30FFFFFF);
            else if (index == m_focus || index == m_hover) Plate(m_content, 18, y, kSide - 16, 36, 14, index == m_focus ? 0x26FFFFFF : 0x14FFFFFF);
            Icon(m_content, kGlyph[i], 15, 24, y, 28, 36, current ? 0.97f : 0.85f);
            Text(m_content, PageName(i), 58, y + 8, kSide - 64, 22, 13.5f, current ? 0.97f : 0.88f, current);
            AddHit(18, y, kSide + 2, y + 36, [this, i](int) { m_page = i; m_scroll = 0; m_focus = -1; m_error.clear(); Render(); });
        }

        // ---- the toolbar: back (on a tool's page) and the pane's name; Windows' buttons at the right.
        CaptionButtons();
        Rows();
        if (m_page >= 100) {  // how to use it, under the tool's own description
            if (auto const* usage = FindToolUsage(ToolOfPage(m_page))) {
                std::wstring title = ToolText(L"How to use", L"使用方法");
                if (usage->chord[0]) title += L"  ·  " + std::wstring(usage->chord);
                if (m_rows.size() >= 1 && m_rows[0].kind == RowKind::Note) m_rows.insert(m_rows.begin() + 1, Row{RowKind::Note, L"", std::move(title), ToolText(usage->en, usage->zh), nullptr, {}, 90});
            }
        }
        size_t first = 0;
        std::wstring title = PageName(navPage), intro = m_page >= 100 ? L"" : PageIntro(m_page);
        if (m_page >= 100 && !m_rows.empty() && m_rows[0].kind == RowKind::Note) { title = m_rows[0].title; intro = m_rows[0].detail; first = 1; }
        float tx = cx;
        if (m_page >= 100) {
            int index = static_cast<int>(m_hits.size());
            bool hot = index == m_hover || index == m_focus;
            Plate(m_content, cx, 14, 30, 30, 15, hot ? 0x36FFFFFF : kTile);
            Icon(m_content, L"\xE76B", 11, cx, 14, 30, 30, 0.95f);
            AddHit(cx, 14, cx + 30, 44, [this](int) { m_page = 4; m_scroll = 0; m_focus = -1; Render(); });
            tx += 42;
        }
        Text(m_content, title, tx, 17, cw - (tx - cx) - 150, 26, 16, 1, true);

        // ---- the pane's header: its tile, name and what it is for (as a macOS pane opens).
        float hy = 60;
        {
            float textW = cw - 32 - 60 - 12;
            float ih = intro.empty() ? 0 : std::min(Measure(intro, textW, 12.5f).height, 120.0f);
            float hh = std::max(84.0f, 16 + 26 + (ih > 0 ? 3 + ih : 0) + 16);
            Frosted(m_content, cx, hy, cw, hh, 20);
            Plate(m_content, cx, hy, cw, hh, 20, kCard);
            float iy = hy + (hh - 52) / 2;
            Plate(m_content, cx + 16, iy, 52, 52, 11, 0x26FFFFFF);
            Icon(m_content, kGlyph[navPage], 22, cx + 16, iy, 52, 52, 1);
            float ty = hy + (hh - 26 - (ih > 0 ? 3 + ih : 0)) / 2;
            Text(m_content, title, cx + 84, ty, textW, 28, 17, 0.97f, true);
            if (ih > 0) Text(m_content, intro, cx + 84, ty + 29, textW, ih + 4, 12.5f, 0.78f);
            hy += hh;
        }
        bool bar = Pending() || m_restartPending || !m_error.empty();
        m_bodyTop = hy + 14;
        m_bodyBottom = H - (bar ? 74 : 14);

        // ---- body: lay out first (a group's plate goes under its rows), then draw what is in view.
        struct Slot { size_t row; float y, h; int group; };
        std::vector<Slot> slots;
        std::vector<std::pair<float, float>> groups;
        auto grouped = [](RowKind k) { return k == RowKind::Setting || k == RowKind::Action || k == RowKind::Module || k == RowKind::Group || k == RowKind::Tool; };
        auto controlWidth = [&](Row const& row) -> float {
            if (row.kind == RowKind::Module) return row.id == L"awake" ? 24 : kTrackW + 30;
            if (row.kind == RowKind::Setting) return IsToggle(row.id) ? kTrackW : std::clamp(Measure(ValueLabel(row.id), 300, 12.5f).width + 40, 96.0f, 210.0f);
            return 112;
        };
        float y = 0;
        int group = -1;
        for (size_t i = first; i < m_rows.size(); ++i) {
            auto const& row = m_rows[i];
            if (grouped(row.kind)) {
                if (group < 0) { groups.push_back({y, 0}); group = static_cast<int>(groups.size()) - 1; }
                float textW = cw - 32 - controlWidth(row) - 16;
                float th = Measure(row.title, textW, 13.5f).height, dh = row.detail.empty() ? 0 : Measure(row.detail, textW, 11.5f).height;
                float h = std::max(52.0f, 12 + th + (dh > 0 ? 2 + dh : 0) + 12);
                slots.push_back({i, y, h, group});
                y += h;
                groups[group].second = y - groups[group].first;
                continue;
            }
            if (group >= 0) { y += 12; group = -1; }
            if (row.kind == RowKind::Header) {
                if (y > 0) y += 10;
                slots.push_back({i, y, 28, -1});
                y += 28;
            } else {
                float th = Measure(row.title, cw - 24, 12.5f, true).height, dh = Measure(row.detail, cw - 24, 11.5f).height;
                float h = 4 + th + (dh > 0 ? 2 + dh : 0) + 12;
                slots.push_back({i, y, h, -1});
                y += h;
            }
        }
        m_contentHeight = y + 8;
        float bodyH = m_bodyBottom - m_bodyTop;
        m_scroll = std::clamp(m_scroll, 0.0f, std::max(0.0f, m_contentHeight - bodyH));
        m_body.Offset({Px(cx - 6), Px(m_bodyTop), 0}); m_body.Size({Px(cw + 12), Px(bodyH)});
        m_body.Clip(m_gpu.Compositor().CreateInsetClip()); m_content.Children().InsertAtTop(m_body);
        float ox = 6;
        auto inView = [&](float top, float h) { return top + h > m_scroll && top < m_scroll + bodyH; };
        for (auto const& g : groups)
            if (inView(g.first, g.second)) { Frosted(m_body, ox, g.first - m_scroll, cw, g.second, 20); Plate(m_body, ox, g.first - m_scroll, cw, g.second, 20, kCard); }
        int lastGroup = -1;
        for (auto const& s : slots) {
            auto const& row = m_rows[s.row];
            bool visible = inView(s.y, s.h);
            float at = s.y - m_scroll, panelY = m_bodyTop + at;
            if (s.group < 0) {
                if (!visible) continue;
                if (row.kind == RowKind::Header) Text(m_body, row.title, ox + 12, at + 8, cw - 24, 20, 12, 0.55f, true);
                else {
                    float th = Measure(row.title, cw - 24, 12.5f, true).height;
                    Text(m_body, row.title, ox + 12, at + 4, cw - 24, th + 4, 13, 0.97f, true);
                    if (!row.detail.empty()) Text(m_body, row.detail, ox + 12, at + 4 + th + 2, cw - 24, s.h - th - 8, 12, 0.78f);
                }
                continue;
            }
            float controlW = controlWidth(row), textW = cw - 32 - controlW - 16;
            if (visible) {
                if (s.group == lastGroup) Plate(m_body, ox + 16, at, cw - 32, 1, 0.5f, 0x26FFFFFF);
                float th = Measure(row.title, textW, 13.5f).height, dh = row.detail.empty() ? 0 : Measure(row.detail, textW, 11.5f).height;
                float ty = at + (s.h - th - (dh > 0 ? 2 + dh : 0)) / 2;
                Text(m_body, row.title, ox + 16, ty, textW, th + 4, 13, 0.97f, true);
                if (dh > 0) Text(m_body, row.detail, ox + 16, ty + th + 2, textW, dh + 4, 11.5f, 0.78f);
            }
            lastGroup = s.group;
            float right = ox + cw - 16, mid = at + s.h / 2;
            auto controlHit = [&](float x, float w, std::function<void(int)> action, bool adjustable, std::wstring sw = L"") {
                AddHit(cx - 6 + x, panelY + s.h / 2 - 15, cx - 6 + x + w, panelY + s.h / 2 + 15, std::move(action), s.y, adjustable, std::move(sw));
            };
            auto switchFor = [&](std::wstring const& id, float x) {
                int index = static_cast<int>(m_hits.size());
                if (visible) Switch(m_body, id, x, mid - kTrackH / 2, m_model.Value(id) != L"0", index == m_focus, index == m_hover);
                controlHit(x, kTrackW, [this, id](int d) { m_animSwitch = id; m_animFromOffset = m_model.Value(id) != L"0" ? kTravel : 0; Change(id, d); }, true, id);
            };
            if (row.kind == RowKind::Setting && IsToggle(row.id)) {
                switchFor(row.id, right - kTrackW);
            } else if (row.kind == RowKind::Setting) {
                auto id = row.id;
                if (visible) Chip(m_body, ValueLabel(id), right - controlW, mid - 14, controlW, static_cast<int>(m_hits.size()) == m_focus, L"\xE8CB");
                controlHit(right - controlW, controlW, [this, id](int d) { Change(id, d); }, true);
            } else if (row.kind == RowKind::Module) {
                auto action = row.action;
                if (row.id != L"awake") switchFor(row.id + L".enabled", right - kTrackW - 26);
                int index = static_cast<int>(m_hits.size());
                if (visible) {
                    if (index == m_focus || index == m_hover) Plate(m_body, ox + 3, at + 3, cw - 6, s.h - 6, 11, index == m_focus ? 0x1EFFFFFF : 0x10FFFFFF);
                    Icon(m_body, L"\xE76C", 10, right - 16, mid - 10, 16, 20, 0.6f);
                }
                AddHit(cx - 6 + ox, panelY, cx - 6 + ox + cw, panelY + s.h, [action](int) { action(); }, s.y);
            } else {
                auto action = row.action;
                std::wstring label = row.id.starts_with(L"button:") ? row.id.substr(7) : row.id == L"browser-wheel" ?
                    (m_wheelState == 1 ? ToolText(L"Turn off", L"关闭") : ToolText(L"Turn on", L"启用")) : ToolText(L"Open", L"打开");
                if (visible) Chip(m_body, label, right - controlW, mid - 14, controlW, static_cast<int>(m_hits.size()) == m_focus, L"\xE76C");
                controlHit(right - controlW, controlW, [action](int) { action(); }, false);
            }
        }
        if (m_contentHeight > bodyH) {
            float thumb = std::max(28.0f, bodyH * bodyH / m_contentHeight);
            Plate(m_content, W - 10, m_bodyTop + (bodyH - thumb) * m_scroll / (m_contentHeight - bodyH), 3, thumb, 1.5f, 0x55FFFFFF);
        }

        // ---- the changes bar, only while there is something to apply (or a restart to make).
        if (bar) {
            float by = H - 62, bw = cw;
            Frosted(m_content, cx, by, bw, 48, 20);
            Plate(m_content, cx, by, bw, 48, 20, kCard);
            std::wstring status = !m_error.empty() ? m_error : m_restartPending && !Pending() ? (m_explorerPending ? ToolText(L"Saved. Restart YDesk and Explorer together to apply.", L"已保存。一起重启 YDesk 和资源管理器后生效。") : ToolText(L"Saved. Restart YDesk to apply the rest.", L"已保存。重启 YDesk 以应用其余更改。")) :
                m_snapWant >= 0 && !m_model.Dirty() ? ToolText(L"Unsaved changes · needs YDesk and Explorer restart", L"有未保存的更改 · 需要重启 YDesk 和资源管理器") :
                m_model.RestartNeeded() ? ToolText(L"Unsaved changes · some need a restart", L"有未保存的更改 · 部分需要重启") : ToolText(L"Unsaved changes", L"有未保存的更改");
            Text(m_content, status, cx + 18, by + 14, bw - 300, 22, 12.5f, 0.92f);
            float x = cx + bw - 12;
            if (Pending()) {
                float aw = 90; x -= aw;
                Chip(m_content, ToolText(L"Apply", L"应用"), x, by + 10, aw, static_cast<int>(m_hits.size()) == m_focus, nullptr, true);
                AddHit(x, by + 10, x + aw, by + 38, [this](int) { Apply(); });
                float dw = 90; x -= dw + 8;
                Chip(m_content, ToolText(L"Discard", L"撤销"), x, by + 10, dw, static_cast<int>(m_hits.size()) == m_focus);
                AddHit(x, by + 10, x + dw, by + 38, [this](int) { m_model.Discard(); m_snapWant = -1; m_error.clear(); Render(); });
            } else if (m_restartPending) {
                float rw = m_explorerPending ? 200 : 128; x -= rw;
                Chip(m_content, m_explorerPending ? ToolText(L"Restart YDesk + Explorer", L"重启 YDesk 和资源管理器") : ToolText(L"Restart YDesk", L"重启 YDesk"), x, by + 10, rw, static_cast<int>(m_hits.size()) == m_focus, nullptr, true);
                AddHit(x, by + 10, x + rw, by + 38, [this](int) { if (!ConfirmDraft()) return; if (m_explorerPending && onRestartAll) onRestartAll(); else if (onRestart) onRestart(); });
            }
        }
        m_animSwitch.clear();
        if (m_focus >= static_cast<int>(m_hits.size())) m_focus = -1;
    }
    bool Apply() {
        bool restart = m_model.RestartNeeded();
        std::vector<std::wstring> changed; DWORD error{};
        if (m_snapWant >= 0) { SetSnapBar(m_snapWant != 0); m_snapWant = -1; m_explorerPending = true; restart = true; }
        if (m_model.Dirty() && !m_model.Save(changed, error)) {
            m_error = error == ERROR_SHARING_VIOLATION ? ToolText(L"Settings changed elsewhere. Close and reopen before retrying.", L"设置已在别处更改，请关闭后重新打开再试。") :
                ToolText(L"Could not save settings. Your current preferences are unchanged.", L"无法保存设置，当前偏好保持不变。");
            Render(); return false;
        }
        m_restartPending = m_restartPending || restart;
        for (auto const& id : changed) {
            if (id == L"glass.mode") {
                SetGlassMode(CurrentGlassMode());
                ApplyMaterial();
                m_glass->Redraw();
            }
            if (id == L"fancyzones.restoresize") PatchFancyZonesRestore(m_model.Value(id) != L"0");
            if (onChanged) onChanged(id);
        }
        m_error.clear(); Render(); return true;
    }
    bool ConfirmDraft() {
        if (!Pending()) return true;
        int choice = MessageBoxW(m_hwnd, ToolText(L"Apply your changes before closing?", L"关闭前应用更改吗？"),
            L"YDesk", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (choice == IDCANCEL) return false;
        if (choice == IDYES) return Apply();
        m_model.Discard(); m_snapWant = -1; return true;
    }
    void RequestClose() { if (ConfirmDraft()) Hide(); }
    int HitAt(float x, float y) const {
        for (int i = 0; i < static_cast<int>(m_hits.size()); ++i) {
            auto const& hit = m_hits[i];
            if (hit.contentY >= 0 && (y < m_bodyTop || y > m_bodyBottom)) continue;
            if (x >= hit.rect.left && x <= hit.rect.right && y >= hit.rect.top && y <= hit.rect.bottom) return i;
        }
        return -1;
    }
    void CaptureKey(UINT vk) {
        if (vk == VK_ESCAPE) { m_capturing.clear(); Render(); return; }
        if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) return;  // wait for the real key
        ChordSpec chord;
        chord.key = vk;
        chord.modifiers = (GetKeyState(VK_CONTROL) < 0 ? MOD_CONTROL : 0) | (GetKeyState(VK_MENU) < 0 ? MOD_ALT : 0) | (GetKeyState(VK_SHIFT) < 0 ? MOD_SHIFT : 0) | ((GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) ? MOD_WIN : 0);
        auto text = FormatChord(chord);
        auto id = m_capturing; m_capturing.clear();
        if (!text.empty() && text.back() != L'?' && chord.modifiers && ParseChordText(text).Valid()) { m_model.Set(id, text); m_error.clear(); }
        else m_error = ToolText(L"That shortcut is not usable. Use at least one of Ctrl, Alt, Shift or Win with a letter, number or F key.", L"该快捷键不可用。请至少配合 Ctrl、Alt、Shift 或 Win，并使用字母、数字或 F 键。");
        Render();
    }
    void Activate(int index, int direction = 1) {
        if (index < 0 || index >= static_cast<int>(m_hits.size())) return;
        auto action = m_hits[index].activate; action(direction);
    }
    void FocusStep(int direction) {
        int count = static_cast<int>(m_hits.size()); if (!count) return;
        m_focus = m_focus < 0 ? (direction < 0 ? count - 1 : 0) : (m_focus + direction + count) % count;
        auto const& hit = m_hits[m_focus];
        if (hit.contentY >= 0) {
            if (hit.rect.top < m_bodyTop) m_scroll = hit.contentY;
            else if (hit.rect.bottom > m_bodyBottom) m_scroll += hit.rect.bottom - m_bodyBottom + 8;
        }
        Render();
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
            if (data && data->dwData == 0x59504147 /* 'YPAG' */ && data->lpData && m_shown) ShowPage(static_cast<wchar_t const*>(data->lpData));
            return TRUE;
        }
        // An app window with its frame hidden: the whole window is the glass's (and Windows still animates it).
        case WM_NCCALCSIZE: if (wp) return 0; break;
        case WM_ACTIVATE: if (m_shown && m_glass && m_behind && !m_placing) { m_underSig = UnderSignature(); RefreshBehind(); m_samplePending = true; } break;  // focus moved: what is under the panel is looked at again
        case WM_NCACTIVATE: return DefWindowProcW(hwnd, msg, wp, -1);  // (no frame to repaint)
        case WM_NCPAINT: return 0;
        case WM_SIZE:
            if (wp == SIZE_MINIMIZED) { if (m_behind) m_behind->SetSuspended(true); }
            else if (wp == SIZE_RESTORED && m_shown && m_glass && m_behind) { m_behind->SetSuspended(false); GetWindowRect(hwnd, &m_window); LayoutGlass(); RefreshBehind(); }
            break;
        case WM_MOUSEMOVE: {
            if (!m_pressedSwitch.empty() && m_lens) {  // dragging a held knob along its track
                m_dragDX = std::clamp(GET_X_LPARAM(lp) / m_scale - m_dragStartX, -m_lensRest, kTravel - m_lensRest);
                if (std::fabs(GET_X_LPARAM(lp) / m_scale - m_dragStartX) > 3) m_dragMoved = true;
                m_lens.Offset({Px(m_lensBaseX + m_dragDX), Px(m_lensTop), 0});
                return 0;
            }
            int hot = HitAt(GET_X_LPARAM(lp) / m_scale - kPad, GET_Y_LPARAM(lp) / m_scale - kPad);
            if (hot != m_hover) {
                m_hover = hot;
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0}; TrackMouseEvent(&track);
                Render();
            }
            return 0;
        }
        case WM_MOUSELEAVE: if (m_hover >= 0) { m_hover = -1; Render(); } return 0;
        case WM_PAINT: { PAINTSTRUCT ps{}; BeginPaint(hwnd, &ps); EndPaint(hwnd, &ps); return 0; }
        case WM_CLOSE: RequestClose(); return 0;
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
        case WM_NCHITTEST: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; ScreenToClient(hwnd, &p);
            float x = p.x / m_scale - kPad, y = p.y / m_scale - kPad;
            if (x < 0 || y < 0 || x >= m_width || y >= m_height) return HTTRANSPARENT;
            // Anything pressable is the panel's; the header and the empty glass around it move the window.
            if (HitAt(x, y) >= 0) return HTCLIENT;
            if (y < m_bodyTop - 8 || (x < kSide && y > 94 + 5 * 44)) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_MOVE:
            // While it is dragged the glass goes with it, showing what is under it at each place (the captures of
            // the windows below are refreshed a few times a second; the lens follows every move).
            if (m_shown && m_glass && !m_placing) {
                GetWindowRect(hwnd, &m_window);
                LayoutGlass();
                ULONGLONG now = GetTickCount64();
                if (now - m_lastBehind > 120) { m_lastBehind = now; RefreshBehind(); }
                else SetTimer(hwnd, kBehindTimer, 130, nullptr);
            }
            break;
        case WM_TIMER:
            if (wp == kLiveTimer) { LiveTick(); return 0; }
            if (wp == kBehindTimer) { KillTimer(hwnd, kBehindTimer); if (m_shown) { m_lastBehind = GetTickCount64(); RefreshBehind(); } return 0; }
            break;
        case WM_EXITSIZEMOVE:
            GetWindowRect(hwnd, &m_window);
            if (m_shown && m_glass) { LayoutGlass(); RefreshBehind(); }
            return 0;
        case WM_DPICHANGED:
            if (m_shown && !m_rendering && !m_placing) { Place(); Render(); } return 0;
        case WM_DISPLAYCHANGE: if (m_shown && !m_placing) { Place(); Render(); } return 0;
        case WM_LBUTTONDOWN:
            m_pressed = HitAt(GET_X_LPARAM(lp) / m_scale - kPad, GET_Y_LPARAM(lp) / m_scale - kPad);
            if (m_pressed >= 0) {
                m_focus = m_pressed; m_pressedSwitch = m_hits[m_pressed].sw;
                m_dragStartX = GET_X_LPARAM(lp) / m_scale; m_dragDX = 0; m_dragMoved = false;
                SetCapture(hwnd); Render();
            }
            return 0;
        case WM_LBUTTONUP: {
            int hit = HitAt(GET_X_LPARAM(lp) / m_scale - kPad, GET_Y_LPARAM(lp) / m_scale - kPad), pressed = m_pressed;
            // (read the held knob before releasing capture: WM_CAPTURECHANGED clears it)
            std::wstring held = m_pressedSwitch; m_pressedSwitch.clear(); m_lens = nullptr;
            m_pressed = -1; if (GetCapture() == hwnd) ReleaseCapture();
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
            if (hit == pressed) Activate(hit);
            return 0;
        }
        case WM_CAPTURECHANGED: m_pressed = -1; if (!m_pressedSwitch.empty()) { m_pressedSwitch.clear(); Render(); } return 0;
        case WM_MOUSEWHEEL: m_scroll -= GET_WHEEL_DELTA_WPARAM(wp) / 120.0f * 80; Render(); return 0;
        case WM_SYSKEYDOWN:
            if (!m_capturing.empty()) { CaptureKey(static_cast<UINT>(wp)); return 0; }
            break;
        case WM_KEYDOWN:
            if (!m_capturing.empty()) { CaptureKey(static_cast<UINT>(wp)); return 0; }
            if (wp == VK_ESCAPE) { RequestClose(); return 0; }
            if (wp == VK_TAB) { FocusStep(GetKeyState(VK_SHIFT) < 0 ? -1 : 1); return 0; }
            if (wp == VK_DOWN || wp == VK_UP) { FocusStep(wp == VK_UP ? -1 : 1); return 0; }
            if (wp == VK_RETURN || wp == VK_SPACE) { Activate(m_focus); return 0; }
            if (wp == VK_LEFT || wp == VK_RIGHT) {
                if (m_focus >= 0 && m_focus < static_cast<int>(m_hits.size()) && m_hits[m_focus].adjustable)
                    Activate(m_focus, wp == VK_LEFT ? -1 : 1);
                return 0;
            }
            if (wp == VK_NEXT || wp == VK_PRIOR) { m_scroll += (wp == VK_NEXT ? 1 : -1) * BodyH() * .8f; Render(); return 0; }
            if (wp == 'S' && GetKeyState(VK_CONTROL) < 0) { Apply(); return 0; }
            break;
        case kRedraw: m_queued = false; if (m_shown && m_glass) m_glass->Redraw(); return 0;
        case kReleaseBackdrop: if (!m_shown && m_behind) m_behind->Clear(); return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};
} // namespace ydesk
