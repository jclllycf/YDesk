// Opt-in companion for the native Pinyin preview.
#define YDESK_PREVIEW
#include <windows.h>
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>

#include <cstdio>
#include <filesystem>

#include "../src/shell_glass.h"

namespace {
namespace protocol = ydesk::shell_glass;
constexpr CLSID kTap{0x2effa160,0x8e23,0x4106,{0xab,0x21,0x0a,0x4c,0x4c,0x81,0x50,0x3d}};

int Attach(DWORD pid, HWND candidate, HWND receiver, ULONGLONG deadline, wchar_t const* path, bool inside, int connected) {
    auto xaml = LoadLibraryExW(L"Windows.UI.Xaml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using Initialize = HRESULT(WINAPI*)(PCWSTR, DWORD, PCWSTR, PCWSTR, CLSID, PCWSTR);
    auto initialize = xaml ? reinterpret_cast<Initialize>(GetProcAddress(xaml, "InitializeXamlDiagnosticsEx")) : nullptr;
    if (!initialize || !protocol::IsTextInputHost(pid) ||
        (candidate && !protocol::PinyinFrame(candidate, pid))) return connected;
    wchar_t data[128]{};
    swprintf(data, ARRAYSIZE(data), L"%llx %llx %llu %u",
             static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(candidate)),
             static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(receiver)), deadline, inside ? 1u : 0u);
    for (int index = connected + 1; index <= 12; ++index) {
        wchar_t endpoint[64]{};
        swprintf(endpoint, ARRAYSIZE(endpoint), L"VisualDiagConnection%d", index);
        HRESULT result = initialize(endpoint, pid, L"", path, kTap, data);
        if (FAILED(result)) {
            if (result != HRESULT_FROM_WIN32(ERROR_NOT_FOUND))
                wprintf(L"Pinyin preview %ls failed 0x%08X\n", endpoint, static_cast<unsigned>(result));
            break;
        }
        wprintf(L"Pinyin preview connected %ls\n", endpoint);
        connected = index;
    }
    fflush(stdout);
    return connected;
}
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
    int connected = Attach(hostPid, candidate, window, deadline, path.c_str(), inside, 0);
    if (!connected && !live) return 1;
    auto scanAt = GetTickCount64() + 250;
    UINT_PTR observedSequence = 0;
    while (WaitForSingleObject(host, 0) == WAIT_TIMEOUT && WaitForSingleObject(stopRequest, 0) == WAIT_TIMEOUT &&
           (live || (IsWindow(candidate) && GetTickCount64() < deadline))) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        auto observedCandidate = live ? reinterpret_cast<HWND>(protocol::Value(window, protocol::kPinyinCandidateOwner)) : candidate;
        if (live && GetTickCount64() >= scanAt) {  // (also while the candidate bar is observed: Win+H's view is made on its first use, later)
            connected = Attach(hostPid, candidate, window, deadline, path.c_str(), inside, connected);
            scanAt = GetTickCount64() + 250;  // (a view made on first use, as Win+H's: found within a quarter second)
        }
        auto applied = protocol::Value(observedCandidate, protocol::kPinyinApplied);
        if (applied != observedSequence) {
            ydesk::Log(applied ? L"Pinyin preview: both native backgrounds handed off, sequence %llu" :
                                L"Pinyin preview: original backgrounds restored after sequence %llu",
                       applied ? applied : observedSequence);
            observedSequence = applied;
        }
        MsgWaitForMultipleObjectsEx(1, &host, live ? 60 : 16, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    return 0;
} catch (winrt::hresult_error const& error) {
    fwprintf(stderr, L"Pinyin preview stopped, HRESULT 0x%08X\n", static_cast<unsigned>(error.code()));
    return 1;
} catch (...) { return 1; }
