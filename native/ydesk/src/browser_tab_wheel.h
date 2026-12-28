#pragma once

#include <windows.h>
#include <tlhelp32.h>
#include <uiautomationclient.h>
#include <winrt/base.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cwctype>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>

#include "strings.h"

namespace ydesk {

inline int BrowserWheelState() {
    return GetPrivateProfileIntW(L"browser", L"tabwheel", 0, SettingsPath().c_str()) != 0;
}

inline bool SetBrowserWheelEnabled(bool enabled) {
    return WritePrivateProfileStringW(L"browser", L"tabwheel", enabled ? L"1" : L"0", SettingsPath().c_str()) != FALSE;
}

// UI Automation calls can wait for another app. Keep them off the input hook
// and use only a recent, verified tab hit for a wheel event.
class BrowserTabWheel {
public:
    explicit BrowserTabWheel(HINSTANCE instance) : m_instance(instance) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = instance;
        wc.lpszClassName = L"YDeskBrowserTabWheel";
        RegisterClassW(&wc);
        m_window = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, this);
        if (m_window) {
            Refresh();
            SetTimer(m_window, 1, 500, nullptr);
        }
    }
    ~BrowserTabWheel() {
        Stop();
        if (m_window) DestroyWindow(m_window);
    }
    BrowserTabWheel(BrowserTabWheel const&) = delete;
    BrowserTabWheel& operator=(BrowserTabWheel const&) = delete;

private:
    friend struct BrowserTabWheelTest;

    struct Hit {
        HWND window = nullptr;
        RECT windowBounds{}, tabBounds{}, wheelBounds{};
        ULONGLONG checkedAt = 0;
        bool tabItem = false;
    };

    void Refresh() {
        m_wheelEnabled = BrowserWheelState() != 0;
        m_blockMiddle = GetPrivateProfileIntW(L"browser", L"tabmiddleclose", 1, SettingsPath().c_str()) == 0;
        if (!m_wheelEnabled && !m_blockMiddle && !m_middleDown) { Stop(); return; }
        if (m_input.joinable() && !m_inputExited) return;
        Stop();
        try {
            m_probe = std::jthread([this](std::stop_token stop) {
                try {
                    Probe(stop);
                } catch (...) {
                    std::lock_guard lock(m_mutex);
                    m_hit = {};
                }
            });
            m_inputExited = false;
            m_input = std::jthread([this](std::stop_token stop) {
                InputLoop(stop);
                m_inputExited = true;
            });
        } catch (...) {
            Stop();
        }
    }

    void Stop() {
        if (!m_input.joinable() && !m_probe.joinable()) return;
        m_input.request_stop();
        m_probe.request_stop();
        if (m_input.joinable()) m_input.join();
        if (m_probe.joinable()) m_probe.join();
        m_gate.Request(false);
        m_hit = {};
        m_delta = 0;
        m_wheelWindow = nullptr;
        m_middleDown = false;
    }

    // The probe owns the foreground decision. Only the input thread touches
    // the hook. An auto-reset event retains a change even before the message
    // queue exists; the request itself always holds the latest decision.
    struct HookGate {
        winrt::handle wake{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
        std::mutex mutex;
        std::condition_variable ready;
        bool wanted = false;
        HHOOK hook = nullptr;

        bool Request(bool enable) {
            if (!wake) return false;
            std::unique_lock lock(mutex);
            if (wanted != enable) {
                wanted = enable;
                SetEvent(wake.get());
            }
            // Only the background probe waits. Never publish a tab hit until
            // the input thread confirms that it can act on it.
            return enable && ready.wait_for(lock, std::chrono::milliseconds(50), [&] { return hook != nullptr; });
        }

        DWORD Sync(bool held, bool renew, auto install, auto remove) {
            std::lock_guard lock(mutex);
            if (!wanted && !held) {
                if (hook) remove(hook);
                hook = nullptr;
                return INFINITE;
            }
            if (!hook || (renew && !held)) {
                if (auto fresh = install()) {
                    if (hook) remove(hook);
                    hook = fresh;
                    ready.notify_one();
                }
            }
            // A failed install retries on a timer, never at mouse-event rate.
            return hook ? 15000 : 1000;
        }

        void Close(auto remove) {
            std::lock_guard lock(mutex);
            if (hook) remove(hook);
            hook = nullptr;
            wanted = false;
        }
    };

    void InputLoop(std::stop_token stop) {
        HANDLE event = m_gate.wake.get();
        if (!event) return;
        std::stop_callback cancel(stop, [event] { SetEvent(event); });
        MSG msg{};
        PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
        s_active = this;
        auto install = [this] { return SetWindowsHookExW(WH_MOUSE_LL, MouseProc, m_instance, 0); };
        auto remove = [](HHOOK hook) { UnhookWindowsHookEx(hook); };
        DWORD wait = WAIT_OBJECT_0, timeout = INFINITE;
        while (!stop.stop_requested()) {
            if (wait == WAIT_OBJECT_0 || wait == WAIT_TIMEOUT) {
                timeout = m_gate.Sync(m_middleDown, wait == WAIT_TIMEOUT, install, remove);
                if (timeout == INFINITE) {
                    m_delta = 0;
                    m_wheelWindow = nullptr;
                }
            }
            wait = MsgWaitForMultipleObjectsEx(1, &event, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (wait == WAIT_FAILED) break;
            if (wait == WAIT_OBJECT_0 + 1) {
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    DispatchMessageW(&msg);
                    if (stop.stop_requested()) break;
                }
            }
        }
        m_gate.Close(remove);
        s_active = nullptr;
    }

    static bool Supported(HWND window, DWORD pid) {
        wchar_t cls[40]{}, image[1024]{};
        if (!pid || !GetClassNameW(window, cls, 40) || wcscmp(cls, L"Chrome_WidgetWin_1") != 0) return false;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) return false;
        DWORD size = ARRAYSIZE(image);
        bool queried = QueryFullProcessImageNameW(process, 0, image, &size) != FALSE;
        CloseHandle(process);
        if (!queried) return false;
        std::wstring path(image, size);
        std::transform(path.begin(), path.end(), path.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        auto file = path.substr(path.find_last_of(L"\\/") + 1);
        return file == L"chrome.exe" || file == L"msedge.exe" || file == L"brave.exe" ||
            file == L"opera.exe" || file == L"thorium.exe" ||
            path.ends_with(L"\\yandexbrowser\\application\\browser.exe");
    }

    static bool LegacyTabWheelLoaded(DWORD pid) {
        // During cutover an installed provider may still be handling the same
        // browser. Prefer the existing behavior until its DLL has unloaded.
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
        if (snapshot == INVALID_HANDLE_VALUE) return true;
        MODULEENTRY32W module{sizeof(module)};
        bool listed = Module32FirstW(snapshot, &module) != FALSE;
        bool found = !listed;
        constexpr wchar_t legacyPrefix[] = L"chrome-wheel-scroll-tabs_";
        do {
            if (listed && _wcsnicmp(module.szModule, legacyPrefix, ARRAYSIZE(legacyPrefix) - 1) == 0) {
                found = true;
                break;
            }
        } while (listed && Module32NextW(snapshot, &module));
        CloseHandle(snapshot);
        return found;
    }

    static bool FindTabAt(IUIAutomationTreeWalker& tree, IUIAutomationElement& node, DWORD pid, POINT pt,
                          RECT& match, int depth, unsigned& remaining, ULONGLONG deadline) {
        if (!remaining || depth > 12 || GetTickCount64() >= deadline) return false;
        --remaining;
        CONTROLTYPEID type{};
        int owner = 0;
        RECT bounds{};
        if (FAILED(node.get_CurrentProcessId(&owner)) || static_cast<DWORD>(owner) != pid ||
            FAILED(node.get_CurrentControlType(&type)) || type == UIA_DocumentControlTypeId) return false;
        if (SUCCEEDED(node.get_CurrentBoundingRectangle(&bounds)) && !IsRectEmpty(&bounds)) {
            if (!PtInRect(&bounds, pt)) return false;
            if (type == UIA_TabItemControlTypeId) { match = bounds; return true; }
        }
        winrt::com_ptr<IUIAutomationElement> child;
        if (FAILED(tree.GetFirstChildElement(&node, child.put()))) return false;
        while (child && remaining && GetTickCount64() < deadline) {
            if (FindTabAt(tree, *child, pid, pt, match, depth + 1, remaining, deadline)) return true;
            winrt::com_ptr<IUIAutomationElement> next;
            if (FAILED(tree.GetNextSiblingElement(child.get(), next.put()))) return false;
            child = std::move(next);
        }
        return false;
    }

    static Hit ReadTab(IUIAutomation& uia, IUIAutomationTreeWalker& tree, HWND window, DWORD pid, POINT pt) {
        Hit hit;
        HWND pointed = WindowFromPoint(pt);
        if (GetAncestor(pointed, GA_ROOT) != window || !GetWindowRect(window, &hit.windowBounds)) return {};
        wchar_t cls[64]{};
        if (pointed != window && GetClassNameW(pointed, cls, ARRAYSIZE(cls)) &&
            !wcscmp(cls, L"Chrome_RenderWidgetHostHWND")) return {};
        winrt::com_ptr<IUIAutomationElement> element;
        if (FAILED(uia.ElementFromPoint(pt, element.put()))) return {};
        bool tab = false;
        for (int depth = 0; element && depth < 20; ++depth) {
            CONTROLTYPEID type{};
            int owner = 0;
            // Some Chromium providers report a zero PID. The ancestor chain
            // still has to reach the exact browser HWND before a hit is valid.
            if (FAILED(element->get_CurrentControlType(&type)) || FAILED(element->get_CurrentProcessId(&owner)) ||
                (owner && static_cast<DWORD>(owner) != pid) || type == UIA_DocumentControlTypeId) return {};
            if (type == UIA_TabItemControlTypeId || type == UIA_TabControlTypeId) {
                RECT bounds{};
                const bool inside = SUCCEEDED(element->get_CurrentBoundingRectangle(&bounds)) && PtInRect(&bounds, pt);
                if (!tab && !inside) return {};
                if (!tab) hit.tabBounds = hit.wheelBounds = bounds;
                if (inside && type == UIA_TabControlTypeId) hit.wheelBounds = bounds;
                if (type == UIA_TabItemControlTypeId) hit.tabItem = true;
                tab = true;
            }
            UIA_HWND native = nullptr;
            if (SUCCEEDED(element->get_CurrentNativeWindowHandle(&native)) && native == window) {
                if (!tab) {
                    // Chromium can return only the top-level HWND from
                    // ElementFromPoint. Verify a real tab in that HWND's tree.
                    if (depth || type != UIA_WindowControlTypeId) return {};
                    winrt::com_ptr<IUIAutomationElement> root;
                    unsigned remaining = 96;
                    if (FAILED(uia.ElementFromHandle(window, root.put())) || !root ||
                        !FindTabAt(tree, *root, pid, pt, hit.tabBounds, 0, remaining, GetTickCount64() + 100)) return {};
                    hit.tabItem = true;
                    hit.wheelBounds = hit.tabBounds;
                }
                hit.window = window;
                hit.checkedAt = GetTickCount64();
                return hit;
            }
            winrt::com_ptr<IUIAutomationElement> parent;
            if (FAILED(tree.GetParentElement(element.get(), parent.put()))) return {};
            element = std::move(parent);
        }
        return {};
    }

    void Probe(std::stop_token stop) {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
        struct ComCleanup { ~ComCleanup() { CoUninitialize(); } } apartment;
        winrt::com_ptr<IUIAutomation2> uia;
        if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER,
                                    __uuidof(IUIAutomation2), uia.put_void()))) return;
        if (FAILED(uia->put_ConnectionTimeout(100)) || FAILED(uia->put_TransactionTimeout(120))) return;
        winrt::com_ptr<IUIAutomationTreeWalker> tree;
        if (FAILED(uia->get_RawViewWalker(tree.put())) || !tree) return;
        HWND previous = nullptr;
        DWORD previousPid = 0;
        ULONGLONG inspectAt = 0, nextProbeAt = 0;
        POINT lastPoint{};
        bool supported = false, allowed = false;
        Hit hit;
        while (!stop.stop_requested()) {
            HWND window = GetForegroundWindow();
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            auto now = GetTickCount64();
            if (window != previous || pid != previousPid) {
                previous = window;
                previousPid = pid;
                supported = Supported(window, pid);
                inspectAt = 0;
                nextProbeAt = 0;
                hit = {};
            }
            if (supported && now >= inspectAt) {
                allowed = !LegacyTabWheelLoaded(pid);
                inspectAt = now + 1000;
            }
            POINT pt{};
            if (m_gate.Request(supported && allowed) && GetCursorPos(&pt)) {
                if (now >= nextProbeAt || ((pt.x != lastPoint.x || pt.y != lastPoint.y) && !PtInRect(&hit.tabBounds, pt))) {
                    lastPoint = pt;
                    hit = ReadTab(*uia, *tree, window, pid, pt);
                    nextProbeAt = now + (hit.window ? 120 : 500);
                }
            } else {
                hit = {};
            }
            {
                std::lock_guard lock(m_mutex);
                m_hit = hit;
            }
            Sleep(supported && allowed ? 60 : 180);
        }
    }

    bool Wheel(MSLLHOOKSTRUCT const& mouse) {
        HWND window = GetForegroundWindow();
        auto forward = [this] { m_delta = 0; m_wheelWindow = nullptr; return false; };
        if (mouse.flags & LLMHF_INJECTED) return forward();
        for (int key : {VK_CONTROL, VK_SHIFT, VK_MENU, VK_LWIN, VK_RWIN, VK_LBUTTON, VK_RBUTTON, VK_MBUTTON})
            if (GetAsyncKeyState(key) < 0) return forward();
        Hit hit;
        {
            std::unique_lock lock(m_mutex, std::try_to_lock);
            if (!lock) return forward();
            hit = m_hit;
        }
        RECT bounds{};
        if (!window || hit.window != window || GetTickCount64() - hit.checkedAt > 280 ||
            !PtInRect(&hit.wheelBounds, mouse.pt) || GetAncestor(WindowFromPoint(mouse.pt), GA_ROOT) != window ||
            !GetWindowRect(window, &bounds) || !EqualRect(&bounds, &hit.windowBounds)) return forward();
        if (window != m_wheelWindow) { m_wheelWindow = window; m_delta = 0; }
        m_delta += static_cast<SHORT>(HIWORD(mouse.mouseData));
        int steps = std::clamp(m_delta / WHEEL_DELTA, -8, 8);
        m_delta %= WHEEL_DELTA;
        if (!steps) return true;
        INPUT inputs[20]{};
        UINT count = 0;
        auto key = [&](WORD vk, DWORD flags = 0) { inputs[count].type = INPUT_KEYBOARD; inputs[count++].ki = KEYBDINPUT{vk, 0, flags}; };
        key(VK_CONTROL);
        if (steps > 0) key(VK_SHIFT);
        for (int i = 0; i < std::abs(steps); ++i) { key(VK_TAB); key(VK_TAB, KEYEVENTF_KEYUP); }
        if (steps > 0) key(VK_SHIFT, KEYEVENTF_KEYUP);
        key(VK_CONTROL, KEYEVENTF_KEYUP);
        if (GetForegroundWindow() != window) return forward();
        UINT inserted = SendInput(count, inputs, sizeof(INPUT));
        if (!inserted) return forward();
        if (inserted < count) {
            // A partial insertion could leave one of the synthetic keys down.
            INPUT release[3]{};
            release[0].type = release[1].type = release[2].type = INPUT_KEYBOARD;
            release[0].ki = KEYBDINPUT{VK_TAB, 0, KEYEVENTF_KEYUP};
            release[1].ki = KEYBDINPUT{static_cast<WORD>(steps > 0 ? VK_SHIFT : VK_CONTROL), 0, KEYEVENTF_KEYUP};
            release[2].ki = KEYBDINPUT{VK_CONTROL, 0, KEYEVENTF_KEYUP};
            SendInput(steps > 0 ? 3 : 2, release, sizeof(INPUT));
        }
        return true;
    }

    static LRESULT CALLBACK MouseProc(int code, WPARAM message, LPARAM data) {
        if (code == HC_ACTION && s_active) {
            auto const& mouse = *reinterpret_cast<MSLLHOOKSTRUCT const*>(data);
            if (message == WM_MOUSEWHEEL && s_active->m_wheelEnabled && s_active->Wheel(mouse)) return 1;
            if (!(mouse.flags & LLMHF_INJECTED)) {
                if (message == WM_MBUTTONDOWN && s_active->m_blockMiddle && s_active->MiddleOnTab(mouse.pt)) {
                    s_active->m_middleDown = true;
                    return 1;
                }
                if (message == WM_MBUTTONUP && s_active->m_middleDown.exchange(false)) {
                    // A suppressed press must still consume its release after Alt+Tab.
                    SetEvent(s_active->m_gate.wake.get());
                    return 1;
                }
            }
        }
        return CallNextHookEx(nullptr, code, message, data);
    }

    bool MiddleOnTab(POINT pt) {
        Hit hit;
        {
            std::unique_lock lock(m_mutex, std::try_to_lock);
            if (!lock) return false;
            hit = m_hit;
        }
        RECT bounds{};
        return hit.tabItem && hit.window && hit.window == GetForegroundWindow() &&
            GetTickCount64() - hit.checkedAt <= 280 && PtInRect(&hit.tabBounds, pt) &&
            GetAncestor(WindowFromPoint(pt), GA_ROOT) == hit.window &&
            GetWindowRect(hit.window, &bounds) && EqualRect(&bounds, &hit.windowBounds);
    }

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) SetWindowLongPtrW(hwnd, GWLP_USERDATA,
            reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        if (message == WM_TIMER)
            if (auto* self = reinterpret_cast<BrowserTabWheel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA))) { self->Refresh(); return 0; }
        return DefWindowProcW(hwnd, message, wp, lp);
    }

    HINSTANCE m_instance = nullptr;
    HWND m_window = nullptr, m_wheelWindow = nullptr;
    std::mutex m_mutex;
    Hit m_hit;
    HookGate m_gate;
    std::jthread m_probe, m_input;
    int m_delta = 0;
    std::atomic_bool m_wheelEnabled{false}, m_blockMiddle{false}, m_middleDown{false}, m_inputExited{false};
    static inline thread_local BrowserTabWheel* s_active = nullptr;
};

}  // namespace ydesk
