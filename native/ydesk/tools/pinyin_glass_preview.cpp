// Opt-in companion for the native Pinyin preview.
#define YDESK_PREVIEW
#include <windows.h>
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>

#include <array>
#include <cstdio>
#include <filesystem>

#include "../src/shell_glass.h"
#include "../src/strings.h"
#include "../src/voice_glass_settings.h"

namespace {
namespace protocol = ydesk::shell_glass;

class FrameAppearance {
public:
    ~FrameAppearance() { Restore(); }

    void Update(HWND view, DWORD hostPid) {
        HWND frame = protocol::PinyinFrame(view, hostPid);
        DWORD owner = 0, shell = 0;
        GetWindowThreadProcessId(frame, &owner);
        GetWindowThreadProcessId(GetShellWindow(), &shell);
        if (!frame || !owner || owner != shell || !Visible(frame) || !Visible(view)) frame = nullptr;
        if (frame == m_frame) return;
        Restore();
        m_frame = frame;
        m_owner = owner;
        if (!frame) return;

        // DWM's small rounded edge casts a separate contour around the larger
        // Composition glass, even with the DWM backdrop and border disabled.
        // Let Composition provide the only visible edge without clipping the HWND.
        if (SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_WINDOW_CORNER_PREFERENCE, &m_corners, sizeof(m_corners))) &&
            m_corners != DWMWCP_DONOTROUND) {
            auto square = DWMWCP_DONOTROUND;
            m_changedCorners = SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_WINDOW_CORNER_PREFERENCE, &square, sizeof(square)));
            if (m_changedCorners) ydesk::Log(L"Input glass: disabled native corner contour on %p (previous policy %d)", frame, m_corners);
        }
        if (SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_SYSTEMBACKDROP_TYPE, &m_backdrop, sizeof(m_backdrop))) &&
            m_backdrop != DWMSBT_NONE) {
            auto none = DWMSBT_NONE;
            m_changedBackdrop = SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_SYSTEMBACKDROP_TYPE, &none, sizeof(none)));
            if (m_changedBackdrop) ydesk::Log(L"Input glass: suppressed shell backdrop for %p (previous type %d)", frame, m_backdrop);
        }
    }

private:
    static bool Visible(HWND window) {
        DWORD cloak = 0;
        return IsWindowVisible(window) && SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && !cloak;
    }

    void Restore() noexcept {
        DWORD owner = 0;
        if (m_frame && GetWindowThreadProcessId(m_frame, &owner) && owner == m_owner) {
            DWM_SYSTEMBACKDROP_TYPE backdrop = DWMSBT_AUTO;
            if (m_changedBackdrop && SUCCEEDED(DwmGetWindowAttribute(m_frame, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop))) &&
                backdrop == DWMSBT_NONE)
                DwmSetWindowAttribute(m_frame, DWMWA_SYSTEMBACKDROP_TYPE, &m_backdrop, sizeof(m_backdrop));
            DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_DEFAULT;
            if (m_changedCorners && SUCCEEDED(DwmGetWindowAttribute(m_frame, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners))) &&
                corners == DWMWCP_DONOTROUND)
                DwmSetWindowAttribute(m_frame, DWMWA_WINDOW_CORNER_PREFERENCE, &m_corners, sizeof(m_corners));
        }
        m_frame = nullptr;
        m_changedCorners = false;
        m_changedBackdrop = false;
    }

    HWND m_frame = nullptr;
    DWORD m_owner = 0;
    DWM_SYSTEMBACKDROP_TYPE m_backdrop = DWMSBT_AUTO;
    DWM_WINDOW_CORNER_PREFERENCE m_corners = DWMWCP_DEFAULT;
    bool m_changedBackdrop = false;
    bool m_changedCorners = false;
};
constexpr CLSID kTap{0x2effa160,0x8e23,0x4106,{0xab,0x21,0x0a,0x4c,0x4c,0x81,0x50,0x3d}};

class ViewConnections {
public:
    using Initialize = HRESULT(WINAPI*)(PCWSTR, DWORD, PCWSTR, PCWSTR, CLSID, PCWSTR);

    ViewConnections(DWORD pid, HWND candidate, HWND receiver, ULONGLONG deadline, wchar_t const* path, bool inside)
        : m_pid(pid), m_path(path) {
        m_xaml = LoadLibraryExW(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (m_xaml) m_initialize = reinterpret_cast<Initialize>(GetProcAddress(m_xaml, "InitializeXamlDiagnosticsEx"));
        swprintf(m_data, ARRAYSIZE(m_data), L"%llx %llx %llu %u",
                 static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(candidate)),
                 static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(receiver)), deadline, inside ? 1u : 0u);
    }

    ~ViewConnections() { if (m_xaml) FreeLibrary(m_xaml); }

    bool Start() {
        for (unsigned index = 1; index <= kLimit && Attach(index); ++index) {}
        return m_highest != 0;
    }

    void Poll() {
        if (!m_initialize) return;
        // A view can go away before its endpoint was attached. A missing ordinal
        // must not prevent discovery of every view created after it.
        if (m_highest < kLimit) Attach(m_highest + 1);
        unsigned end = std::min(kLimit, m_highest + 8);
        if (m_near > end) m_near = std::max(1u, m_highest);
        Attach(m_near++);
        if (m_cursor > kLimit) m_cursor = 1;
        Attach(m_cursor++);
    }

private:
    bool Attach(unsigned index) {
        if (!m_initialize) return false;
        if (m_connected[index]) return true;
        wchar_t endpoint[64]{};
        swprintf(endpoint, ARRAYSIZE(endpoint), L"VisualDiagConnection%u", index);
        HRESULT result = m_initialize(endpoint, m_pid, L"", m_path, kTap, m_data);
        if (FAILED(result)) {
            if (result != HRESULT_FROM_WIN32(ERROR_NOT_FOUND) && m_errors[index] != result)
                ydesk::Log(L"Pinyin preview %ls failed %08X", endpoint, static_cast<unsigned>(result));
            m_errors[index] = result;
            return false;
        }
        m_connected[index] = true;
        m_highest = std::max(m_highest, index);
        ydesk::Log(L"Pinyin preview connected %ls", endpoint);
        return true;
    }

    static constexpr unsigned kLimit = 200;
    DWORD m_pid;
    wchar_t const* m_path;
    wchar_t m_data[128]{};
    HMODULE m_xaml = nullptr;
    Initialize m_initialize = nullptr;
    unsigned m_highest = 0, m_near = 1, m_cursor = 1;
    std::array<bool, kLimit + 1> m_connected{};
    std::array<HRESULT, kLimit + 1> m_errors{};
};
}

int wmain(int argc, wchar_t** argv) try {
    bool live = argc == 3 && wcscmp(argv[1], L"--live") == 0;
    bool inside = live || (argc == 3 && wcscmp(argv[2], L"--inside") == 0);
    if (argc != 2 && !inside) {
        fwprintf(stderr, L"Usage: pinyin-glass-preview --live <TextInputHost PID> | <candidate HWND in hex> [--inside]\n");
        return 2;
    }
    wchar_t* end = nullptr;
    HWND candidate = nullptr;
    DWORD hostPid = 0;
    if (live) {
        hostPid = wcstoul(argv[2], &end, 10);
    } else {
        auto raw = _wcstoui64(argv[1], &end, 16);
        candidate = reinterpret_cast<HWND>(static_cast<UINT_PTR>(raw));
        GetWindowThreadProcessId(candidate, &hostPid);
    }
    if (!end || end == argv[live ? 2 : 1] || *end || !protocol::IsTextInputHost(hostPid) ||
        (!live && !protocol::PinyinFrame(candidate, hostPid))) {
        fwprintf(stderr, L"The selected Windows input host or candidate window is invalid.\n");
        return 2;
    }
    auto host = OpenProcess(SYNCHRONIZE, FALSE, hostPid);
    if (!host) return 1;
    struct CloseLease { HANDLE handle; ~CloseLease() { CloseHandle(handle); } } closeHost{host};
    auto lease = CreateMutexW(nullptr, FALSE, L"Local\\YDeskPinyinGlassPreview");
    bool busy = GetLastError() == ERROR_ALREADY_EXISTS;
    if (!lease) return 1;
    CloseLease closeLease{lease};
    if (busy) return 1;
    // YDesk's loader asks for a calm end through this event (the host is not left with a session that is cut off mid-frame).
    HANDLE stopRequest = CreateEventW(nullptr, TRUE, FALSE, L"Local\\YDeskPinyinGlassStop");
    CloseLease closeStop{stopRequest};
    if (!stopRequest) return 1;
    wchar_t executable[32768]{};
    auto length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
    if (!length || length >= ARRAYSIZE(executable)) return 2;
    auto path = std::filesystem::path(executable).parent_path() / L"pinyin-glass-tap.dll";
    if (!std::filesystem::is_regular_file(path)) return 2;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    std::unique_ptr<ydesk::Gpu> gpu;
    std::unique_ptr<ydesk::WallpaperSource> wallpaper;
    std::unique_ptr<ydesk::ShellGlass> receiver;
    struct WindowLease {
        HWND window{};
        ~WindowLease() { if (window) DestroyWindow(window); }
    } hidden;
    auto instance = GetModuleHandleW(nullptr);
    if (inside) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = DefWindowProcW;
        cls.hInstance = instance;
        cls.lpszClassName = protocol::kPinyinReceiverClass;
        if (!RegisterClassW(&cls)) return 1;
        hidden.window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, cls.lpszClassName, L"YDesk Pinyin Glass Test",
            WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    } else {
        DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
        winrt::check_hresult(CreateDispatcherQueueController(options, reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
        gpu = std::make_unique<ydesk::Gpu>(ydesk::wuc::Compositor());
        wallpaper = std::make_unique<ydesk::WallpaperSource>(*gpu);
        if (!wallpaper->Start()) return 1;
        receiver = std::make_unique<ydesk::ShellGlass>(*gpu, *wallpaper, instance, false, false, candidate);
        if (!receiver->Created()) return 1;
    }
    auto window = inside ? hidden.window : FindWindowW(protocol::kPinyinReceiverClass, nullptr);
    DWORD receiverPid = 0;
    GetWindowThreadProcessId(window, &receiverPid);
    if (receiverPid != GetCurrentProcessId()) return 1;

    auto deadline = live ? 0 : GetTickCount64() + 110000;
    auto settingsPath = ydesk::SettingsPath();
    if (live) ydesk::PublishNativeVoiceGlassSetting(window, settingsPath.c_str());
    auto nextSettingsRead = GetTickCount64() + 250;
    ViewConnections connections(hostPid, candidate, window, deadline, path.c_str(), inside);
    if (!connections.Start() && !live) return 1;
    auto scanAt = GetTickCount64() + 40;
    UINT_PTR observedSequence = 0;
    FrameAppearance expressiveFrame, dictationFrame;
    while (WaitForSingleObject(host, 0) == WAIT_TIMEOUT && WaitForSingleObject(stopRequest, 0) == WAIT_TIMEOUT &&
           (live || (IsWindow(candidate) && GetTickCount64() < deadline))) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        auto observedCandidate = live ? reinterpret_cast<HWND>(protocol::Value(window, protocol::kPinyinCandidateOwner)) : candidate;
        if (live) {
            auto now = GetTickCount64();
            if (now >= nextSettingsRead) {
                ydesk::PublishNativeVoiceGlassSetting(window, settingsPath.c_str());
                nextSettingsRead = now + 250;
            }
            expressiveFrame.Update(reinterpret_cast<HWND>(protocol::Value(window, protocol::kPinyinExpressiveFrameView)), hostPid);
            dictationFrame.Update(reinterpret_cast<HWND>(protocol::Value(window, protocol::kPinyinDictationFrameView)), hostPid);
        }
        if (live && GetTickCount64() >= scanAt) {
            connections.Poll();
            scanAt = GetTickCount64() + 40;
        }
        auto applied = protocol::Value(observedCandidate, protocol::kPinyinApplied);
        if (applied != observedSequence) {
            ydesk::Log(applied ? L"Pinyin preview: both native backgrounds handed off, sequence %llu" :
                                L"Pinyin preview: original backgrounds restored after sequence %llu",
                       applied ? applied : observedSequence);
            observedSequence = applied;
        }
        MsgWaitForMultipleObjectsEx(1, &host, live ? 25 : 16, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    return 0;
} catch (winrt::hresult_error const& error) {
    fwprintf(stderr, L"Pinyin preview stopped, HRESULT 0x%08X\n", static_cast<unsigned>(error.code()));
    return 1;
} catch (...) { return 1; }
