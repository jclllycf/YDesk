// A small append-only log at %LOCALAPPDATA%\YDesk\ydesk.log (bounded size),
// so failures in the field leave a trace instead of a silent exit.
#pragma once

#include <windows.h>
#include <shlobj.h>

#include <winrt/base.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <string>

namespace ydesk {

// The material lab logs into its own output folder (set before the first Log).
inline std::wstring& LabLogPath() {
    static std::wstring path;
    return path;
}

inline std::wstring const& LogPath() {
    static std::wstring path = [] {
        if (!LabLogPath().empty()) return LabLogPath();
#ifdef YDESK_PREVIEW
        // Isolated preview builds never write the installed product's log.
        wchar_t module[32768]{};
        GetModuleFileNameW(nullptr, module, ARRAYSIZE(module));
        return (std::filesystem::path(module).parent_path() / L"preview.log").wstring();
#else
        wchar_t* base = nullptr;
        std::wstring result;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
            std::filesystem::path dir = std::filesystem::path(base) / L"YDesk";
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
#ifdef YDESK_IN_WINDHAWK
            result = (dir / L"control-center.log").wstring();  // (the Windhawk mod, in ShellHost)
            // In a sandboxed (AppContainer) host such as ShellExperienceHost (Win+N) that folder
            // cannot be written: the process's own temp folder (…\Packages\<app>\AC\Temp) instead.
            {
                HANDLE token = nullptr;
                DWORD container = 0, size = 0;
                if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
                    GetTokenInformation(token, TokenIsAppContainer, &container, sizeof(container), &size);
                    CloseHandle(token);
                }
                if (container) {
                    wchar_t temp[MAX_PATH]{};
                    if (GetTempPathW(MAX_PATH, temp)) result = (std::filesystem::path(temp) / L"ydesk-control-center.log").wstring();
                }
            }
#else
            result = (dir / L"ydesk.log").wstring();
#endif
            if (std::filesystem::file_size(result, ec) > 512 * 1024) std::filesystem::remove(result, ec);
        }
        CoTaskMemFree(base);
        return result;
#endif
    }();
    return path;
}

inline void Log(wchar_t const* format, ...) {
#ifdef YDESK_IN_WINDHAWK
    // Built into a Windhawk mod (modules/control-center): Windhawk's own log too, and its own file.
    {
        wchar_t line[1024] = {};
        va_list args;
        va_start(args, format);
        _vsnwprintf(line, 1023, format, args);
        va_end(args);
        Wh_Log(L"%s", line);
    }
#endif
    if (LogPath().empty()) return;
    wchar_t buffer[1024] = {};
    va_list args;
    va_start(args, format);
    _vsnwprintf(buffer, 1023, format, args);
    va_end(args);
    SYSTEMTIME t;
    GetLocalTime(&t);
    if (FILE* f = _wfopen(LogPath().c_str(), L"a, ccs=UTF-8")) {
        fwprintf(f, L"%04d-%02d-%02d %02d:%02d:%02d.%03d %ls\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
                 t.wMilliseconds, buffer);
        fclose(f);
    }
}

// What the UI thread is doing in calls that cross into other processes
// (Explorer, DWM, Windows Graphics Capture). A watchdog logs it if the thread
// stops answering, so a hang names its cause.
inline std::atomic<wchar_t const*> g_busyWith{L"idle"};
inline DWORD g_watchThread = 0; // set before workers start; workers must not overwrite UI diagnostics
struct Busy {
    wchar_t const* previous = nullptr;
    explicit Busy(wchar_t const* what) {
        if (!g_watchThread || GetCurrentThreadId() == g_watchThread) previous = g_busyWith.exchange(what);
    }
    ~Busy() { if (previous) g_busyWith = previous; }
};

// Runs a window procedure body; an escaping exception is logged instead of
// tearing the whole process down.
template <typename Body>
LRESULT Guarded(wchar_t const* where, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, Body&& body) {
    Busy busy(where);
    struct Timing {
        wchar_t const* name; UINT message; ULONGLONG began = GetTickCount64();
        ~Timing() { auto ms = GetTickCount64() - began; if (ms >= 500) Log(L"Slow dispatch: %ls message 0x%04X took %llu ms", name, message, ms); }
    } timing{where, msg};
    try {
        return body();
    } catch (winrt::hresult_error const& e) {
        Log(L"%ls: message 0x%04X failed: %08X %ls", where, msg, static_cast<unsigned>(e.code()), e.message().c_str());
    } catch (std::exception const& e) {
        Log(L"%ls: message 0x%04X failed: %hs", where, msg, e.what());
    } catch (...) {
        Log(L"%ls: message 0x%04X failed", where, msg);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace ydesk
