#include "../../../modules/control-center/mod/ui_dispatch.h"
#include <thread>
#include <cstdio>
#include <cassert>
#include <atomic>
int wmain() {
    std::atomic<HWND> window{nullptr};
    std::atomic<DWORD> owner{0};
    std::thread ui([&]{
        WNDCLASSW cls{};cls.lpfnWndProc=DefWindowProcW;cls.hInstance=GetModuleHandleW(nullptr);cls.lpszClassName=L"YDesk.LifecycleTest";
        RegisterClassW(&cls);owner=GetCurrentThreadId();
        window=CreateWindowW(cls.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,cls.hInstance,nullptr);
        MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
        DestroyWindow(window);UnregisterClassW(cls.lpszClassName,cls.hInstance);
    });
    while(!window.load())Sleep(1);
    struct Check {DWORD thread;unsigned calls=0;};Check check{owner};
    for(int i=0;i<200;++i)assert(ydeskcc::RunUiTask(window,[](void* p){
        auto& c=*static_cast<Check*>(p);assert(GetCurrentThreadId()==c.thread);
        assert((InSendMessageEx(nullptr)&ISMEX_SEND)==0);++c.calls;
    },&check));
    assert(check.calls==200);
    assert(!ydeskcc::RunUiTask(nullptr,[](void*){},nullptr));
    PostThreadMessageW(owner,WM_QUIT,0,0);ui.join();
    puts("PASS: 200 completed lifecycle tasks on owner UI thread, no SendMessage context, invalid target rejected; no visible windows or user input");
}
