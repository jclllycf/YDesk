#pragma once
#include "shell_minrect.h"
#include "window_motion_anchor.h"
#include <atomic>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace ydesk {

// Shell minimize targets must not wait behind rendering, app discovery or a
// synchronous window activation on the Dock's UI thread. This receiver only
// reads a published snapshot and answers the native packet on its own thread.
class WindowMotionRouter {
public:
    struct Target {
        HWND window{};
        DWORD pid{};
        RECT screenAnchor{};
    };

    WindowMotionRouter() = default;
    WindowMotionRouter(WindowMotionRouter const&) = delete;
    WindowMotionRouter& operator=(WindowMotionRouter const&) = delete;
    ~WindowMotionRouter() { Stop(); }

    bool Start(HWND eventSink = nullptr, UINT eventMessage = 0) noexcept {
        try {
            std::lock_guard lock(m_lifecycle);
            if (m_thread.joinable()) return m_window.load(std::memory_order_acquire) != nullptr;
            m_shellMessage = RegisterWindowMessageW(L"SHELLHOOK");
            if (!m_shellMessage) return false;
            m_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!m_stop) return false;
            m_eventSink = eventSink;
            m_eventMessage = eventMessage;
            std::promise<bool> ready;
            auto result = ready.get_future();
            try {
                m_thread = std::thread([this, ready = std::move(ready)]() mutable { Run(std::move(ready)); });
            } catch (...) {
                CloseHandle(m_stop); m_stop = nullptr;
                return false;
            }
            bool started = false;
            try { started = result.get(); } catch (...) {}
            if (!started) {
                SetEvent(m_stop);
                m_thread.join();
                CloseHandle(m_stop); m_stop = nullptr;
            }
            return started;
        } catch (...) { return false; }
    }

    // Call from the Dock's normal layout/catalog path, never from the shell
    // callback. A failed allocation preserves the last complete snapshot.
    bool Publish(std::vector<Target> targets) noexcept {
        try {
            RECT desktop{GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), 0, 0};
            desktop.right = desktop.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
            desktop.bottom = desktop.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
            const auto previous = std::atomic_load_explicit(&m_snapshot, std::memory_order_acquire);
            if (previous && Same(previous->desktop, desktop) && Same(previous->targets, targets)) return true;
            auto snapshot = std::make_shared<Snapshot>();
            snapshot->desktop = desktop;
            snapshot->targets = std::move(targets);
            std::shared_ptr<Snapshot const> immutable = std::move(snapshot);
            std::atomic_store_explicit(&m_snapshot, std::move(immutable), std::memory_order_release);
            return true;
        } catch (...) { return false; }
    }

    HWND Window() const noexcept { return m_window.load(std::memory_order_acquire); }

    void Stop() noexcept {
        try {
            std::lock_guard lock(m_lifecycle);
            if (!m_thread.joinable()) return;
            // WM_CLOSE is the normal shutdown path. The event also releases the
            // wait if the HWND was already destroyed or the message queue fails.
            if (HWND window = m_window.load(std::memory_order_acquire)) PostMessageW(window, WM_CLOSE, 0, 0);
            if (m_stop) SetEvent(m_stop);
            m_thread.join();
            m_window.store(nullptr, std::memory_order_release);
            if (m_stop) { CloseHandle(m_stop); m_stop = nullptr; }
        } catch (...) {}
    }

private:
    struct Snapshot { RECT desktop{}; std::vector<Target> targets; };
    static constexpr wchar_t kClass[] = L"YDeskWindowMotionRouter";
    std::shared_ptr<Snapshot const> m_snapshot;
    std::atomic<HWND> m_window{};
    std::mutex m_lifecycle;
    std::thread m_thread;
    HANDLE m_stop{};
    HWND m_eventSink{};
    UINT m_eventMessage{}, m_shellMessage{};

    static bool Same(RECT a, RECT b) noexcept {
        return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
    }
    static bool Same(std::vector<Target> const& a, std::vector<Target> const& b) noexcept {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i].window != b[i].window || a[i].pid != b[i].pid || !Same(a[i].screenAnchor, b[i].screenAnchor)) return false;
        return true;
    }
    static bool Current(Target const& target) noexcept {
        DWORD pid{};
        return target.window && target.pid && GetWindowThreadProcessId(target.window, &pid) && pid == target.pid &&
            AllowsDockMinimizeTarget(target.window);
    }

    bool Route(LPARAM packet) noexcept {
        try {
            if (!packet) return false;
            const auto snapshot = std::atomic_load_explicit(&m_snapshot, std::memory_order_acquire);
            if (!snapshot || snapshot->targets.empty()) return false;
            HWND window{}; SIZE_T copied{};
            // A registered shell message is pointer-bearing. Decline malformed
            // payloads without allowing a bad pointer to escape the callback.
            if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void const*>(packet), &window, sizeof(window), &copied) ||
                copied != sizeof(window) || !IsWindow(window)) return false;
            Target const* target = nullptr;
            for (auto const& candidate : snapshot->targets)
                if (candidate.window == window && Current(candidate)) { target = &candidate; break; }
            if (!target) {
                const HWND owner = GetAncestor(window, GA_ROOTOWNER);
                if (owner && owner != window)
                    for (auto const& candidate : snapshot->targets)
                        if (candidate.window == owner && Current(candidate)) { target = &candidate; break; }
            }
            if (!target) return false;
            auto* coordinates = reinterpret_cast<unsigned char*>(packet) + sizeof(HWND);
            std::array<unsigned char, sizeof(RECT)> local{};
            if (!ReadProcessMemory(GetCurrentProcess(), coordinates, local.data(), 8, &copied) || copied != 8) return false;
            std::array<unsigned char, sizeof(RECT)> full{};
            const bool fullRead = ReadProcessMemory(GetCurrentProcess(), coordinates, full.data(), full.size(), &copied) && copied == full.size();
            if (fullRead) local = full;
            // Decode only our copy, so malformed pointers and a compact packet
            // ending at a page boundary cannot fault on the callback thread.
            auto request = ReadShellMinRect(local.data(), snapshot->desktop);
            if (!request || (request->encoding == ShellMinRectEncoding::Rect32 && !fullRead) ||
                !WriteShellMinRect(local.data(), request->encoding, target->screenAnchor)) return false;
            const SIZE_T length = request->encoding == ShellMinRectEncoding::Points16 ? 8 : sizeof(RECT);
            return WriteProcessMemory(GetCurrentProcess(), coordinates, local.data(), length, &copied) && copied == length;
        } catch (...) { return false; }
    }

    LRESULT Proc(HWND hwnd, UINT message, WPARAM w, LPARAM l) noexcept {
        if (message == m_shellMessage && m_shellMessage) {
            if ((w & 0x7FFF) == HSHELL_GETMINRECT) return Route(l) ? TRUE : 0;
            // Payloads for other events are not retained or relayed: the Dock
            // just schedules its ordinary refresh on this asynchronous signal.
            if (m_eventSink && m_eventMessage) PostMessageW(m_eventSink, m_eventMessage, w, 0);
            return 0;
        }
        if (message == WM_CLOSE) { PostQuitMessage(0); return 0; }
        return DefWindowProcW(hwnd, message, w, l);
    }

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) noexcept {
        auto* self = reinterpret_cast<WindowMotionRouter*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            self = static_cast<WindowMotionRouter*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (message == WM_NCDESTROY) {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            if (self) self->m_window.store(nullptr, std::memory_order_release);
        }
        return self ? self->Proc(hwnd, message, w, l) : DefWindowProcW(hwnd, message, w, l);
    }

    void Run(std::promise<bool> ready) noexcept {
        HWND window{}; bool registered = false, reported = false;
        try {
            WNDCLASSW cls{}; cls.hInstance = GetModuleHandleW(nullptr); cls.lpszClassName = kClass; cls.lpfnWndProc = WindowProc;
            if (!RegisterClassW(&cls)) {
                WNDCLASSW existing{};
                if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS || !GetClassInfoW(cls.hInstance, kClass, &existing) ||
                    existing.lpfnWndProc != WindowProc) {
                    ready.set_value(false); return;
                }
            }
            window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, L"", WS_POPUP,
                                      0, 0, 0, 0, nullptr, nullptr, cls.hInstance, this);
            if (window) registered = RegisterShellHookWindow(window) != FALSE;
            if (!window || !registered) {
                ready.set_value(false); reported = true;
            } else {
                m_window.store(window, std::memory_order_release);
                ready.set_value(true); reported = true;
                bool done = false;
                while (!done) {
                    const DWORD wait = MsgWaitForMultipleObjects(1, &m_stop, FALSE, INFINITE, QS_ALLINPUT);
                    if (wait == WAIT_OBJECT_0 || wait == WAIT_FAILED) break;
                    MSG msg{};
                    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                        if (msg.message == WM_QUIT) { done = true; break; }
                        TranslateMessage(&msg); DispatchMessageW(&msg);
                    }
                }
            }
        } catch (...) {
            if (!reported) { try { ready.set_value(false); } catch (...) {} }
        }
        if (registered) DeregisterShellHookWindow(window);
        if (window && IsWindow(window)) DestroyWindow(window);
        m_window.store(nullptr, std::memory_order_release);
    }
};

} // namespace ydesk
