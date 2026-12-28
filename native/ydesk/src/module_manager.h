// YDesk Runtime Manager v1: the one place that owns tool modules.
//  - Module registry with states (off/starting/running/paused/failed) and failure isolation.
//  - HotkeyRouter: every module chord has exactly one owner. Chords without the Windows key use
//    RegisterHotKey; Windows-key chords and context-limited chords use one low-level hook on the
//    router thread. Context-limited chords leave the key stream untouched in other applications.
//  - Resource accounting for child processes (working set / private bytes / CPU time).
//  - Module work runs on workers. The keyboard router only handles input and chord ownership.
// Modules never register hotkeys or hooks themselves.
#pragma once
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include "foreground_assist.h"
#include "settings_app.h"
#include <algorithm>
#include <atomic>
#include <array>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <thread>
#include <vector>

namespace ydesk {
// ---- chords ---------------------------------------------------------------------------------
struct ChordSpec {
    UINT modifiers{};  // MOD_WIN | MOD_CONTROL | MOD_ALT | MOD_SHIFT
    UINT key{};        // virtual-key code
    bool Valid() const { return key != 0; }
    bool operator==(ChordSpec const& o) const { return modifiers == o.modifiers && key == o.key; }
};
inline ChordSpec ParseChordText(std::wstring text) {
    ChordSpec chord;
    size_t pos = 0;
    while (pos < text.size()) {
        auto plus = text.find(L'+', pos);
        auto part = text.substr(pos, plus == std::wstring::npos ? std::wstring::npos : plus - pos);
        while (!part.empty() && part.front() == L' ') part.erase(part.begin());
        while (!part.empty() && part.back() == L' ') part.pop_back();
        for (auto& c : part) c = static_cast<wchar_t>(towupper(c));
        pos = plus == std::wstring::npos ? text.size() : plus + 1;
        if (part == L"WIN") chord.modifiers |= MOD_WIN;
        else if (part == L"CTRL" || part == L"CONTROL") chord.modifiers |= MOD_CONTROL;
        else if (part == L"ALT") chord.modifiers |= MOD_ALT;
        else if (part == L"SHIFT") chord.modifiers |= MOD_SHIFT;
        else if (chord.key) return {};  // two non-modifier keys
        else if (part.size() == 1 && ((part[0] >= L'A' && part[0] <= L'Z') || (part[0] >= L'0' && part[0] <= L'9'))) chord.key = part[0];
        else if (part == L"SPACE") chord.key = VK_SPACE;
        else if (part == L"BREAK") chord.key = VK_CANCEL;
        else if (part == L"TAB") chord.key = VK_TAB;
        else if (part == L"`" || part == L"OEM3") chord.key = VK_OEM_3;
        else if (part == L"+" || part == L"PLUS") chord.key = VK_OEM_PLUS;
        else if (part == L"-" || part == L"MINUS") chord.key = VK_OEM_MINUS;
        else if (part.rfind(L"VK", 0) == 0 && part.size() > 2 && _wtoi(part.c_str() + 2) > 0 && _wtoi(part.c_str() + 2) < 255) chord.key = static_cast<UINT>(_wtoi(part.c_str() + 2));
        else if (part.size() >= 2 && part[0] == L'F' && _wtoi(part.c_str() + 1) >= 1 && _wtoi(part.c_str() + 1) <= 24) chord.key = static_cast<UINT>(VK_F1 + _wtoi(part.c_str() + 1) - 1);
        else return {};
    }
    // A bare key (no modifier) would hijack typing: never accepted.
    if (!chord.modifiers) return {};
    return chord;
}
inline std::wstring FormatChord(ChordSpec chord) {
    if (!chord.Valid()) return L"";
    std::wstring text;
    if (chord.modifiers & MOD_WIN) text += L"Win+";
    if (chord.modifiers & MOD_CONTROL) text += L"Ctrl+";
    if (chord.modifiers & MOD_ALT) text += L"Alt+";
    if (chord.modifiers & MOD_SHIFT) text += L"Shift+";
    if ((chord.key >= 'A' && chord.key <= 'Z') || (chord.key >= '0' && chord.key <= '9')) text += static_cast<wchar_t>(chord.key);
    else if (chord.key == VK_SPACE) text += L"Space";
    else if (chord.key == VK_CANCEL) text += L"Break";
    else if (chord.key == VK_TAB) text += L"Tab";
    else if (chord.key == VK_OEM_3) text += L"`";
    else if (chord.key >= VK_F1 && chord.key <= VK_F24) text += L"F" + std::to_wstring(chord.key - VK_F1 + 1);
    else if (chord.key == VK_OEM_PLUS) text += L"Plus";
    else if (chord.key == VK_OEM_MINUS) text += L"Minus";
    else text += L"VK" + std::to_wstring(chord.key);
    return text;
}

// ---- hotkey router --------------------------------------------------------------------------
enum class ChordStatus { None, Owned, Suspended, Conflict, Unavailable };
struct ChordInfo { ChordSpec chord; ChordStatus status{ChordStatus::None}; std::wstring owner; DWORD error{}; bool viaHook{}; };

class HotkeyRouter {
public:
    using Condition = bool (*)();
    using Trigger = std::function<void(std::wstring const& moduleId)>;
    explicit HotkeyRouter(Trigger trigger) : m_trigger(std::move(trigger)) {
        m_ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        m_thread = std::thread([this] { Run(); });
        WaitForSingleObject(m_ready, 5000);
    }
    HotkeyRouter(HotkeyRouter const&) = delete;
    HotkeyRouter& operator=(HotkeyRouter const&) = delete;
    ~HotkeyRouter() {
        if (m_window) SendMessageW(m_window, WM_CLOSE, 0, 0);
        if (m_thread.joinable()) m_thread.join();
        if (m_ready) CloseHandle(m_ready);
    }
    // One owner per chord. A second module asking for the same chord gets Conflict and the owner id.
    ChordInfo Claim(std::wstring const& module, ChordSpec chord, Condition condition = nullptr) {
        return Call(kClaim, module, chord, condition);
    }
    void Release(std::wstring const& module) { Call(kRelease, module, {}); }
    void Suspend(std::wstring const& module) { Call(kSuspend, module, {}); }   // the module's own process handles the chord
    void Resume(std::wstring const& module) { Call(kResume, module, {}); }
    ChordInfo Info(std::wstring const& module) { return Call(kInfo, module, {}); }
    bool HookInstalled() { return Call(kHookQuery, L"", {}).viaHook; }

private:
    enum Op { kClaim = 1, kRelease, kSuspend, kResume, kInfo, kHookQuery };
    struct Request { Op op; std::wstring module; ChordSpec chord; ChordInfo result; Condition condition; };
    struct Entry {
        std::wstring module;
        ChordSpec chord;
        ChordStatus status;
        DWORD error;
        bool viaHook;
        int id;
        Condition condition;
    };
    static constexpr UINT kRequest = WM_APP + 1, kFire = WM_APP + 2;
    static inline HotkeyRouter* s_self = nullptr;

    ChordInfo Call(Op op, std::wstring const& module, ChordSpec chord, Condition condition = nullptr) {
        if (!m_window) return {};
        Request request{op, module, chord, {}, condition};
        SendMessageW(m_window, kRequest, 0, reinterpret_cast<LPARAM>(&request));
        return request.result;
    }
    static bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
    static bool SendToShortcutEditor(ChordSpec chord) {
        HWND window = GetForegroundWindow();
        return window && GetPropW(window, kShortcutEditorProperty) &&
            PostMessageW(window, kSettingsShortcutMessage, chord.key, chord.modifiers);
    }
    static LRESULT CALLBACK Hook(int code, WPARAM wp, LPARAM lp) {
        auto* self = s_self;
        if (code == HC_ACTION && self) {
            auto const* key = reinterpret_cast<KBDLLHOOKSTRUCT const*>(lp);
            bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
            auto vk = key->vkCode;
            if (vk < self->m_scopedDown.size() && self->m_scopedDown[vk]) {
                if (!down) {
                    self->m_scopedDown[vk] = false;
                    self->SyncHook();
                }
                return 1;
            }
            if (!down) return CallNextHookEx(nullptr, code, wp, lp);
            UINT mods = ((Down(VK_LWIN) || Down(VK_RWIN)) ? MOD_WIN : 0) | (Down(VK_CONTROL) ? MOD_CONTROL : 0) | (Down(VK_MENU) ? MOD_ALT : 0) | (Down(VK_SHIFT) ? MOD_SHIFT : 0);
            for (auto const& e : self->m_entries) {
                if (e.viaHook && e.status == ChordStatus::Owned && e.chord.key == key->vkCode && e.chord.modifiers == mods) {
                    if (SendToShortcutEditor(e.chord)) {
                        if (vk < self->m_scopedDown.size()) self->m_scopedDown[vk] = true;
                        return 1;
                    }
                    if (e.condition && !e.condition()) continue;
                    if (!PostMessageW(self->m_window, kFire, e.id, 0)) break;
                    if (e.condition && vk < self->m_scopedDown.size()) self->m_scopedDown[vk] = true;
                    return 1;
                }
            }
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    void SyncHook() {
        bool need = std::ranges::any_of(m_scopedDown, [](bool down) { return down; });
        for (auto const& e : m_entries) need = need || (e.viaHook && e.status == ChordStatus::Owned);
        if (need && !m_hook) { s_self = this; m_hook = SetWindowsHookExW(WH_KEYBOARD_LL, Hook, GetModuleHandleW(nullptr), 0); }
        if (!need && m_hook) { UnhookWindowsHookEx(m_hook); m_hook = nullptr; }
    }
    void Unregister(Entry& e) { if (!e.viaHook && e.status == ChordStatus::Owned) UnregisterHotKey(m_window, e.id); }
    void Handle(Request& r) {
        auto find = [&](std::wstring const& module) { for (size_t i = 0; i < m_entries.size(); ++i) if (m_entries[i].module == module) return static_cast<int>(i); return -1; };
        int at = find(r.module);
        switch (r.op) {
        case kClaim: {
            if (at >= 0) { Unregister(m_entries[at]); m_entries.erase(m_entries.begin() + at); }
            ChordInfo info{r.chord, ChordStatus::None, r.module, 0, false};
            if (!r.chord.Valid()) { SyncHook(); r.result = info; return; }
            for (auto const& e : m_entries) if (e.chord == r.chord) { info.status = ChordStatus::Conflict; info.owner = e.module; SyncHook(); r.result = info; return; }
            Entry entry{r.module, r.chord, ChordStatus::Owned, 0, r.condition || (r.chord.modifiers & MOD_WIN) != 0, m_nextId++, r.condition};
            if (!entry.viaHook && !RegisterHotKey(m_window, entry.id, r.chord.modifiers | MOD_NOREPEAT, r.chord.key)) { entry.status = ChordStatus::Unavailable; entry.error = GetLastError(); }
            m_entries.push_back(entry); SyncHook();
            info.status = entry.status; info.error = entry.error; info.viaHook = entry.viaHook; r.result = info; return;
        }
        case kRelease: if (at >= 0) { Unregister(m_entries[at]); m_entries.erase(m_entries.begin() + at); SyncHook(); } return;
        case kSuspend: if (at >= 0 && m_entries[at].status == ChordStatus::Owned) { Unregister(m_entries[at]); m_entries[at].status = ChordStatus::Suspended; SyncHook(); } return;
        case kResume:
            if (at >= 0 && m_entries[at].status == ChordStatus::Suspended) {
                auto& e = m_entries[at];
                e.status = ChordStatus::Owned;
                if (!e.viaHook && !RegisterHotKey(m_window, e.id, e.chord.modifiers | MOD_NOREPEAT, e.chord.key)) { e.status = ChordStatus::Unavailable; e.error = GetLastError(); }
                SyncHook();
            }
            return;
        case kInfo: if (at >= 0) { auto const& e = m_entries[at]; r.result = {e.chord, e.status, e.module, e.error, e.viaHook}; } return;
        case kHookQuery: r.result.viaHook = m_hook != nullptr; return;
        }
    }
    static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<HotkeyRouter*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) { SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams)); return TRUE; }
        if (!self) return DefWindowProcW(hwnd, message, wp, lp);
        switch (message) {
        case kRequest: self->Handle(*reinterpret_cast<Request*>(lp)); return 0;
        case WM_HOTKEY:
            for (auto const& e : self->m_entries)
                if (!e.viaHook && e.id == static_cast<int>(wp) && e.status == ChordStatus::Owned) {
                    if (!SendToShortcutEditor(e.chord)) self->Fire(e.module);
                    break;
                }
            return 0;
        case kFire:
            for (auto const& e : self->m_entries)
                if (e.viaHook && e.id == static_cast<int>(wp) && e.status == ChordStatus::Owned) { self->Fire(e.module); break; }
            return 0;
        case WM_CLOSE:
            for (auto& e : self->m_entries) self->Unregister(e);
            self->m_entries.clear(); self->m_scopedDown.fill(false); self->SyncHook(); DestroyWindow(hwnd); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(hwnd, message, wp, lp);
    }
    // The trigger never runs on the router thread: a module may take seconds to start a process.
    void Fire(std::wstring const& module) {
        auto* job = new std::pair<Trigger, std::wstring>(m_trigger, module);
        if (!QueueUserWorkItem([](PVOID p) -> DWORD { std::unique_ptr<std::pair<Trigger, std::wstring>> j(static_cast<std::pair<Trigger, std::wstring>*>(p)); j->first(j->second); return 0; }, job, WT_EXECUTEDEFAULT))
            delete job;
    }
    void Run() {
        WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"YDeskHotkeyRouter";
        RegisterClassW(&wc);
        m_window = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, this);
        SetEvent(m_ready);
        MSG message;
        while (m_window && GetMessageW(&message, nullptr, 0, 0) > 0) { TranslateMessage(&message); DispatchMessageW(&message); }
        m_window = nullptr;
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    }
    Trigger m_trigger;
    std::thread m_thread;
    HANDLE m_ready{};
    std::atomic<HWND> m_window{};
    HHOOK m_hook{};
    std::array<bool, 256> m_scopedDown{};
    std::vector<Entry> m_entries;  // touched only on the router thread
    int m_nextId{100};
};

// ---- modules --------------------------------------------------------------------------------
enum class ModuleState { Off, Starting, Running, Paused, Failed };
inline wchar_t const* StateName(ModuleState s) {
    switch (s) { case ModuleState::Off: return L"off"; case ModuleState::Starting: return L"starting"; case ModuleState::Running: return L"running"; case ModuleState::Paused: return L"paused"; default: return L"failed"; }
}
struct ModuleUsage { unsigned long long workingSet{}, privateBytes{}, cpuMs{}; unsigned processes{}; };
inline ModuleUsage UsageOfProcess(HANDLE process) {
    ModuleUsage usage;
    if (!process || WaitForSingleObject(process, 0) != WAIT_TIMEOUT) return usage;
    usage.processes = 1;
    PROCESS_MEMORY_COUNTERS_EX memory{}; memory.cb = sizeof(memory);
    if (GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory))) { usage.workingSet = memory.WorkingSetSize; usage.privateBytes = memory.PrivateUsage; }
    FILETIME created, exited, kernel, user;
    if (GetProcessTimes(process, &created, &exited, &kernel, &user)) {
        auto ms = [](FILETIME t) { return ((static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 10000ull; };
        usage.cpuMs = ms(kernel) + ms(user);
    }
    return usage;
}

// All hosted modules in one report use the same process tree. Process counters are still read live.
class ModuleProcessTree {
public:
    ModuleUsage Usage(DWORD root) {
        ModuleUsage total;
        if (!root) return total;
        if (!m_attempted) {
            m_attempted = true;
            HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (snapshot != INVALID_HANDLE_VALUE) {
                PROCESSENTRY32W entry{sizeof(entry)};
                for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) {
                    m_children[entry.th32ParentProcessID].push_back(entry.th32ProcessID);
                }
                CloseHandle(snapshot);
                m_available = true;
            }
        }
        if (!m_available) return total;
        std::vector<DWORD> pending{root};
        std::set<DWORD> visited;
        while (!pending.empty()) {
            DWORD pid = pending.back();
            pending.pop_back();
            if (!visited.insert(pid).second) continue;
            auto children = m_children.find(pid);
            if (children != m_children.end()) pending.insert(pending.end(), children->second.begin(), children->second.end());
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ | SYNCHRONIZE, FALSE, pid);
            if (!process) continue;
            auto usage = UsageOfProcess(process);
            CloseHandle(process);
            total.processes += usage.processes;
            total.workingSet += usage.workingSet;
            total.privateBytes += usage.privateBytes;
            total.cpuMs += usage.cpuMs;
        }
        return total;
    }
private:
    std::map<DWORD, std::vector<DWORD>> m_children;
    bool m_attempted{}, m_available{};
};

class Module {
public:
    virtual ~Module() = default;
    virtual std::wstring Id() const = 0;
    virtual std::wstring Title() const = 0;
    virtual std::wstring DefaultChord() const { return L""; }
    virtual HotkeyRouter::Condition ChordCondition() const { return nullptr; }
    // A module may own several chords (slots). Slot "" is the primary chord (settings key "hotkey");
    // other slots use "hotkey.<slot>". Slots may be discovered when the module is enabled.
    virtual std::vector<std::wstring> Slots() const { return {L""}; }
    virtual std::wstring SlotDefaultChord(std::wstring const& slot) const { return slot.empty() ? DefaultChord() : L""; }
    virtual void OnSlotChord(std::wstring const& slot) { OnChord(); }
    // Enable: allocate only what the module needs while enabled (on-demand modules allocate nothing).
    virtual bool Enable(std::wstring& error) = 0;
    virtual void Disable() = 0;
    // YDesk is exiting (not the user switching the tool off). Default: same as Disable. Shell-registered
    // tools override it to stay registered, so a restart of YDesk never touches Explorer.
    virtual void Shutdown() { Disable(); }
    virtual void Reconfigure() {}              // settings changed while enabled (router-independent)
    virtual void OnChord() {}                  // pool thread
    virtual void Tick(ULONGLONG nowMs) {}     // maintenance worker every 5 s while enabled (idle release)
    virtual ModuleState State() const = 0;
    virtual ModuleUsage Usage() const { return {}; }
    virtual ModuleUsage ReportUsage(ModuleProcessTree&) const { return Usage(); }
    virtual std::wstring Detail() const { return L""; }
    // Set by the manager: lets an on-demand module hand its chord to its own process and take it back.
    std::function<void()> suspendChord, resumeChord;
};

class ModuleManager {
public:
    struct Policy { int maxFailures = 3; ULONGLONG failureWindowMs = 10 * 60 * 1000; };
    using Reader = std::function<std::wstring(std::wstring const& id, std::wstring const& key, std::wstring const& fallback)>;
    ModuleManager(Reader read, std::function<void(std::wstring const&)> log = {}) : m_read(std::move(read)), m_log(std::move(log)),
        m_router([this, gate = m_dispatch](std::wstring const& id) {
            // Fire queues a copy of this callback. It can start after the manager has exited.
            std::shared_lock lock(gate->mutex);
            if (!gate->closed) Dispatch(id);
        }),
        m_maintenance([this](std::stop_token stop) {
            // One interruptible wait per completed pass. Slow process shutdown
            // cannot block the hook thread or accumulate pending timer jobs.
            std::mutex mutex;
            std::condition_variable_any wake;
            std::unique_lock lock(mutex);
            while (!stop.stop_requested()) {
                wake.wait_for(lock, stop, std::chrono::seconds(5), [] { return false; });
                if (!stop.stop_requested()) TickAll(stop);
            }
        }) {}
    ~ModuleManager() {
        // Both Tick and OnSlotChord may call back into the router. Keep it alive
        // and never hold the module registry lock while joining or draining.
        m_maintenance.request_stop();
        m_maintenance.join();
        {
            std::unique_lock lock(m_dispatch->mutex);
            m_dispatch->closed = true;
        }
        DisableAll();
    }
    void Add(std::unique_ptr<Module> module) {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto* raw = module.get(); auto id = raw->Id();
        raw->suspendChord = [this, id] { m_router.Suspend(id); };
        raw->resumeChord = [this, id] { m_router.Resume(id); };
        Slot s; s.module = std::move(module); m_modules.push_back(std::move(s));
    }
    // Brings every module in line with its settings: <id>.enabled and <id>.hotkey. Safe to call repeatedly.
    void Apply() {
        for (auto const& id : Ids()) Apply(id);
    }
    void Apply(std::wstring const& id) {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto* slot = Find(id); if (!slot) return;
        bool want = m_read(id, L"enabled", L"0") == L"1";
        auto* module = slot->module.get();
        if (!want) { if (slot->enabled) { Stop(*slot); } return; }
        if (slot->enabled) {
            try { module->Reconfigure(); } catch (...) { Fail(*slot, L"exception while reconfiguring"); return; }
            ClaimSlots(*slot);
            return;
        }
        if (Paused(*slot)) { Log(id + L": paused after repeated failures; not restarting"); return; }
        std::wstring error;
        bool ok = false;
        try { ok = module->Enable(error); } catch (...) { error = L"exception while enabling"; }
        if (!ok) { Fail(*slot, error); return; }
        slot->enabled = true; slot->lastError.clear();
        ClaimSlots(*slot);
        Log(id + L": enabled, chord=" + FormatChord(slot->chord.chord) + L" status=" + std::to_wstring(static_cast<int>(slot->chord.status)) + L" slots=" + std::to_wstring(slot->chords.size()));
    }
    void DisableAll() {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& slot : m_modules) if (slot.enabled) { for (auto const& entry : slot.chords) m_router.Release(RouterId(slot.module->Id(), entry.first)); slot.chords.clear(); m_router.Release(slot.module->Id()); try { slot.module->Shutdown(); } catch (...) {} slot.enabled = false; Log(slot.module->Id() + L": stopped (YDesk exiting)"); }
    }
    std::vector<std::wstring> Ids() {
        std::lock_guard<std::mutex> lock(m_mutex);
        std::vector<std::wstring> ids; for (auto& s : m_modules) ids.push_back(s.module->Id()); return ids;
    }
    // JSON snapshot for the settings page and diagnostics.
    std::string ReportJson() {
        std::lock_guard<std::mutex> lock(m_mutex);
        std::string out = "{\"modules\":[";
        bool first = true;
        ModuleProcessTree processes;
        for (auto& slot : m_modules) {
            auto usage = slot.module->ReportUsage(processes);
            auto info = slot.enabled ? m_router.Info(slot.module->Id()) : ChordInfo{};
            if (slot.enabled && info.status == ChordStatus::None) info = slot.chord;
            char buffer[512];
            auto state = slot.failed >= m_policy.maxFailures ? ModuleState::Paused : (slot.lastError.empty() ? slot.module->State() : ModuleState::Failed);
            snprintf(buffer, sizeof(buffer), "%s{\"id\":\"%s\",\"state\":\"%s\",\"chord\":\"%s\",\"chordStatus\":%d,\"chordError\":%lu,\"viaHook\":%s,\"processes\":%u,\"workingSetBytes\":%llu,\"privateBytes\":%llu,\"cpuMs\":%llu,\"failures\":%d,\"error\":\"%s\"}",
                     first ? "" : ",", Narrow(slot.module->Id()).c_str(), Narrow(StateName(state)).c_str(), Narrow(FormatChord(info.chord)).c_str(), static_cast<int>(info.status), info.error,
                     info.viaHook ? "true" : "false", usage.processes, usage.workingSet, usage.privateBytes, usage.cpuMs, slot.failed, Narrow(slot.lastError).c_str());
            out += buffer; first = false;
        }
        return out + "],\"hookInstalled\":" + (m_router.HookInstalled() ? "true" : "false") + "}";
    }
    ModuleState State(std::wstring const& id) { std::lock_guard<std::mutex> lock(m_mutex); auto* s = Find(id); return s ? s->module->State() : ModuleState::Off; }
    // Live router state; a rejected claim (conflict) has no router entry, so the manager's record answers.
    ChordInfo Chord(std::wstring const& id, std::wstring const& slotName = L"") {
        auto info = m_router.Info(RouterId(id, slotName));
        if (info.status != ChordStatus::None) return info;
        std::lock_guard<std::mutex> lock(m_mutex);
        auto* s = Find(id);
        if (!s || !s->enabled) return info;
        auto at = s->chords.find(slotName);
        return at != s->chords.end() ? at->second : info;
    }
    Module* Get(std::wstring const& id) { std::lock_guard<std::mutex> lock(m_mutex); auto* s = Find(id); return s ? s->module.get() : nullptr; }
    HotkeyRouter& Router() { return m_router; }

private:
    struct Slot { std::unique_ptr<Module> module; ChordInfo chord; std::map<std::wstring, ChordInfo> chords; bool enabled{}; int failed{}; ULONGLONG firstFailure{}; std::wstring lastError; };
    static std::string Narrow(std::wstring const& text) {
        std::string out(WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr), 0);
        if (!out.empty()) { WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), static_cast<int>(out.size()), nullptr, nullptr); out.pop_back(); }
        for (auto& c : out) if (c == '"' || c == '\\' || c == '\n' || c == '\r') c = ' ';
        return out;
    }
    Slot* Find(std::wstring const& id) { for (auto& s : m_modules) if (s.module->Id() == id) return &s; return nullptr; }
    bool Paused(Slot const& s) const { return s.failed >= m_policy.maxFailures && GetTickCount64() - s.firstFailure < m_policy.failureWindowMs; }
    void Fail(Slot& slot, std::wstring const& error) {
        ULONGLONG now = GetTickCount64();
        if (!slot.failed || now - slot.firstFailure > m_policy.failureWindowMs) { slot.failed = 0; slot.firstFailure = now; }
        ++slot.failed; slot.lastError = error;
        try { slot.module->Disable(); } catch (...) {}
        slot.enabled = false;
        for (auto const& entry : slot.chords) m_router.Release(RouterId(slot.module->Id(), entry.first));
        slot.chords.clear(); m_router.Release(slot.module->Id());
        Log(slot.module->Id() + L": failed (" + error + L")");
    }
    static std::wstring RouterId(std::wstring const& id, std::wstring const& slot) { return slot.empty() ? id : id + L"#" + slot; }
    void ClaimSlots(Slot& slot) {
        auto id = slot.module->Id();
        std::map<std::wstring, ChordInfo> next;
        for (auto const& name : slot.module->Slots()) {
            auto text = m_read(id, name.empty() ? L"hotkey" : L"hotkey." + name, slot.module->SlotDefaultChord(name));
            auto chord = text.empty() ? ChordSpec{} : ParseChordText(text);
            auto key = RouterId(id, name);
            auto current = slot.chords.find(name);
            if (current != slot.chords.end() && current->second.chord == chord && current->second.status != ChordStatus::None) { next[name] = current->second; continue; }
            if (!chord.Valid()) { m_router.Release(key); next[name] = {}; }
            else next[name] = m_router.Claim(key, chord, slot.module->ChordCondition());
        }
        slot.chords = next;
        slot.chord = next.count(L"") ? next[L""] : (next.empty() ? ChordInfo{} : next.begin()->second);
    }
    void Stop(Slot& slot) {
        for (auto const& entry : slot.chords) m_router.Release(RouterId(slot.module->Id(), entry.first));
        slot.chords.clear();
        m_router.Release(slot.module->Id());
        try { slot.module->Disable(); } catch (...) {}
        slot.enabled = false; slot.chord = {};
        Log(slot.module->Id() + L": disabled");
    }
    void Dispatch(std::wstring const& key) {
        std::wstring id = key, slotName;
        if (auto hash = key.find(L'#'); hash != std::wstring::npos) { id = key.substr(0, hash); slotName = key.substr(hash + 1); }
        Module* module = nullptr;
        { std::lock_guard<std::mutex> lock(m_mutex); auto* s = Find(id); if (s && s->enabled) module = s->module.get(); }
        if (module && (id == L"colorpicker" || id == L"peek" || id == L"textextractor" || id == L"advancedpaste" || id == L"shortcutguide" || id == L"measure" || id == L"cropandlock")) RaiseNewPowerToysWindow();
        if (module) { try { module->OnSlotChord(slotName); } catch (...) { std::lock_guard<std::mutex> lock(m_mutex); if (auto* s = Find(id)) Fail(*s, L"exception in chord handler"); } }
    }
    void TickAll(std::stop_token stop) {
        // An activation may be starting the same process that an idle check
        // would stop. Skip this pass during activation or reconfiguration.
        std::unique_lock idle(m_dispatch->mutex, std::try_to_lock);
        if (!idle.owns_lock()) return;
        std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (!lock.owns_lock()) return;
        for (auto& slot : m_modules) if (slot.enabled) {
            if (stop.stop_requested()) return;
            try { slot.module->Tick(GetTickCount64()); } catch (...) { Fail(slot, L"exception in tick"); continue; }
            // A hosted process that died on its own is a failure, not an idle release: surfaced, never looped.
        }
    }
    void Log(std::wstring const& text) { if (m_log) m_log(text); }
    Reader m_read;
    std::function<void(std::wstring const&)> m_log;
    Policy m_policy;
    std::mutex m_mutex;
    std::vector<Slot> m_modules;
    struct DispatchGate { std::shared_mutex mutex; bool closed{}; };
    std::shared_ptr<DispatchGate> m_dispatch = std::make_shared<DispatchGate>();
    HotkeyRouter m_router;
    std::jthread m_maintenance;
};
} // namespace ydesk
