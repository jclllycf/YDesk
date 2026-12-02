// A tray app's own right-click menu, on YDesk's glass (user, 2026-11-07 11:45: "右键应用可以像原生托盘
// 一样直接在托盘界面显示应用的右键菜单和固定选项，并且都直接ydesk化").
//
// The app keeps its menu: YDesk right-clicks its icon as Windows' tray would, and the moment the app's
// menu (a #32768 window) opens it is moved out of sight and read: its items (words, shortcuts,
// separators, greyed, checked, submenus) from the menu itself (MN_GETHMENU; menus are the window
// manager's, readable from any process). The app's menu is then closed and YDesk shows the same items.
// Choosing one: the app's menu is opened again out of sight, that item selected in it (MN_SELECTITEM;
// through each submenu) and Enter pressed on it, so the app does exactly what it does when it is
// clicked in its own menu (whether it waits for the menu's answer or for a WM_COMMAND).
// Apps whose menu is not a Windows menu (drawn by the app itself: no #32768, or items with no words)
// are left alone: their own menu shows as it always did.
#pragma once

#include "log.h"
#include "tray_bridge.h"

#include <functional>
#include <string>
#include <vector>

namespace ydesk {

struct MirroredItem {
    std::wstring text, shortcut;
    bool separator = false, enabled = true, checked = false;
    int index = 0;  // its place in its menu (separators counted, as MN_SELECTITEM counts)
    std::vector<MirroredItem> children;  // a submenu
};

class TrayMenuMirror {
public:
    enum class Result { Mirrored, Native, NoMenu };
    using ReadDone = std::function<void(Result, std::vector<MirroredItem>, bool)>;

    TrayMenuMirror() {
        s_self = this;
        m_hook = SetWinEventHook(EVENT_SYSTEM_MENUPOPUPSTART, EVENT_SYSTEM_MENUPOPUPSTART, nullptr, &TrayMenuMirror::Popup, 0, 0, WINEVENT_OUTOFCONTEXT);
    }
    ~TrayMenuMirror() {
        if (m_hook) UnhookWinEvent(m_hook);
        Finish();
        s_self = nullptr;
    }
    TrayMenuMirror(TrayMenuMirror const&) = delete;
    TrayMenuMirror& operator=(TrayMenuMirror const&) = delete;

    void Read(TrayIcon const& icon, POINT at, ReadDone done) {
        m_done = std::move(done);
        Start(icon, at, Job::Read);
    }
    // Opens the menu again out of sight and chooses the item at `path` (indices, through submenus).
    void Choose(TrayIcon const& icon, POINT at, std::vector<int> path, bool contextMessage) {
        m_path = std::move(path);
        m_level = 0;
        Start(icon, at, Job::Choose, contextMessage);
    }
    void Cancel() { Finish(); m_done = nullptr; }
    DWORD ProviderPid() const { return m_pid; }
    static bool ReadNative(HMENU menu, std::vector<MirroredItem>& items) { return ReadMenu(menu, items, 0); }

private:
    enum class Job { None, Read, Dismiss, Choose };
    static constexpr UINT kSelectItem = 0x01E5, kGetMenu = 0x01E1;  // MN_SELECTITEM, MN_GETHMENU

    void Start(TrayIcon const& icon, POINT at, Job job, bool contextMessage = false) {
        Finish();
        m_job = job;
        m_pid = 0;
        GetWindowThreadProcessId(icon.hwnd, &m_pid);
        m_at = at;
        m_icon = icon;
        m_contextMessage = contextMessage;
        m_previousForeground = GetForegroundWindow();
        m_custom = nullptr;
        m_image = ProcessImage(m_pid);
        if (job == Job::Read && m_pid)
            m_showHook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, &TrayMenuMirror::CustomPopup, m_pid, 0, WINEVENT_OUTOFCONTEXT);
        m_timer = SetTimer(nullptr, 0, job == Job::Read && icon.version >= 4 ? 550 : 1200, &TrayMenuMirror::Timeout);
        TrayBridge::Click(icon, true, false, at, contextMessage);
    }
    void Finish() {
        if (m_timer) KillTimer(nullptr, m_timer);
        m_timer = 0;
        if (m_showHook) UnhookWinEvent(m_showHook);
        m_showHook = nullptr;
        if (m_dismissing && IsWindowVisible(m_dismissing))
            SetWindowPos(m_dismissing, nullptr, m_nativeRect.left, m_nativeRect.top, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        m_dismissing = nullptr;
        m_pending.clear();
        m_job = Job::None;
    }

    void Complete(Result result, std::vector<MirroredItem> items = {}) {
        auto done = std::move(m_done);
        Finish();
        if (done) done(result, std::move(items), m_contextMessage);
    }

    static void CALLBACK Timeout(HWND, UINT, UINT_PTR timer, DWORD) {
        auto* self = s_self;
        if (!self || timer != self->m_timer || self->m_job == Job::None) return;
        if (self->m_job == Job::Dismiss) {
            if (!IsWindowVisible(self->m_dismissing)) {
                auto items = std::move(self->m_pending);
                return self->Complete(Result::Mirrored, std::move(items));
            }
            if (GetTickCount64() < self->m_dismissUntil) return;
            return self->Complete(Result::Native);
        }
        if (self->m_job != Job::Read) return self->Finish();
        if (self->m_custom && IsWindowVisible(self->m_custom)) return self->Complete(Result::Native);
        HWND foreground = GetForegroundWindow();
        DWORD pid = 0;
        if (foreground && foreground != self->m_previousForeground) GetWindowThreadProcessId(foreground, &pid);
        if (pid && pid == self->m_pid) return self->Complete(Result::Native);
        if (self->m_icon.version >= 4 && !self->m_contextMessage) {
            KillTimer(nullptr, self->m_timer);
            self->m_contextMessage = true;
            self->m_timer = SetTimer(nullptr, 0, 650, &TrayMenuMirror::Timeout);
            TrayBridge::Click(self->m_icon, true, false, self->m_at, true);
            if (self->m_timer) return;
        }
        self->Complete(Result::NoMenu);
    }

    static bool Adjacent(RECT const& rect, POINT anchor) {
        LONG x = std::clamp(anchor.x, rect.left, rect.right), y = std::clamp(anchor.y, rect.top, rect.bottom);
        return std::abs(anchor.x - x) <= 128 && std::abs(anchor.y - y) <= 128;
    }

    static void CALLBACK CustomPopup(HWINEVENTHOOK hook, DWORD, HWND window, LONG object, LONG child, DWORD, DWORD) {
        auto* self = s_self;
        if (!self || hook != self->m_showHook || object != OBJID_WINDOW || child != CHILDID_SELF || !window) return;
        LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
        if (GetAncestor(window, GA_ROOT) != window || !(style & WS_POPUP) || (style & WS_CAPTION)) return;
        wchar_t cls[64]{};
        GetClassNameW(window, cls, 64);
        if (wcscmp(cls, L"#32768") == 0 || _wcsicmp(cls, TOOLTIPS_CLASSW) == 0) return;
        RECT rect{};
        if (!IsWindowVisible(window) || !GetWindowRect(window, &rect) || IsRectEmpty(&rect) || !Adjacent(rect, self->m_at)) return;
        self->m_custom = window;
        FitNativePopup(window, self->m_at);
    }

    static void FitNativePopup(HWND window, POINT anchor) {
        RECT rect{};
        MONITORINFO mi{sizeof(mi)};
        if (!GetWindowRect(window, &rect) || !GetMonitorInfoW(MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST), &mi)) return;
        auto const& work = mi.rcWork;
        LONG x = std::clamp(rect.left, work.left, std::max(work.left, work.right - (rect.right - rect.left)));
        LONG y = std::clamp(rect.top, work.top, std::max(work.top, work.bottom - (rect.bottom - rect.top)));
        if (x != rect.left || y != rect.top)
            SetWindowPos(window, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }

    static void CALLBACK Popup(HWINEVENTHOOK, DWORD, HWND menuWindow, LONG, LONG, DWORD, DWORD) {
        auto* self = s_self;
        if (!self || (self->m_job != Job::Read && self->m_job != Job::Choose) || !menuWindow) return;
        DWORD pid = 0;
        GetWindowThreadProcessId(menuWindow, &pid);
        wchar_t cls[16]{};
        GetClassNameW(menuWindow, cls, 16);
        if (wcscmp(cls, L"#32768") != 0) return;
        if (pid != self->m_pid) {
            // Some multiprocess tray apps create their HMENU in a sibling
            // process. Require the identical executable and a menu adjacent
            // to the requested anchor; never adopt an arbitrary popup.
            RECT rect{}; if (!GetWindowRect(menuWindow, &rect)) return;
            if (!Adjacent(rect, self->m_at) ||
                self->m_image.empty() || _wcsicmp(self->m_image.c_str(), ProcessImage(pid).c_str()) != 0) return;
            self->m_pid = pid;
        }
        self->OnMenu(menuWindow);
    }

    static std::wstring ProcessImage(DWORD pid) {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return {};
        wchar_t image[32768]{}; DWORD length = 32768;
        bool read = QueryFullProcessImageNameW(process, 0, image, &length) != FALSE;
        CloseHandle(process);
        return read ? std::wstring(image, length) : std::wstring{};
    }

    void OnMenu(HWND menuWindow) {
        RECT was{};
        GetWindowRect(menuWindow, &was);
        DWORD_PTR result = 0;
        if (!SendMessageTimeoutW(menuWindow, kGetMenu, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &result)) {
            if (m_job == Job::Read) {
                FitNativePopup(menuWindow, m_at);
                Complete(Result::Native);
            }
            return;
        }
        HMENU menu = reinterpret_cast<HMENU>(result);
        if (m_job == Job::Read) {
            std::vector<MirroredItem> items;
            bool readable = menu && ReadMenu(menu, items, 0);
            if (!readable || items.empty()) {
                FitNativePopup(menuWindow, m_at);
                Complete(Result::Native);
                return;
            }
            Hide(menuWindow);
            PostMessageW(menuWindow, WM_KEYDOWN, VK_ESCAPE, 0);
            PostMessageW(menuWindow, WM_KEYUP, VK_ESCAPE, 0);
            // TrackPopupMenu restores its foreground on exit. Opening the
            // glass while that is still pending makes it dismiss itself.
            KillTimer(nullptr, m_timer);
            m_job = Job::Dismiss;
            m_dismissing = menuWindow;
            m_nativeRect = was;
            m_pending = std::move(items);
            m_dismissUntil = GetTickCount64() + 450;
            m_timer = SetTimer(nullptr, 0, 35, &TrayMenuMirror::Timeout);
            if (!m_timer) Complete(Result::Native);
            return;
        }
        // Choosing: this level's item, then on into its submenu, or Enter on it.
        Hide(menuWindow);
        if (m_level >= static_cast<int>(m_path.size())) return Finish();
        int index = m_path[m_level++];
        if (!SendMessageTimeoutW(menuWindow, kSelectItem, static_cast<WPARAM>(index), 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &result)) {
            SetWindowPos(menuWindow, nullptr, was.left, was.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            return Finish();
        }
        bool last = m_level >= static_cast<int>(m_path.size());
        PostMessageW(menuWindow, WM_KEYDOWN, last ? VK_RETURN : VK_RIGHT, 0);
        PostMessageW(menuWindow, WM_KEYUP, last ? VK_RETURN : VK_RIGHT, 0);
        if (last) Finish();
    }

    static void Hide(HWND menuWindow) {
        SetWindowPos(menuWindow, nullptr, -32000, -32000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // The items of `menu` (and its submenus, two levels down at most); false if one is drawn by the app.
    static bool ReadMenu(HMENU menu, std::vector<MirroredItem>& out, int depth) {
        int n = GetMenuItemCount(menu);
        if (n <= 0) return n == 0;
        for (int i = 0; i < n; i++) {
            MENUITEMINFOW info{sizeof(info)};
            info.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_SUBMENU | MIIM_STRING;
            wchar_t text[512]{};
            info.dwTypeData = text;
            info.cch = 511;
            if (!GetMenuItemInfoW(menu, i, TRUE, &info)) return false;
            MirroredItem item;
            item.index = i;
            if (info.fType & MFT_SEPARATOR) {
                item.separator = true;
                out.push_back(std::move(item));
                continue;
            }
            if ((info.fType & (MFT_OWNERDRAW | MFT_BITMAP)) && !text[0]) return false;
            std::wstring words;
            for (wchar_t const* p = text; *p; p++) {
                if (*p == L'&') {
                    if (p[1] == L'&') words += *++p;
                    continue;
                }
                words += *p;
            }
            if (auto tab = words.find(L'\t'); tab != std::wstring::npos) {
                item.shortcut = words.substr(tab + 1);
                words.resize(tab);
            }
            item.text = words;
            item.enabled = !(info.fState & (MFS_DISABLED | MFS_GRAYED));
            item.checked = (info.fState & MFS_CHECKED) != 0;
            // If a hierarchy is too deep to read safely, preserve the complete
            // native menu instead of silently dropping its deeper commands.
            if (info.hSubMenu && (depth >= 8 || !ReadMenu(info.hSubMenu, item.children, depth + 1))) return false;
            out.push_back(std::move(item));
        }
        return true;
    }

    static inline TrayMenuMirror* s_self = nullptr;
    HWINEVENTHOOK m_hook = nullptr, m_showHook = nullptr;
    UINT_PTR m_timer = 0;
    Job m_job = Job::None;
    DWORD m_pid = 0;
    POINT m_at{};
    HWND m_custom = nullptr, m_previousForeground = nullptr;
    HWND m_dismissing = nullptr;
    RECT m_nativeRect{};
    ULONGLONG m_dismissUntil = 0;
    std::vector<MirroredItem> m_pending;
    TrayIcon m_icon{};
    bool m_contextMessage = false;
    std::wstring m_image;
    ReadDone m_done;
    std::vector<int> m_path;
    int m_level = 0;
};

}  // namespace ydesk
