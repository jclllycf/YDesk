// The tray icons of other apps in YDesk's status bar (the "tray bridge").
// Apps add, change and remove their icons with Shell_NotifyIcon, which hands
// the request (WM_COPYDATA) to the top-level window of class Shell_TrayWnd
// that FindWindow finds first. YDesk creates such a window of its own, hidden,
// on its own thread, above Explorer's in z-order:
//  - every request is passed on to Explorer's real tray unchanged and its
//    answer returned, so Windows keeps exactly the icons it would have (and
//    has them all when YDesk quits or crashes: nothing to restore);
//  - icon requests are also read, so YDesk knows each icon (its picture, tip,
//    callback message and version) and shows it in the status bar;
//  - "where is my icon?" (Shell_NotifyIconGetRect, apps placing their menus)
//    is answered with the icon's place in YDesk's bar;
//  - app-bar and every other request is only passed on.
// Clicking an icon in the bar sends the app the same callback messages
// Explorer would (left: button down/up and NIN_SELECT; right: button down/up
// and WM_CONTEXTMENU), so its own menu or window opens. When YDesk starts it
// broadcasts TaskbarCreated, as Explorer does when it starts, so running apps
// add their icons again (Explorer gets those too and ignores the duplicates).
// [statusbar] tray=0 turns the bridge off.
#pragma once

#include "log.h"
#include "strings.h"

#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ydesk {

inline bool TrayBridgeEnabled() { return GetPrivateProfileIntW(L"statusbar", L"tray", 1, SettingsPath().c_str()) != 0; }
// [statusbar] compare=1 (user 12:25: "把原本windows托盘和现在我们的托盘都显示出来，我简单做一个对比"): Windows'
// own taskbar is left visible (still auto-hidden at the top: Win+T, or Win+B and Enter on its ^, show its
// tray) and Win+B is Windows' again; YDesk's tray is the ▾ in the bar. Temporary, for comparing.
inline bool TrayCompare() { return GetPrivateProfileIntW(L"statusbar", L"compare", 0, SettingsPath().c_str()) != 0; }

// Explorer's own taskbar (not the bridge's stand-in, which has the same class).
inline HWND ExplorerTaskbar() {
    DWORD self = GetCurrentProcessId();
    for (HWND h = FindWindowExW(nullptr, nullptr, L"Shell_TrayWnd", nullptr); h; h = FindWindowExW(nullptr, h, L"Shell_TrayWnd", nullptr)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != self) return h;
    }
    return nullptr;
}

// As shell32 sends it: handles as 32-bit values, whatever the app's bitness.
struct TrayIconData32 {
    DWORD cbSize, hWnd;
    UINT uID, uFlags, uCallbackMessage;
    DWORD hIcon;
    WCHAR szTip[128];
    DWORD dwState, dwStateMask;
    WCHAR szInfo[256];
    UINT uTimeoutOrVersion;
    WCHAR szInfoTitle[64];
    DWORD dwInfoFlags;
    GUID guidItem;
    DWORD hBalloonIcon;
};
struct TrayRequest {
    DWORD signature, message;
    TrayIconData32 nid;
};
// Shell_NotifyIconGetRect's question.
struct TrayRectQuestion {
    DWORD magic, message, cbSize, padding;
    UINT64 hWnd;
    UINT uID;
    GUID guidItem;
};

struct TrayIcon {
    HWND hwnd = nullptr;
    UINT uid = 0, callback = 0, version = 0;
    GUID guid{};
    bool hasGuid = false, hidden = false;
    HICON icon = nullptr;  // YDesk's own copy
    std::wstring tip;
    UINT64 serial = 0;  // order of arrival (the bar keeps it)
    bool Same(TrayIcon const& o) const { return hasGuid && o.hasGuid ? IsEqualGUID(guid, o.guid) : hwnd == o.hwnd && uid == o.uid; }
};

// Legacy shell volume/power entries are already represented by the status bar.
// Match identity, never translated tooltip text or all of explorer.exe: Bluetooth,
// safely-remove hardware and microphone indicators must remain available.
inline bool RedundantSystemTrayIcon(TrayIcon const& icon) {
    if (!icon.hasGuid) return false;
    constexpr GUID volume{0x7820ae76, 0x23e3, 0x4229, {0x82, 0xc1, 0xe4, 0x1c, 0xb6, 0x7d, 0x5b, 0x9c}};
    constexpr GUID power{0x025a5937, 0xa6be, 0x4686, {0xa8, 0x44, 0x36, 0xfe, 0x4b, 0xec, 0x8b, 0x6d}};
    return IsEqualGUID(icon.guid, volume) || IsEqualGUID(icon.guid, power);
}

class TrayBridge {
public:
    // `owner` hears `message` (coalesced) whenever the icons change.
    TrayBridge(HWND owner, UINT message) : m_owner(owner), m_message(message) {
        m_thread = std::thread([this] { Run(); });
    }
    ~TrayBridge() {
        if (m_hwnd) PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        if (m_thread.joinable()) m_thread.join();
        std::lock_guard lock(m_mutex);
        for (auto& i : m_icons)
            if (i.icon) DestroyIcon(i.icon);
    }

    // The icons to show (copies of the pictures stay owned by the bridge; use them on the UI thread only now).
    std::vector<TrayIcon> Icons() const {
        std::lock_guard lock(m_mutex);
        std::vector<TrayIcon> shown;
        for (auto const& i : m_icons)
            if (!i.hidden && i.icon && IsWindow(i.hwnd)) shown.push_back(i);
        return shown;
    }

    void RefreshRegistration() const {
        if (HWND window = m_hwnd.load()) PostMessageW(window, kRefreshRegistration, 0, 0);
    }

    // Where each icon is in the bar (screen px), for apps asking; `fallback` for the rest.
    void SetPlaces(std::vector<std::pair<TrayIcon, RECT>> places, RECT fallback) {
        std::lock_guard lock(m_mutex);
        m_places = std::move(places);
        m_fallback = fallback;
    }

    // A click on an icon, as Explorer would send it: the app opens its own menu or window.
    static void Click(TrayIcon const& icon, bool right, bool twice, POINT at) {
        if (!IsWindow(icon.hwnd) || !icon.callback) return;
        DWORD pid = 0;
        GetWindowThreadProcessId(icon.hwnd, &pid);
        AllowSetForegroundWindow(pid);
        auto send = [&](UINT mouse) {
            if (icon.version >= 4) SendNotifyMessageW(icon.hwnd, icon.callback, MAKEWPARAM(at.x, at.y), MAKELPARAM(mouse, icon.uid));
            else SendNotifyMessageW(icon.hwnd, icon.callback, icon.uid, mouse);
        };
        if (right) {
            send(WM_RBUTTONDOWN);
            send(WM_RBUTTONUP);
            if (icon.version >= 4) send(WM_CONTEXTMENU);
        } else if (twice) {
            send(WM_LBUTTONDBLCLK);
            send(WM_LBUTTONUP);
        } else {
            send(WM_LBUTTONDOWN);
            send(WM_LBUTTONUP);
            if (icon.version >= 4) send(NIN_SELECT);
        }
    }

private:
    static constexpr DWORD kSignature = 0x34753423;
    static constexpr UINT kRefreshRegistration = WM_APP + 1;

    void Run() {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = &TrayBridge::Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"Shell_TrayWnd";
        RegisterClassExW(&wc);
        RECT r{};
        if (HWND real = ExplorerTaskbar()) GetWindowRect(real, &r);  // the same place, for apps that look
        m_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, wc.lpszClassName, L"", WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top, nullptr,
                                 nullptr, wc.hInstance, this);
        if (!m_hwnd) {
            Log(L"Tray bridge: could not create its window (%lu)", GetLastError());
            return;
        }
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        KeepFirst();
        m_created = RegisterWindowMessageW(L"TaskbarCreated");
        ChangeWindowMessageFilterEx(m_hwnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);  // (elevated apps' icons reach Explorer through us)
        ChangeWindowMessageFilterEx(m_hwnd, m_created, MSGFLT_ALLOW, nullptr);
        SetTimer(m_hwnd, 1, 2000, nullptr);  // stay the one FindWindow finds
        Log(L"Tray bridge: on (asking running apps for their icons)");
        Rebroadcast();
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
        m_hwnd = nullptr;
    }

    void Rebroadcast() {
        m_ownBroadcastAt = GetTickCount64();
        PostMessageW(HWND_BROADCAST, m_created, 0, 0);
    }

    void KeepFirst() {
        MirrorTaskband();
        if (FindWindowW(L"Shell_TrayWnd", nullptr) != m_hwnd) SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    void MirrorTaskband() {
        // ITaskbarList::HrInit also locates Shell_TrayWnd. Its TaskbandHWND
        // must refer to Explorer's implementation, not our notification relay.
        // Without it WinUI AppWindow.IsShownInSwitchers fails with E_NOTIMPL,
        // preventing e.g. PowerToys' OCR overlay from being constructed.
        HWND real = ExplorerTaskbar();
        auto taskband = real ? GetPropW(real, L"TaskbandHWND") : nullptr;
        if (taskband && IsWindow(reinterpret_cast<HWND>(taskband)))
            SetPropW(m_hwnd, L"TaskbandHWND", taskband);
        else
            RemovePropW(m_hwnd, L"TaskbandHWND");
    }

    void Changed() { PostMessageW(m_owner, m_message, 0, 0); }  // (the owner coalesces a burst)

    void Record(TrayRequest const& req) {
        auto const& n = req.nid;
        TrayIcon key;
        key.hwnd = reinterpret_cast<HWND>(static_cast<UINT_PTR>(n.hWnd));
        key.uid = n.uID;
        key.hasGuid = (n.uFlags & NIF_GUID) != 0;
        key.guid = n.guidItem;
        std::lock_guard lock(m_mutex);
        auto it = std::find_if(m_icons.begin(), m_icons.end(), [&](TrayIcon const& i) { return i.Same(key); });
        if (req.message == NIM_DELETE) {
            if (it != m_icons.end()) {
                if (it->icon) DestroyIcon(it->icon);
                m_icons.erase(it);
                Changed();
            }
            return;
        }
        if (req.message != NIM_ADD && req.message != NIM_MODIFY && req.message != NIM_SETVERSION) return;
        if (it == m_icons.end()) {
            if (req.message != NIM_ADD && req.message != NIM_MODIFY) return;
            key.serial = ++m_serial;
            m_icons.push_back(key);
            it = std::prev(m_icons.end());
        }
        if (req.message == NIM_SETVERSION) {
            it->version = n.uTimeoutOrVersion;
        } else {
            if (n.uFlags & NIF_MESSAGE) it->callback = n.uCallbackMessage;
            if (n.uFlags & NIF_ICON) {
                if (it->icon) DestroyIcon(it->icon);
                it->icon = n.hIcon ? CopyIcon(reinterpret_cast<HICON>(static_cast<UINT_PTR>(n.hIcon))) : nullptr;
            }
            if (n.uFlags & NIF_TIP) it->tip.assign(n.szTip, wcsnlen(n.szTip, 128));
            if ((n.uFlags & NIF_STATE) && (n.dwStateMask & NIS_HIDDEN)) it->hidden = (n.dwState & NIS_HIDDEN) != 0;
        }
        Changed();
    }

    // Shell_NotifyIconGetRect: 1 asks for the top-left, 2 for the bottom-right.
    bool Answer(TrayRectQuestion const& q, LRESULT& result) {
        std::lock_guard lock(m_mutex);
        RECT r = m_fallback;
        bool known = false;
        for (auto const& [icon, place] : m_places) {
            bool same = !IsEqualGUID(q.guidItem, GUID{}) && icon.hasGuid ? IsEqualGUID(icon.guid, q.guidItem)
                                                                        : reinterpret_cast<UINT_PTR>(icon.hwnd) == static_cast<UINT_PTR>(q.hWnd & 0xFFFFFFFF) && icon.uid == q.uID;
            if (same) {
                r = place;
                known = true;
                break;
            }
        }
        if (!known && r.right <= r.left) return false;
        result = q.message == 1 ? MAKELONG(r.left, r.top) : MAKELONG(r.right, r.bottom);
        return true;
    }

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<TrayBridge*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        HWND real = ExplorerTaskbar();
        switch (msg) {
            case WM_COPYDATA: {
                auto const* cds = reinterpret_cast<COPYDATASTRUCT const*>(lp);
                if (cds && cds->dwData == 3 && cds->cbData >= sizeof(TrayRectQuestion)) {
                    LRESULT answer = 0;
                    if (self->Answer(*static_cast<TrayRectQuestion const*>(cds->lpData), answer)) return answer;
                }
                DWORD_PTR result = 0;
                if (real) SendMessageTimeoutW(real, WM_COPYDATA, wp, lp, SMTO_ABORTIFHUNG, 4000, &result);
                if (cds && cds->dwData == 1 && cds->cbData >= sizeof(DWORD) * 2 + offsetof(TrayIconData32, szInfo)) {
                    TrayRequest req{};
                    std::memcpy(&req, cds->lpData, std::min<size_t>(cds->cbData, sizeof(req)));
                    if (req.signature == kSignature) {
                        self->Record(req);
                        if (req.message == NIM_ADD || req.message == NIM_MODIFY || req.message == NIM_DELETE || req.message == NIM_SETVERSION) {
                            result = result ? result : TRUE;  // (a duplicate add after our broadcast is fine)
                        }
                    }
                }
                return static_cast<LRESULT>(result);
            }
            case WM_TIMER: self->KeepFirst(); return 0;
            case kRefreshRegistration:
                self->KeepFirst();
                self->Rebroadcast();
                return 0;
            case WM_CLOSE: DestroyWindow(hwnd); return 0;
            case WM_DESTROY: PostQuitMessage(0); return 0;
        }
        if (msg == self->m_created && msg) {
            self->MirrorTaskband();
            // A new Explorer: be first again and ask the apps once more (not for our own broadcast).
            if (GetTickCount64() - self->m_ownBroadcastAt > 1500) {
                SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                self->Rebroadcast();
            }
            return 0;
        }
        // Anything else sent to the taskbar (its private messages, WM_COMMAND) goes to the taskbar.
        // Broadcasts are not passed on (Explorer hears those itself) and nor are registered messages.
        if ((msg == WM_COMMAND || (msg >= WM_USER && msg < 0xC000)) && real && (InSendMessageEx(nullptr) & ISMEX_SEND)) {
            DWORD_PTR result = 0;
            SendMessageTimeoutW(real, msg, wp, lp, SMTO_ABORTIFHUNG, 2000, &result);
            return static_cast<LRESULT>(result);
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    HWND m_owner;
    UINT m_message;
    std::thread m_thread;
    std::atomic<HWND> m_hwnd{nullptr};
    UINT m_created = 0;
    ULONGLONG m_ownBroadcastAt = 0;
    mutable std::mutex m_mutex;
    std::vector<TrayIcon> m_icons;
    UINT64 m_serial = 0;
    std::vector<std::pair<TrayIcon, RECT>> m_places;
    RECT m_fallback{};
};

}  // namespace ydesk
