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

// Opt-in UI-thread cost accounting (environment variable YDESK_PERF=1 at
// start): how often each named piece of work ran and how long it took, written
// to the log every 30 s. Off by default: no timing calls, no log lines.
inline bool PerfOn() {
    static bool const on = GetEnvironmentVariableW(L"YDESK_PERF", nullptr, 0) > 0;
    return on;
}
struct PerfSlot {
    wchar_t const* name = nullptr;  // a string literal: compared by address
    unsigned code = 0;              // window message (WM_TIMER: 0x10000 | timer id), 0 for named work
    unsigned long long count = 0, micros = 0, worst = 0;
};
// Named work (scopes) is reported with its own time; window messages are
// reported per message as a breakdown and are not added to the busy total
// twice (scopes inside a message already count within that message).
inline void PerfAdd(wchar_t const* name, unsigned long long micros, unsigned code = 0) {
    if (!g_watchThread || GetCurrentThreadId() != g_watchThread) return;  // UI thread only: no locking
    static PerfSlot slots[128];
    static ULONGLONG windowStart = GetTickCount64();
    for (auto& s : slots) {
        if ((s.name == name && s.code == code) || !s.name) {
            s.name = name;
            s.code = code;
            s.count++;
            s.micros += micros;
            s.worst = std::max(s.worst, micros);
            break;
        }
    }
    ULONGLONG now = GetTickCount64();
    if (now - windowStart < 30000) return;
    double seconds = (now - windowStart) / 1000.0, dispatched = 0;
    for (auto& s : slots) if (s.code) dispatched += s.micros;
    Log(L"perf: UI thread in window messages %.1f%% over %.0f s", dispatched / 1000.0 / (seconds * 1000.0) * 100.0, seconds);
    for (auto& s : slots) {
        if (!s.name || !s.count) continue;
        double share = s.micros / 1000.0 / (seconds * 1000.0) * 100.0;
        if (share >= 0.05 || !s.code)
            Log(L"perf:   %-36ls %-8ls %6.1f/s  %7.3f ms each  %5.2f%%", s.name,
                s.code ? (s.code & 0x10000 ? (L"T" + std::to_wstring(s.code & 0xFFFF)).c_str() : (L"0x" + [&] { wchar_t b[8]; swprintf(b, 8, L"%04X", s.code); return std::wstring(b); }()).c_str()) : L"",
                s.count / seconds, s.micros / 1000.0 / s.count, share);
        if (s.worst >= 30000) Log(L"perf:     ^ worst single %ls %.0f ms", s.name, s.worst / 1000.0);
        s.count = s.micros = s.worst = 0;
    }
    windowStart = now;
}
struct PerfScope {
    wchar_t const* name;
    unsigned code;
    LARGE_INTEGER began{};
    explicit PerfScope(wchar_t const* what, unsigned message = 0) : name(PerfOn() ? what : nullptr), code(message) {
        if (name) QueryPerformanceCounter(&began);
    }
    ~PerfScope() {
        if (!name) return;
        LARGE_INTEGER end{}, frequency{};
        QueryPerformanceCounter(&end);
        QueryPerformanceFrequency(&frequency);
        PerfAdd(name, static_cast<unsigned long long>((end.QuadPart - began.QuadPart) * 1000000 / frequency.QuadPart), code);
    }
};

// Runs a window procedure body; an escaping exception is logged instead of
// tearing the whole process down.
template <typename Body>
LRESULT Guarded(wchar_t const* where, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, Body&& body) {
    Busy busy(where);
    PerfScope perf(where, msg == WM_TIMER ? 0x10000u | static_cast<unsigned>(wp & 0xFFFF) : (msg ? msg : 0xFFFFu));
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
