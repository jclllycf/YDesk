// Isolated Apps + temporary desktop folders: no real desktop files are modified.
#define YDESK_PREVIEW 1
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>
#include "../src/launchpad.h"
#include <cassert>
#include <cstdio>
#include <fstream>

namespace ydesk {
struct DesktopSyncTest {
    static void Run(Launchpad& app);
};
}

int wmain() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    ydesk::LabSettingsPath() = (std::filesystem::path(ydesk::LogPath()).parent_path()/L"sync-settings.ini").wstring();
    DispatcherQueueOptions options{sizeof(options),DQTYPE_THREAD_CURRENT,DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options,reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    winrt::Windows::UI::Composition::Compositor compositor;
    ydesk::Gpu gpu(compositor);
    ydesk::WallpaperSource wallpaper(gpu);
    wallpaper.Start();
    { ydesk::Launchpad app(gpu,wallpaper,GetModuleHandleW(nullptr));
      ydesk::DesktopSyncTest::Run(app);
      wallpaper.Stop(); }
}

void ydesk::DesktopSyncTest::Run(Launchpad& app) {
    auto pump = [&](DWORD ms) {
        auto deadline = GetTickCount64()+ms;
        do {
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            if (app.Animating()) app.Tick();
            if (FrameClock::Active()) FrameClock::Step();
            Sleep(8);
        } while (GetTickCount64()<deadline);
    };
    auto until = GetTickCount64()+20000;
    while (!app.m_catalogReady && GetTickCount64()<until) pump(25);
    assert(app.m_catalogReady);
    app.m_desktopWatch.reset();
    pump(100);
    auto root = std::filesystem::path(LogPath()).parent_path()/L"fixture-desktop";
    std::filesystem::create_directories(root/L"Public");
    std::vector<std::wstring> roots{root.wstring(), (root/L"Public").wstring()};
    auto read = [roots, hwnd=app.Hwnd()] {
        auto* list = new std::vector<CatalogItem>(LoadDesktopItems(roots,false));
        SortByName(*list);
        if (!PostMessageW(hwnd,Launchpad::kDesktopMessage,0,reinterpret_cast<LPARAM>(list))) delete list;
    };
    app.m_desktopWatch=std::make_unique<DesktopWatch>(roots,read);
    pump(500);
    app.Show(); pump(300);
    auto has = [&](std::wstring const& name) {
        return std::any_of(app.m_cells[1].begin(),app.m_cells[1].end(),[&](auto const& cell){ return cell.present && cell.item.name==name; });
    };
    auto wait = [&](auto condition) {
        auto deadline=GetTickCount64()+8000;
        while (!condition() && GetTickCount64()<deadline) pump(30);
        assert(condition());
    };
    auto write = [&](std::filesystem::path path) { std::ofstream f(path); f<<"[InternetShortcut]\nURL=https://example.com/\n"; };
    write(root/L"Added.url"); wait([&]{return has(L"Added");});
    auto* stable=&app.m_cells[1].back();
    winrt::com_ptr<IShellLinkW> link;
    winrt::check_hresult(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(link.put())));
    wchar_t system[MAX_PATH]{}; GetSystemDirectoryW(system,MAX_PATH);
    link->SetPath((std::filesystem::path(system)/L"notepad.exe").c_str());
    winrt::check_hresult(link.as<IPersistFile>()->Save((root/L"Native shortcut.lnk").c_str(),TRUE));
    wait([&]{return has(L"Native shortcut");});
    for(int i=0;i<70;++i) write(root/(L"Bulk"+std::to_wstring(i)+L".url"));
    write(root/L"Public"/L"Shared.url");
    wait([&]{return has(L"Bulk69")&&has(L"Shared");});
    assert(stable->item.name==L"Added" && stable->present);
    app.FlipTo(1); app.m_page.Snap(); assert(app.CurrentPage()==1);
    write(root/L"Later.url"); wait([&]{return has(L"Later");});
    assert(app.CurrentPage()==1);
    app.SetEditing(true);
    write(root/L"Deferred.url"); pump(900);
    assert(!has(L"Deferred"));
    app.SetEditing(false); wait([&]{return has(L"Deferred");});
    std::filesystem::rename(root/L"Added.url",root/L"Renamed.url");
    wait([&]{return has(L"Renamed")&&!has(L"Added");});
    std::filesystem::remove(root/L"Renamed.url");
    wait([&]{return !has(L"Renamed");});
    app.m_desktopWatch.reset();
    app.DismissForAppSwitch();
    puts("PASS: event-driven user/public desktop add, batch, rename, delete; stable icon pointers; page retention; deferred edit refresh");
}
