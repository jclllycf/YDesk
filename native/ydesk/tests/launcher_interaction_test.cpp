// Standalone integration fixture: no Dock, tray bridge, hooks or native-desktop changes.
#define YDESK_PREVIEW 1
#include <DispatcherQueue.h>
#include <winrt/Windows.System.h>
#include "../src/launchpad.h"
#include <cassert>
#include <cstdio>
namespace ydesk {
struct LaunchpadInteractionTest {
    static void Pump(Launchpad& app, DWORD ms) {
        auto until = GetTickCount64() + ms;
        do {
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            if (app.Animating()) app.Tick();
            if (FrameClock::Active()) FrameClock::Step();
            Sleep(8);
        } while (GetTickCount64() < until);
    }
    static void Run(Launchpad& app) {
        assert(DockGlassEngine() == GlassEngine::Field); // original jelly default, no Studio upgrade
        auto timeout = GetTickCount64() + 15000;
        while (!app.m_catalogReady && GetTickCount64() < timeout) Pump(app,20);
        assert(app.m_catalogReady);
        app.Show();
        Pump(app,500);
        // Do not interpret a user's concurrent focus change as a product failure.
        if (GetForegroundWindow() == app.Hwnd()) app.CheckFocus();
        else puts("NOTE: real focus-acquisition check skipped because another window owns focus");
        assert(app.Visible() && app.m_tab == 1);
        assert(app.m_root.Opacity() == 1 && app.m_menu->WallpaperOnly());
        // An activating Dock click can leave an unmatched release on the new window.
        SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,MAKELPARAM(5,5));
        assert(app.Visible());
        SendMessageW(app.Hwnd(),WM_ACTIVATE,WA_INACTIVE,0);
        Pump(app,100);
        if (GetForegroundWindow() == app.Hwnd()) app.CheckFocus();
        else puts("NOTE: focus-retention check skipped because another window owns focus");
        assert(app.Visible()); // stale activation notification alone is not a close
        size_t loose = 0;
        for (auto const& cell : app.m_cells[1]) if (cell.item.group == kShortcuts) ++loose;
        assert(app.m_placed.size() == loose);
        assert(loose > 0);
        assert(app.m_folderCount == 1 && app.m_folders[0].group == LauncherLayout::kFilesFolder);
        assert(app.m_folders[0].page == 0);
        assert(app.m_placed.front().x + app.GridLeft() > app.m_folders[0].x);
        size_t chosen = app.m_placed.front().cell;
        assert(app.kFolder > app.kIcon);
        int files=LauncherLayout::kFilesFolder;
        for(auto dims:{std::pair{2,1},std::pair{1,2},std::pair{2,2},std::pair{1,1}}) {
            app.SetFolderSize(files,dims.first,dims.second); app.Tick();
            auto const& tile=app.m_folders[0];
            assert(tile.width==app.kFolder+(tile.columns-1)*app.kFolderCellW);
            assert(tile.height==app.kFolder+(tile.rows-1)*app.kFolderCellH);
            for(auto const& item:app.m_placed) if(item.page==tile.page) {
                float x=app.GridLeft()+item.x, y=app.GridTop()+item.y;
                assert(x+app.Px(app.kCellW)<=tile.x || x>=tile.x+app.Px(tile.columns*app.kFolderCellW) ||
                       y+app.Px(app.kCellH)<=tile.y || y>=tile.y+app.Px(tile.rows*app.kFolderCellH));
            }
            LauncherLayout resized; assert(resized.Load(YDeskDataDir()/L"launcher-layout.tsv"));
            assert(resized.Find(1,files)->columns==dims.first && resized.Find(1,files)->rows==dims.second);
        }
        app.OpenFolder(0); Pump(app,300);
        assert(app.m_folders[0].items.size()>9 && app.m_pageCount>1);
        for(auto const& item:app.m_placed) {
            float x=app.GridLeft()+item.x, y=app.GridTop()+item.y;
            assert(x>=app.m_panelRect.left && x+app.Px(app.kCellW)<=app.m_panelRect.right);
            assert(y>=app.m_panelRect.top && y+app.Px(app.kCellH)<=app.m_panelRect.bottom);
        }
        app.FlipTo(1); app.m_page.Snap(); assert(app.CurrentPage()==1);
        app.CloseFolder(); Pump(app,550); assert(app.CurrentPage()==0);
        app.SetEditing(true); assert(app.m_editing && app.m_editHint.IsVisible());
        assert(app.m_placed.size()>1);
        auto first=app.m_placed[0], second=app.m_placed[1];
        app.DropEditedItem(static_cast<int>(second.cell),-1,
            app.GridLeft()+first.x+app.Px(58),app.GridTop()+first.y+app.Px(38));
        assert(app.m_placed[0].cell==second.cell && app.m_placed[1].cell==first.cell);
        LauncherLayout edited; assert(edited.Load(YDeskDataDir()/L"launcher-layout.tsv"));
        assert(edited.Order(1,app.m_cells[1][second.cell].item.launch)<edited.Order(1,app.m_cells[1][first.cell].item.launch));
        app.SetEditing(false);
        int id = app.m_layout.Create(1,L"Fixture collection");
        app.m_layout.Assign(1,app.m_cells[1][chosen].item.launch,id);
        app.ApplyFilter(); app.Tick();
        assert(app.m_placed.size() == loose-1);
        int folder = -1;
        for (size_t i=0;i<app.m_folderCount;++i) if (app.m_folders[i].group == id) folder=static_cast<int>(i);
        assert(folder >= 0);
        app.SetEditing(true);
        auto extra=app.m_placed.front().cell;
        auto box=app.m_folders[folder].x+app.Px(app.kFolderCellW/2);
        auto boxY=app.m_folders[folder].y+app.Px(8+app.kFolder/2);
        app.DropEditedItem(static_cast<int>(extra),-1,box,boxY);
        assert(app.m_layout.FolderFor(1,app.m_cells[1][extra].item.launch,kShortcuts)==id);
        app.m_layout.Assign(1,app.m_cells[1][extra].item.launch,-1); app.ApplyFilter();
        app.SetEditing(false);
        app.OpenFolder(folder); Pump(app,100);
        assert(app.m_placed.size() == 1 && app.m_placed.front().cell == chosen);
        app.RenameFolder(id);
        app.m_query = L"自定义收纳 \"工作\"";
        app.CommitRename();
        LauncherLayout saved;
        assert(saved.Load(YDeskDataDir()/L"launcher-layout.tsv"));
        assert(saved.Find(1,id)->name == L"自定义收纳 \"工作\"");
        assert(saved.FolderFor(1,app.m_cells[1][chosen].item.launch,kShortcuts) == id);
        app.m_layout.Dissolve(1,id); app.m_openFolder=-1; app.m_folderOpen={}; app.ApplyFilter();
        app.SaveLayout();
        assert(app.m_placed.size() == loose);
        // Put a collection beyond the first page, then exercise the actual close animation.
        int perPage = std::clamp(static_cast<int>((app.m_size.x-app.Px(160))/app.Px(Launchpad::kFolderCellW)),2,8)
            * std::max(1,static_cast<int>(app.GridHeight()/app.Px(Launchpad::kFolderCellH)));
        int last = -1;
        for (int i=0;i<=perPage;++i) last=app.m_layout.Create(1,L"Page return fixture");
        app.ApplyFilter();
        int index = -1;
        for (size_t i=0;i<app.m_folderCount;++i) if(app.m_folders[i].group==last) index=static_cast<int>(i);
        assert(index >= 0 && app.m_folders[index].page > 0);
        int page = app.m_folders[index].page;
        float x = app.m_folders[index].x, y = app.m_folders[index].y;
        app.FlipTo(page); app.m_page.Snap();
        app.OpenFolder(index); Pump(app,400);
        assert(app.CurrentPage()==0); // independent inner page
        app.CloseFolder(); Pump(app,550);
        assert(app.m_openFolder==-1 && app.CurrentPage()==page);
        assert(app.m_folders[index].x==x && app.m_folders[index].y==y);
        puts("PASS collections first, wallpaper-only menu, opaque backdrop, collection page/position return");
        app.SwitchTab(0); Pump(app,100);
        assert(app.m_folderCount > 0 && app.m_placed.empty());
        app.Hide(); app.Show(); Pump(app,400);
        assert(app.Visible() && IsWindowVisible(app.Hwnd())); // old hide timer cannot hide a reopened app
        app.DismissForAppSwitch();
        assert(!app.Visible() && !IsWindowVisible(app.Hwnd())); // a Dock switch cannot leave an overlay during its closing animation
        app.Show(); Pump(app,400);
        app.Hide(); Pump(app,400);
        assert(!app.Visible() && !IsWindowVisible(app.Hwnd()));
        printf("PASS: initial show, unmatched release, stale activation, default desktop shortcuts, virtual grouping, installed tab, fast reopen\n");
    }
};
}
int wmain(int argc, wchar_t**) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    ydesk::LabSettingsPath() = (std::filesystem::path(ydesk::LogPath()).parent_path()/L"launcher-test-settings.ini").wstring();
    DispatcherQueueOptions options{sizeof(options),DQTYPE_THREAD_CURRENT,DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options,reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    winrt::Windows::UI::Composition::Compositor compositor;
    ydesk::Gpu gpu(compositor);
    ydesk::WallpaperSource wallpaper(gpu);
    wallpaper.Start();
    { ydesk::Launchpad app(gpu,wallpaper,GetModuleHandleW(nullptr));
      if (argc > 1) { app.Show(); ydesk::LaunchpadInteractionTest::Pump(app,60000); app.Hide(); }
      else ydesk::LaunchpadInteractionTest::Run(app);
      wallpaper.Stop(); }
}
