#include "../src/browser_tab_wheel.h"

#include <commctrl.h>

#include <atomic>
#include <cassert>
#include <cstdio>

namespace ydesk {

struct BrowserTabWheelTest {
    static bool Verify(HWND root, POINT tab, POINT edit) {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return false;
        bool ok = false;
        {
            winrt::com_ptr<IUIAutomation2> uia;
            winrt::com_ptr<IUIAutomationTreeWalker> tree;
            if (SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER,
                                           __uuidof(IUIAutomation2), uia.put_void())) &&
                SUCCEEDED(uia->get_RawViewWalker(tree.put())) && tree) {
                auto match = BrowserTabWheel::ReadTab(*uia, *tree, root, GetCurrentProcessId(), tab);
                auto miss = BrowserTabWheel::ReadTab(*uia, *tree, root, GetCurrentProcessId(), edit);
                winrt::com_ptr<IUIAutomationElement> windowElement;
                RECT found{};
                unsigned remaining = 96;
                ok = match.window == root && PtInRect(&match.tabBounds, tab) && !miss.window &&
                    SUCCEEDED(uia->ElementFromHandle(root, windowElement.put())) && windowElement &&
                    BrowserTabWheel::FindTabAt(*tree, *windowElement, GetCurrentProcessId(), tab, found, 0, remaining,
                                               GetTickCount64() + 1000) && PtInRect(&found, tab);
            }
        }
        CoUninitialize();
        return ok;
    }
};

}  // namespace ydesk

int wmain() {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_TAB_CLASSES};
    assert(InitCommonControlsEx(&controls));
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = instance;
    wc.lpszClassName = L"YDeskTabWheelFixture";
    assert(RegisterClassW(&wc));
    HWND root = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, wc.lpszClassName, L"YDesk UIA fixture",
                                WS_POPUP, 25, 65, 240, 135, nullptr, nullptr, instance, nullptr);
    assert(root);
    HWND tabs = CreateWindowW(WC_TABCONTROL, L"", WS_CHILD | WS_VISIBLE, 3, 3, 230, 60, root, nullptr, instance, nullptr);
    HWND edit = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER, 3, 75, 230, 25, root, nullptr, instance, nullptr);
    assert(tabs && edit);
    TCITEMW item{};
    item.mask = TCIF_TEXT;
    wchar_t name[] = L"Test tab";
    item.pszText = name;
    assert(TabCtrl_InsertItem(tabs, 0, &item) == 0);
    ShowWindow(root, SW_SHOWNOACTIVATE);
    UpdateWindow(root);
    RECT tab{};
    assert(TabCtrl_GetItemRect(tabs, 0, &tab));
    POINT tabPoint{(tab.left + tab.right) / 2, (tab.top + tab.bottom) / 2};
    POINT editPoint{20, 12};
    ClientToScreen(tabs, &tabPoint);
    ClientToScreen(edit, &editPoint);
    std::atomic<int> result = 0;
    std::thread reader([&] { result = ydesk::BrowserTabWheelTest::Verify(root, tabPoint, editPoint) ? 1 : -1; });
    while (!result) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        Sleep(5);
    }
    reader.join();
    DestroyWindow(root);
    assert(result == 1);
    puts("PASS UIA tab hit and edit control pass-through; no mouse or keyboard events sent");
}
