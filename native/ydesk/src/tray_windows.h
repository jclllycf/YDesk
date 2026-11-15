// On-demand hide-to-tray host. The host watches YDesk; YDesk watches the host.
// Either survivor restores the windows if the other process exits unexpectedly.
// This uses normal notification icons and window messages, never injection.
#pragma once
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ydesk {
namespace tray_windows {
inline constexpr wchar_t kClass[] = L"YDeskTrayWindowHost";
inline constexpr ULONG_PTR kProtocol = 0x59545731;
inline constexpr UINT kNotify = WM_APP + 1;
inline constexpr UINT kState = WM_APP + 92;
inline constexpr size_t kMaxWindows = 64;
struct Window {
    HWND hwnd = nullptr;
    DWORD pid = 0, tid = 0;
    FILETIME created{};
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
};
struct NativeIcon {
    Window owner;
    UINT uid = 0;
    GUID guid{};
    bool hasGuid = false;
    bool Same(NativeIcon const& other) const {
        return owner.hwnd == other.owner.hwnd && owner.pid == other.owner.pid && owner.tid == other.owner.tid &&
            CompareFileTime(&owner.created, &other.owner.created) == 0 &&
            (hasGuid && other.hasGuid ? IsEqualGUID(guid, other.guid) : !hasGuid && !other.hasGuid && uid == other.uid);
    }
};
struct Request {
    UINT version = 2, command = 0, id = 0, count = 0;
    DWORD parent = 0;
    WCHAR name[160]{}, restore[80]{}, restoreAll[80]{};
    Window windows[kMaxWindows]{};
    NativeIcon native;
};
inline std::wstring Property(Request const& r) {
    return L"YDesk.TrayWindow." + std::to_wstring(r.parent) + L"." + std::to_wstring(r.id);
}
inline bool Alive(Window const& w) {
    DWORD pid = 0;
    if (!IsWindow(w.hwnd) || GetWindowThreadProcessId(w.hwnd, &pid) != w.tid || pid != w.pid) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!process) return false;
    FILETIME created{}, exit{}, kernel{}, user{};
    bool valid = WaitForSingleObject(process, 0) == WAIT_TIMEOUT && GetProcessTimes(process, &created, &exit, &kernel, &user) &&
                 CompareFileTime(&created, &w.created) == 0;
    CloseHandle(process);
    return valid;
}
inline bool Capture(HWND hwnd, Window& out) {
    if (!IsWindowVisible(hwnd) || IsHungAppWindow(hwnd)) return false;
    out.hwnd = hwnd;
    out.tid = GetWindowThreadProcessId(hwnd, &out.pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, out.pid);
    if (!process) return false;
    FILETIME exit{}, kernel{}, user{};
    bool ok = GetProcessTimes(process, &out.created, &exit, &kernel, &user) && GetWindowPlacement(hwnd, &out.placement);
    CloseHandle(process);
    return ok;
}
// Tray callbacks commonly belong to hidden helper HWNDs; capture only identity.
inline NativeIcon Native(HWND hwnd, UINT uid, GUID guid = {}, bool hasGuid = false) {
    NativeIcon result; result.owner.hwnd = hwnd; result.uid = uid; result.guid = guid; result.hasGuid = hasGuid;
    result.owner.tid = GetWindowThreadProcessId(hwnd, &result.owner.pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, result.owner.pid);
    FILETIME exit{}, kernel{}, user{};
    if (!process || !GetProcessTimes(process, &result.owner.created, &exit, &kernel, &user)) result = {};
    if (process) CloseHandle(process);
    return result;
}
inline bool BelongsTo(NativeIcon const& icon, Request const& request) {
    if (!icon.owner.hwnd || !Alive(icon.owner)) return false;
    for (UINT i = 0; i < request.count; ++i)
        if (request.windows[i].pid == icon.owner.pid &&
            CompareFileTime(&request.windows[i].created, &icon.owner.created) == 0) return true;
    return false;
}
inline NativeIcon FindNative(Request const& request, std::vector<NativeIcon> const& icons) {
    for (auto const& icon : icons) if (BelongsTo(icon, request)) return icon;
    return {};
}
inline void AddWindows(Request& request, std::vector<HWND> const& roots) {
    auto add = [&](HWND hwnd) {
        for (UINT i = 0; i < request.count; ++i) if (request.windows[i].hwnd == hwnd) return;
        if (request.count < kMaxWindows && Capture(hwnd, request.windows[request.count])) ++request.count;
    };
    for (HWND root : roots) add(root);
    struct Context { std::vector<HWND> const* roots; decltype(add)* append; } context{&roots, &add};
    EnumWindows([](HWND hwnd, LPARAM value) -> BOOL {
        auto& c = *reinterpret_cast<Context*>(value);
        if (!IsWindowVisible(hwnd)) return TRUE;
        for (HWND owner = GetWindow(hwnd, GW_OWNER); owner; owner = GetWindow(owner, GW_OWNER)) {
            if (std::find(c.roots->begin(), c.roots->end(), owner) != c.roots->end()) { (*c.append)(hwnd); break; }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&context));
}
inline HWND Restore(Request const& r, bool activate) {
    auto property = Property(r);
    HWND front = nullptr;
    for (UINT i = 0; i < std::min<UINT>(r.count, kMaxWindows); ++i) {
        auto const& w = r.windows[i];
        if (!Alive(w) || GetPropW(w.hwnd, property.c_str()) != reinterpret_cast<HANDLE>(1)) continue;
        // The app's normal rectangle was never changed. Preserve maximization,
        // including a window that was already minimized before hiding to tray.
        bool maximized = w.placement.showCmd == SW_SHOWMAXIMIZED ||
            (w.placement.showCmd == SW_SHOWMINIMIZED && (w.placement.flags & WPF_RESTORETOMAXIMIZED));
        ShowWindowAsync(w.hwnd, maximized ? SW_SHOWMAXIMIZED : SW_SHOWNOACTIVATE);
        RemovePropW(w.hwnd, property.c_str());
        front = w.hwnd;
    }
    if (activate && front) {
        DWORD pid = 0; GetWindowThreadProcessId(front, &pid);
        AllowSetForegroundWindow(pid);
        SetForegroundWindow(front);
    }
    return front;
}

class Host {
    struct Entry { Request request; HICON icon = nullptr; ULONGLONG hiddenAt = 0; bool registered = false; };
    HWND m_hwnd = nullptr, m_owner = nullptr;
    HANDLE m_parent = nullptr;
    DWORD m_parentPid = 0;
    UINT m_taskbarCreated = 0;
    std::map<UINT, Entry> m_entries;
    Window m_activate{};
    ULONGLONG m_activateUntil = 0;
    DWORD m_activationInput = 0;
    void ActivateRestored() {
        LASTINPUTINFO input{sizeof(input)}; GetLastInputInfo(&input);
        HWND front = GetForegroundWindow();
        if (!Alive(m_activate) || GetTickCount64() >= m_activateUntil || front == m_activate.hwnd || input.dwTime != m_activationInput) {
            KillTimer(m_hwnd, 3); m_activate = {}; return;
        }
        if (!IsWindowVisible(m_activate.hwnd) || IsIconic(m_activate.hwnd) || IsHungAppWindow(m_activate.hwnd)) return;
        SetWindowPos(m_activate.hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_ASYNCWINDOWPOS);
        if (SetForegroundWindow(m_activate.hwnd)) { KillTimer(m_hwnd, 3); m_activate = {}; return; }
        DWORD ownThread = GetCurrentThreadId(), frontThread = GetWindowThreadProcessId(front, nullptr);
        if (frontThread && frontThread != ownThread && !IsHungAppWindow(front) && AttachThreadInput(ownThread, frontThread, TRUE)) {
            BringWindowToTop(m_activate.hwnd);
            SetForegroundWindow(m_activate.hwnd);
            AttachThreadInput(ownThread, frontThread, FALSE);
        }
        if (GetForegroundWindow() != m_activate.hwnd) SwitchToThisWindow(m_activate.hwnd, TRUE);
    }

    void State(UINT id, LPARAM state) { if (IsWindow(m_owner)) PostMessageW(m_owner, kState, id, state); }
    bool Icon(Entry const& e, DWORD action) {
        NOTIFYICONDATAW n{sizeof(n)};
        n.hWnd = m_hwnd; n.uID = e.request.id;
        n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        n.uCallbackMessage = kNotify; n.hIcon = e.icon;
        wcsncpy_s(n.szTip, e.request.name, _TRUNCATE);
        bool result = Shell_NotifyIconW(action, &n) != FALSE;
        if (result && action == NIM_ADD) { n.uVersion = NOTIFYICON_VERSION_4; Shell_NotifyIconW(NIM_SETVERSION, &n); }
        return result;
    }
    void Remove(UINT id, bool restore, bool activate = false) {
        auto it = m_entries.find(id); if (it == m_entries.end()) return;
        if (restore) {
            HWND target = Restore(it->second.request, false);
            if (activate && target) {
                for (UINT i = 0; i < it->second.request.count; ++i)
                    if (it->second.request.windows[i].hwnd == target) m_activate = it->second.request.windows[i];
                m_activateUntil = GetTickCount64() + 1200;
                LASTINPUTINFO input{sizeof(input)}; GetLastInputInfo(&input); m_activationInput = input.dwTime;
                SetTimer(m_hwnd, 3, 30, nullptr);
            }
        }
        if (it->second.registered) Icon(it->second, NIM_DELETE);
        if (it->second.icon) DestroyIcon(it->second.icon);
        m_entries.erase(it); State(id, 0);
        if (m_entries.empty()) { KillTimer(m_hwnd, 1); SetTimer(m_hwnd, 2, 30000, nullptr); }
    }
    void RestoreAll() { while (!m_entries.empty()) Remove(m_entries.begin()->first, true); }
    bool Hide(Request request) {
        if (m_entries.contains(request.id)) return true;
        request.count = std::min<UINT>(request.count, kMaxWindows);
        auto property = Property(request);
        UINT valid = 0;
        for (UINT i = 0; i < request.count; ++i) {
            auto const& w = request.windows[i];
            if (Alive(w) && IsWindowVisible(w.hwnd) && !IsHungAppWindow(w.hwnd) &&
                SetPropW(w.hwnd, property.c_str(), reinterpret_cast<HANDLE>(1))) request.windows[valid++] = w;
        }
        request.count = valid;
        if (!valid) return false;
        Entry entry{request};
        DWORD_PTR icon = 0;
        SendMessageTimeoutW(request.windows[0].hwnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 100, &icon);
        if (!icon) icon = GetClassLongPtrW(request.windows[0].hwnd, GCLP_HICON);
        entry.icon = CopyIcon(icon ? reinterpret_cast<HICON>(icon) : LoadIconW(nullptr, IDI_APPLICATION));
        // Reuse the app's existing tray identity. Create a surrogate only when
        // it has no native icon; its icon/commands are never replaced or copied.
        if (!BelongsTo(request.native, request)) entry.request.native = {};
        if (entry.icon && !entry.request.native.owner.hwnd) entry.registered = Icon(entry, NIM_ADD);
        if (!entry.icon || (!entry.request.native.owner.hwnd && !entry.registered)) {
            Restore(request, false);
            if (entry.icon) DestroyIcon(entry.icon);
            return false;
        }
        entry.hiddenAt = GetTickCount64();
        // Store recovery state BEFORE posting any hide request.
        m_entries.emplace(request.id, entry);
        KillTimer(m_hwnd, 2); SetTimer(m_hwnd, 1, 1000, nullptr);
        for (UINT i = request.count; i > 0; --i) ShowWindowAsync(request.windows[i - 1].hwnd, SW_HIDE);
        State(request.id, 1);
        return true;
    }
    void SetNative(UINT id, NativeIcon native) {
        auto it = m_entries.find(id); if (it == m_entries.end()) return;
        auto& entry = it->second;
        if (!BelongsTo(native, entry.request)) native = {};
        entry.request.native = native;
        if (native.owner.hwnd) {
            if (entry.registered) { Icon(entry, NIM_DELETE); entry.registered = false; }
        } else if (!entry.registered) {
            entry.registered = Icon(entry, NIM_ADD);
            if (!entry.registered) Remove(id, true); // no reachable restore icon
        }
    }
    void Check() {
        if (WaitForSingleObject(m_parent, 0) != WAIT_TIMEOUT) {
            EndMenu(); RestoreAll(); PostMessageW(m_hwnd, WM_CLOSE, 0, 0); return;
        }
        std::vector<UINT> finished;
        std::vector<UINT> nativeLost;
        for (auto& [id, entry] : m_entries) {
            if (entry.request.native.owner.hwnd && !Alive(entry.request.native.owner)) nativeLost.push_back(id);
            bool hidden = false;
            auto property = Property(entry.request);
            for (UINT i = 0; i < entry.request.count; ++i) {
                auto const& w = entry.request.windows[i];
                if (!Alive(w) || GetPropW(w.hwnd, property.c_str()) != reinterpret_cast<HANDLE>(1)) continue;
                if (!IsWindowVisible(w.hwnd) || GetTickCount64() - entry.hiddenAt < 2000) hidden = true;
            }
            if (!hidden) finished.push_back(id);
        }
        // If an app reopens itself, release its tray surrogate. Queue a show
        // after any delayed hide as well, so an unresponsive app cannot vanish.
        for (UINT id : finished) Remove(id, true);
        for (UINT id : nativeLost) SetNative(id, {});
    }
    LRESULT Proc(UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == m_taskbarCreated) {
            std::vector<UINT> failed;
            for (auto const& [id, e] : m_entries) if (e.registered && !Icon(e, NIM_ADD)) failed.push_back(id);
            for (UINT id : failed) Remove(id, true);
            return 0;
        }
        if (msg == WM_COPYDATA) {
            DWORD sender = 0; GetWindowThreadProcessId(reinterpret_cast<HWND>(wp), &sender);
            auto data = reinterpret_cast<COPYDATASTRUCT const*>(lp);
            if (sender != m_parentPid || !data || data->dwData != kProtocol || data->cbData != sizeof(Request) || !data->lpData) return FALSE;
            Request request; memcpy(&request, data->lpData, sizeof(request));
            if (request.version != 2 || request.parent != m_parentPid || request.id == 0 || request.id > 65535 || request.count > kMaxWindows) return FALSE;
            request.name[159] = request.restore[79] = request.restoreAll[79] = 0;
            m_owner = reinterpret_cast<HWND>(wp);
            if (request.command == 1) { bool result = Hide(request); if (!result) State(request.id, 2); return result; }
            if (request.command == 2) { Remove(request.id, true, true); return TRUE; }
            if (request.command == 4) { SetNative(request.id, request.native); return TRUE; }
            return FALSE;
        }
        if (msg == kNotify) {
            UINT id = HIWORD(lp), action = LOWORD(lp);
            auto it = m_entries.find(id); if (it == m_entries.end()) return 0;
            if (action == NIN_SELECT || action == NIN_KEYSELECT || action == WM_LBUTTONUP) Remove(id, true, true);
            else if (action == WM_CONTEXTMENU) {
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, 1, it->second.request.restore);
                AppendMenuW(menu, MF_STRING, 2, it->second.request.restoreAll);
                POINT at{GET_X_LPARAM(wp), GET_Y_LPARAM(wp)};
                if (at.x == -1 && at.y == -1) GetCursorPos(&at);
                SetForegroundWindow(m_hwnd);
                UINT choice = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, m_hwnd, nullptr);
                DestroyMenu(menu); PostMessageW(m_hwnd, WM_NULL, 0, 0);
                if (choice == 1) Remove(id, true, true); else if (choice == 2) RestoreAll();
            }
            return 0;
        }
        if (msg == WM_TIMER) {
            if (wp == 2 && m_entries.empty()) PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
            else if (wp == 1) Check();
            else if (wp == 3) ActivateRestored();
            return 0;
        }
        if (msg == WM_CLOSE) { RestoreAll(); DestroyWindow(m_hwnd); return 0; }
        if (msg == WM_DESTROY) { PostQuitMessage(0); return 0; }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }
    static LRESULT CALLBACK StaticProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        auto self = reinterpret_cast<Host*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) { self = static_cast<Host*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams); self->m_hwnd = hwnd; SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); }
        return self ? self->Proc(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    }
public:
    static int Run(DWORD parent) {
        Host host; host.m_parentPid = parent;
        host.m_parent = OpenProcess(SYNCHRONIZE, FALSE, parent);
        if (!host.m_parent || WaitForSingleObject(host.m_parent, 0) != WAIT_TIMEOUT) { if (host.m_parent) CloseHandle(host.m_parent); return 1; }
        WNDCLASSEXW wc{sizeof(wc)}; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = kClass; wc.lpfnWndProc = StaticProc;
        RegisterClassExW(&wc);
        auto title = std::to_wstring(parent);
        HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, title.c_str(), WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, &host);
        if (!hwnd) { CloseHandle(host.m_parent); return 2; }
        host.m_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        SetTimer(hwnd, 2, 10000, nullptr); // startup that never receives a request exits by itself
        bool done = false;
        while (!done) {
            DWORD wait = MsgWaitForMultipleObjects(1, &host.m_parent, FALSE, INFINITE, QS_ALLINPUT);
            if (wait == WAIT_OBJECT_0 || wait == WAIT_FAILED) break;
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) { done = true; break; }
                TranslateMessage(&message); DispatchMessageW(&message);
            }
        }
        host.RestoreAll();
        if (IsWindow(hwnd)) DestroyWindow(hwnd);
        CloseHandle(host.m_parent);
        return 0;
    }
};
} // namespace tray_windows

class TrayWindowManager {
    struct Command { tray_windows::Request request; };
    HWND m_owner = nullptr, m_host = nullptr;
    HANDLE m_process = nullptr;
    std::atomic<DWORD> m_hostPid{0};
    HANDLE m_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::mutex m_mutex;
    std::deque<Command> m_commands;
    std::map<UINT, std::wstring> m_keys;
    std::map<UINT, tray_windows::Request> m_records;
    std::vector<tray_windows::NativeIcon> m_nativeIcons;
    std::map<UINT, tray_windows::Request> m_recovery;
    UINT m_nextId = 1;
    std::thread m_worker;
    bool m_stop = false;

    bool EnsureHost() {
        if (m_process && WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT && IsWindow(m_host)) return true;
        if (m_process && WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT) {
            auto title = std::to_wstring(GetCurrentProcessId());
            HWND host = FindWindowW(tray_windows::kClass, title.c_str());
            DWORD pid = 0; if (host) GetWindowThreadProcessId(host, &pid);
            if (pid == GetProcessId(m_process)) { m_host = host; return true; }
            return false; // keep watching the still-starting helper, never orphan it
        }
        Recover();
        wchar_t exe[32768]{}; GetModuleFileNameW(nullptr, exe, 32768);
        auto args = L"\"" + std::wstring(exe) + L"\" --tray-host " + std::to_wstring(GetCurrentProcessId());
        STARTUPINFOW start{sizeof(start)}; PROCESS_INFORMATION process{};
        start.dwFlags = STARTF_USESHOWWINDOW; start.wShowWindow = SW_HIDE;
        if (!CreateProcessW(exe, args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &process)) return false;
        m_process = process.hProcess; CloseHandle(process.hThread);
        m_hostPid = process.dwProcessId;
        auto title = std::to_wstring(GetCurrentProcessId());
        for (int i = 0; i < 100; ++i) {
            HWND host = FindWindowW(tray_windows::kClass, title.c_str());
            DWORD pid = 0; if (host) GetWindowThreadProcessId(host, &pid);
            if (pid == process.dwProcessId) { m_host = host; return true; }
            if (WaitForSingleObject(m_process, 20) != WAIT_TIMEOUT) break;
        }
        return false;
    }
    void Recover() {
        for (auto const& [id, request] : m_recovery) { tray_windows::Restore(request, false); PostMessageW(m_owner, tray_windows::kState, id, 0); }
        m_recovery.clear();
        if (m_process) { CloseHandle(m_process); m_process = nullptr; }
        m_host = nullptr;
        m_hostPid = 0;
    }
    void Work() {
        for (;;) {
            HANDLE waits[]{m_wake, m_process};
            DWORD wait = WaitForMultipleObjects(m_process ? 2 : 1, waits, FALSE, INFINITE);
            if (wait == WAIT_OBJECT_0 + 1) { Recover(); continue; }
            if (wait == WAIT_FAILED) break;
            Command command; bool haveCommand = false;
            {
                std::lock_guard lock(m_mutex);
                if (m_stop) break;
                if (!m_commands.empty()) { command = m_commands.front(); m_commands.pop_front(); haveCommand = true; }
                if (!m_commands.empty()) SetEvent(m_wake);
            }
            if (m_process && WaitForSingleObject(m_process, 0) != WAIT_TIMEOUT) Recover();
            if (!haveCommand) continue;
            auto& request = command.request;
            if (request.command == 3) { m_recovery.erase(request.id); continue; }
            if (!EnsureHost()) { PostMessageW(m_owner, tray_windows::kState, request.id, 2); continue; }
            if (request.command == 1) m_recovery[request.id] = request;
            if (request.command == 2) AllowSetForegroundWindow(m_hostPid.load());
            COPYDATASTRUCT data{tray_windows::kProtocol, sizeof(request), &request}; DWORD_PTR result = 0;
            if (!SendMessageTimeoutW(m_host, WM_COPYDATA, reinterpret_cast<WPARAM>(m_owner), reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG | SMTO_BLOCK, 3000, &result)) {
                // A timed-out helper may still complete its request. Keep the
                // recovery record; never terminate either app or helper here.
                PostMessageW(m_host, WM_CLOSE, 0, 0);
            }
        }
        if (IsWindow(m_host)) PostMessageW(m_host, WM_CLOSE, 0, 0);
        if (m_process) WaitForSingleObject(m_process, 1500);
        Recover();
    }
public:
    ~TrayWindowManager() { Stop(); if (m_wake) CloseHandle(m_wake); }
    void SetOwner(HWND owner) { m_owner = owner; }
    void Stop() {
        { std::lock_guard lock(m_mutex); m_stop = true; }
        if (m_wake) SetEvent(m_wake); if (m_worker.joinable()) m_worker.join();
    }
    bool Hide(std::wstring key, std::wstring const& name, std::vector<HWND> const& windows, wchar_t const* restore, wchar_t const* restoreAll) {
        std::lock_guard lock(m_mutex);
        if (m_stop || !m_wake || m_nextId > 65535) return false;
        for (auto const& [id, existing] : m_keys) if (existing == key) return true;
        tray_windows::Request request;
        request.command = 1; request.id = m_nextId++; request.parent = GetCurrentProcessId();
        wcsncpy_s(request.name, name.c_str(), _TRUNCATE); wcsncpy_s(request.restore, restore, _TRUNCATE); wcsncpy_s(request.restoreAll, restoreAll, _TRUNCATE);
        tray_windows::AddWindows(request, windows);
        if (!request.count) return false;
        request.native = tray_windows::FindNative(request, m_nativeIcons);
        m_records[request.id] = request;
        m_keys[request.id] = std::move(key); m_commands.push_back({request});
        if (!m_worker.joinable()) m_worker = std::thread([this] { Work(); });
        SetEvent(m_wake); return true;
    }
    bool Restore(std::wstring const& key) {
        std::lock_guard lock(m_mutex);
        for (auto const& [id, existing] : m_keys) if (existing == key) {
            if (DWORD pid = m_hostPid.load()) AllowSetForegroundWindow(pid);
            tray_windows::Request request; request.command = 2; request.id = id; request.parent = GetCurrentProcessId();
            m_commands.push_back({request}); SetEvent(m_wake); return true;
        }
        return false;
    }
    void UpdateNativeIcons(std::vector<tray_windows::NativeIcon> icons) {
        std::lock_guard lock(m_mutex);
        m_nativeIcons = std::move(icons);
        for (auto& [id, record] : m_records) {
            auto native = tray_windows::FindNative(record, m_nativeIcons);
            if (record.native.Same(native)) continue;
            record.native = native;
            tray_windows::Request request; request.command = 4; request.id = id;
            request.parent = GetCurrentProcessId(); request.native = native;
            m_commands.push_back({request}); SetEvent(m_wake);
        }
    }
    bool RestoreNative(tray_windows::NativeIcon const& icon) {
        std::lock_guard lock(m_mutex);
        if (!icon.owner.hwnd) return false;
        bool restored = false;
        for (auto const& [id, record] : m_records) if (record.native.Same(icon) && tray_windows::BelongsTo(icon, record)) {
            if (DWORD pid = m_hostPid.load()) AllowSetForegroundWindow(pid);
            tray_windows::Request request; request.command = 2; request.id = id; request.parent = GetCurrentProcessId();
            m_commands.push_back({request}); restored = true;
        }
        if (restored) SetEvent(m_wake);
        return restored;
    }
    void State(UINT id, LPARAM state) {
        if (state == 0 || state == 2) {
            std::lock_guard lock(m_mutex); m_keys.erase(id); m_records.erase(id);
            tray_windows::Request request; request.command = 3; request.id = id;
            m_commands.push_back({request}); SetEvent(m_wake);
        }
    }
};
} // namespace ydesk
