#include "../src/shell_notification_probe.h"
#include "../src/recycle_bin_probe.h"
#include <cassert>
#include <cstdio>
static std::atomic<bool> releaseQuery{false}, finished{false};
static std::atomic<int> calls{0};
static std::atomic<int> completedCalls{0};
static HRESULT WINAPI SlowQuery(QUERY_USER_NOTIFICATION_STATE* value) {
    ++calls;
    while (!releaseQuery) Sleep(1);
    *value = QUNS_RUNNING_D3D_FULL_SCREEN;
    finished = true;
    ++completedCalls;
    return S_OK;
}
static void Wait(std::atomic<bool>& flag) {
    auto deadline = GetTickCount64() + 3000;
    while (!flag && GetTickCount64() < deadline) Sleep(1);
    assert(flag);
}
static HRESULT WINAPI SlowBin(LPCWSTR, LPSHQUERYRBINFO bin) {
    ++calls;
    while (!releaseQuery) Sleep(1);
    bin->i64NumItems = 2;
    finished = true;
    return S_OK;
}
static HRESULT WINAPI IntermittentBin(LPCWSTR, LPSHQUERYRBINFO bin) {
    auto n = ++calls;
    bin->i64NumItems = n == 1 ? 1 : 0;
    finished = true;
    return n == 2 ? HRESULT_FROM_WIN32(ERROR_NOT_READY) : S_OK;
}
int wmain() {
    {
        ydesk::ShellNotificationProbe probe(SlowQuery);
        auto began = GetTickCount64();
        assert(!probe.Sample());
        for (int i = 0; i < 1000; ++i) assert(!probe.Sample());
        assert(GetTickCount64() - began < 100); // a blocked shell query cannot block the UI caller
        auto deadline = GetTickCount64() + 2000;
        while (calls == 0 && GetTickCount64() < deadline) Sleep(1);
        assert(calls == 1);
        releaseQuery = true; Wait(finished); Sleep(20);
        assert(probe.Sample());
        assert(!probe.Sample(GetTickCount64() + 5000)); // stale fullscreen state expires
        auto completedDeadline = GetTickCount64() + 3000;
        while (completedCalls < 2 && GetTickCount64() < completedDeadline) Sleep(1);
        assert(completedCalls == 2);
    }
    Sleep(30);
    releaseQuery = false; finished = false; calls = 0;
    auto probe = std::make_unique<ydesk::ShellNotificationProbe>(SlowQuery);
    probe->Sample();
    auto deadline = GetTickCount64() + 2000;
    while (calls == 0 && GetTickCount64() < deadline) Sleep(1);
    assert(calls == 1);
    auto began = GetTickCount64();
    probe.reset();
    assert(GetTickCount64() - began < 100); // shutdown never joins an unresponsive Shell call
    releaseQuery = true; Wait(finished); Sleep(20);
    puts("PASS blocked Shell query leaves caller responsive, one query in flight, stale state expires, destruction during query is safe");
    releaseQuery = false; finished = false; calls = 0;
    auto bin = std::make_unique<ydesk::RecycleBinProbe>(SlowBin);
    began = GetTickCount64();
    for (int i=0;i<1000;++i) assert(bin->Sample()==-1);
    assert(GetTickCount64()-began<100);
    deadline = GetTickCount64()+2000;
    while(calls==0 && GetTickCount64()<deadline) Sleep(1);
    assert(calls==1);
    releaseQuery=true; Wait(finished); Sleep(20);
    assert(bin->Sample()==1);
    releaseQuery=false; finished=false;
    bin->Invalidate();
    bin->Sample(GetTickCount64()+4000);
    deadline=GetTickCount64()+2000;
    while(calls<2 && GetTickCount64()<deadline) Sleep(1);
    assert(calls==2);
    began=GetTickCount64(); bin.reset();
    assert(GetTickCount64()-began<100);
    releaseQuery=true; Wait(finished); Sleep(20);
    puts("PASS recycle-bin query cannot block window discovery or destruction, one request, cached result");
    calls = 0; finished = false;
    ydesk::RecycleBinProbe flaky(IntermittentBin);
    auto now = GetTickCount64();
    assert(flaky.Sample(now) == -1);
    Wait(finished); Sleep(20); finished = false;
    flaky.Invalidate();
    assert(flaky.Sample(now + 4000) == 1);
    Wait(finished); Sleep(20); finished = false;
    for (int i = 8; i <= 25; ++i) assert(flaky.Sample(now + i * 1000) == 1);
    assert(calls == 2);
    assert(flaky.Sample(now + 40000) == 1);
    Wait(finished); Sleep(20);
    assert(flaky.Sample(now + 40001) == 0 && calls == 3);
    puts("PASS disconnected drive backs off, retains last icon and recovers");

    // Only register for notifications. All bin queries use synthetic data.
    assert(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    HWND sink = CreateWindowW(L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    assert(sink);
    ydesk::RecycleBinProbe dock(SlowBin);
    dock.Watch(sink, WM_APP + 35);
    calls = 0; finished = false;
    now = GetTickCount64();
    for (int i = 0; i < 43200; ++i) {
        dock.Invalidate();
        assert(dock.Sample(now, false) == -1);
        now += 1000;
    }
    assert(calls == 0);
    assert(dock.Sample(now) == -1);
    Wait(finished); Sleep(20); finished = false;
    for (int i = 1; i < 60; ++i) assert(dock.Sample(now + i * 1000) == 1);
    assert(calls == 1);
    assert(dock.Sample(now + 60000) == 1);
    Wait(finished); Sleep(20); finished = false;
    assert(calls == 2);
    for (int i = 0; i < 1000; ++i) {
        dock.Invalidate();
        assert(dock.Sample(now + 61000) == 1);
    }
    assert(dock.Sample(now + 63000) == 1);
    Wait(finished); Sleep(20); finished = false;
    assert(calls == 3);
    dock.StopWatching();
    assert(dock.Sample(now + 73000) == 1);
    Wait(finished); Sleep(20);
    assert(calls == 4);
    DestroyWindow(sink);
    CoUninitialize();
    puts("PASS no queries in 12 hidden hours, resume, Shell watch, safety poll, event coalescing and fallback");
}
