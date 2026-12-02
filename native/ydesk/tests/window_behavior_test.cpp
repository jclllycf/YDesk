#define YDESK_PREVIEW 1
#include "../src/window_behavior.h"
#include <cassert>
#include <cstdio>

static void Pump() {
    auto until=GetTickCount64()+100; MSG msg{};
    do {while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);} Sleep(4);} while(GetTickCount64()<until);
}
static RECT Rect(HWND h) {RECT r{};GetWindowRect(h,&r);return r;}
static bool Near(RECT a,RECT b) {return abs(a.left-b.left)<=2&&abs(a.top-b.top)<=2&&abs(a.right-b.right)<=2&&abs(a.bottom-b.bottom)<=2;}
static LONG Width(RECT r) {return r.right-r.left;}
static LONG Height(RECT r) {return r.bottom-r.top;}
static void SameSize(RECT a,RECT b) {assert(Width(a)==Width(b)&&Height(a)==Height(b));}
static std::string Contents(std::filesystem::path const& path) {
    std::ifstream file(path);return {std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
}
int wmain() {
    using Memory=ydesk::WindowPlacementMemory;
    // Pure geometry covers monitors that need not exist on the test machine.
    RECT negative{-1920,-1080,0,-80};
    RECT narrow{40,70,380,830}, wide{50,60,950,360};
    auto centered=Memory::Fit(negative,narrow,true);
    SameSize(centered,narrow);
    assert(centered.left==negative.left+(Width(negative)-Width(narrow))/2);
    assert(centered.top==negative.top+(Height(negative)-Height(narrow))/2);
    SameSize(Memory::Fit(negative,wide,true),wide);
    RECT oversize{100,200,3100,1700};
    auto reduced=Memory::Fit(negative,oversize,true);
    assert(Width(reduced)==1920&&Height(reduced)==960); // uniform 0.64, same 2:1 aspect
    assert(reduced.left>=negative.left&&reduced.top>=negative.top&&reduced.right<=negative.right&&reduced.bottom<=negative.bottom);
    SameSize(Memory::Fit({0,0,1000,800},{-50,40,250,640}),{0,0,300,600});
    SameSize(Memory::Fit({0,0,1000,800},{0,0,1000,800},true),{0,0,1000,800}); // fitting full-size window is not reduced for a margin
    puts("PASS native narrow/tall/wide dimensions retained; negative origins and oversized uniform downscale");
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"YDeskWindowBehaviorFixture";
    RegisterClassW(&wc);
    auto create=[&](wchar_t const* title){auto h=CreateWindowW(wc.lpszClassName,title,WS_OVERLAPPEDWINDOW,140,130,620,410,nullptr,nullptr,wc.hInstance,nullptr);assert(h);ShowWindow(h,SW_SHOWNOACTIVATE);return h;};
    HWND a=create(L"YDesk fixture A"),b=create(L"YDesk fixture B");
    ShowWindow(a,SW_SHOWMAXIMIZED);Pump();assert(IsZoomed(a));
    ShowWindow(a,SW_MINIMIZE);Pump();assert(IsIconic(a));
    ydesk::RestoreMinimizedWindow(a);ydesk::RestoreMinimizedWindow(a);Pump();assert(IsZoomed(a)&&!IsIconic(a));
    puts("PASS maximized -> minimized -> repeated asynchronous restore retains maximized state");
    ShowWindow(a,SW_RESTORE);Pump();
    SetWindowPos(a,nullptr,140,130,620,410,SWP_NOZORDER|SWP_NOACTIVATE);Pump();auto normal=Rect(a);
    ShowWindow(a,SW_MINIMIZE);Pump();ydesk::RestoreMinimizedWindow(a);Pump();assert(!IsZoomed(a)&&Near(Rect(a),normal));
    ydesk::DockWindowCycle cycle;
    auto choice=cycle.Next(L"test",{a,b,a},nullptr);assert(choice.target==a);
    choice=cycle.Next(L"test",{b,a},a);assert(choice.target==b); // reordered enumeration must not change cycle
    choice=cycle.Next(L"test",{b,a},b);assert(!choice.target&&choice.minimize.size()==2);
    for(auto h:choice.minimize) ShowWindow(h,SW_MINIMIZE);Pump();
    choice=cycle.Next(L"test",{b,a},nullptr);assert(choice.target==a);
    LONG_PTR secondaryStyle=GetWindowLongPtrW(b,GWL_EXSTYLE);
    SetWindowLongPtrW(b,GWL_EXSTYLE,secondaryStyle|WS_EX_APPWINDOW);
    assert(cycle.Next(L"taskbar-primary",{a,b},nullptr).target==b);
    SetWindowLongPtrW(b,GWL_EXSTYLE,secondaryStyle);
    ydesk::RestoreMinimizedWindow(a);Pump();
    assert(cycle.Next(L"single",{a},a).minimize.size()==1);
    puts("PASS window 1 -> window 2 -> all minimized -> window 1; duplicate handles and changing z-order");
    wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,32768);
    auto path=std::filesystem::path(exe).parent_path()/L"fixture-placement.tsv";
    auto prefPath=path;
    prefPath += L".maximize";
    ydesk::AppMaximizePreferences prefs(prefPath);
    assert(prefs.Set(L"app|fixture.cover", true));
    assert(prefs.CoversBars(L"app|fixture.cover") && !prefs.CoversBars(L"app|fixture.other"));
    ydesk::AppMaximizePreferences savedPrefs(prefPath);
    assert(savedPrefs.CoversBars(L"app|fixture.cover") && savedPrefs.Set(L"app|fixture.cover", false));
    assert(ydesk::AppMaximizePreferences(prefPath).Empty());
    puts("PASS per-app maximize covers, default keep and reload");
    ydesk::AppEntry app;app.appId=L"fixture.memory";app.windows={a};
    {
        ydesk::WindowPlacementMemory memory(path);
        memory.Observe({app});
        SetWindowPos(a,nullptr,170,150,700,470,SWP_NOZORDER|SWP_NOACTIVATE);Pump();normal=Rect(a);
        memory.Remember(a);memory.Save();
    }
    ydesk::RestoreMinimizedWindow(b);Pump();
    SetWindowPos(b,nullptr,140,130,340,760,SWP_NOZORDER|SWP_NOACTIVATE);Pump();
    auto native=Rect(b);
    MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(b,MONITOR_DEFAULTTONEAREST),&mi);
    auto available=Memory::AvailableWork(MonitorFromWindow(b,MONITOR_DEFAULTTONEAREST),mi.rcWork);
    auto recordBefore=Contents(path);
    ydesk::WindowPlacementMemory reloaded(path);
    reloaded.ApplyNew(b,ydesk::WindowAppKey(app));Pump();
    auto expected=Memory::Fit(available,native,true);
    assert(Near(Rect(b),expected));SameSize(Rect(b),native);
    assert(!IsZoomed(b)&&Contents(path)==recordBefore);
    auto once=Rect(b);reloaded.ApplyNew(b,ydesk::WindowAppKey(app));Pump();assert(Near(Rect(b),once));
    puts("PASS same-app secondary Steam-Friends-like window keeps 340x760 size, centers once and ignores main-window record");
    {
        ydesk::WindowPlacementMemory memory(path);memory.Observe({app});
        ShowWindow(a,SW_SHOWMAXIMIZED);Pump();ShowWindow(a,SW_MINIMIZE);Pump();
        memory.Remember(a);memory.Save();
    }
    ydesk::WindowPlacementMemory reloadMax(path);
    reloadMax.ApplyNew(b,ydesk::WindowAppKey(app));Pump();assert(!IsZoomed(b));SameSize(Rect(b),native);
    assert(!Contents(path).empty()); // observations remain available; no destructive migration
    // R13 synthetic app-wide dimensions/maximize state must not affect a new HWND.
    auto legacy=path;legacy+=L".legacy";
    {std::ofstream file(legacy);file<<"\"app|fixture.memory\" 1 0.1 0.09 0.8 0.82 \"obsolete-monitor\"\n";}
    auto legacyBefore=Contents(legacy);
    Memory legacyMemory(legacy);
    SetWindowPos(b,nullptr,mi.rcWork.left+20,mi.rcWork.top+35,900,300,SWP_NOZORDER|SWP_NOACTIVATE);Pump();
    native=Rect(b);legacyMemory.ApplyNew(b,ydesk::WindowAppKey(app));Pump();
    assert(Near(Rect(b),Memory::Fit(available,native,true)));SameSize(Rect(b),native);
    assert(!IsZoomed(b)&&Contents(legacy)==legacyBefore);
    ShowWindow(b,SW_SHOWMAXIMIZED);Pump();auto maximized=Rect(b);
    legacyMemory.ApplyNew(b,ydesk::WindowAppKey(app));Pump();assert(IsZoomed(b)&&Near(Rect(b),maximized));
    ShowWindow(b,SW_MINIMIZE);Pump();legacyMemory.ApplyNew(b,ydesk::WindowAppKey(app));Pump();assert(IsIconic(b));
    ydesk::RestoreMinimizedWindow(b);Pump();assert(IsZoomed(b));
    ShowWindow(b,SW_RESTORE);Pump();
    puts("PASS legacy synthetic placement ignored without file deletion; native maximized/minimized/restore state preserved");
    native=Rect(b);
    reloadMax.ApplyNew(b,L"fixture.first-launch");Pump();
    expected=Memory::Fit(available,native,true);assert(Near(Rect(b),expected));SameSize(Rect(b),native);
    assert(Rect(b).top>=mi.rcWork.top&&Rect(b).bottom<=mi.rcWork.bottom);
    SetWindowPos(b,nullptr,available.left-80,available.top+40,340,760,SWP_NOACTIVATE|SWP_NOZORDER);Pump();native=Rect(b);
    reloadMax.FitExisting(b);Pump();SameSize(Rect(b),native);assert(Near(Rect(b),Memory::Fit(available,native)));
    SetWindowPos(b,nullptr,available.left-80,available.top+50,Width(available)+500,Height(available)/2,SWP_NOACTIVATE|SWP_NOZORDER);Pump();native=Rect(b);
    reloadMax.FitExisting(b);Pump();expected=Memory::Fit(available,native);assert(Near(Rect(b),expected));
    assert(Rect(b).left>=available.left&&Rect(b).top>=available.top&&Rect(b).right<=available.right&&Rect(b).bottom<=available.bottom);
    assert(std::fabs(static_cast<double>(Width(Rect(b)))/Height(Rect(b))-static_cast<double>(Width(native))/Height(native))<0.01);
    puts("PASS first launch keeps native dimensions; out-of-bounds windows shift or uniformly shrink into usable work area");
    SetWindowPos(b,nullptr,available.left-80,available.top+40,340,520,SWP_NOACTIVATE|SWP_NOZORDER);Pump();
    auto shapedBounds=Rect(b);
    auto region=CreateRoundRectRgn(0,0,340,520,26,26);
    assert(region&&SetWindowRgn(b,region,FALSE));
    assert(ydesk::HasWindowRegion(b)&&!Memory::Eligible(b));
    reloadMax.ApplyNew(b,L"fixture.shaped");
    reloadMax.FitExisting(b);
    assert(!ydesk::SetDockMinimizeAnchor(b,{100,100,160,160}));
    Pump();assert(Near(Rect(b),shapedBounds)&&ydesk::HasWindowRegion(b));
    puts("PASS app-owned window region and placement survive automatic positioning and minimize-anchor checks");
    DestroyWindow(a);assert(cycle.Next(L"test",{a,b},nullptr).target==b);DestroyWindow(b);
    puts("PASS closed-window cycle member removal");
    return 0;
}
