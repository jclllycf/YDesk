#pragma once

#include <optional>

#include "live_backdrop_feed.h"
#include "shell_glass_protocol.h"

namespace ydesk {

class HardwareOsdGlass {
public:
    HardwareOsdGlass(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance)
        : m_file(LiveFile::InputHostPath(L"ydesk-hardware-live.raw"), 1920, 1080) {
        wchar_t executable[MAX_PATH]{};
        auto size = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
        auto* end = size && size < ARRAYSIZE(executable) ? wcsrchr(executable, L'\\') : nullptr;
        if (!end || !m_file.Head()) return;
        m_loader = std::wstring(executable, end + 1) + L"ShellPanels\\HardwareOsd\\xamldump.exe";
        if (GetFileAttributesW(m_loader.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        WNDCLASSW cls{};
        cls.hInstance = instance;
        cls.lpszClassName = shell_glass::kHardwareReceiverClass;
        cls.lpfnWndProc = Proc;
        RegisterClassW(&cls);
        m_window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, nullptr,
                                   WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, this);
        if (!m_window) return;
        m_feed.emplace(gpu, wallpaper, m_file.Head(), 1920, 1080,
                       &LiveBackdropFeed::HardwarePanelSource, true, L"hardware OSD");
        if (shell_glass::Put(m_window, shell_glass::kHardwareMode, 3)) {
            SetTimer(m_window, 1, 500, nullptr);
            Tick();
        }
    }

    ~HardwareOsdGlass() {
        if (m_window) DestroyWindow(m_window);
        if (m_child) CloseHandle(m_child);
    }
    HardwareOsdGlass(HardwareOsdGlass const&) = delete;
    HardwareOsdGlass& operator=(HardwareOsdGlass const&) = delete;

    bool Ready() const {
        DWORD shell = 0;
        GetWindowThreadProcessId(GetShellWindow(), &shell);
        return shell && shell_glass::Value(m_window, shell_glass::kHardwareReady) == shell;
    }

    // Use the same system command as the physical key so the shell opens the
    // same indicator. Return only the steps Windows did not accept.
    int StepVolume(int steps) const {
        if (!m_window) return steps;
        WORD key = steps > 0 ? VK_VOLUME_UP : VK_VOLUME_DOWN;
        int direction = steps > 0 ? 1 : -1;
        INPUT events[2]{};
        events[0].type = events[1].type = INPUT_KEYBOARD;
        events[0].ki.wVk = events[1].ki.wVk = key;
        events[0].ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
        events[1].ki.dwFlags = KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP;
        while (steps) {
            UINT sent = SendInput(2, events, sizeof(INPUT));
            if (!sent) break;
            steps -= direction;
            if (sent == 1) {
                SendInput(1, &events[1], sizeof(INPUT));
                break;
            }
        }
        return steps;
    }

private:
    void Tick() {
        auto now = GetTickCount64();
        DWORD shell = 0;
        GetWindowThreadProcessId(GetShellWindow(), &shell);
        if (!shell) return;
        if (m_shell != shell) {
            m_shell = shell;
            m_attempt = 0;
            m_nextTry = 0;
            RemovePropW(m_window, shell_glass::kHardwareReady);
        }
        if (m_child) {
            if (WaitForSingleObject(m_child, 0) == WAIT_TIMEOUT) {
                // A diagnostic view can block the short-lived loader while
                // Explorer is creating or replacing its hardware island.
                if (now - m_childStarted < 5000 || !TerminateProcess(m_child, ERROR_TIMEOUT)) return;
                Log(L"Hardware OSD: loader timed out; trying another view");
            }
            CloseHandle(m_child);
            m_child = nullptr;
        }
        if (shell_glass::Value(m_window, shell_glass::kHardwareReady) == shell || now < m_nextTry) return;
        // The first view carries the tray. The hardware island normally
        // exposes the third endpoint, with an earlier index on some boots.
        constexpr unsigned views[]{3, 2, 4, 5};
        auto view = views[m_attempt++ % std::size(views)];
        m_nextTry = now + (m_attempt % std::size(views) ? 2500 : 6000);
        auto command = L"\"" + m_loader + L"\" " + std::to_wstring(shell) + L" --hardware-osd " + std::to_wstring(view);
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        if (CreateProcessW(m_loader.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                           nullptr, nullptr, &startup, &process)) {
            CloseHandle(process.hThread);
            m_child = process.hProcess;
            m_childStarted = now;
        }
    }

    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        if (message == WM_TIMER && wp == 1) {
            if (auto* self = reinterpret_cast<HardwareOsdGlass*>(GetWindowLongPtrW(window, GWLP_USERDATA))) self->Tick();
            return 0;
        }
        return DefWindowProcW(window, message, wp, lp);
    }

    LiveFile m_file;
    std::optional<LiveBackdropFeed> m_feed;
    std::wstring m_loader;
    HWND m_window = nullptr;
    HANDLE m_child = nullptr;
    DWORD m_shell = 0;
    unsigned m_attempt = 0;
    ULONGLONG m_nextTry = 0;
    ULONGLONG m_childStarted = 0;
};

}  // namespace ydesk
