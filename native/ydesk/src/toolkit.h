// YDesk Toolkit: the small control window that works even when YDesk's own UI is stuck (like the Windhawk
// Toolkit). `ydesk.exe --toolkit` is a separate, short-lived process with a plain Win32 window: no GPU, no
// hooks, no modules. It is opened by Ctrl+Alt+Shift+Y (registered by the recovery guardian, which is a separate
// process too) and from the YDesk menu.
//   Open YDesk settings | Loaded modules | Exit YDesk | Safe mode (or back to normal) | Close Toolkit
// Safe mode = YDesk without any PowerToys module, extra hook or native add-on (safe_mode.h). It never changes
// settings.ini, so leaving it restores everything. Anything YDesk registered with Windows on request (Explorer
// right-click tools, preview handlers, Command Palette, classic menu) stays until it is switched off in Settings.
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "dock.h"
#include "log.h"
#include "productivity_tools.h"
#include "safe_mode.h"

namespace ydesk {
inline constexpr wchar_t kToolkitClass[] = L"YDeskToolkit";
inline constexpr int kToolkitHotkey = 0x5954;  // 'YT'

namespace toolkit_detail {
enum { kOpen = 1, kModules, kExit, kSafe, kClose };

inline void StartYDeskArgs(std::wstring const& args, DWORD afterPid = 0) {
    wchar_t exe[MAX_PATH]{}; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(exe) + L"\"" + (afterPid ? L" --after " + std::to_wstring(afterPid) : L"") + (args.empty() ? L"" : L" " + args);
    STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}

inline DWORD RunningDockPid() {
    HWND dock = FindWindowW(Dock::kClassName, nullptr); DWORD pid = 0;
    if (dock) GetWindowThreadProcessId(dock, &pid);
    return pid;
}

inline std::wstring ModulesText() {
    auto path = SettingsPath(); path.resize(path.find_last_of(L'\\') + 1); path += L"modules-state.json";
    std::string json; HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) { char buf[8192]; DWORD got = 0; while (ReadFile(f, buf, sizeof(buf), &got, nullptr) && got) json.append(buf, got); CloseHandle(f); }
    if (SafeModeActive()) return ToolText(L"Safe mode: no module is loaded.", L"安全模式：没有加载任何模块。");
    if (json.empty()) return ToolText(L"No module report yet. YDesk may not be running.", L"还没有模块报告，YDesk 可能没有运行。");
    std::wstring text;
    for (size_t at = 0; (at = json.find("\"id\":\"", at)) != std::string::npos;) {
        at += 6; size_t end = json.find('"', at); std::string id = json.substr(at, end - at);
        size_t stateAt = json.find("\"state\":\"", end); std::string state = stateAt == std::string::npos ? "" : json.substr(stateAt + 9, json.find('"', stateAt + 9) - stateAt - 9);
        size_t memAt = json.find("\"privateBytes\":", end); long long mem = memAt == std::string::npos ? 0 : atoll(json.c_str() + memAt + 15);
        text += std::wstring(id.begin(), id.end()) + L"  -  " + std::wstring(state.begin(), state.end());
        if (mem) text += L"  " + std::to_wstring((mem + 524288) / 1048576) + L" MB";
        text += L"\n";
    }
    return text.empty() ? std::wstring(ToolText(L"No modules.", L"没有模块。")) : text;
}

inline LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case kOpen:
            if (HWND dock = FindWindowW(Dock::kClassName, nullptr)) { DWORD pid = RunningDockPid(); AllowSetForegroundWindow(pid); PostMessageW(dock, Dock::kSettingsMessage, 0, 0); }
            else StartYDeskArgs(L"--settings");
            DestroyWindow(hwnd); return 0;
        case kModules:
            MessageBoxW(hwnd, ModulesText().c_str(), ToolText(L"Loaded modules", L"已加载的模块"), MB_OK | MB_ICONINFORMATION);
            return 0;
        case kExit:
            if (HWND dock = FindWindowW(Dock::kClassName, nullptr)) PostMessageW(dock, WM_CLOSE, 0, 0);  // YDesk puts the Windows taskbar back itself
            DestroyWindow(hwnd); return 0;
        case kSafe: {
            bool safe = SafeModeActive();
            if (MessageBoxW(hwnd, safe ? ToolText(L"Restart YDesk in normal mode?", L"以正常模式重新启动 YDesk？") :
                                         ToolText(L"Restart YDesk in safe mode? PowerToys modules and add-ons stay off until you restart normally. Your settings are not changed.",
                                                  L"以安全模式重新启动 YDesk？PowerToys 模块和附加功能会保持关闭，直到你以正常模式重启。你的设置不会被改变。"),
                            L"YDesk Toolkit", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
            DWORD pid = RunningDockPid();
            if (pid) { StartYDeskArgs(safe ? L"" : L"--safe-mode", pid); if (HWND dock = FindWindowW(Dock::kClassName, nullptr)) PostMessageW(dock, WM_CLOSE, 0, 0); }
            else StartYDeskArgs(safe ? L"" : L"--safe-mode");
            DestroyWindow(hwnd); return 0;
        }
        case kClose: DestroyWindow(hwnd); return 0;
        }
        break;
    case WM_KEYDOWN: if (wp == VK_ESCAPE) { DestroyWindow(hwnd); return 0; } break;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}
}  // namespace toolkit_detail

inline int RunToolkit(HINSTANCE instance) {
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\YDesk.Toolkit");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {  // already open: bring it to the front
        if (HWND open = FindWindowW(kToolkitClass, nullptr)) { ShowWindow(open, SW_SHOW); SetForegroundWindow(open); }
        return 0;
    }
    WNDCLASSW wc{}; wc.lpfnWndProc = toolkit_detail::Proc; wc.hInstance = instance; wc.lpszClassName = kToolkitClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    NONCLIENTMETRICSW metrics{sizeof(metrics)}; SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    HFONT font = CreateFontIndirectW(&metrics.lfMessageFont);
    UINT dpi = GetDpiForSystem(); auto px = [dpi](int v) { return MulDiv(v, dpi, 96); };
    int width = px(340), height = px(330);
    RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kToolkitClass, L"YDesk Toolkit", WS_POPUPWINDOW | WS_CAPTION, (work.left + work.right - width) / 2, (work.top + work.bottom - height) / 2, width, height, nullptr, nullptr, instance, nullptr);
    struct Item { int id; wchar_t const* en; wchar_t const* zh; };
    bool safe = SafeModeActive();
    Item items[] = {{toolkit_detail::kOpen, L"(O) Open YDesk settings", L"(O) 打开 YDesk 设置"}, {toolkit_detail::kModules, L"(M) Loaded modules", L"(M) 已加载的模块"},
                    {toolkit_detail::kExit, L"(E) Exit YDesk", L"(E) 退出 YDesk"}, {toolkit_detail::kSafe, safe ? L"(S) Leave safe mode" : L"(S) Safe mode", safe ? L"(S) 退出安全模式" : L"(S) 安全模式"},
                    {toolkit_detail::kClose, L"(C) Close Toolkit", L"(C) 关闭 Toolkit"}};
    int top = px(14);
    HWND status = CreateWindowExW(0, L"STATIC", safe ? ToolText(L"Safe mode: modules and add-ons are off", L"安全模式：模块和附加功能已关闭") : ToolText(L"YDesk is running normally", L"YDesk 正常运行"), WS_CHILD | WS_VISIBLE | SS_CENTER, px(12), top, width - px(24) - 2 * GetSystemMetrics(SM_CXFIXEDFRAME), px(22), hwnd, nullptr, instance, nullptr);
    SendMessageW(status, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    top += px(34);
    for (auto const& item : items) {
        HWND b = CreateWindowExW(0, L"BUTTON", ToolText(item.en, item.zh), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, px(16), top, width - px(32) - 2 * GetSystemMetrics(SM_CXFIXEDFRAME), px(40), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(item.id)), instance, nullptr);
        SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        top += px(48);
    }
    ShowWindow(hwnd, SW_SHOW); SetForegroundWindow(hwnd);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) { DestroyWindow(hwnd); continue; }
        if (msg.message == WM_KEYDOWN || msg.message == WM_CHAR) {  // the underlined accelerators
            wchar_t key = static_cast<wchar_t>(towupper(static_cast<wint_t>(msg.wParam)));
            if (msg.message == WM_KEYDOWN) { int id = key == L'O' ? toolkit_detail::kOpen : key == L'M' ? toolkit_detail::kModules : key == L'E' ? toolkit_detail::kExit : key == L'S' ? toolkit_detail::kSafe : key == L'C' ? toolkit_detail::kClose : 0; if (id) { SendMessageW(hwnd, WM_COMMAND, id, 0); continue; } }
        }
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    DeleteObject(font); CloseHandle(single);
    return 0;
}
}  // namespace ydesk
