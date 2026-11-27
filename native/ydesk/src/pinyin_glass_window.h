#pragma once

#include <windows.h>

namespace ydesk::shell_glass {

inline constexpr wchar_t kTextInputHostPath[] =
    L"\\SystemApps\\MicrosoftWindows.Client.CBS_cw5n1h2txyewy\\TextInputHost.exe";

inline bool IsTextInputHostPath(wchar_t const* image) {
    wchar_t windows[MAX_PATH]{};
    auto length = GetWindowsDirectoryW(windows, ARRAYSIZE(windows));
    return length && length < ARRAYSIZE(windows) &&
           !_wcsnicmp(image, windows, length) && !_wcsicmp(image + length, kTextInputHostPath);
}

inline bool IsTextInputHost(DWORD pid) {
    DWORD session = 0, ownSession = 0;
    if (!ProcessIdToSessionId(pid, &session) || !ProcessIdToSessionId(GetCurrentProcessId(), &ownSession) ||
        session != ownSession) return false;
    auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t image[1024]{};
    DWORD length = ARRAYSIZE(image);
    bool read = QueryFullProcessImageNameW(process, 0, image, &length) != FALSE;
    CloseHandle(process);
    return read && IsTextInputHostPath(image);
}

inline HWND PinyinFrame(HWND window, DWORD expectedPid = 0, bool verifyImage = false) {
    DWORD pid = 0, session = 0, ownSession = 0;
    if (!GetWindowThreadProcessId(window, &pid) || (expectedPid && pid != expectedPid) ||
        !ProcessIdToSessionId(pid, &session) || !ProcessIdToSessionId(GetCurrentProcessId(), &ownSession) ||
        ownSession != session) return nullptr;
    wchar_t cls[80]{};
    if (!GetClassNameW(window, cls, ARRAYSIZE(cls)) || wcscmp(cls, L"Windows.UI.Core.CoreWindow")) return nullptr;
    auto frame = GetAncestor(window, GA_ROOT);
    if (frame == window || !GetClassNameW(frame, cls, ARRAYSIZE(cls)) ||
        wcscmp(cls, L"ApplicationFrameWindow")) return nullptr;
    if (verifyImage && !IsTextInputHost(pid)) return nullptr;
    return frame;
}

inline bool PinyinClientBounds(HWND window, RECT& bounds) {
    auto context = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!context) return false;
    RECT client{};
    POINT origin{};
    bool ok = GetClientRect(window, &client) && !IsRectEmpty(&client) && ClientToScreen(window, &origin);
    SetThreadDpiAwarenessContext(context);
    if (!ok) return false;
    bounds = {origin.x, origin.y, origin.x + client.right, origin.y + client.bottom};
    return true;
}

}  // namespace ydesk::shell_glass
