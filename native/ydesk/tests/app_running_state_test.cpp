// Only this test executable and a copied no-window instance are started.
// The child exits through a named event/timeout; no process is terminated.
#include "../src/app_running_state.h"
#include <cassert>
#include <cstdio>

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && !wcscmp(argv[1], L"--background-child")) {
        HANDLE stop = OpenEventW(SYNCHRONIZE, FALSE, argv[2]);
        if (!stop) return 2;
        WaitForSingleObject(stop, 15000);CloseHandle(stop);return 0;
    }
    using ydesk::IsAppRunning;
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    assert(SUCCEEDED(com));
    wchar_t buffer[32768]{};
    DWORD size = GetModuleFileNameW(nullptr, buffer, ARRAYSIZE(buffer));
    assert(size && size < ARRAYSIZE(buffer));
    const std::wstring self(buffer, size);
    assert(IsAppRunning(self, L"") == std::optional<bool>{true});
    // A desktop custom AppID is not misclassified as a packaged identity when
    // an exact executable path is available.
    assert(IsAppRunning(self, L"Fixture.Desktop.CustomAppID") == std::optional<bool>{true});
    assert(!IsAppRunning(L"", L"Fixture.Desktop.CustomAppID").has_value());
    assert(!IsAppRunning(L"app-running-state-test.exe", L"").has_value());
    puts("PASS own process and custom AppID fallback; incomplete identities are unknown");

    const auto slash = self.find_last_of(L'\\');
    const std::wstring directory = self.substr(0, slash) + L"\\app-running-child";
    const std::wstring childPath = directory + L"\\app-running-state-child.exe";
    // An identical basename under a different full directory must not match.
    const std::wstring wrongPath = directory + L"\\" + self.substr(slash + 1);
    assert(IsAppRunning(wrongPath, L"") == std::optional<bool>{false});
    assert(IsAppRunning(childPath, L"") == std::optional<bool>{false});
    // A packaged ID with an exact executable candidate must not become
    // unknown just because unrelated protected system processes are present.
    const std::wstring packageId = L"Fixture.UnregisteredPackage_123456789abcd!App";
    assert(IsAppRunning(childPath, packageId) == std::optional<bool>{false});
    assert(IsAppRunning(self, packageId) == std::optional<bool>{false}); // own process has no package identity
    assert(!IsAppRunning(L"", packageId).has_value()); // no registered Shell executable path
    puts("PASS no match, including identical basename in another directory");
    puts("PASS package candidates exclude unrelated process failures; unresolved package identity stays unknown");

    assert(CreateDirectoryW(directory.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS);
    assert(CopyFileW(self.c_str(), childPath.c_str(), FALSE));
    const std::wstring eventName = L"Local\\AppRunningStateFixtureStop-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, eventName.c_str());assert(stop);
    std::wstring command = L"\"" + childPath + L"\" --background-child \"" + eventName + L"\"";
    STARTUPINFOW startup{sizeof(startup)};startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;
    PROCESS_INFORMATION child{};
    assert(CreateProcessW(childPath.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child));
    CloseHandle(child.hThread);
    auto running = IsAppRunning(childPath, L"");
    SetEvent(stop);DWORD exit = WaitForSingleObject(child.hProcess, 5000);
    CloseHandle(child.hProcess);CloseHandle(stop);
    assert(running == std::optional<bool>{true});
    assert(exit == WAIT_OBJECT_0);
    assert(IsAppRunning(childPath, L"") == std::optional<bool>{false});
    puts("PASS same-session background process without windows detected and clean event-driven exit verified");
    CoUninitialize();
}
