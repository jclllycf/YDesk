#include "../src/shell_glass_protocol.h"

#include <cassert>
#include <cstdio>

int wmain(int argc, wchar_t** argv) {
    using namespace ydesk::shell_glass;
    auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = instance;
    cls.lpszClassName = L"YDeskShellGlassFixture";
    assert(RegisterClassW(&cls));
    wchar_t label[64]{};
    swprintf(label, 64, L"YDesk Shell Fixture %lu", GetCurrentProcessId());
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, label, WS_POPUP,
                                 -32000, -32000, 420, 700, nullptr, nullptr, instance, nullptr);
    assert(owner);
    Layout layout{Surface::QuickSettings, {420, 700}, 1, {{{0,0,420,330}, {0,350,420,680}}}, 2};
    if (argc == 2 && !wcscmp(argv[1], L"--publish-fixture")) {
        assert(Publish(owner, layout));
        auto until = GetTickCount64() + 6000;
        while (GetTickCount64() < until) {
            if (auto receiver = FindWindowW(cls.lpszClassName, L"YDesk Shell Fixture Receiver");
                Presented(receiver, owner, layout.sequence)) {
                Clear(owner);
                DestroyWindow(owner);
                return 0;
            }
            Sleep(20);
        }
        return 1;
    }
    HWND receiver = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, nullptr, WS_POPUP | WS_VISIBLE,
                                    -32000, -32000, 32, 32, nullptr, nullptr, instance, nullptr);
    assert(owner && receiver);
    assert(!Read(owner).sequence);
    assert(Publish(owner, layout));
    auto read = Read(owner);
    assert(SameGeometry(read, layout) && read.sequence == 1);
    assert(Put(receiver, kOwner, reinterpret_cast<UINT_PTR>(owner)));
    assert(Put(receiver, kSequence, read.sequence));
    assert(Put(receiver, kPresentedAt, GetTickCount64()));
    assert(Presented(receiver, owner, 1));
    assert(!Presented(receiver, owner, 2));
    assert(!Presented(receiver, receiver, 1));
    assert(Put(receiver, kPresentedAt, GetTickCount64() - 301));
    assert(!Presented(receiver, owner, 1));
    layout.cards[0].right = 421;
    assert(!Publish(owner, layout));
    assert(!Read(owner).sequence);
    layout.cards[0].right = 420;
    layout.sequence++;
    layout.count = 1;
    layout.surface = Surface::TrayOverflow;
    assert(Publish(owner, layout) && Read(owner).count == 1 && Read(owner).surface == Surface::TrayOverflow);
    auto panelLayout = layout;
    panelLayout.surface = Surface::Notifications;
    assert(Publish(owner, panelLayout, true) && Read(owner, true).surface == Surface::Notifications);
    assert(Put(receiver, kPanelOwner, reinterpret_cast<UINT_PTR>(owner)) && Put(receiver, kPanelSequence, panelLayout.sequence) &&
           Put(receiver, kPanelPresentedAt, GetTickCount64()));
    assert(Presented(receiver, owner, panelLayout.sequence, true) && !Presented(receiver, owner, panelLayout.sequence));
    layout.surface = Surface::PinyinCandidate;
    layout.count = 2;
    assert(!Publish(owner, layout, true) && !Read(owner, true).sequence);
    layout.count = 1;
    layout.size = {901, 109};
    layout.cards[0] = {15, 27, 887, 83};
    layout.sequence = panelLayout.sequence + 1;
    assert(Publish(owner, layout, true));
    assert(SameGeometry(layout, Read(owner, true)));
    assert(!Presented(receiver, owner, layout.sequence, true));
    // Restore the notification fixture before checking channel independence.
    assert(Publish(owner, panelLayout, true));
    layout.surface = static_cast<Surface>(5);
    assert(!Publish(owner, layout) && !Read(owner).sequence);
    Clear(owner);
    assert(!Read(owner).sequence);
    assert(Read(owner, true).sequence == panelLayout.sequence);
    Clear(owner, true);
    DestroyWindow(receiver);
    DestroyWindow(owner);

    wchar_t exe[MAX_PATH]{}, command[MAX_PATH + 40]{};
    assert(GetModuleFileNameW(nullptr, exe, MAX_PATH) > 0);
    swprintf(command, std::size(command), L"\"%ls\" --publish-fixture", exe);
    STARTUPINFOW start{sizeof(start)};
    PROCESS_INFORMATION child{};
    assert(CreateProcessW(exe, command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &child));
    CloseHandle(child.hThread);
    swprintf(label, std::size(label), L"YDesk Shell Fixture %lu", child.dwProcessId);
    auto until = GetTickCount64() + 3000;
    HWND publisher = nullptr;
    Layout crossProcess{};
    while (GetTickCount64() < until) {
        publisher = FindWindowW(cls.lpszClassName, label);
        if (publisher && (crossProcess = Read(publisher)).sequence) break;
        Sleep(20);
    }
    assert(publisher && crossProcess.count == 2);
    receiver = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, L"YDesk Shell Fixture Receiver",
                                WS_POPUP | WS_VISIBLE, -32000, -32000, 32, 32, nullptr, nullptr, instance, nullptr);
    assert(receiver && Put(receiver, kOwner, reinterpret_cast<UINT_PTR>(publisher)) &&
           Put(receiver, kSequence, crossProcess.sequence) && Put(receiver, kPresentedAt, GetTickCount64()));
    assert(WaitForSingleObject(child.hProcess, 2000) == WAIT_OBJECT_0);
    DWORD exitCode = 1;
    assert(GetExitCodeProcess(child.hProcess, &exitCode) && exitCode == 0);
    CloseHandle(child.hProcess);
    DestroyWindow(receiver);
    puts("PASS local and cross-process layout, bounds validation and fresh presentation");
}
