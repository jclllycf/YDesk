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
    TrayMenuMirror() {
        s_self = this;
        m_hook = SetWinEventHook(EVENT_SYSTEM_MENUPOPUPSTART, EVENT_SYSTEM_MENUPOPUPSTART, nullptr, &TrayMenuMirror::Popup, 0, 0, WINEVENT_OUTOFCONTEXT);
    }
    ~TrayMenuMirror() {
        if (m_hook) UnhookWinEvent(m_hook);
        if (m_timer) KillTimer(nullptr, m_timer);
        s_self = nullptr;
    }
    TrayMenuMirror(TrayMenuMirror const&) = delete;
    TrayMenuMirror& operator=(TrayMenuMirror const&) = delete;

    // Right-clicks the icon and hands over its menu's items; none: the app's own menu is showing as ever.
    void Read(TrayIcon const& icon, POINT at, std::function<void(std::vector<MirroredItem>)> done) {
        m_done = std::move(done);
        Start(icon, at, Job::Read);
    }
    // Opens the menu again out of sight and chooses the item at `path` (indices, through submenus).
    void Choose(TrayIcon const& icon, POINT at, std::vector<int> path) {
        m_path = std::move(path);
        m_level = 0;
        Start(icon, at, Job::Choose);
    }
    void Cancel() { Finish(); m_done = nullptr; }
    DWORD ProviderPid() const { return m_pid; }
    static bool ReadNative(HMENU menu, std::vector<MirroredItem>& items) { return ReadMenu(menu, items, 0); }

private:
    enum class Job { None, Read, Choose };
    static constexpr UINT kSelectItem = 0x01E5, kGetMenu = 0x01E1;  // MN_SELECTITEM, MN_GETHMENU

    void Start(TrayIcon const& icon, POINT at, Job job) {
        Finish();
        m_job = job;
        m_pid = 0;
        GetWindowThreadProcessId(icon.hwnd, &m_pid);
        m_at = at;
        m_image = ProcessImage(m_pid);
        m_timer = SetTimer(nullptr, 0, 1500, &TrayMenuMirror::Timeout);  // (no Windows menu by then: the app draws its own)
        TrayBridge::Click(icon, true, false, at);
    }
    void Finish() {
        if (m_timer) KillTimer(nullptr, m_timer);
        m_timer = 0;
        m_job = Job::None;
    }

    static void CALLBACK Timeout(HWND, UINT, UINT_PTR, DWORD) {
        auto* self = s_self;
        if (!self || self->m_job == Job::None) return;
        bool reading = self->m_job == Job::Read;
        self->Finish();
        Log(L"Tray menu: no Windows menu from the app (its own menu shows)");
        if (reading && self->m_done) self->m_done({});
    }

    static void CALLBACK Popup(HWINEVENTHOOK, DWORD, HWND menuWindow, LONG, LONG, DWORD, DWORD) {
        auto* self = s_self;
        if (!self || self->m_job == Job::None || !menuWindow) return;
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
            LONG nearestX = std::clamp<LONG>(self->m_at.x, rect.left, rect.right);
            LONG nearestY = std::clamp<LONG>(self->m_at.y, rect.top, rect.bottom);
            if (std::abs(self->m_at.x - nearestX) > 128 || std::abs(self->m_at.y - nearestY) > 128 ||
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
        if (!SendMessageTimeoutW(menuWindow, kGetMenu, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &result)) return;
        HMENU menu = reinterpret_cast<HMENU>(result);
        if (m_job == Job::Read) {
            std::vector<MirroredItem> items;
            bool readable = menu && ReadMenu(menu, items, 0);
            if (!readable || items.empty()) {
                Finish();  // (drawn by the app: left as it is, where it is)
                Log(L"Tray menu: the app's menu has no words to read (left as it is)");
                if (m_done) m_done({});
                return;
            }
            Hide(menuWindow);
            PostMessageW(menuWindow, WM_KEYDOWN, VK_ESCAPE, 0);
            PostMessageW(menuWindow, WM_KEYUP, VK_ESCAPE, 0);
            Finish();
            if (m_done) m_done(std::move(items));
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
    HWINEVENTHOOK m_hook = nullptr;
    UINT_PTR m_timer = 0;
    Job m_job = Job::None;
    DWORD m_pid = 0;
    POINT m_at{};
    std::wstring m_image;
    std::function<void(std::vector<MirroredItem>)> m_done;
    std::vector<int> m_path;
    int m_level = 0;
};

}  // namespace ydesk
