#pragma once
// YDesk's glass under Windows' notification centre (Win+N). That panel runs in ShellExperienceHost,
// an AppContainer sandbox that may not capture the screen, so YDesk's control-centre mod there
// cannot draw glass (2026-11-07). It writes where its two cards are (notifications, calendar) into
// its own temp folder; YDesk reads that and lays its own LiquidGlass — the dock's and Win+A's —
// under exactly those rectangles, in one click-through window just below the Notification Center
// window, only while that is on screen (user: "材质请使用和win+a以及ydesk的一样").
//   file: %LOCALAPPDATA%\Packages\Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy\AC\Temp\ydesk-cards.txt
//   lines: "<x> <y> <w> <h> <radius>" (screen px) per card, or "hidden"
#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "adaptive_material.h"
#include "behind_windows.h"
#include "gpu.h"
#include "hidden_capture.h"
#include "launchpad_material.h"
#include "liquid_glass.h"
#include "log.h"
#include "wallpaper_source.h"

namespace ydesk {

class NotificationGlass {
public:
    static constexpr wchar_t kClassName[] = L"YDeskNotificationGlass";

    NotificationGlass(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance) : m_gpu(gpu), m_wallpaper(wallpaper) {
        wchar_t* base = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base)))
            m_path = (std::filesystem::path(base) / L"Packages" / L"Microsoft.Windows.ShellExperienceHost_cw5n1h2txyewy" / L"AC" / L"Temp" /
                      L"ydesk-cards.txt")
                         .wstring();
        CoTaskMemFree(base);
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &NotificationGlass::StaticProc;
        wc.hInstance = instance;
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        m_hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClassName,
                                 L"YDesk Notification Glass", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
        DWORD corner = 1;  // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(m_hwnd, 33, &corner, sizeof(corner));
        m_scale = GetDpiForWindow(m_hwnd) / 96.0f;
        auto const& c = gpu.Compositor();
        winrt::com_ptr<interop::ICompositorDesktopInterop> desktop;
        winrt::check_hresult(winrt::get_unknown(c)->QueryInterface(interop::IID_ICompositorDesktopInterop, desktop.put_void()));
        winrt::check_hresult(desktop->CreateDesktopWindowTarget(m_hwnd, TRUE, winrt::put_abi(m_target)));
        m_root = c.CreateContainerVisual();
        m_target.Root(m_root);
        m_behind = std::make_unique<BehindWindows>(gpu);
        wallpaper.Listen([this] { m_dirty = true; });
        m_behind->onChange = [this] { m_dirty = true; };
        ChangeWindowMessageFilterEx(m_hwnd, WM_APP + 0x63, MSGFLT_ALLOW, nullptr);
        SetTimer(m_hwnd, 1, 250, nullptr); // fallback when sandbox IPC cannot reach us
        // Win+N losing the keyboard (Win+A opening over it, a click elsewhere) takes this glass away at
        // once: waiting for Win+N's own close and the next poll left its cards' glass under Win+A's
        // opening for a few frames (user 11:05: "win+a打开的瞬间的背景会有明显的撕裂感").
        s_self = this;
        m_front = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, &NotificationGlass::Front, 0, 0, WINEVENT_OUTOFCONTEXT);
        // Win+N's window coming out of hiding starts the glass at once, not at the
        // keyboard-focus change (or the next timer tick) that used to follow it.
        m_uncloak = SetWinEventHook(EVENT_OBJECT_UNCLOAKED, EVENT_OBJECT_UNCLOAKED, nullptr, &NotificationGlass::Uncloaked, 0, 0,
                                    WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    ~NotificationGlass() {
        if (m_front) UnhookWinEvent(m_front);
        if (m_uncloak) UnhookWinEvent(m_uncloak);
        s_self = nullptr;
        m_behind->onChange = {};
        if (m_hwnd) DestroyWindow(m_hwnd);
    }
    NotificationGlass(NotificationGlass const&) = delete;
    NotificationGlass& operator=(NotificationGlass const&) = delete;

private:
    struct Card {
        RECT r{};
        float radius = 26;
        bool operator==(Card const& o) const { return EqualRect(&r, &o.r) && radius == o.radius; }
    };
    std::vector<Card> m_lastCards;
    ULONGLONG m_standInUntil = 0, m_openedAt = 0;
    HWINEVENTHOOK m_uncloak = nullptr;
    struct Piece {
        std::unique_ptr<LiquidGlass> glass;
        Card at;
    };

    static HWND NotificationCenter() {
        for (auto title : {L"Notification Center", L"通知中心"})
            if (HWND h = FindWindowW(L"Windows.UI.Core.CoreWindow", title)) return h;
        return nullptr;
    }
    static bool OnScreen(HWND h) {
        if (!h || !IsWindowVisible(h)) return false;
        DWORD cloaked = 0;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        return !cloaked;
    }

    std::vector<Card> ReadCards() {
        std::vector<Card> cards;
        if (m_path.empty()) return cards;
        FILE* f = _wfopen(m_path.c_str(), L"r");
        if (!f) return cards;
        float x, y, w, h, radius;
        while (fwscanf(f, L"%f %f %f %f %f", &x, &y, &w, &h, &radius) == 5)
            cards.push_back({{static_cast<LONG>(x), static_cast<LONG>(y), static_cast<LONG>(x + w), static_cast<LONG>(y + h)}, radius});
        fclose(f);
        return cards;
    }

    void Hide() {
        RemovePropW(m_hwnd, L"YDesk.NotificationGlassReadyAt");
        m_presentedAt = 0;
        if (!m_shown) return;
        m_shown = false;
        ShowWindow(m_hwnd, SW_HIDE);
        m_hiddenCapture.Hide(m_hwnd, *m_behind);
        SetTimer(m_hwnd, 1, 250, nullptr);
    }

    static DWORD ProcessOf(HWND h) {
        DWORD pid = 0;
        if (h) GetWindowThreadProcessId(h, &pid);
        return pid;
    }
    static bool IsShellHost(DWORD pid) {
        bool yes = false;
        if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            wchar_t path[MAX_PATH]{};
            DWORD n = MAX_PATH;
            if (QueryFullProcessImageNameW(h, 0, path, &n)) {
                std::wstring p(path, n);
                yes = p.size() >= 13 && _wcsicmp(p.c_str() + p.size() - 13, L"ShellHost.exe") == 0 &&
                      (p.size() == 13 || p[p.size() - 14] == L'\\');
            }
            CloseHandle(h);
        }
        return yes;
    }
    static void CALLBACK Uncloaked(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
        auto* self = s_self;
        if (!self || object != OBJID_WINDOW || child != CHILDID_SELF || self->m_shown) return;
        wchar_t cls[40]{};
        if (!GetClassNameW(hwnd, cls, 40) || wcscmp(cls, L"Windows.UI.Core.CoreWindow") != 0) return;
        if (hwnd == NotificationCenter()) PostMessageW(self->m_hwnd, WM_APP + 0x63, 0, 0);
    }
    static void CALLBACK Front(HWINEVENTHOOK, DWORD, HWND hwnd, LONG, LONG, DWORD, DWORD) {
        auto* self = s_self;
        if (!self) return;
        DWORD nc = ProcessOf(NotificationCenter());
        if (nc && ProcessOf(hwnd) == nc) {
            self->m_away = false;
            PostMessageW(self->m_hwnd, WM_APP + 0x63, 0, 0);
            return;
        }
        if (!self->m_shown) return;
        // Only Win+A taking over (ShellHost's Quick Settings opening over it) takes the glass at once;
        // a click elsewhere lets it follow Win+N's own closing slide, as Win+N's key does (user 12:25:
        // clicking away had gone back to the old see-through closing).
        if (!IsShellHost(ProcessOf(hwnd))) return;
        self->m_away = true;
        self->Hide();
    }

    void Poll() {
        PerfScope perf(L"NotificationGlass::Poll");
        HWND nc = NotificationCenter();
        if (!OnScreen(nc)) {
            m_away = false;
            return Hide();
        }
        // Win+N lost the keyboard (Windows is closing it): the glass fades out in the same 140 ms as the mod fades the panel's
        // words (they cannot be followed in their slide, so both leave together instead of one staying behind).
        if (m_away) {
            auto now = GetTickCount64();
            if (!m_fadeAt) m_fadeAt = now;
            float t = std::min(1.0f, static_cast<float>(now - m_fadeAt) / 140.0f);
            m_root.Opacity(1.0f - t * t);
            if (t >= 1.0f) { m_root.Opacity(1.0f); m_fadeAt = 0; return Hide(); }
            SetTimer(m_hwnd, 1, 16, nullptr);
            return;
        }
        if (m_fadeAt) { m_fadeAt = 0; m_root.Opacity(1.0f); }
        auto cards = ReadCards();
        // Opening: Win+N's window is up but its cards are not measured yet (they
        // are written a few frames later). The last opening's cards stand in for
        // those frames, so the glass is there from the first one; the real ones
        // replace them as soon as they are written.
        if (cards.empty() && !m_shown && !m_lastCards.empty()) {
            cards = m_lastCards;
            m_standInUntil = GetTickCount64() + 700;
        }
        // The stand-in is kept for as long as the real cards are late: dropping it at the
        // first poll without a card file made the glass flash away and back (user's
        // recording, 2026-11-15: panel, one empty frame, panel).
        if (cards.empty() && m_shown && GetTickCount64() < m_standInUntil) cards = m_lastCards;
        if (cards.empty()) return Hide();
        if (m_shown || cards != m_lastCards) m_lastCards = cards;
        bool changed = cards.size() != m_pieces.size();
        for (size_t i = 0; !changed && i < cards.size(); i++) changed = !EqualRect(&cards[i].r, &m_pieces[i].at.r);
        RECT all = cards[0].r;
        for (auto const& card : cards) UnionRect(&all, &all, &card.r);
        LONG margin = static_cast<LONG>(std::ceil(34 * m_scale));  // (room for the rim light and shadow)
        RECT window{all.left - margin, all.top - margin, all.right + margin, all.bottom + margin};
        int ww = window.right - window.left, wh = window.bottom - window.top;
        if (!m_shown) {
            RemovePropW(m_hwnd, L"YDesk.NotificationGlassReadyAt");
            // The look for what is behind, read before this glass is on screen (the cards are clear).
            m_look = SolveGlass(Glass::Regular, ReadBackdrop(all));
            changed = true;
        }
        if (changed) {
            auto const& c = m_gpu.Compositor();
            (void)c;
            while (m_pieces.size() < cards.size()) {
                LiquidStyle style = PanelStyle(26);
                style.blur = 0.6f;
                Piece p;
                p.glass = std::make_unique<LiquidGlass>(m_gpu, m_wallpaper, m_behind.get(), style, m_scale);
                m_root.Children().InsertAtTop(p.glass->Visual());
                m_pieces.push_back(std::move(p));
            }
            while (m_pieces.size() > cards.size()) {
                m_root.Children().Remove(m_pieces.back().glass->Visual());
                m_pieces.pop_back();
            }
            m_root.Size({static_cast<float>(ww), static_cast<float>(wh)});
            if (!m_shown) m_hiddenCapture.Resume(m_hwnd, *m_behind);
            m_behind->Update(m_hwnd, all);
            for (size_t i = 0; i < cards.size(); i++) {
                auto& p = m_pieces[i];
                p.at = cards[i];
                auto const& r = cards[i].r;
                float w = static_cast<float>(r.right - r.left), h = static_cast<float>(r.bottom - r.top);
                p.glass->SetAdaptive(m_look.lo, m_look.hi, m_look.shadow);
                p.glass->SetDepth(m_look.depth);
                p.glass->Layout(static_cast<float>(r.left - window.left), static_cast<float>(r.top - window.top), w, h, {window.left, window.top},
                                static_cast<float>(ww), 1.0f, static_cast<float>(r.left), static_cast<float>(r.top));
                p.glass->Redraw();
            }
            if (!m_logged++) Log(L"Notification glass: %zu card(s) under Win+N, first [%ld,%ld %ldx%ld]", cards.size(), cards[0].r.left, cards[0].r.top,
                                 cards[0].r.right - cards[0].r.left, cards[0].r.bottom - cards[0].r.top);
        } else {
            // While it is open: the windows behind found again (one opened, closed or moved behind
            // Win+N; user 10:20: "打开其它界面都不会自动适配"); their first frames redraw it.
            if (GetTickCount64() - m_behindAt > 400) {
                m_behindAt = GetTickCount64();
                m_behind->Update(m_hwnd, all);
            }
        }
        if (m_dirty && !changed) {
            for (auto& p : m_pieces) p.glass->Redraw();
        }
        m_dirty = false;
        // Just below the Notification Center window (its cards over this glass).
        if (changed || GetTickCount64() - m_placedAt > 1000) {  // (and once a second: stay just under it)
            SetWindowPos(m_hwnd, nc, window.left, window.top, ww, wh, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            m_placedAt = GetTickCount64();
        }
        if (!m_shown) m_openedAt = GetTickCount64();
        // Every frame while it opens (the dark fallback cards leave as soon as the stamp
        // below is newer than the mod's opening), then back to 33 ms.
        SetTimer(m_hwnd, 1, GetTickCount64() - m_openedAt < 700 ? 16 : 33, nullptr);
        // Do not ask the native cards to clear their fallback on the same tick
        // that creates the surfaces. A later composition frame must come first.
        auto now = GetTickCount64();
        // (Poll runs again every 33 ms while the glass comes up, so one more
        // poll is already a composition frame later: 20 ms is enough, 60 ms
        // kept the dark fallback cards on screen for two extra frames.)
        if (!m_presentedAt) m_presentedAt = now;
        else if (now - m_presentedAt >= 20 && (m_wallpaper.Surface() || m_behind->Ready()))
            SetPropW(m_hwnd,L"YDesk.NotificationGlassReadyAt",reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(now)));
        m_shown = true;
    }

    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto* self = reinterpret_cast<NotificationGlass*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && msg == WM_TIMER && wp == HiddenCapture::kReleaseTimer) {
            self->m_hiddenCapture.OnTimer(hwnd, *self->m_behind);
            return 0;
        }
        if (self && (msg == WM_TIMER || msg == WM_APP + 0x63)) {
            try {
                self->Poll();
            } catch (...) {
            }
            return 0;
        }
        if (msg == WM_NCHITTEST) return HTTRANSPARENT;
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    Gpu const& m_gpu;
    WallpaperSource& m_wallpaper;
    std::wstring m_path;
    HWND m_hwnd = nullptr;
    float m_scale = 1;
    wuc::Desktop::DesktopWindowTarget m_target{nullptr};
    wuc::ContainerVisual m_root{nullptr};
    std::unique_ptr<BehindWindows> m_behind;
    HiddenCapture m_hiddenCapture;
    std::vector<Piece> m_pieces;
    GlassLook m_look;
    bool m_shown = false, m_dirty = false;
    ULONGLONG m_fadeAt = 0;
    bool m_away = false;  // Win+N lost the keyboard: no glass until it has it again
    HWINEVENTHOOK m_front = nullptr;
    static inline NotificationGlass* s_self = nullptr;
    int m_logged = 0;
    ULONGLONG m_placedAt = 0, m_behindAt = 0, m_presentedAt = 0;
};

}  // namespace ydesk
