#pragma once

#include <inspectable.h>
#include <tlhelp32.h>

#include "adaptive_material.h"
#include "hidden_capture.h"
#include "scene_backdrop.h"
#include "launchpad_material.h"
#include "pinyin_glass_window.h"
#include "shell_glass_protocol.h"

namespace ydesk {

// Shared YDesk renderer for the isolated native Quick Settings and notification
// adapter. Windows owns all input and controls. The adapter leaves the original
// backdrop visible until this window has drawn the matching layout.
class ShellGlass {
public:
    ShellGlass(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance, bool panels, bool tray,
               HWND pinyinCandidate = nullptr)
        : m_gpu(gpu), m_wallpaper(wallpaper), m_behind(gpu, true),
          m_pinyinCandidate(pinyinCandidate), m_panels(panels), m_tray(tray) {
        if (m_pinyinCandidate) {
            if (!shell_glass::PinyinFrame(m_pinyinCandidate, 0, true)) return;
            GetWindowThreadProcessId(m_pinyinCandidate, &m_pinyinPid);
        }
        WNDCLASSW cls{};
        cls.lpfnWndProc = WindowProc;
        cls.hInstance = instance;
        cls.lpszClassName = m_pinyinCandidate ? shell_glass::kPinyinReceiverClass : shell_glass::kReceiverClass;
        if (m_pinyinCandidate && FindWindowW(cls.lpszClassName, nullptr)) return;
        RegisterClassW(&cls);
        m_window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                                   cls.lpszClassName, L"YDesk Shell Glass", WS_POPUP, 0, 0, 1, 1,
                                   nullptr, nullptr, instance, this);
        if (!m_window) return;
        try {
            auto& compositor = m_gpu.Compositor();
            winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
            winrt::check_hresult(winrt::get_unknown(compositor)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
            winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_window, TRUE, winrt::put_abi(m_target)));
            m_root = compositor.CreateContainerVisual();
            m_target.Root(m_root);
            m_behind.onChange = [this] { m_dirty = true; };
            SetTimer(m_window, 1, m_pinyinCandidate ? 16 : 33, nullptr);
            if (m_pinyinCandidate) return;
            SetTimer(m_window, 2, 750, nullptr);
            for (auto const& range : {std::pair{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
                                      std::pair{EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE}}) {
                m_hooks[m_hookCount++] = SetWinEventHook(range.first, range.second, nullptr, OnWinEvent, 0, 0,
                                                        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
            }
            AttachAdapters();
        } catch (...) {
            DestroyWindow(m_window);
            m_window = nullptr;
        }
    }
    ~ShellGlass() {
        for (auto hook : m_hooks)
            if (hook) UnhookWinEvent(hook);
        for (auto& adapter : m_adapters)
            if (adapter.loader) CloseHandle(adapter.loader);
        if (m_window) {
            Hide();
            DestroyWindow(m_window);
        }
    }
    ShellGlass(ShellGlass const&) = delete;
    ShellGlass& operator=(ShellGlass const&) = delete;
    bool Created() const { return m_window != nullptr; }

private:
    struct Adapter {
        DWORD shellPid = 0;
        HANDLE loader = nullptr;
        ULONGLONG retryAt = 0;
        bool attached = false;
        bool wasVisible = false;
        DWORD lastExit = MAXDWORD;
        ULONGLONG rescanAt = 0;  // while a panel is open the loader looks for XAML views the host has created since
        int rescans = 0;
        int views = 0;  // XAML views (diagnostic connections) the loader has attached in this host
    };

    static constexpr wchar_t kQuickClass[] = L"ControlCenterWindow";
    static constexpr wchar_t kNotificationClass[] = L"Windows.UI.Core.CoreWindow";
    static constexpr wchar_t kOverflowClass[] = L"TopLevelWindowForOverflowXamlIsland";
    static constexpr UINT kShellWindow = WM_APP + 50;

    static void CALLBACK OnWinEvent(HWINEVENTHOOK, DWORD, HWND shell, LONG object, LONG child, DWORD, DWORD) {
        if (!shell || object != OBJID_WINDOW || child != CHILDID_SELF) return;
        wchar_t cls[64]{};
        if (!GetClassNameW(shell, cls, ARRAYSIZE(cls))) return;
        if (wcscmp(cls, kQuickClass) && wcscmp(cls, kNotificationClass) && wcscmp(cls, kOverflowClass)) return;
        if (auto receiver = FindWindowW(shell_glass::kReceiverClass, nullptr))
            PostMessageW(receiver, kShellWindow, 0, reinterpret_cast<LPARAM>(shell));
    }

    bool SurfaceEnabled(shell_glass::Surface surface) const {
        return surface == shell_glass::Surface::TrayOverflow ? m_tray : m_panels;
    }

    void AttachAdapters() {
        wchar_t executable[MAX_PATH]{};
        auto length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
        if (!length || length >= ARRAYSIZE(executable)) return;
        auto* filename = wcsrchr(executable, L'\\');
        if (!filename) return;
        std::wstring program(executable, filename + 1);
        auto panelLoader = program + L"ShellPanels\\xamldump.exe";
        auto notificationLoader = program + L"ShellPanels\\Notification\\xamldump.exe";
        bool notificationSpecific = GetFileAttributesW(notificationLoader.c_str()) != INVALID_FILE_ATTRIBUTES;
        auto trayLoader = program + L"ShellGlass\\xamldump.exe";
        if (GetFileAttributesW(trayLoader.c_str()) == INVALID_FILE_ATTRIBUTES) trayLoader = panelLoader;

        DWORD shellPids[3]{};
        HWND windows[] = {m_panels ? FindWindowW(kQuickClass, nullptr) : nullptr,
                          m_panels ? FindWindowW(kNotificationClass, L"Notification Center") : nullptr,
                          m_tray ? FindWindowW(kOverflowClass, nullptr) : nullptr};
        for (size_t i = 0; i < std::size(windows); ++i) {
            if (i == 2 ? !m_tray : !m_panels) continue;
            if (windows[i] && OnScreen(windows[i])) GetWindowThreadProcessId(windows[i], &shellPids[i]);
        }
        if (OnScreen(m_observedOwner)) {
            for (size_t i = 0; i < std::size(windows); ++i) {
                auto surface = static_cast<shell_glass::Surface>(i + 1);
                if (SurfaceEnabled(surface) && IsShellOwner(m_observedOwner, surface))
                    GetWindowThreadProcessId(windows[i] = m_observedOwner, &shellPids[i]);
            }
        }
        // The desktop shell already identifies the taskbar's Explorer even when
        // the overflow is closed and standalone folder Explorer processes exist.
        if (m_tray && !shellPids[2]) GetWindowThreadProcessId(GetShellWindow(), &shellPids[2]);
        if ((m_panels && (!shellPids[0] || !shellPids[1])) || (m_tray && !shellPids[2])) {
            auto processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (processes == INVALID_HANDLE_VALUE) return;
            DWORD session = 0;
            ProcessIdToSessionId(GetCurrentProcessId(), &session);
            PROCESSENTRY32W entry{sizeof(entry)};
            for (BOOL more = Process32FirstW(processes, &entry); more; more = Process32NextW(processes, &entry)) {
                int index = _wcsicmp(entry.szExeFile, L"ShellHost.exe") == 0 ? 0 :
                            _wcsicmp(entry.szExeFile, L"ShellExperienceHost.exe") == 0 ? 1 :
                            _wcsicmp(entry.szExeFile, L"explorer.exe") == 0 ? 2 : -1;
                DWORD targetSession = 0;
                if (index >= 0 && (index == 2 ? m_tray : m_panels) && !shellPids[index] &&
                    ProcessIdToSessionId(entry.th32ProcessID, &targetSession) && targetSession == session)
                    shellPids[index] = entry.th32ProcessID;
            }
            CloseHandle(processes);
        }

        auto now = GetTickCount64();
        for (size_t i = 0; i < std::size(shellPids); ++i) {
            auto& adapter = m_adapters[i];
            if (adapter.shellPid != shellPids[i]) {
                if (adapter.loader) CloseHandle(adapter.loader);
                adapter = {};
                adapter.shellPid = shellPids[i];
            }
            if (adapter.loader && WaitForSingleObject(adapter.loader, 0) == WAIT_OBJECT_0) {
                DWORD exitCode = 1;
                GetExitCodeProcess(adapter.loader, &exitCode);
                CloseHandle(adapter.loader);
                adapter.loader = nullptr;
                adapter.attached = exitCode == 0 || exitCode == 3 || exitCode >= 100; // An older adapter must retire with its host.
                if (exitCode >= 100) adapter.views = static_cast<int>(exitCode) - 100;
                if (adapter.lastExit != exitCode) Log(L"Shell glass adapter pid %lu exited %lu", adapter.shellPid, exitCode);
                adapter.lastExit = exitCode;
            }
            bool visible = OnScreen(windows[i]);
            if (visible && !adapter.wasVisible) { adapter.retryAt = now; adapter.rescans = 0; adapter.rescanAt = now + 200; }
            adapter.wasVisible = visible;
            bool rescan = adapter.attached && visible && i != 2 && adapter.rescans < 8 && now >= adapter.rescanAt;
            if (rescan) { adapter.rescans++; adapter.rescanAt = now + 700; }
            if (!adapter.shellPid || (adapter.attached && !rescan) || adapter.loader || (!rescan && now < adapter.retryAt)) continue;
            if (i == 1 && notificationSpecific && !visible) continue;
            auto const& loader = i == 2 ? trayLoader : i == 1 && notificationSpecific ? notificationLoader : panelLoader;
            if (GetFileAttributesW(loader.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
            adapter.retryAt = now + (visible ? 2250 : 15000);
            auto args = L"\"" + loader + L"\" " + std::to_wstring(adapter.shellPid) +
                        (i == 2 ? L" --tray-glass" : i == 1 && notificationSpecific ? L" --notification-glass" : L" --shell-glass") +
                        (i == 2 ? L"" : L" " + std::to_wstring(adapter.views));
            STARTUPINFOW startup{sizeof(startup)};
            PROCESS_INFORMATION process{};
            if (CreateProcessW(loader.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                               nullptr, nullptr, &startup, &process)) {
                CloseHandle(process.hThread);
                adapter.loader = process.hProcess;
            }
        }
    }

    struct Candidate {
        HWND owner = nullptr;
        shell_glass::Layout layout;
        RECT bounds{};
        HWND frame = nullptr;
    };

    static bool OnScreen(HWND window) {
        DWORD cloak = 0;
        return window && IsWindowVisible(window) && !IsIconic(window) &&
            (FAILED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof(cloak))) || !cloak);
    }

    static bool IsShellOwner(HWND window, shell_glass::Surface surface) {
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return false;
        wchar_t image[1024]{}, windows[MAX_PATH]{};
        DWORD length = ARRAYSIZE(image);
        bool ok = QueryFullProcessImageNameW(process, 0, image, &length) != FALSE;
        CloseHandle(process);
        UINT size = GetWindowsDirectoryW(windows, ARRAYSIZE(windows));
        if (!ok || !size || size >= ARRAYSIZE(windows) || length <= size ||
            _wcsnicmp(image, windows, size) != 0 || image[size] != L'\\') return false;
        auto* name = wcsrchr(image, L'\\');
        wchar_t cls[64]{};
        GetClassNameW(window, cls, ARRAYSIZE(cls));
        if (surface == shell_glass::Surface::QuickSettings)
            return name && _wcsicmp(name + 1, L"ShellHost.exe") == 0 && wcscmp(cls, kQuickClass) == 0;
        if (surface == shell_glass::Surface::TrayOverflow)
            return name && _wcsicmp(name + 1, L"explorer.exe") == 0 && wcscmp(cls, kOverflowClass) == 0;
        return name && _wcsicmp(name + 1, L"ShellExperienceHost.exe") == 0 &&
            wcscmp(cls, kNotificationClass) == 0;
    }

    void ReportPinyinWait(wchar_t const* reason) {
        if (reason == m_pinyinWait) return;
        m_pinyinWait = reason;
        if (reason) Log(L"Pinyin preview: %ls", reason);
    }

    Candidate FindSurface() {
        if (m_pinyinCandidate) {
            auto frame = shell_glass::PinyinFrame(m_pinyinCandidate, m_pinyinPid);
            if (!OnScreen(frame) || !OnScreen(m_pinyinCandidate)) return {};
            auto layout = shell_glass::Read(m_pinyinCandidate, true);
            RECT bounds{};
            if (layout.surface != shell_glass::Surface::PinyinCandidate) return {};
            if (!shell_glass::PinyinClientBounds(m_pinyinCandidate, bounds) ||
                layout.size.cx != bounds.right - bounds.left || layout.size.cy != bounds.bottom - bounds.top) {
                ReportPinyinWait(L"renderer bounds differ from the published client size");
                return {};
            }
            return {m_pinyinCandidate, layout, bounds, frame};
        }
        // Quick Settings is in a shell z-band. Use the event handle and the
        // foreground window directly, even when ordinary enumeration omits it.
        auto candidate = [&](HWND window) -> Candidate {
            if (!OnScreen(window)) return {};
            auto layout = shell_glass::Read(window, true);
            if (!layout.sequence) {
                layout = shell_glass::Read(window);
                if (layout.surface != shell_glass::Surface::TrayOverflow) return {};
            }
            RECT bounds{};
            if (!layout.sequence || !SurfaceEnabled(layout.surface) || !GetWindowRect(window, &bounds) ||
                layout.size.cx != bounds.right - bounds.left || layout.size.cy != bounds.bottom - bounds.top) return {};
            if ((window != m_owner || layout.surface != m_layout.surface) && !IsShellOwner(window, layout.surface)) return {};
            return {window, layout, bounds};
        };
        for (auto window : {GetForegroundWindow(), m_observedOwner, m_owner}) {
            if (auto found = candidate(window); found.owner) return found;
        }
        if (m_panels) {
            if (auto found = candidate(FindWindowW(kQuickClass, nullptr)); found.owner) return found;
            for (auto title : {L"Notification Center", L"通知中心"})
                if (auto found = candidate(FindWindowW(kNotificationClass, title)); found.owner) return found;
        }
        return m_tray ? candidate(FindWindowW(kOverflowClass, nullptr)) : Candidate{};
    }

    void ClearReady() {
        RemovePropW(m_window, shell_glass::kPresentedAt);
        RemovePropW(m_window, shell_glass::kSequence);
        RemovePropW(m_window, shell_glass::kOwner);
        RemovePropW(m_window, shell_glass::kPanelPresentedAt);
        RemovePropW(m_window, shell_glass::kPanelSequence);
        RemovePropW(m_window, shell_glass::kPanelOwner);
        m_firstPaintAt = 0;
    }
    void Hide() {
        if (!m_owner) return;
        ClearReady();
        ShowWindow(m_window, SW_HIDE);
        if (m_pinyinCandidate) m_behind.Clear();
        else m_hiddenCapture.Hide(m_window, m_behind);
        m_owner = nullptr;
        m_openedAt = m_anchorAt = 0;
    }

    static RECT ScreenBand(Candidate const& candidate) {
        RECT band{};
        for (size_t i = 0; i < candidate.layout.count; ++i)
            UnionRect(&band, &band, &candidate.layout.cards[i]);
        OffsetRect(&band, candidate.bounds.left, candidate.bounds.top);
        return band;
    }

    void Anchor(Candidate& panel, ULONGLONG now) {
        if (m_anchorAt && now - m_anchorAt < 95) return;
        if (panel.layout.surface == shell_glass::Surface::TrayOverflow || panel.frame) return;
        HWND bar = FindWindowW(L"YDeskStatusBar", nullptr);
        RECT barBounds{};
        HMONITOR monitor = MonitorFromWindow(panel.owner, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{sizeof(info)};
        if (!bar || !IsWindowVisible(bar) || MonitorFromWindow(bar, MONITOR_DEFAULTTONEAREST) != monitor ||
            !GetWindowRect(bar, &barBounds) || !GetMonitorInfoW(monitor, &info)) return;
        RECT cards = ScreenBand(panel);
        int gap = MulDiv(8, GetDpiForWindow(panel.owner), 96);
        LONG top = std::max(info.rcWork.top, barBounds.bottom) + gap;
        if (cards.bottom - cards.top > info.rcWork.bottom - top) return;
        // The first measurement can include the native slide offset.
        if (now - m_openedAt > 650 && cards.top >= top - 2) return;
        LONG dx = 0, dy = top - cards.top;
        auto anchorName = panel.layout.surface == shell_glass::Surface::QuickSettings ?
            L"YDesk.QuickSettingsAnchorRight" : L"YDesk.NotificationsAnchorRight";
        if (auto anchor = GetPropW(bar, anchorName)) {
            LONG minRight = info.rcWork.left + cards.right - cards.left;
            LONG right = std::clamp(static_cast<LONG>(reinterpret_cast<INT_PTR>(anchor)), std::min(minRight, info.rcWork.right), info.rcWork.right);
            dx = right - cards.right;
        }
        if (std::abs(dx) <= 2 && std::abs(dy) <= 2) return;
        m_anchorAt = now;
        if (SetWindowPos(panel.owner, nullptr, panel.bounds.left + dx, panel.bounds.top + dy, 0, 0,
                         SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOSIZE | SWP_ASYNCWINDOWPOS))
            GetWindowRect(panel.owner, &panel.bounds);
    }

    void UpdateLook(shell_glass::Surface surface, RECT band, ULONGLONG now) {
        m_sampleAt = now;
        m_sampledReady = m_behind.Ready();
        auto backdrop = m_backdropProbe.Read(m_gpu, m_wallpaper, &m_behind, band);
        auto mode = CurrentGlassMode();
        m_look = SolveGlass(Glass::Regular, backdrop, mode);
        if (surface == shell_glass::Surface::QuickSettings && mode != GlassMode::Light) {
            // Windows' labels don't have YDesk's text halos.
            float exposure = backdrop.valid ? Smooth(0.55f, 0.95f, LinearToSrgb(backdrop.bright)) : 0.55f;
            m_look.hi = std::min(m_look.hi, std::lerp(0.96f, 0.59f, exposure));
            m_look.depth = std::max(m_look.depth, exposure * 0.8f);
        }
    }

    void ApplyLook(LiquidGlass& glass) const {
        glass.SetAdaptive(m_look.lo, m_look.hi, m_look.shadow);
        glass.SetDepth(m_look.depth);
    }

    void DrawLayout(Candidate const& panel, RECT band, float scale, bool first) {
        LONG margin = static_cast<LONG>(std::ceil(34 * scale));
        InflateRect(&band, margin, margin);
        if (scale != m_scale || panel.layout.surface != m_layout.surface) {
            m_root.Children().RemoveAll();
            m_pieces.clear();
            m_scale = scale;
        }
        while (m_pieces.size() < panel.layout.count) {
            // Every shell surface: YDesk's material (user, 2026-11-29: one material, one look; others were frosted, blur 2).
            LiquidStyle style = PanelStyle(26);
            style.blur = 0.6f;
            if (panel.layout.surface == shell_glass::Surface::QuickSettings) {
                style.blur = 0.5f;
                style.shadowBlur = 12.0f;
                style.shadowOffset = 3.5f;
                style.shadowOpacity = 0.09f;
            }
            if (panel.frame) {
                style = PanelStyle(10);
                style.shadowOpacity = 0.0f;
            }
            auto piece = std::make_unique<LiquidGlass>(m_gpu, m_wallpaper, &m_behind, style, scale);
            m_root.Children().InsertAtTop(piece->Visual());
            m_pieces.push_back(std::move(piece));
        }
        while (m_pieces.size() > panel.layout.count) {
            m_root.Children().Remove(m_pieces.back()->Visual());
            m_pieces.pop_back();
        }
        int width = band.right - band.left, height = band.bottom - band.top;
        m_root.Size({static_cast<float>(width), static_cast<float>(height)});
        for (size_t i = 0; i < m_pieces.size(); ++i) {
            auto rect = panel.layout.cards[i];
            OffsetRect(&rect, panel.bounds.left, panel.bounds.top);
            auto& glass = *m_pieces[i];
            if (panel.layout.surface != shell_glass::Surface::TrayOverflow) ApplyLook(glass);
            glass.Layout(static_cast<float>(rect.left - band.left), static_cast<float>(rect.top - band.top),
                         static_cast<float>(rect.right - rect.left), static_cast<float>(rect.bottom - rect.top),
                         {band.left, band.top}, static_cast<float>(width), 1.0f,
                         static_cast<float>(rect.left), static_cast<float>(rect.top));
            if (first && !glass.HasDrawnFrame()) glass.Redraw();
        }
        HWND after = panel.frame ? panel.frame :
            panel.layout.surface == shell_glass::Surface::QuickSettings ? HWND_TOPMOST : panel.owner;
        UINT flags = SWP_NOACTIVATE | (panel.frame ? 0 : SWP_SHOWWINDOW);
        if (!SetWindowPos(m_window, after, band.left, band.top, width, height, flags))
            winrt::throw_last_error();
    }

    void Poll() {
        auto panel = FindSurface();
        if (!panel.owner || !m_wallpaper.Bitmap()) { Hide(); return; }
        auto now = GetTickCount64();
        bool first = panel.owner != m_owner;
        if (first) {
            Hide();
            if (!m_pinyinCandidate) m_hiddenCapture.Resume(m_window, m_behind);
            m_owner = panel.owner;
            m_openedAt = now;
        }
        Anchor(panel, now);
        bool geometry = first || !EqualRect(&m_bounds, &panel.bounds) || panel.layout.sequence != m_layout.sequence;
        RECT band = ScreenBand(panel);
        if (panel.frame && (geometry || now - m_captureAt >= 250)) {
            size_t startBudget = !first && now - m_captureAt >= 35 ? 1 : 0;
            if (!m_behind.Update(panel.frame, band, startBudget, true)) {
                ReportPinyinWait(L"the input frame is absent from the capture z-order");
                Hide();
                return;
            }
            if (first || startBudget) m_captureAt = now;
        }
        if (panel.frame && (!m_wallpaper.Frames() || m_behind.Count() != m_behind.Ready())) {
            ReportPinyinWait(!m_wallpaper.Frames() ? L"waiting for wallpaper capture" : L"waiting for application capture");
            ClearReady();
            ShowWindow(m_window, SW_HIDE);
            m_layout = {};
            return;
        }
        if (geometry) {
            // Reserve the visible footprints before drawing any glass. A window
            // with a pending WGC frame covers its area with a neutral fill.
            if (!panel.frame) m_behind.Update(panel.owner, band, 0);
            if (first) m_captureAt = now;
            if (first || now - m_sampleAt >= 180)
                UpdateLook(panel.layout.surface, band, now);
            ClearReady();
            float scale = std::max(96u, GetDpiForWindow(panel.owner)) / 96.0f;
            DrawLayout(panel, band, scale, first);
            if (panel.frame && GetWindow(m_window, GW_HWNDPREV) == panel.frame && !IsWindowVisible(m_window))
                SetWindowPos(m_window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            m_bounds = panel.bounds;
            m_layout = panel.layout;
            m_firstPaintAt = GetTickCount64();
        } else if (!panel.frame && ((m_behind.HasUnstarted() && now - m_captureAt >= 100) || now - m_captureAt >= 450)) {
            m_captureAt = now;
            m_behind.Update(panel.owner, band, 1);
        }
        if (!geometry &&
            ((m_behind.Ready() != m_sampledReady && now - m_sampleAt >= 150) || now - m_sampleAt >= 1000)) {
            UpdateLook(panel.layout.surface, band, now);
            for (auto& glass : m_pieces) ApplyLook(*glass);
            m_dirty = true;
        }
        if (m_dirty || m_wallpaperFrames != m_wallpaper.Frames()) {
            m_dirty = false;
            m_wallpaperFrames = m_wallpaper.Frames();
            for (auto& glass : m_pieces) glass->Redraw();
        }
        bool drawn = std::all_of(m_pieces.begin(), m_pieces.end(), [](auto const& piece) { return piece->HasDrawnFrame(); });
        if (!drawn) { ClearReady(); m_firstPaintAt = now; m_dirty = true; return; }
        bool panels = panel.layout.surface != shell_glass::Surface::TrayOverflow;
        auto ownerKey = panels ? shell_glass::kPanelOwner : shell_glass::kOwner;
        auto sequenceKey = panels ? shell_glass::kPanelSequence : shell_glass::kSequence;
        auto presentedKey = panels ? shell_glass::kPanelPresentedAt : shell_glass::kPresentedAt;
        if (panel.frame) {
            if (!OnScreen(panel.frame) || !IsWindowVisible(m_window) || GetWindow(m_window, GW_HWNDPREV) != panel.frame) {
                ReportPinyinWait(L"the receiver could not stay below the input frame");
                Hide();
                return;
            }
            ReportPinyinWait(nullptr);
            if (!geometry && m_firstPaintAt && now - m_firstPaintAt >= 20 && !shell_glass::Value(m_window, presentedKey)) {
                if (FAILED(DwmFlush())) return;
                auto latest = FindSurface();
                if (latest.frame != panel.frame || latest.layout.sequence != panel.layout.sequence ||
                    !EqualRect(&latest.bounds, &panel.bounds)) return;
            }
        }
        if (!geometry && m_firstPaintAt && now - m_firstPaintAt >= 20 &&
            shell_glass::Put(m_window, ownerKey, reinterpret_cast<UINT_PTR>(panel.owner)) &&
            shell_glass::Put(m_window, sequenceKey, panel.layout.sequence)) {
            if (!shell_glass::Value(m_window, presentedKey))
                Log(L"Shell glass: drew surface %u sequence %llu cards=%zu [%ld,%ld–%ld,%ld]",
                    static_cast<unsigned>(panel.layout.surface), panel.layout.sequence, panel.layout.count,
                    band.left, band.top, band.right, band.bottom);
            shell_glass::Put(m_window, presentedKey, now);
        }
    }

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) SetWindowLongPtrW(window, GWLP_USERDATA,
            reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto* self = reinterpret_cast<ShellGlass*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self && message == kShellWindow) {
            self->m_observedOwner = reinterpret_cast<HWND>(lp);
            if (OnScreen(self->m_observedOwner) && IsShellOwner(self->m_observedOwner, shell_glass::Surface::Notifications)) {
                try { self->AttachAdapters(); } catch (...) {}
            }
            return 0;
        }
        if (self && message == WM_TIMER && wp == HiddenCapture::kReleaseTimer) {
            self->m_hiddenCapture.OnTimer(window, self->m_behind);
            return 0;
        }
        if (self && message == WM_TIMER && wp == 2) {
            try { self->AttachAdapters(); } catch (...) {}
            return 0;
        }
        if (self && message == WM_TIMER) {
            if (!self->m_polling) {
                self->m_polling = true;
                try { self->Poll(); } catch (winrt::hresult_error const& error) {
                    auto result = static_cast<HRESULT>(error.code());
                    if (self->m_drawError != result) Log(L"Shell glass draw failed %08X", static_cast<unsigned>(result));
                    self->m_drawError = result;
                    self->Hide();
                } catch (...) { self->Hide(); }
                self->m_polling = false;
            }
            return 0;
        }
        if (message == WM_NCHITTEST) return HTTRANSPARENT;
        if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        return DefWindowProcW(window, message, wp, lp);
    }

    Gpu const& m_gpu;
    WallpaperSource& m_wallpaper;
    BehindWindows m_behind;
    HiddenCapture m_hiddenCapture;
    HWND m_window = nullptr, m_owner = nullptr, m_observedOwner = nullptr;
    HWND m_pinyinCandidate = nullptr;
    DWORD m_pinyinPid = 0;
    wchar_t const* m_pinyinWait = nullptr;
    RECT m_bounds{};
    shell_glass::Layout m_layout;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr};
    SceneBackdrop m_backdropProbe;
    GlassLook m_look;
    std::vector<std::unique_ptr<LiquidGlass>> m_pieces;
    Adapter m_adapters[3]{};
    HWINEVENTHOOK m_hooks[2]{};
    size_t m_hookCount = 0;
    bool m_panels, m_tray;
    HRESULT m_drawError = S_OK;
    float m_scale = 0;
    bool m_polling = false, m_dirty = false;
    size_t m_sampledReady = 0;
    ULONGLONG m_sampleAt = 0;
    ULONGLONG m_captureAt = 0, m_firstPaintAt = 0, m_wallpaperFrames = 0, m_openedAt = 0, m_anchorAt = 0;
};

}  // namespace ydesk
