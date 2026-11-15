#define YDESK_PREVIEW 1
#include "../src/strip_reserver.h"
#include <cassert>
#include <cstdio>
namespace ydesk {
struct StripReservationTest {
    static void Pump(DWORD ms) {
        auto until=GetTickCount64()+ms;
        do {
            MSG msg{};
            while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
            Sleep(10);
        } while(GetTickCount64()<until);
    }
    static void Run(bool ownThread) {
        MONITORINFO before{sizeof(before)};
        auto monitor=MonitorFromPoint({1,1},MONITOR_DEFAULTTOPRIMARY);
        assert(GetMonitorInfoW(monitor,&before));
        {
            StripReserver top(nullptr,WM_APP+21,ABE_TOP,ownThread);
            top.Reserve({before.rcMonitor.left,before.rcMonitor.top,before.rcMonitor.right,before.rcMonitor.top+7});
            StripReserver strip(nullptr,WM_APP+20,ABE_BOTTOM,ownThread);
            RECT wanted{before.rcMonitor.left,before.rcMonitor.bottom-12,before.rcMonitor.right,before.rcMonitor.bottom};
            strip.Reserve(wanted);
            SendMessageW(strip.m_window,StripReserver::kSetMessage,0,0);
            SendMessageW(top.m_window,StripReserver::kSetMessage,0,0);
            assert(top.m_set.bottom-top.m_set.top==7);
            // A tray icon refresh can broadcast TaskbarCreated while Explorer
            // still retains both registrations (it need not have restarted).
            for(auto* bar:{&top,&strip}) {
                PostMessageW(bar->m_window,RegisterWindowMessageW(L"TaskbarCreated"),0,0);
                Pump(500);
                auto deadline=GetTickCount64()+5000;
                while(!bar->Registered() && GetTickCount64()<deadline) Pump(50);
                assert(bar->Registered());
                assert(bar->m_set.bottom>bar->m_set.top);
            }
            for(int pass=0;pass<8;++pass) {
                MONITORINFO current{sizeof(current)}; assert(GetMonitorInfoW(monitor,&current));
                assert(current.rcWork.bottom<=strip.m_set.top);
                assert(current.rcWork.top>=top.m_set.bottom);
                // Simulate losing only this fixture's registration. Never reset
                // the shell or override the global work area.
                APPBARDATA data{sizeof(data)}; data.hWnd=strip.m_window;
                SHAppBarMessage(ABM_REMOVE,&data);
                for(int attempt=0;attempt<4;++attempt) SendMessageW(strip.m_window,StripReserver::kSetMessage+1,0,0);
                assert(GetMonitorInfoW(monitor,&current));
                assert(current.rcWork.bottom<=strip.m_set.top);
            }
        }
        MONITORINFO after{sizeof(after)}; assert(GetMonitorInfoW(monitor,&after));
        // Other real appbars also receive queued ABN_POSCHANGED after our
        // fixture unregisters; allow their normal restoration to settle.
        auto restoredBy=GetTickCount64()+6000;
        while(!EqualRect(&before.rcWork,&after.rcWork) && GetTickCount64()<restoredBy) {
            Pump(100); assert(GetMonitorInfoW(monitor,&after));
        }
        assert(EqualRect(&before.rcWork,&after.rcWork));
        puts("PASS 8 bottom-reservation losses recovered, prior work area restored");
    }
};
}
int wmain() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ydesk::StripReservationTest::Run(false);
    ydesk::StripReservationTest::Run(false);
}
