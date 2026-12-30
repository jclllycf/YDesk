// YDesk's glass under Windows' own panels (the hybrid route, docs/NATIVE_PANELS_ROUTE_2026-11-06.md):
// "打开 Windows 原生的东西等等都是要把ui效果全部换成我们的ydesk效果" with "所有原本的功能一个都不能少"
// (user, 2026-11-06). Windows' Quick Settings keeps every function; the Windhawk notification-centre
// styler (scripts/Native/Set-NativeSkin.ps1) only makes its cards' own background almost invisible
// (alpha 3/255) and takes away their shadow and border, and YDesk draws its liquid glass beneath.
//
// Quick Settings is ShellHost's `ControlCenterWindow`, a tall transparent window in Windows'
// notification band (z-band 4, above every desktop window, so a YDesk topmost window always stays
// under it). Its cards are found in Windows Graphics Capture frames of that window: the rows that
// are not fully transparent. So the glass follows Windows' own slide in, page changes (Wi-Fi list,
// mixer) and media card exactly, and opens with YDesk's elastic motion. Nothing is drawn while the
// cards are still opaque (no styler): the glass is then just hidden behind them.
// [skin] quicksettings=0 in settings.ini turns it off.
#pragma once

#include "adaptive_material.h"
#include "panel_cards.h"
#include "behind_windows.h"
#include "elastic_motion.h"
#include "frame_clock.h"
#include "glass_opening.h"
#include "gpu.h"
#include "hidden_capture.h"
#include "launchpad_material.h"
#include "liquid_glass.h"
#include "log.h"
#include "strings.h"
#include "wallpaper_source.h"

#include <dwmapi.h>
#include <winrt/Windows.Graphics.Capture.h>

#include <algorithm>
#include <memory>
#include <vector>

namespace ydesk {

inline bool SkinQuickSettings() { return GetPrivateProfileIntW(L"skin", L"quicksettings", 1, SettingsPath().c_str()) != 0; }

class NativePanelSkin {
public:
    NativePanelSkin(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance) : m_gpu(gpu), m_open(StartTuning()) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &NativePanelSkin::StaticProc;
        wc.hInstance = instance;
        wc.lpszClassName = L"YDeskPanelSkin";
        RegisterClassExW(&wc);
        // Click-through and never active: Windows' panel above it takes every click.
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                                 wc.lpszClassName, L"YDesk", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
        m_scale = GetDpiForWindow(m_hwnd) / 96.0f;
        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)));
        m_root = c.CreateContainerVisual();
        m_target.Root(m_root);
        m_behind = std::make_unique<BehindWindows>(gpu);
        // YDesk's material at the cards' radius (user, 2026-11-29: one material, one look; it was frosted, blur 3.5).
        LiquidStyle style = PanelStyle(kRadius);
        for (int i = 0; i < kMaxCards; i++) {
            m_glass.push_back(std::make_unique<LiquidGlass>(gpu, wallpaper, m_behind.get(), style, m_scale));
            m_root.Children().InsertAtTop(m_glass.back()->Visual());
        }
        wallpaper.Listen([this] { Queue(); });
        m_behind->onChange = [this] { Queue(); };
        s_self = this;
        for (auto range : {std::pair{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND}, std::pair{EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE},
                           std::pair{EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED}}) {
            if (auto hook = SetWinEventHook(range.first, range.second, nullptr, &NativePanelSkin::OnEvent, 0, 0,
                                            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS))
                m_hooks.push_back(hook);
        }
        Log(L"Panel skin: watching Windows' Quick Settings");
    }
    ~NativePanelSkin() {
        for (auto hook : m_hooks) UnhookWinEvent(hook);
        if (m_mouse) UnhookWindowsHookEx(m_mouse);
        s_self = nullptr;
        m_panel = nullptr;
        FrameClock::Stop(this);
        // Closing WGC can pump messages. Disarm the window and the background
        // callbacks before releasing the panel's own capture.
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
        m_behind->onChange = {};
        m_behind->Clear();
        StopCapture();
        DestroyWindow(m_hwnd);
    }

private:
    static constexpr float kRadius = 24;  // dips; the styler gives the cards the same corners
    static constexpr int kMaxCards = 3;
    static constexpr UINT kPanelMessage = WM_APP + 1, kRedrawMessage = WM_APP + 2, kOutsideMessage = WM_APP + 3;
    static constexpr UINT_PTR kCheckTimer = 1, kKeyboardCloseTimer = 2, kStuckCloseTimer = 3;

    static bool IsQuickSettings(HWND h) {
        wchar_t cls[32]{};
        return h && GetClassNameW(h, cls, 32) && !wcscmp(cls, L"ControlCenterWindow");
    }
    static bool OnScreen(HWND h) {
        if (!h || !IsWindow(h) || !IsWindowVisible(h)) return false;
        DWORD cloaked = 0;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        return cloaked == 0;
    }
    static void CALLBACK OnEvent(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
        if (!s_self || object != OBJID_WINDOW || child != CHILDID_SELF || !IsQuickSettings(hwnd)) return;
        PostMessageW(s_self->m_hwnd, kPanelMessage, 0, reinterpret_cast<LPARAM>(hwnd));
    }

    // Quick Settings came up or went: follow it.
    void Check(HWND panel) {
        bool shown = OnScreen(panel);
        if (shown && panel != m_panel) Attach(panel);
        else if (!shown && panel == m_panel) Detach();
    }

    // Shown: the glass is drawn from the first frame with cards. Quick Settings keeps one window
    // between openings, so its capture is kept running too and frames come with Windows' first
    // one (a fresh capture each time left Windows' tiles bare for ~150 ms, 10:28 check).
    void Attach(HWND panel) {
        if (!SkinQuickSettings()) return;
        if (panel != m_captured && !StartCapture(panel)) return;
        m_panel = panel;
        GetWindowRect(panel, &m_window);
        m_cards.clear();
        m_opened = false;
        int w = m_window.right - m_window.left, h = m_window.bottom - m_window.top;
        SetWindowPos(m_hwnd, HWND_TOPMOST, m_window.left, m_window.top, w, h, SWP_NOACTIVATE);
        m_root.Size({static_cast<float>(w), static_cast<float>(h)});
        SetTimer(m_hwnd, kCheckTimer, 250, nullptr);  // in case an event is missed
        if (!m_mouse) m_mouse = SetWindowsHookExW(WH_MOUSE_LL, &NativePanelSkin::Mouse, GetModuleHandleW(nullptr), 0);
        Log(L"Panel skin: Quick Settings up (%ld,%ld %dx%d)", m_window.left, m_window.top, w, h);
    }

    // A click outside Quick Settings closes it, as in Windows. Windows does that itself when the
    // click activates another window; a click on YDesk's bar, dock or desktop activates nothing,
    // so Quick Settings kept the keyboard and stayed open (user, 11:00: "点击别的地方不会消失").
    static LRESULT CALLBACK Mouse(int code, WPARAM wp, LPARAM lp) {
        if (code == HC_ACTION && s_self && s_self->m_panel && (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN)) {
            auto const& m = *reinterpret_cast<MSLLHOOKSTRUCT const*>(lp);
            if (!(m.flags & LLMHF_INJECTED) && !PtInRect(&s_self->m_window, m.pt)) PostMessageW(s_self->m_hwnd, kOutsideMessage, 0, 0);
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    void ClickedOutside() {
        if (!m_panel) return;
        SetTimer(m_hwnd, kKeyboardCloseTimer, 120, nullptr);  // still in front then: it heard nothing
        SetTimer(m_hwnd, kStuckCloseTimer, 450, nullptr);     // still open, not in front: stuck
    }
    // Windows' own ways to close it: Esc while it has the keyboard, else Win+A again.
    void CloseQuickSettings(bool keyboard) {
        if (!m_panel || !OnScreen(m_panel)) return;
        bool front = GetForegroundWindow() == m_panel;
        if (keyboard != front) return;
        s_dismissedAt = GetTickCount64();
        std::vector<WORD> keys = front ? std::vector<WORD>{VK_ESCAPE} : std::vector<WORD>{VK_LWIN, 'A'};
        std::vector<INPUT> in;
        for (WORD k : keys) in.push_back(Key(k, false));
        for (auto it = keys.rbegin(); it != keys.rend(); ++it) in.push_back(Key(*it, true));
        SendInput(static_cast<UINT>(in.size()), in.data(), sizeof(INPUT));
        Log(L"Panel skin: clicked outside, closing Quick Settings (%ls)", front ? L"Esc" : L"Win+A");
    }
    static INPUT Key(WORD vk, bool up) {
        INPUT k{};
        k.type = INPUT_KEYBOARD;
        k.ki.wVk = vk;
        k.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
        return k;
    }

public:
    // Suppress only the press that dismissed the panel, never a later intentional click.
    static bool DismissedSince(ULONGLONG press) { return press && s_dismissedAt && s_dismissedAt >= press; }

private:

    bool StartCapture(HWND panel) {
        StopCapture();
        try {
            auto factory = winrt::get_activation_factory<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>();
            winrt::com_ptr<interop::IGraphicsCaptureItemInterop> itemInterop;
            winrt::check_hresult(winrt::get_unknown(factory)->QueryInterface(interop::IID_IGraphicsCaptureItemInterop, itemInterop.put_void()));
            winrt::check_hresult(itemInterop->CreateForWindow(panel, winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(),
                                                              winrt::put_abi(m_item)));
            m_size = m_item.Size();
            m_pool = winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool::Create(
                m_gpu.Device(), winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, m_size);
            m_session = m_pool.CreateCaptureSession(m_item);
            try { m_session.IsBorderRequired(false); } catch (...) {}
            try { m_session.IsCursorCaptureEnabled(false); } catch (...) {}
            m_frameToken = m_pool.FrameArrived({this, &NativePanelSkin::OnFrame});
            m_session.StartCapture();
            m_captured = panel;
            Log(L"Panel skin: capturing Quick Settings' window");
            return true;
        } catch (winrt::hresult_error const& e) {
            Log(L"Panel skin: Windows would not let Quick Settings be captured (0x%08X); no glass", static_cast<unsigned>(e.code()));
            StopCapture();
            return false;
        }
    }

    // Windows closed it: the glass goes with it (Windows' content is already leaving).
    void Detach() {
        KillTimer(m_hwnd, kCheckTimer);
        KillTimer(m_hwnd, kKeyboardCloseTimer);
        KillTimer(m_hwnd, kStuckCloseTimer);
        if (m_mouse) UnhookWindowsHookEx(m_mouse);
        m_mouse = nullptr;
        m_panel = nullptr;
        LogCards(L"closed; last");
        if (!IsWindow(m_captured)) StopCapture();  // (a new ShellHost: captured afresh next time)
        Fade();
    }
    void Fade() {
        m_opened = false;
        if (!IsWindowVisible(m_hwnd)) return;
        m_open.Aim(0);
        FrameClock::Run(this, [this](float dt) { return Step(dt); });
    }
    void LogCards(wchar_t const* what) const {
        std::wstring list;
        for (auto const& r : m_cards)
            list += L" " + std::to_wstring(r.left) + L"," + std::to_wstring(r.top) + L"-" + std::to_wstring(r.right) + L"," + std::to_wstring(r.bottom);
        Log(L"Panel skin: %ls %zu card(s):%ls", what, m_cards.size(), list.c_str());
    }

    void StopCapture() {
        if (m_pool) {
            m_pool.FrameArrived(m_frameToken);
            try { m_session.Close(); } catch (...) {}
            try { m_pool.Close(); } catch (...) {}
        }
        m_session = nullptr;
        m_pool = nullptr;
        m_item = nullptr;
        m_captured = nullptr;
    }

    void OnFrame(winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool const& pool, winrt::Windows::Foundation::IInspectable const&) {
        Busy busy(L"panel skin: reading Quick Settings' cards");
        auto frame = pool.TryGetNextFrame();
        if (!frame || !m_panel) return;  // (closed: frames are let go unread)
        if (!OnScreen(m_panel)) return Detach();
        auto size = frame.ContentSize();
        if (size.Width != m_size.Width || size.Height != m_size.Height) {
            m_size = size;
            m_pool.Recreate(m_gpu.Device(), winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
            return;
        }
        winrt::com_ptr<interop::IDirect3DDxgiInterfaceAccess> access;
        if (FAILED(winrt::get_unknown(frame.Surface())->QueryInterface(interop::IID_IDirect3DDxgiInterfaceAccess, access.put_void()))) return;
        winrt::com_ptr<ID3D11Texture2D> source;
        if (FAILED(access->GetInterface(__uuidof(ID3D11Texture2D), source.put_void()))) return;
        if (!m_staging || m_stagingW != size.Width || m_stagingH != size.Height) {
            m_staging = nullptr;
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = static_cast<UINT>(size.Width);
            desc.Height = static_cast<UINT>(size.Height);
            desc.MipLevels = desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(m_gpu.D3D()->CreateTexture2D(&desc, nullptr, m_staging.put()))) return;
            m_stagingW = size.Width;
            m_stagingH = size.Height;
        }
        D3D11_BOX box{0, 0, 0, static_cast<UINT>(size.Width), static_cast<UINT>(size.Height), 1};
        m_gpu.Context()->CopySubresourceRegion(m_staging.get(), 0, 0, 0, 0, source.get(), 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_gpu.Context()->Map(m_staging.get(), 0, D3D11_MAP_READ, 0, &mapped))) return;
        auto cards = FindCards(static_cast<BYTE const*>(mapped.pData), mapped.RowPitch, size.Width, size.Height);
        m_gpu.Context()->Unmap(m_staging.get(), 0);
        if (cards.size() > kMaxCards) cards.resize(kMaxCards);
        // Windows fading its cards out (closing): the glass fades where it was.
        if (cards.empty()) {
            if (m_opened) Fade();
            return;
        }
        bool counted = cards.size() != m_cards.size(), changed = counted;
        for (size_t i = 0; !changed && i < cards.size(); i++) changed = !EqualRect(&cards[i], &m_cards[i]);
        m_cards = std::move(cards);
        if (counted) LogCards(L"now");
        if (!m_opened) Open();
        else if (changed) Apply();
    }

    // The first frame with cards: the look for what is behind them, then YDesk's opening, which
    // starts a little way in (Windows' own content is already fading in).
    void Open() {
        bool showing = IsWindowVisible(m_hwnd) != FALSE;  // (back while it was fading out)
        m_opened = true;
        m_hiddenCapture.Resume(m_hwnd, *m_behind);
        if (!showing) {
            RECT all = Union();
            RECT screen{m_window.left + all.left, m_window.top + all.top, m_window.left + all.right, m_window.top + all.bottom};
            auto look = SolveGlass(Glass::Regular, ReadBackdrop(screen));
            for (auto& g : m_glass) {
                g->SetAdaptive(look.lo, look.hi, look.shadow);
                g->SetDepth(look.depth);
            }
            m_behind->Update(m_hwnd, {screen.left - 8, screen.top - 8, screen.right + 8, screen.bottom + 8});
            m_open.Reset(0.12f);
        }
        m_open.Aim(1);
        Apply();
        // Drawn afresh from what is behind now: reopened at the same place, Layout sees nothing
        // new, and over a still desktop nothing else asks for a redraw, so the glass showed the
        // last opening's backdrop (user, 11:00: an old page and a stripe of wallpaper in it).
        for (size_t i = 0; i < m_cards.size() && i < m_glass.size(); i++) m_glass[i]->Redraw();
        if (!showing) ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        FrameClock::Run(this, [this](float dt) { return Step(dt); });
    }

    RECT Union() const {
        RECT all = m_cards.empty() ? RECT{} : m_cards[0];
        for (auto const& r : m_cards) UnionRect(&all, &all, &r);
        return all;
    }

    bool Step(float dt) {
        m_open.Step(dt);
        Apply();
        if (!m_opened && m_open.OpenClamped() < 0.02f) {
            ShowWindow(m_hwnd, SW_HIDE);
            m_cards.clear();
            // Keep the panel's own card detector warm. Only its background
            // windows are idle, and only once the last fade frame has gone.
            m_hiddenCapture.Hide(m_hwnd, *m_behind);
            return false;
        }
        return !m_open.Settled();
    }

    // Each card's glass, at its shape this frame: YDesk's opening about the corner nearest the
    // bar (top) or the screen edge Windows opened it from.
    void Apply() {
        float ww = static_cast<float>(m_window.right - m_window.left);
        RECT all = Union();
        bool fromTop = (all.top + all.bottom) / 2 < (m_window.bottom - m_window.top) / 2;
        D2D1_POINT_2F anchor{static_cast<float>(all.right), static_cast<float>(fromTop ? all.top : all.bottom)};
        m_root.Opacity(std::clamp(m_open.OpenClamped() * 2.4f, 0.0f, 1.0f));
        for (size_t i = 0; i < m_glass.size(); i++) {
            auto& g = m_glass[i];
            if (i >= m_cards.size()) {
                g->Visual().IsVisible(false);
                continue;
            }
            auto const& r = m_cards[i];
            D2D1_RECT_F rest{static_cast<float>(r.left), static_cast<float>(r.top), static_cast<float>(r.right), static_cast<float>(r.bottom)};
            auto f = OpeningShape(rest, anchor, 0.94f, m_open);
            g->Visual().IsVisible(true);
            g->Layout(f.x, f.y, f.w, f.h, {m_window.left, m_window.top}, ww, 1.0f, m_window.left + f.x, m_window.top + f.y);
        }
    }

    void Queue() {
        if (m_panel && !m_queued) m_queued = PostMessageW(m_hwnd, kRedrawMessage, 0, 0) != FALSE;
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto* self = reinterpret_cast<NativePanelSkin*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self) {
            switch (msg) {
                case kPanelMessage:
                    self->Check(reinterpret_cast<HWND>(lp));
                    return 0;
                case kRedrawMessage:
                    self->m_queued = false;
                    if (self->m_panel)
                        for (size_t i = 0; i < self->m_cards.size() && i < self->m_glass.size(); i++) self->m_glass[i]->Redraw();
                    return 0;
                case kOutsideMessage:
                    self->ClickedOutside();
                    return 0;
                case WM_TIMER:
                    if (wp == HiddenCapture::kReleaseTimer) {
                        self->m_hiddenCapture.OnTimer(hwnd, *self->m_behind);
                        return 0;
                    }
                    if (wp == kCheckTimer && self->m_panel && !OnScreen(self->m_panel)) self->Detach();
                    if (wp == kKeyboardCloseTimer || wp == kStuckCloseTimer) {
                        KillTimer(hwnd, wp);
                        self->CloseQuickSettings(wp == kKeyboardCloseTimer);
                    }
                    return 0;
                case WM_MOUSEACTIVATE:
                    return MA_NOACTIVATE;
            }
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    Gpu const& m_gpu;
    HWND m_hwnd = nullptr, m_panel = nullptr, m_captured = nullptr;
    RECT m_window{};
    float m_scale = 1;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr};
    std::unique_ptr<BehindWindows> m_behind;
    HiddenCapture m_hiddenCapture;
    std::vector<std::unique_ptr<LiquidGlass>> m_glass;
    std::vector<RECT> m_cards;
    ElasticMotion m_open;
    bool m_opened = false, m_queued = false;
    std::vector<HWINEVENTHOOK> m_hooks;
    HHOOK m_mouse = nullptr;  // only while Quick Settings is open
    static inline ULONGLONG s_dismissedAt = 0;
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem m_item{nullptr};
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool m_pool{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession m_session{nullptr};
    winrt::event_token m_frameToken{};
    winrt::Windows::Graphics::SizeInt32 m_size{};
    winrt::com_ptr<ID3D11Texture2D> m_staging;
    int m_stagingW = 0, m_stagingH = 0;
    static inline NativePanelSkin* s_self = nullptr;
};

}  // namespace ydesk
