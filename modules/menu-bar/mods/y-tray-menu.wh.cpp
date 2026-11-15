// ==WindhawkMod==
// @id              y-tray-menu
// @name            Y Tray Menus in the Menu Bar
// @description     Lets YDesk open a tray app's own menu from the menu bar: notes the notification-area icons Explorer is given and, when YDesk asks, sends that app the right-click messages the tray itself would
// @version         0.1.1
// @author          Y Windows Desktop Customization
// @include         explorer.exe
// @architecture    x86-64
// @compilerOptions -luser32 -lkernel32
// ==/WindhawkMod==

// Original implementation using only documented messages: apps hand their
// tray icons to Explorer as WM_COPYDATA (dwData 1) sent to Shell_TrayWnd,
// which a WH_CALLWNDPROC hook on that window's thread reads without changing
// anything. Icons are learnt as apps add or change them. An icon not known yet
// (added before the mod loaded) is asked for only when YDesk wants it: that one
// app gets "TaskbarCreated", the message Windows sends when the taskbar
// starts, so it hands its icon over again, and the menu follows. Nothing is
// broadcast: some apps (BongoCat) lose their window transparency on it.
//
// YDesk asks with WM_COPYDATA (dwData 'YDTM') to Shell_TrayWnd: a point on the
// screen and a program path. The newest icon of that program gets
// WM_RBUTTONDOWN, WM_RBUTTONUP and (NOTIFYICON_VERSION_4) WM_CONTEXTMENU, as
// from a right-click on it, so the app shows its own menu at that point.

#include <windows.h>

#include <string>
#include <vector>

namespace {

constexpr ULONG_PTR kTrayData = 1, kYDeskAsk = 0x5944544D;  // 'YDTM'
constexpr DWORD kTraySignature = 0x34753423;

// NOTIFYICONDATAW as the tray receives it: handles as 32-bit values.
#pragma pack(push, 4)
struct TrayIconData {
    DWORD cbSize, hWnd;
    UINT uID, uFlags, uCallbackMessage;
    DWORD hIcon;
    WCHAR szTip[128];
    DWORD dwState, dwStateMask;
    WCHAR szInfo[256];
    UINT uVersion;
    WCHAR szInfoTitle[64];
    DWORD dwInfoFlags;
    GUID guidItem;
    DWORD hBalloonIcon;
};
struct TrayMessage {
    DWORD signature, message;
    TrayIconData nid;
};
#pragma pack(pop)

struct YDeskAsk {
    LONG x, y;
    WCHAR program[MAX_PATH];
};

struct Icon {
    HWND hwnd;
    UINT id, callback, version;
    std::wstring program;  // lower case
};

std::vector<Icon> g_icons;  // touched only on the tray's thread
HWND g_tray = nullptr;
HHOOK g_hook = nullptr;
HANDLE g_waiter = nullptr;
volatile bool g_unloading = false;

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring ProgramOf(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    std::wstring path;
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        WCHAR buffer[MAX_PATH];
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(process, 0, buffer, &size)) path.assign(buffer, size);
        CloseHandle(process);
    }
    return Lower(path);
}

std::wstring FileName(std::wstring const& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

struct Pending {
    YDeskAsk ask{};
    ULONGLONG at = 0;
};
Pending g_pending;

void Answer(YDeskAsk const& ask, bool mayAsk);

VOID CALLBACK FirePending(HWND, UINT, UINT_PTR timer, DWORD) {
    KillTimer(nullptr, timer);
    if (g_pending.at && GetTickCount64() - g_pending.at < 3000) Answer(g_pending.ask, false);
    g_pending.at = 0;
}

// The app asked for, to hand its icons over again (it alone).
void AskAgain(std::wstring const& program) {
    UINT created = RegisterWindowMessageW(L"TaskbarCreated");
    struct Search { std::wstring const* program; UINT message; } search{&program, created};
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto const* s = reinterpret_cast<Search const*>(lp);
        if (ProgramOf(hwnd) == *s->program) PostMessageW(hwnd, s->message, 0, 0);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
}

Icon* Find(HWND hwnd, UINT id) {
    for (auto& icon : g_icons) {
        if (icon.hwnd == hwnd && icon.id == id) return &icon;
    }
    return nullptr;
}

void Note(TrayMessage const& m, DWORD bytes) {
    if (bytes < offsetof(TrayMessage, nid.szTip) || m.signature != kTraySignature) return;
    HWND hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(m.nid.hWnd));
    UINT id = m.nid.uID;
    Icon* icon = Find(hwnd, id);
    switch (m.message) {
        case NIM_ADD:
        case NIM_MODIFY:
            if (!icon) {
                g_icons.push_back({hwnd, id, 0, 0, ProgramOf(hwnd)});
                icon = &g_icons.back();
            }
            if (m.nid.uFlags & NIF_MESSAGE) icon->callback = m.nid.uCallbackMessage;
            // The app asked for has handed its icon over: its menu, once it has
            // also said which tray version it speaks.
            if (g_pending.at && m.message == NIM_ADD && icon->program == Lower(g_pending.ask.program)) SetTimer(nullptr, 0, 200, FirePending);
            break;
        case NIM_SETVERSION:
            if (icon && bytes >= offsetof(TrayMessage, nid.szInfoTitle)) icon->version = m.nid.uVersion;
            break;
        case NIM_DELETE:
            if (icon) g_icons.erase(g_icons.begin() + (icon - g_icons.data()));
            break;
    }
}

void Answer(YDeskAsk const& ask, bool mayAsk) {
    std::wstring program = Lower(std::wstring(ask.program, wcsnlen(ask.program, MAX_PATH)));
    Icon const* best = nullptr;
    for (auto const& icon : g_icons) {
        if (!icon.callback || !IsWindow(icon.hwnd)) continue;
        if (icon.program == program) best = &icon;  // the newest wins
    }
    if (!best) {
        for (auto const& icon : g_icons) {
            if (icon.callback && IsWindow(icon.hwnd) && FileName(icon.program) == FileName(program)) best = &icon;
        }
    }
    if (!best) {
        Wh_Log(L"No tray icon known for %s%s", program.c_str(), mayAsk ? L", asking it" : L"");
        if (mayAsk) {
            g_pending = {ask, GetTickCount64()};
            AskAgain(program);
        }
        return;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(best->hwnd, &pid);
    AllowSetForegroundWindow(pid);
    if (best->version >= 4) {
        WPARAM at = MAKEWPARAM(static_cast<WORD>(ask.x), static_cast<WORD>(ask.y));
        for (UINT what : {WM_RBUTTONDOWN, WM_RBUTTONUP, WM_CONTEXTMENU}) {
            SendNotifyMessageW(best->hwnd, best->callback, at, MAKELPARAM(what, best->id));
        }
    } else {
        for (UINT what : {WM_RBUTTONDOWN, WM_RBUTTONUP}) SendNotifyMessageW(best->hwnd, best->callback, best->id, what);
    }
}

LRESULT CALLBACK CallWndProc(int code, WPARAM wp, LPARAM lp) {
    auto const* call = reinterpret_cast<CWPSTRUCT const*>(lp);
    if (code == HC_ACTION && call->message == WM_COPYDATA && call->hwnd == g_tray && !g_unloading) {
        auto const* data = reinterpret_cast<COPYDATASTRUCT const*>(call->lParam);
        if (data && data->lpData) {
            if (data->dwData == kTrayData) Note(*static_cast<TrayMessage const*>(data->lpData), data->cbData);
            if (data->dwData == kYDeskAsk && data->cbData >= sizeof(YDeskAsk)) Answer(*static_cast<YDeskAsk const*>(data->lpData), true);
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// The taskbar may not be up yet when Explorer loads the mod.
DWORD WINAPI WaitForTray(void*) {
    for (int i = 0; i < 600 && !g_unloading; i++) {
        if (HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr)) {
            HMODULE self = nullptr;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(&CallWndProc), &self);
            g_tray = tray;
            g_hook = SetWindowsHookExW(WH_CALLWNDPROC, CallWndProc, self, GetWindowThreadProcessId(tray, nullptr));
            Wh_Log(L"Tray hook %s", g_hook ? L"ready" : L"failed");
            return 0;
        }
        Sleep(100);
    }
    return 0;
}

}  // namespace

BOOL Wh_ModInit() {
    g_waiter = CreateThread(nullptr, 0, WaitForTray, nullptr, 0, nullptr);
    return TRUE;
}

void Wh_ModUninit() {
    g_unloading = true;
    if (g_waiter) {
        WaitForSingleObject(g_waiter, 5000);
        CloseHandle(g_waiter);
    }
    if (g_hook) UnhookWindowsHookEx(g_hook);
}
