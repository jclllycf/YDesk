// YDesk's recovery guardian (plan 2026-11-06, P1): a second, tiny ydesk.exe
// (`--guardian <pid>`) that does nothing but wait for the main one. The
// desktop is either all YDesk or plain Windows (native_desktop.h), never
// wallpaper with no way in:
//  - YDesk quit (its menu, the dock's menu, Ctrl+Alt+Shift+Q): YDesk has put
//    the Windows taskbar back itself; the guardian only finishes the job if
//    YDesk could not (the lease file is still there) and leaves;
//  - YDesk stopped unexpectedly (a crash, killed): it is started again, up to
//    3 times in 2 minutes; if it does not come back, the Windows desktop is
//    restored and the user is told so;
//  - restarted by its own hang watchdog (exit code 3) or by an install: it
//    follows the new YDesk.
// `ydesk.exe --quit` (installers, scripts) tells it to stand down first, so it
// never restarts anything during an update and never holds the exe open. It
// shares no state with the renderer: no window, no GPU, no hooks; one at a time.
#pragma once

#include "log.h"
#include "native_desktop.h"

#include <string>
#include <thread>
#include <vector>

namespace ydesk {

inline constexpr wchar_t kGuardianMutex[] = L"Local\\YDesk.Guardian";
inline constexpr wchar_t kGuardianStandDown[] = L"Local\\YDesk.GuardianStandDown";

// Called by the main YDesk a moment after it starts (the guardian of a YDesk
// that just stood down may still be leaving).
inline void StartGuardian() {
    std::thread([] {
        Sleep(3000);
        wchar_t exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring command = L"\"" + std::wstring(exe) + L"\" --guardian " + std::to_wstring(GetCurrentProcessId());
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }).detach();
}

// `ydesk.exe --quit`: tell the guardian this is on purpose (an update or a script).
inline void StandDownGuardian() {
    if (HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, kGuardianStandDown)) {
        SetEvent(e);
        CloseHandle(e);
    }
}

namespace guardian {

inline DWORD WaitForYDesk(DWORD ms, HANDLE standDown) {
    for (DWORD waited = 0; waited <= ms; waited += 250) {
        if (HWND dock = FindWindowW(L"YDeskDock", nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(dock, &pid);
            if (pid) return pid;
        }
        if (WaitForSingleObject(standDown, 250) == WAIT_OBJECT_0) return 0;
    }
    return 0;
}

inline void StartYDesk(bool safe = false) {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(exe) + L"\"" + (safe ? L" --safe-mode" : L"");
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

inline int Run(DWORD pid) {
    HANDLE single = CreateMutexW(nullptr, TRUE, kGuardianMutex);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (single) CloseHandle(single);
        return 0;
    }
    HANDLE standDown = CreateEventW(nullptr, TRUE, FALSE, kGuardianStandDown);
    ResetEvent(standDown);
    Log(L"Recovery guardian: watching YDesk %lu", pid);
    // The YDesk Toolkit hotkey lives here, in a process that shares nothing with the renderer, so it works when the main UI is stuck.
    std::thread([] {
        if (!RegisterHotKey(nullptr, 0x5954, MOD_CONTROL | MOD_WIN | MOD_NOREPEAT, 'Y')) { Log(L"Toolkit hotkey Ctrl+Win+Y is taken (%lu)", GetLastError()); return; }
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) if (msg.message == WM_HOTKEY) {
            AllowSetForegroundWindow(ASFW_ANY);  // the hotkey is input: let the Toolkit window come to the front
            wchar_t exe[MAX_PATH]{}; GetModuleFileNameW(nullptr, exe, MAX_PATH);
            std::wstring command = L"\"" + std::wstring(exe) + L"\" --toolkit";
            STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
            if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
        }
    }).detach();
    std::vector<ULONGLONG> restarts;
    while (pid) {
        HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) break;
        HANDLE waits[] = {process, standDown};
        DWORD which = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        DWORD code = 0;
        GetExitCodeProcess(process, &code);
        CloseHandle(process);
        if (which == WAIT_OBJECT_0 + 1 || WaitForSingleObject(standDown, 300) == WAIT_OBJECT_0) {
            Log(L"Recovery guardian: told to stand down (YDesk quit by a script or an update)");
            break;
        }
        // A new YDesk may already be on its way (the hang watchdog, an install).
        DWORD next = WaitForYDesk(code == 0 ? 3000 : code == 3 ? 15000 : 2000, standDown);  // (3: its hang watchdog started a new one)
        if (next) {
            Log(L"Recovery guardian: YDesk %lu ended (%08lX); following the new one, %lu", pid, code, next);
            pid = next;
            continue;
        }
        if (WaitForSingleObject(standDown, 0) == WAIT_OBJECT_0) break;
        if (code == 0) {
            // Quit on purpose: the Windows desktop is back (YDesk restores it; this only finishes the job).
            NativeDesktopIcons::Restore();
            if (NativeCover::RestoreFromLease()) Log(L"Recovery guardian: YDesk quit without restoring the taskbar; restored");
            break;
        }
        ULONGLONG now = GetTickCount64();
        std::erase_if(restarts, [&](ULONGLONG t) { return now - t > 120000; });
        if (restarts.size() < 3) {
            restarts.push_back(now);
            Log(L"Recovery guardian: YDesk %lu stopped unexpectedly (%08lX); starting it again (%zu of 3)", pid, code, restarts.size());
            StartYDesk(restarts.size() >= 3);  // the last attempt: safe mode (no modules, no extra hooks)
            pid = WaitForYDesk(15000, standDown);
            if (pid) continue;
        }
        // It does not come back: plain Windows, and say so.
        NativeDesktopIcons::Restore();
        NativeCover::RestoreFromLease();
        Log(L"Recovery guardian: YDesk keeps stopping (%08lX); Windows desktop restored", code);
        wchar_t text[400];
        swprintf_s(text,
                   L"YDesk stopped unexpectedly several times (last exit code %08lX), so the Windows desktop is back.\n\n"
                   L"Start YDesk again from the Start menu when you want it.",
                   code);
        MessageBoxW(nullptr, text, L"YDesk", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
        break;
    }
    Log(L"Recovery guardian: leaving");
    CloseHandle(standDown);
    ReleaseMutex(single);
    CloseHandle(single);
    return 0;
}

}  // namespace guardian
}  // namespace ydesk
