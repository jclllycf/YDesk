// PtGlassHost: renders YDesk's Start-menu LiquidGlass (PanelStyle + SolveGlass(Glass::Tinted) + FolderRim)
// beneath hosted PowerToys utilities and Command Palette windows, and attaches ydesk-pt-tap.dll to their
// WinUI 3 visual trees on demand. Controlled by [skin] ptglass=1 (default on).
#pragma once

#include <windows.h>
#include <dwmapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include "adaptive_material.h"
#include "behind_windows.h"
#include "gpu.h"
#include "launchpad_material.h"
#include "liquid_glass.h"
#include "log.h"
#include "pt_glass_protocol.h"
#include "scene_backdrop.h"
#include "strings.h"
#include "wallpaper_source.h"

namespace ydesk {

inline bool PtGlassEnabled() {
    return GetPrivateProfileIntW(L"skin", L"ptglass", 1, SettingsPath().c_str()) != 0;
}

class PtGlassHost {
public:
    PtGlassHost(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance)
        : m_gpu(gpu), m_wallpaper(wallpaper), m_instance(instance), m_behind(gpu, true) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = &PtGlassHost::ReceiverProc;
        wc.hInstance = instance;
        wc.lpszClassName = pt_glass::kReceiverClass;
        RegisterClassW(&wc);

        m_receiver = CreateWindowExW(0, pt_glass::kReceiverClass, L"YDesk PT Glass Receiver", 0,
                                     0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, this);
        if (!m_receiver) return;

        s_self = this;
        m_behind.onChange = [this] { m_backdropDirty = true; };
        m_wallpaper.Listen([this] { m_backdropDirty = true; });

        for (auto const& range : {
                 std::pair{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
                 std::pair{EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE},
                 std::pair{EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED},
                 std::pair{EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE}}) {
            if (auto h = SetWinEventHook(range.first, range.second, nullptr, &PtGlassHost::OnWinEvent,
                                         0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS)) {
                m_hooks.push_back(h);
            }
        }

        SetTimer(m_receiver, kTimerSync, 33, nullptr);
        SetTimer(m_receiver, kTimerScan, 700, nullptr);
        ScanProcesses();
    }

    ~PtGlassHost() {
        s_self = nullptr;
        for (auto h : m_hooks) if (h) UnhookWinEvent(h);
        for (auto& [pid, proc] : m_processes) if (proc.helper) CloseHandle(proc.helper);
        m_slots.clear();
        if (m_receiver) DestroyWindow(m_receiver);
    }

    PtGlassHost(PtGlassHost const&) = delete;
    PtGlassHost& operator=(PtGlassHost const&) = delete;

private:
    static constexpr UINT kMsgWinEvent = WM_APP + 78;
    static constexpr UINT_PTR kTimerSync = 1, kTimerScan = 2;
    static constexpr wchar_t kSlotClass[] = L"YDesk.PtGlass.Slot";

    struct CardVisual {
        std::unique_ptr<LiquidGlass> glass;
        wuc::SpriteVisual veil{nullptr};
        wuc::CompositionRoundedRectangleGeometry veilShape{nullptr};
        FolderRim rim;
        float radiusDip = 0;
        float scale = 0;
        GlassLook look{};
        bool hasLook = false;
        bool sampledWindows = false;
    };

    struct WindowSlot {
        HWND target = nullptr;
        HWND hwnd = nullptr;
        bool topmost = false;
        winrt::Windows::UI::Composition::Desktop::DesktopWindowTarget compTarget{nullptr};
        wuc::ContainerVisual root{nullptr};
        std::array<CardVisual, pt_glass::kMaxCards> cards{};
        RECT lastWinRect{};
        pt_glass::WindowLayout lastLayout{};
        float lastScale = 0;

        ~WindowSlot() {
            if (hwnd) DestroyWindow(hwnd);
        }
    };

    struct AttachedProcess {
        DWORD pid = 0;
        HANDLE helper = nullptr;
        int attachedViews = 0;
        ULONGLONG retryAt = 0;
        bool wpfStyled = false;
    };

    inline static PtGlassHost* s_self = nullptr;

    Gpu const& m_gpu;
    WallpaperSource& m_wallpaper;
    HINSTANCE m_instance{};
    BehindWindows m_behind;
    SceneBackdrop m_scene;
    HWND m_receiver = nullptr;
    std::vector<HWINEVENTHOOK> m_hooks;
    std::unordered_map<DWORD, AttachedProcess> m_processes;
    std::unordered_map<HWND, std::unique_ptr<WindowSlot>> m_slots;
    bool m_backdropDirty = true;
    ULONGLONG m_allClosedAt = 0;
    ULONGLONG m_lastBehindUpdate = 0;

    static bool IsTargetExeName(wchar_t const* name, bool& isWpf) {
        isWpf = false;
        if (!name) return false;
        if (!_wcsicmp(name, L"PowerToys.FancyZonesEditor.exe")) { isWpf = true; return true; }
        if (!_wcsicmp(name, L"Microsoft.CmdPal.UI.exe")) return true;
        static constexpr wchar_t const* kWinUiExes[] = {
            L"PowerToys.ColorPickerUI.exe",
            L"PowerToys.PowerOCR.exe",
            L"PowerToys.MeasureToolUI.exe",
            L"PowerToys.Peek.UI.exe",
            L"PowerToys.AdvancedPaste.exe",
            L"PowerToys.ShortcutGuide.exe",
            L"PowerToys.PowerAccent.exe",
            L"PowerToys.EnvironmentVariables.exe",
            L"PowerToys.RegistryPreview.exe",
            L"PowerToys.FileLocksmithUI.exe",
            L"PowerToys.ImageResizer.exe",
            L"PowerToys.PowerRename.exe",
        };
        for (auto* e : kWinUiExes) if (!_wcsicmp(name, e)) return true;
        return false;
    }

    static bool OnScreen(HWND h) {
        if (!h || !IsWindow(h) || !IsWindowVisible(h) || IsIconic(h)) return false;
        DWORD cloaked = 0;
        return FAILED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || !cloaked;
    }

    static void CALLBACK OnWinEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG obj, LONG child, DWORD, DWORD) {
        if (!s_self || !hwnd || obj != OBJID_WINDOW || child != CHILDID_SELF) return;
        if (event == EVENT_OBJECT_LOCATIONCHANGE) {
            if (GetPropW(hwnd, pt_glass::kPropSeq)) {
                PostMessageW(s_self->m_receiver, pt_glass::kUpdateMessage, 1, reinterpret_cast<LPARAM>(hwnd));
            }
            return;
        }
        wchar_t cls[64]{};
        if (!GetClassNameW(hwnd, cls, ARRAYSIZE(cls))) return;
        if (!wcscmp(cls, L"WinUIDesktopWin32WindowClass") || !wcsncmp(cls, L"HwndWrapper[PowerToys.FancyZonesEditor", 38)) {
            PostMessageW(s_self->m_receiver, kMsgWinEvent, event, reinterpret_cast<LPARAM>(hwnd));
        }
    }

    std::wstring AttachHelperPath() const {
        wchar_t self[MAX_PATH]{};
        DWORD len = GetModuleFileNameW(nullptr, self, ARRAYSIZE(self));
        wchar_t* slash = len ? wcsrchr(self, L'\\') : nullptr;
        if (!slash) return {};
        return std::wstring(self, slash + 1) + L"ShellPanels\\PtGlass\\ydesk-pt-attach.exe";
    }

    void StyleWpfWindows(DWORD pid) {
        EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            DWORD wpid = 0;
            GetWindowThreadProcessId(hwnd, &wpid);
            if (wpid != static_cast<DWORD>(lp) || !IsWindowVisible(hwnd)) return TRUE;
            DWORD dark = 1, round = 2 /*DWMWCP_ROUND*/, acrylic = 3 /*DWMSBT_TRANSIENTWINDOW*/;
            DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
            DwmSetWindowAttribute(hwnd, 33, &round, sizeof(round));
            DwmSetWindowAttribute(hwnd, 38, &acrylic, sizeof(acrylic));
            return TRUE;
        }, static_cast<LPARAM>(pid));
    }

    void ScanProcesses(DWORD urgentPid = 0) {
        if (!PtGlassEnabled()) return;
        std::wstring helper = AttachHelperPath();
        bool haveHelper = !helper.empty() && GetFileAttributesW(helper.c_str()) != INVALID_FILE_ATTRIBUTES;

        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return;
        DWORD mySession = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &mySession);

        ULONGLONG now = GetTickCount64();
        std::map<DWORD, bool> aliveTargets;
        PROCESSENTRY32W pe{sizeof(pe)};
        for (BOOL more = Process32FirstW(snap, &pe); more; more = Process32NextW(snap, &pe)) {
            bool isWpf = false;
            if (!IsTargetExeName(pe.szExeFile, isWpf)) continue;
            DWORD sess = 0;
            if (!ProcessIdToSessionId(pe.th32ProcessID, &sess) || sess != mySession) continue;
            aliveTargets[pe.th32ProcessID] = isWpf;
        }
        CloseHandle(snap);

        for (auto it = m_processes.begin(); it != m_processes.end();) {
            if (!aliveTargets.count(it->first)) {
                if (it->second.helper) CloseHandle(it->second.helper);
                it = m_processes.erase(it);
            } else {
                ++it;
            }
        }

        for (auto const& [pid, isWpf] : aliveTargets) {
            auto& st = m_processes[pid];
            st.pid = pid;
            if (isWpf) {
                StyleWpfWindows(pid);
                continue;
            }
            if (!haveHelper) continue;
            if (st.helper && WaitForSingleObject(st.helper, 0) == WAIT_OBJECT_0) {
                DWORD code = 1;
                GetExitCodeProcess(st.helper, &code);
                CloseHandle(st.helper);
                st.helper = nullptr;
                if (code >= 100) st.attachedViews = static_cast<int>(code) - 100;
            }
            if (st.helper) continue;
            bool needRetry = (pid == urgentPid) || (st.attachedViews == 0 && now >= st.retryAt);
            if (!needRetry) continue;
            st.retryAt = now + (st.attachedViews == 0 ? 1500 : 4000);
            std::wstring cmd = L"\"" + helper + L"\" " + std::to_wstring(pid) + L" " + std::to_wstring(st.attachedViews);
            STARTUPINFOW si{sizeof(si)};
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(helper.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                st.helper = pi.hProcess;
            }
        }
    }

    WindowSlot* EnsureSlot(HWND target, bool topmost) {
        auto& ptr = m_slots[target];
        if (ptr && ptr->hwnd && ptr->topmost != topmost) {
            ptr.reset();
        }
        if (ptr) return ptr.get();

        static bool registered = false;
        if (!registered) {
            WNDCLASSEXW wc{sizeof(wc)};
            wc.lpfnWndProc = DefWindowProcW;
            wc.hInstance = m_instance;
            wc.lpszClassName = kSlotClass;
            RegisterClassExW(&wc);
            registered = true;
        }

        auto slot = std::make_unique<WindowSlot>();
        slot->target = target;
        slot->topmost = topmost;
        DWORD ex = WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
        if (topmost) ex |= WS_EX_TOPMOST;
        slot->hwnd = CreateWindowExW(ex, kSlotClass, L"YDesk Module Glass", WS_POPUP, 0, 0, 1, 1,
                                     nullptr, nullptr, m_instance, nullptr);
        if (!slot->hwnd) return nullptr;
        DWORD corner = 1;  // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(slot->hwnd, 33, &corner, sizeof(corner));
        SetLayeredWindowAttributes(slot->hwnd, 0, 255, LWA_ALPHA);

        auto& c = m_gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        if (FAILED(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()))) return nullptr;
        if (FAILED(desktop->CreateDesktopWindowTarget(slot->hwnd, FALSE, winrt::put_abi(slot->compTarget)))) return nullptr;
        slot->root = c.CreateContainerVisual();
        slot->compTarget.Root(slot->root);

        ptr = std::move(slot);
        return ptr.get();
    }

    void EnsureCardVisual(CardVisual& cv, wuc::ContainerVisual const& parent, float radiusDip, float scale) {
        if (cv.glass && std::fabs(cv.radiusDip - radiusDip) <= 0.4f && std::fabs(cv.scale - scale) <= 0.02f) return;
        if (cv.glass) {
            try { parent.Children().Remove(cv.glass->Visual()); } catch (...) {}
            if (cv.veil) try { parent.Children().Remove(cv.veil); } catch (...) {}
            if (cv.rim.visual) try { parent.Children().Remove(cv.rim.visual); } catch (...) {}
        }
        auto& c = m_gpu.Compositor();
        cv.glass = std::make_unique<LiquidGlass>(m_gpu, m_wallpaper, &m_behind, ReadablePanelStyle(radiusDip), scale);  // sealed PowerToys glass: unchanged
        parent.Children().InsertAtTop(cv.glass->Visual());
        cv.veil = c.CreateSpriteVisual();
        cv.veilShape = c.CreateRoundedRectangleGeometry();
        cv.veil.Clip(c.CreateGeometricClip(cv.veilShape));
        parent.Children().InsertAtTop(cv.veil);
        cv.rim = {};
        if (!cv.glass->OwnsRim()) {
            cv.rim.Make(c, 1.2f * scale);
            parent.Children().InsertAtTop(cv.rim.visual);
        }
        cv.radiusDip = radiusDip;
        cv.scale = scale;
        cv.hasLook = false;
        cv.sampledWindows = false;
    }

    void UpdateTarget(HWND target) {
        if (!PtGlassEnabled() || !OnScreen(target)) {
            m_slots.erase(target);
            return;
        }
        DWORD pid = 0;
        GetWindowThreadProcessId(target, &pid);
        if (!m_processes.contains(pid)) return;
        auto layout = pt_glass::Read(target);
        if (!layout.seq || layout.count == 0) {
            m_slots.erase(target);
            return;
        }
        RECT winRect{};
        if (!GetWindowRect(target, &winRect)) {
            m_slots.erase(target);
            return;
        }
        int winW = winRect.right - winRect.left;
        int winH = winRect.bottom - winRect.top;
        if (winW <= 8 || winH <= 8) return;

        for (size_t i = 0; i < layout.count; ++i) {
            auto const& box = layout.cards[i].rect;
            if (box.left < 0 || box.top < 0 || box.right > layout.winSize.cx || box.bottom > layout.winSize.cy ||
                box.right <= box.left || box.bottom <= box.top) return;
        }
        bool topmost = (GetWindowLongPtrW(target, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        WindowSlot* slot = EnsureSlot(target, topmost);
        if (!slot) return;

        float scale = GetDpiForWindow(target) / 96.0f;
        if (scale < 0.5f) scale = 1.0f;

        // Union of all cards in screen coordinates for BehindWindows capture.
        RECT unionScreen{};
        for (size_t i = 0; i < layout.count; ++i) {
            RECT s{
                winRect.left + layout.cards[i].rect.left,
                winRect.top + layout.cards[i].rect.top,
                winRect.left + layout.cards[i].rect.right,
                winRect.top + layout.cards[i].rect.bottom,
            };
            if (i == 0) unionScreen = s;
            else UnionRect(&unionScreen, &unionScreen, &s);
        }

        // Position slot->hwnd immediately beneath target in Z-order BEFORE BehindWindows::Update scans below slot->hwnd,
        // so neither target nor slot->hwnd is ever captured into the glass backdrop!
        SetWindowPos(slot->hwnd, target, winRect.left, winRect.top, winW, winH,
                     SWP_NOACTIVATE | (IsWindowVisible(slot->hwnd) ? 0 : SWP_NOREDRAW));

        ULONGLONG now = GetTickCount64();
        bool movedOrResized = !EqualRect(&winRect, &slot->lastWinRect) || slot->lastLayout.seq != layout.seq;
        if (movedOrResized || now - m_lastBehindUpdate >= 160) {
            m_lastBehindUpdate = now;
            RECT captureArea = unionScreen;
            InflateRect(&captureArea, 12, 12);
            m_behind.Update(target, captureArea, 6, true);
        }

        slot->root.Size({static_cast<float>(winW), static_cast<float>(winH)});

        for (size_t i = 0; i < pt_glass::kMaxCards; ++i) {
            auto& cv = slot->cards[i];
            if (i >= layout.count) {
                if (cv.glass) cv.glass->Visual().IsVisible(false);
                if (cv.veil) cv.veil.IsVisible(false);
                if (cv.rim.visual) cv.rim.visual.IsVisible(false);
                continue;
            }

            auto const& spec = layout.cards[i];
            float cw = static_cast<float>(spec.rect.right - spec.rect.left);
            float ch = static_cast<float>(spec.rect.bottom - spec.rect.top);
            float cx = static_cast<float>(spec.rect.left);
            float cy = static_cast<float>(spec.rect.top);
            if (cw < 8.0f || ch < 8.0f) continue;

            EnsureCardVisual(cv, slot->root, spec.radiusDip, scale);
            cv.glass->Visual().IsVisible(true);
            cv.veil.IsVisible(true);
            if (cv.rim.visual) cv.rim.visual.IsVisible(true);

            bool capturedWindows = m_behind.Ready() != 0;
            if (!cv.hasLook || (capturedWindows && !cv.sampledWindows)) {
                RECT cardScreen{
                    winRect.left + spec.rect.left,
                    winRect.top + spec.rect.top,
                    winRect.left + spec.rect.right,
                    winRect.top + spec.rect.bottom,
                };
                // Sample the same wallpaper and captured windows as the lens.
                // The foreground tool window is already visible at this point.
                cv.look = SolveGlass(Glass::Tinted, m_scene.Read(m_gpu, m_wallpaper, &m_behind, cardScreen));
                cv.veil.Brush(m_gpu.Compositor().CreateColorBrush(Argb(cv.look.veil)));
                cv.glass->SetAdaptive(cv.look.lo, cv.look.hi, cv.look.shadow);
                cv.glass->SetDepth(cv.look.depth);
                cv.hasLook = true;
                cv.sampledWindows = capturedWindows;
            }

            POINT origin{winRect.left + spec.rect.left, winRect.top + spec.rect.top};
            cv.glass->Layout(cx, cy, cw, ch, {winRect.left, winRect.top}, static_cast<float>(winW), 1.0f,
                             static_cast<float>(origin.x), static_cast<float>(origin.y));
            float rPx = spec.radiusDip * scale;
            cv.veil.Offset({cx, cy, 0.0f});
            cv.veil.Size({cw, ch});
            cv.veilShape.Size({cw, ch});
            cv.veilShape.CornerRadius({rPx, rPx});
            if (cv.rim.visual) cv.rim.Place(cx, cy, cw, ch, rPx);
            if (!movedOrResized && m_backdropDirty) cv.glass->Redraw();
        }

        // Place glass slot immediately beneath target HWND in Z-order!
        SetWindowPos(slot->hwnd, target, winRect.left, winRect.top, winW, winH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        slot->lastWinRect = winRect;
        slot->lastLayout = layout;
        slot->lastScale = scale;
        m_allClosedAt = 0;
    }

    void SyncAll() {
        for (auto it = m_slots.begin(); it != m_slots.end();) {
            HWND target = it->first;
            if (!OnScreen(target) || !pt_glass::Read(target).seq) {
                it = m_slots.erase(it);
            } else {
                ++it;
            }
        }
        std::vector<HWND> changed;
        for (auto& [target, slot] : m_slots) {
            RECT cur{};
            auto seq = reinterpret_cast<UINT_PTR>(GetPropW(target, pt_glass::kPropSeq));
            if (GetWindowRect(target, &cur) && (!EqualRect(&cur, &slot->lastWinRect) || m_backdropDirty || seq != slot->lastLayout.seq)) {
                changed.push_back(target);
            } else {
                // Ensure Z-order stays directly under target if focus changed.
                if (GetWindow(target, GW_HWNDNEXT) != slot->hwnd) {
                    SetWindowPos(slot->hwnd, target, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                }
            }
        }
        for (auto target : changed) UpdateTarget(target);
        m_backdropDirty = false;

        if (m_slots.empty()) {
            ULONGLONG now = GetTickCount64();
            if (!m_allClosedAt) m_allClosedAt = now;
            else if (now - m_allClosedAt >= 5000) {
                m_behind.Clear();
                m_allClosedAt = 0;
            }
        }
    }

    void DiscoverPublishedWindows() {
        EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
            auto& host = *reinterpret_cast<PtGlassHost*>(param);
            if (host.m_slots.contains(hwnd) || !GetPropW(hwnd, pt_glass::kPropSeq) || !OnScreen(hwnd)) return TRUE;
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (host.m_processes.contains(pid)) host.UpdateTarget(hwnd);
            return TRUE;
        }, reinterpret_cast<LPARAM>(this));
    }

    static LRESULT CALLBACK ReceiverProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        auto* self = reinterpret_cast<PtGlassHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        try {
            if (msg == pt_glass::kUpdateMessage) {
                HWND target = reinterpret_cast<HWND>(lp);
                if (wp == 0) self->m_slots.erase(target);
                else self->UpdateTarget(target);
                return 0;
            }
            if (msg == kMsgWinEvent) {
                HWND target = reinterpret_cast<HWND>(lp);
                DWORD pid = 0;
                GetWindowThreadProcessId(target, &pid);
                if (pid) self->ScanProcesses(pid);
                if (GetPropW(target, pt_glass::kPropSeq)) self->UpdateTarget(target);
                return 0;
            }
            if (msg == WM_TIMER) {
                if (wp == kTimerSync) self->SyncAll();
                else if (wp == kTimerScan) { self->ScanProcesses(); self->DiscoverPublishedWindows(); }
                return 0;
            }
        } catch (...) {}
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

}  // namespace ydesk
