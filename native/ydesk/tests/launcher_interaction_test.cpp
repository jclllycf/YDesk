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
    static bool ClosedFocusTimerIsIdle(Launchpad& app) {
        assert(!app.Visible() && !IsWindowVisible(app.Hwnd()));
        SendMessageW(app.Hwnd(), WM_ACTIVATE, WA_INACTIVE, 0);
        int wakeups = 0;
        auto until = GetTickCount64() + 250;
        do {
            MSG msg{};
            while (PeekMessageW(&msg, app.Hwnd(), WM_TIMER, WM_TIMER, PM_REMOVE)) {
                if (msg.wParam == app.kFocusTimer) ++wakeups;
                DispatchMessageW(&msg);
            }
            Sleep(8);
        } while (GetTickCount64() < until);
        printf("Closed Apps focus-timer wakeups in 250 ms: %d\n", wakeups);
        return wakeups == 0;
    }
    static bool IconRetriesOnNextOpening(Launchpad& app) {
        auto& cell = app.m_cells[0].emplace_back();
        auto fail = [&](unsigned revision) {
            auto result = std::make_unique<Launchpad::IconResult>();
            result->revision = revision;
            app.OnIcon(&cell, std::move(result));
        };
        cell.iconRequested = true;
        fail(cell.iconRevision + 1);
        if (!cell.iconRequested) return false;
        fail(cell.iconRevision);
        if (cell.iconRequested) return false;
        app.RequestIcon(&cell);
        if (cell.iconRequested) return false;
        ++app.m_opening;
        app.RequestIcon(&cell);
        if (!cell.iconRequested) return false;
        app.ResetIcon(cell);
        app.RequestIcon(&cell);
        if (!cell.iconRequested) return false;
        puts("PASS Apps retries a failed icon on the next opening and discards stale failures");
        return true;
    }
    static bool IconSurfacesFollowPlate(Launchpad& app) {
        auto& cell = app.m_cells[0].emplace_back();
        app.EnsureCellVisual(cell);
        auto deliver = [&](bool framed) {
            auto result = std::make_unique<Launchpad::IconResult>();
            result->revision = cell.iconRevision;
            result->frame = framed;
            BITMAPINFO info{};
            info.bmiHeader = {sizeof(BITMAPINFOHEADER), 32, -32, 1, 32, BI_RGB};
            void* pixels = nullptr;
            result->bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
            if (!result->bitmap || !pixels) return false;
            std::fill_n(static_cast<uint32_t*>(pixels), 32 * 32, 0xFF4477AA);
            app.OnIcon(&cell, std::move(result));
            auto expected = framed ? cell.framedIcon : cell.rawIcon;
            auto shadow = cell.icon.Shadow().try_as<wuc::DropShadow>();
            return expected && (framed ? !cell.rawIcon : !cell.framedIcon) && cell.miniIcon &&
                cell.icon.Brush() == expected && shadow && shadow.Mask() == expected && cell.plated == framed;
        };
        if (!deliver(true)) return false;
        app.ResetIcon(cell);
        if (cell.rawIcon || cell.framedIcon || cell.miniIcon || cell.icon.Brush()) return false;
        if (!deliver(false)) return false;
        app.ResetIcon(cell);
        if (!deliver(true)) return false;
        puts("PASS Apps allocates only the selected full icon surface, keeps the miniature, and switches both ways");
        return true;
    }
    static void Run(Launchpad& app) {
        assert(ClosedFocusTimerIsIdle(app));
        assert(DockGlassEngine() == GlassEngine::Field); // original jelly default, no Studio upgrade
        auto timeout = GetTickCount64() + 15000;
        while (!app.m_catalogReady && GetTickCount64() < timeout) Pump(app,20);
        assert(app.m_catalogReady);
        std::vector<bool> visibility;
        app.onVisibility = [&](bool open) { visibility.push_back(open); };
        app.Show();
        Pump(app,500);
        assert(visibility == std::vector<bool>{true});
        assert(!app.m_sortButton.IsVisible() && !app.m_editButton.IsVisible() && !app.m_editLabel.IsVisible());
        // Do not interpret a user's concurrent focus change as a product failure.
        if (GetForegroundWindow() == app.Hwnd()) app.CheckFocus();
        else puts("NOTE: real focus-acquisition check skipped because another window owns focus");
        assert(app.Visible() && app.m_tab == 1);
        MONITORINFO monitor{sizeof(monitor)};
        RECT bounds{};
        assert(GetWindowRect(app.Hwnd(), &bounds));
        assert(GetMonitorInfoW(MonitorFromWindow(app.Hwnd(), MONITOR_DEFAULTTONEAREST), &monitor));
        assert(EqualRect(&bounds, &monitor.rcMonitor));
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
            assert(std::fabs(tile.height-(app.kFolder+(tile.rows-1)*app.PitchY()/app.m_scale))<0.01f);
            for(auto const& item:app.m_placed) if(item.page==tile.page) {
                float x=app.GridLeft()+item.x, y=app.GridTop()+item.y;
                assert(x+app.Px(app.kCellW)<=tile.x || x>=tile.x+app.Px(tile.columns*app.kFolderCellW) ||
                       y+app.Px(app.kCellH)<=tile.y+app.Px(4) || y>=tile.y+tile.rows*app.PitchY());
            }
            LauncherLayout resized; assert(resized.Load(YDeskDataDir()/L"launcher-layout.tsv"));
            assert(resized.Find(1,files)->columns==dims.first && resized.Find(1,files)->rows==dims.second);
        }
        app.OpenFolder(0); Pump(app,300);
        // The panel grows with what is in it, so a page more only when it is full.
        auto onePage = [&] { int n = 0; for (auto const& item : app.m_placed) n += item.page == 0; return n; }();
        assert(app.m_folders[0].items.size()>9 && onePage > 9);
        assert(app.m_pageCount == (static_cast<int>(app.m_folders[0].items.size()) + onePage - 1) / onePage);
        for(auto const& item:app.m_placed) {
            float x=app.GridLeft()+item.x, y=app.GridTop()+item.y;
            assert(x>=app.m_panelRect.left && x+app.Px(app.kCellW)<=app.m_panelRect.right);
            assert(y>=app.m_panelRect.top && y+app.Px(app.kCellH)<=app.m_panelRect.bottom);
        }
        app.FlipTo(1); app.m_page.Snap(); assert(app.CurrentPage()==std::min(1, app.m_pageCount-1));
        app.CloseFolder(); Pump(app,550); assert(app.CurrentPage()==0);
        auto mousePoint = [](float x, float y) { return MAKELPARAM(std::lround(x), std::lround(y)); };
        auto click = [&](LPARAM xy) {
            SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,xy);
            SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,xy);
        };
        auto edit = app.ToolbarBounds().edit;
        auto editPoint = mousePoint((edit.left+edit.right)/2, (edit.top+edit.bottom)/2);
        assert(!app.InEditButton(GET_X_LPARAM(editPoint), GET_Y_LPARAM(editPoint)));
        auto const& entry = app.m_placed.front();
        auto held = mousePoint(app.GridLeft() + entry.x + app.Px(app.kCellW / 2),
                               app.GridTop() + entry.y + app.Px(12 + app.kIcon / 2));
        SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,held);
        SendMessageW(app.Hwnd(),WM_TIMER,app.kHoldTimer,0);
        SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,held);
        assert(app.m_editing && !app.m_editHint.IsVisible() && app.m_sortButton.IsVisible());
        app.SwitchTab(0);
        click(mousePoint(app.Px(8), app.Px(8)));
        assert(app.Visible() && app.m_editing);
        for (auto const key : {VK_ESCAPE, VK_RETURN, VK_RETURN}) {
            auto sort = app.ToolbarBounds().sort;
            click(mousePoint((sort.left + sort.right)/2, (sort.top + sort.bottom)/2));
            auto menu = app.m_menu->Hwnd();
            assert(app.m_menu->Visible() && GetWindow(menu, GW_OWNER) == app.Hwnd());
            bool wasForeground = GetForegroundWindow() == menu;
            if (key == VK_RETURN) SendMessageW(menu, WM_KEYDOWN, VK_DOWN, 0);
            SendMessageW(menu, WM_KEYDOWN, key, 0);
            if (wasForeground) {
                assert(GetForegroundWindow() == app.Hwnd());
                app.CheckFocus();
            }
            assert(!app.m_menu->Visible() && app.Visible() && app.m_editing);
            Pump(app, 180);
        }
        puts("PASS editing blank area, repeated sort menu commands, cancel and foreground return");
        app.SwitchTab(1);
        edit = app.ToolbarBounds().edit;
        editPoint = mousePoint((edit.left+edit.right)/2, (edit.top+edit.bottom)/2);
        click(editPoint);
        assert(!app.m_editing && !app.m_editButton.IsVisible());
        assert(app.m_placed.size()>1);
        auto first=app.m_placed[0], second=app.m_placed[1];
        auto at = [&](auto const& item) {
            return mousePoint(app.GridLeft()+item.x+app.Px(app.kCellW/2),
                              app.GridTop()+item.y+app.Px(12+app.kIcon/2));
        };
        SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,at(first));
        SendMessageW(app.Hwnd(),WM_TIMER,app.kHoldTimer,0);
        assert(app.m_editing && app.m_editDrag.cell == static_cast<int>(first.cell));
        SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,at(second));
        SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,at(second));
        assert(app.m_placed[0].cell==second.cell && app.m_placed[1].cell==first.cell);
        auto movedFirst = app.m_placed[0], movedSecond = app.m_placed[1];
        SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,at(movedSecond));
        SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,at(movedFirst));
        SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,at(movedFirst));
        assert(app.m_placed[0].cell==first.cell && app.m_placed[1].cell==second.cell);
        LauncherLayout edited; assert(edited.Load(YDeskDataDir()/L"launcher-layout.tsv"));
        assert(edited.Order(1,app.m_cells[1][first.cell].item.launch)<edited.Order(1,app.m_cells[1][second.cell].item.launch));
        auto mergeFrom = app.m_placed[0], mergeTo = app.m_placed[1];
        SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,at(mergeFrom));
        SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,at(mergeTo));
        assert(app.m_editDrag.mergeCell == static_cast<int>(mergeTo.cell));
        Pump(app,610);
        SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,at(mergeTo));
        assert(app.m_renameFolder >= 100);
        assert(edited.Load(YDeskDataDir()/L"launcher-layout.tsv"));
        assert(edited.FolderFor(1,app.m_cells[1][mergeFrom.cell].item.launch,kShortcuts)==app.m_renameFolder);
        assert(edited.FolderFor(1,app.m_cells[1][mergeTo.cell].item.launch,kShortcuts)==app.m_renameFolder);
        app.m_layout.Dissolve(1, app.m_renameFolder);
        app.m_renameFolder = -1;
        app.ApplyFilter();
        assert(app.m_placed.size() > 3);
        auto select = [&](auto const& item) {
            SendMessageW(app.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON | MK_SHIFT, at(item));
            SendMessageW(app.Hwnd(), WM_LBUTTONUP, MK_SHIFT, at(item));
        };
        auto multiFirst = app.m_placed[0], multiSecond = app.m_placed[2], multiTarget = app.m_placed[3];
        select(multiFirst);
        select(multiSecond);
        assert(app.m_selectedCells.size() == 2);
        select(multiFirst);
        assert(app.m_selectedCells.size() == 1);
        select(multiFirst);
        SendMessageW(app.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, at(multiFirst));
        SendMessageW(app.Hwnd(), WM_MOUSEMOVE, MK_LBUTTON, at(multiTarget));
        SendMessageW(app.Hwnd(), WM_LBUTTONUP, 0, at(multiTarget));
        auto moveOrder = app.GroupOrder(-1);
        auto destination = std::find(moveOrder.begin(), moveOrder.end(), multiTarget.cell);
        assert(destination != moveOrder.end() && moveOrder.end() - destination >= 3);
        assert(destination[1] == multiFirst.cell && destination[2] == multiSecond.cell);
        auto folderOrder = app.m_layout.folders;
        auto& candidates = app.m_cells[1];
        for (auto& candidate : candidates) candidate.item.addedAt = 0;
        candidates[multiFirst.cell].item.addedAt = 20;
        candidates[multiSecond.cell].item.addedAt = 10;
        app.SortApps(Launchpad::AppSort::Newest);
        auto ordered = app.GroupOrder(-1);
        assert(ordered[0] == multiFirst.cell && ordered[1] == multiSecond.cell);
        app.SortApps(Launchpad::AppSort::Oldest);
        ordered = app.GroupOrder(-1);
        assert(ordered[0] == multiSecond.cell && ordered[1] == multiFirst.cell);
        app.SortApps(Launchpad::AppSort::NameAscending);
        ordered = app.GroupOrder(-1);
        assert(edited.Load(YDeskDataDir()/L"launcher-layout.tsv"));
        assert(edited.Order(1, candidates[ordered.front()].item.launch) == 0);
        assert(edited.folders.size() == folderOrder.size());
        for (size_t i = 0; i < folderOrder.size(); ++i)
            assert(edited.folders[i].id == folderOrder[i].id && edited.folders[i].tab == folderOrder[i].tab &&
                   edited.folders[i].columns == folderOrder[i].columns && edited.folders[i].rows == folderOrder[i].rows);
        auto iconDeadline = GetTickCount64() + 2500;
        auto frameable = [&] {
            return std::find_if(candidates.begin(), candidates.end(), [&](auto const& cell) {
                return cell.icon && cell.framedIcon && app.IsCurrentPageCell(&cell);
            });
        };
        while (frameable() == candidates.end() && GetTickCount64() < iconDeadline) Pump(app, 25);
        auto icon = frameable();
        assert(icon != candidates.end());
        assert(!icon->rawIcon);
        app.SetIconPlates(false);
        iconDeadline = GetTickCount64() + 2500;
        while (!icon->rawIcon && GetTickCount64() < iconDeadline) Pump(app, 25);
        assert(icon->rawIcon && !icon->framedIcon && icon->icon.Brush() == icon->rawIcon);
        app.SetIconPlates(true);
        iconDeadline = GetTickCount64() + 2500;
        while (!icon->framedIcon && GetTickCount64() < iconDeadline) Pump(app, 25);
        assert(!icon->rawIcon && icon->framedIcon && icon->icon.Brush() == icon->framedIcon);
        puts("PASS Shift selection and group drag, date sorting, manual folders, and Dock icon frames");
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
        app.DropEditedItem(static_cast<int>(extra),box,boxY);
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
        int perPage = app.FolderColumns()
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
        puts("PASS full monitor, hold to edit, Done, drag both ways, merge into saved collection, and folder page return");
        app.SwitchTab(0); Pump(app,100);
        assert(app.m_folderCount > 0 && app.m_placed.empty());
        app.Hide(); app.Show(); Pump(app,400);
        assert(app.Visible() && IsWindowVisible(app.Hwnd())); // old hide timer cannot hide a reopened app
        app.DismissForAppSwitch();
        assert(!app.Visible() && !IsWindowVisible(app.Hwnd())); // a Dock switch cannot leave an overlay during its closing animation
        app.Show(); Pump(app,400);
        assert(visibility.back());
        app.Hide();
        assert(visibility.back() && IsWindowVisible(app.Hwnd()));
        Pump(app,400);
        assert(!visibility.back());
        assert(!app.Visible() && !IsWindowVisible(app.Hwnd()));
        // ---- the keys, the search, the gap while dragging, a flick
        for (auto& f : app.m_layout.folders) if (f.name == L"Page return fixture") f.enabled = false;
        app.Show(); Pump(app,500);
        if (POINT real{}; GetCursorPos(&real) && ScreenToClient(app.Hwnd(),&real)) app.m_pointer = real; // the resting mouse has not moved
        auto key = [&](WPARAM k) { SendMessageW(app.Hwnd(),WM_KEYDOWN,k,0); };
        key(VK_DOWN); assert(app.m_cursor.on);
        auto firstAt = app.m_cursor;
        key(VK_RIGHT); assert(app.m_cursor.on && (app.m_cursor.folder != firstAt.folder || app.m_cursor.index != firstAt.index));
        key(VK_LEFT); assert(app.m_cursor.folder == firstAt.folder && app.m_cursor.index == firstAt.index);
        assert(firstAt.folder); // collections come first
        app.OpenCursor(); Pump(app,300);
        assert(app.m_openFolder >= 0 && app.m_cursor.on && !app.m_cursor.folder && app.m_cursor.index == 0);
        key(VK_ESCAPE); Pump(app,600);
        assert(app.Visible() && app.m_openFolder < 0 && app.m_cursor.on && app.m_cursor.folder);
        for (int i = 0; i < 12; ++i) key(VK_RIGHT); // past the edge: the next page, when there is one
        assert(app.m_pageCount == 1 || app.CurrentPage() > 0);
        key(VK_HOME); assert(app.CurrentPage() == 0);
        auto name = app.CellOf(app.m_placed.back()).item.name;
        for (wchar_t ch : name) SendMessageW(app.Hwnd(),WM_CHAR,ch,0);
        assert(!app.m_placed.empty() && app.CellOf(app.m_placed[0]).item.name == name && app.m_cursor.on && app.m_cursor.index == 0);
        key(VK_ESCAPE); assert(app.m_query.empty() && app.Visible());
        app.m_page.Snap();
        assert(AppMatch(L"微信",L"wx")==2 && AppMatch(L"腾讯会议",L"hy")==5 && AppMatch(L"Visual Studio Code",L"vsc")==3);
        assert(AppMatch(L"ComfyUI",L"com")==0 && AppMatch(L"Codex Web GPT",L"gpt")==1 && AppMatch(L"BitComet",L"ome")==4 && AppMatch(L"Brave",L"zz")==-1);
        app.SetEditing(true); Pump(app,60);
        auto a = app.m_placed[0], b = app.m_placed[2];
        auto beside = mousePoint(app.GridLeft()+b.x+app.Px(app.kCellW-14), app.GridTop()+b.y+app.Px(app.kIconTop+app.kIcon/2));
        SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,at(a));
        SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,beside);
        Pump(app,300);
        assert(app.m_reflow.active && app.m_placed[2].cell == a.cell);
        SendMessageW(app.Hwnd(),WM_CANCELMODE,0,0); // let go of by the system: nothing changed
        assert(!app.m_reflow.active && app.m_placed[0].cell == a.cell);
        SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,at(a));
        SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,beside);
        Pump(app,300);
        printf("before drop: gap %d, dragging %d, capture %d, foreground %d\n", app.m_reflow.active, app.m_editDrag.active, GetCapture()==app.Hwnd(), GetForegroundWindow()==app.Hwnd()); fflush(stdout);
        SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,beside);
        assert(!app.m_reflow.active && app.m_placed[2].cell == a.cell && app.m_placed[1].cell == b.cell);
        // After a gap has opened: resting on another app's middle still makes a collection of those two.
        auto c = app.m_placed[0], d = app.m_placed[3];
        SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,at(c));
        SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,beside);
        Pump(app,300);
        assert(app.m_reflow.active);
        SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,at(d));
        Pump(app,650);
        SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,at(d));
        int made = app.m_renameFolder;
        assert(made >= 100 && app.m_layout.FolderFor(1,app.m_cells[1][c.cell].item.launch,kShortcuts) == made &&
               app.m_layout.FolderFor(1,app.m_cells[1][d.cell].item.launch,kShortcuts) == made);
        app.m_renameFolder = -1; app.m_layout.Dissolve(1,made); app.ApplyFilter(); app.m_page = {};
        // Let go beside another app before its own gap opened: that place counts.
        auto e = app.m_placed[0], g = app.m_placed[4];
        SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,at(e));
        SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,beside);
        Pump(app,300);
        auto later = mousePoint(app.GridLeft()+g.x+app.Px(app.kCellW-14), app.GridTop()+g.y+app.Px(app.kIconTop+app.kIcon/2));
        SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,later);
        SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,later);
        assert(app.m_placed[4].cell == e.cell && app.m_placed[3].cell == g.cell);
        app.Paste(); assert(app.m_query.empty() && app.FolderMode()); // nothing is typed while editing
        app.SetEditing(false);
        if (app.m_pageCount > 1) {
            float fy = app.GridTop() - app.Px(16);
            SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,mousePoint(app.m_size.x*0.6f,fy));
            for (int i = 1; i <= 4; ++i) { Pump(app,12); SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,mousePoint(app.m_size.x*0.6f-i*app.Px(16),fy)); }
            SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,mousePoint(app.m_size.x*0.6f-4*app.Px(16),fy));
            assert(app.CurrentPage() == 1);
        }
        assert(Contrast(1.0f, SrgbToLinear(AppsCurve(AppsTone{}, 1.0f))) >= 4.4f); // white words over a white wallpaper
        assert(app.m_backdrop->Drawn());
        // ---- collections move as apps do; one drag goes in and out of them
        {
            int box1 = app.m_layout.Create(1,L"Box one"), box2 = app.m_layout.Create(1,L"Box two");
            app.ApplyFilter(); app.SetEditing(true); Pump(app,60);
            auto folderAt = [&](int id) { for (size_t i=0;i<app.m_folderCount;++i) if (app.m_folders[i].group==id) return static_cast<int>(i); return -1; };
            auto tile = [&](int id, float dx = 0) { auto const& f=app.m_folders[folderAt(id)];
                return mousePoint(f.x+app.Px(app.kFolderCellW/2+dx), f.y+app.Px(app.kFolderTop+app.kFolder/2)); };
            auto down = [&](LPARAM p) { SendMessageW(app.Hwnd(),WM_LBUTTONDOWN,MK_LBUTTON,p); };
            auto move = [&](LPARAM p) { SendMessageW(app.Hwnd(),WM_MOUSEMOVE,MK_LBUTTON,p); };
            auto up = [&](LPARAM p) { SendMessageW(app.Hwnd(),WM_LBUTTONUP,0,p); };
            auto index = [&](Launchpad::Entry e) { return static_cast<int>(std::find(app.m_sequence.begin(),app.m_sequence.end(),e)-app.m_sequence.begin()); };
            // a collection past another one
            int before1 = index({true,box1}), before2 = index({true,box2}); assert(before1 < before2);
            auto past = tile(box2,30);
            down(tile(box1)); move(past); Pump(app,260); assert(app.m_reflow.active && app.m_folders[folderAt(box1)].visual.Opacity() == 0); up(past); Pump(app,400);
            assert(index({true,box1}) > index({true,box2}) && app.m_folders[folderAt(box1)].visual.Opacity() == 1);
            // a collection among the apps, kept in the file
            auto neighbour = app.m_placed[2];
            auto right = mousePoint(app.GridLeft()+neighbour.x+app.Px(app.kCellW/2+30), app.GridTop()+neighbour.y+app.Px(60));
            down(tile(box1)); move(right); up(right); Pump(app,400); // let go at once
            assert(index({true,box1}) == index({false,static_cast<int>(neighbour.cell)})+1 && app.m_layout.Find(1,box1)->place > 0);
            LauncherLayout kept; assert(kept.Load(YDeskDataDir()/L"launcher-layout.tsv") && kept.Find(1,box1)->place == app.m_layout.Find(1,box1)->place);
            auto shown = app.m_sequence; app.ApplyFilter(); assert(shown == app.m_sequence);
            // pressing without moving still opens it
            down(tile(box2)); up(tile(box2)); Pump(app,400); assert(app.m_openFolder == folderAt(box2)); app.CloseFolder(); Pump(app,600);
            // an app rests on a collection: it opens, and the app is put down inside
            auto one = app.m_placed[0]; auto two = app.m_placed[1];
            auto put = [&](Launchpad::Placed what) { down(at(what)); move(tile(box2)); printf("spring %d hover %d active %d cell %d folder %d page %d/%d fp %d\n",app.m_springFolder,app.m_folderHover,app.m_editDrag.active,app.m_editDrag.cell,app.m_openFolder,app.CurrentPage(),app.m_pageCount,app.m_folders[folderAt(box2)].page); fflush(stdout); Pump(app,1250); printf("after: open %d want %d drag %d sel %d fg %d\n",app.m_openFolder,folderAt(box2),app.m_editDrag.active,(int)app.m_selectedCells.size(),GetForegroundWindow()==app.Hwnd()); fflush(stdout);
                assert(app.m_openFolder == folderAt(box2) && app.m_editDrag.active && app.m_selectedCells.contains(what.cell));
                auto inside = mousePoint((app.m_panelRect.left+app.m_panelRect.right)/2,(app.m_panelRect.top+app.m_panelRect.bottom)/2);
                move(inside); up(inside); Pump(app,300);
                assert(app.m_layout.FolderFor(1,app.m_cells[1][what.cell].item.launch,kShortcuts)==box2 && app.m_openFolder>=0); };
            put(one); app.CloseFolder(); Pump(app,600);
            for (auto const& p : app.m_placed) if (p.cell == two.cell) two = p;
            put(two);
            assert(app.m_placed.size() == 2);
            // and out again in one movement: the collection closes by itself, the app is put down beside another
            auto mine = app.m_placed[0];
            down(at(mine)); auto out = mousePoint(app.Px(120),app.m_size.y-app.Px(60)); move(out); Pump(app,1000);
            assert(app.m_openFolder < 0 && app.m_editDrag.active && app.m_selectedCells.contains(mine.cell));
            auto n = app.m_placed[1]; auto by = mousePoint(app.GridLeft()+n.x+app.Px(app.kCellW/2+40), app.GridTop()+n.y+app.Px(60));
            move(by); Pump(app,260); assert(app.m_reflow.active); up(by); Pump(app,300);
            assert(app.m_layout.FolderFor(1,app.m_cells[1][mine.cell].item.launch,kShortcuts)==-1);
            assert(index({false,static_cast<int>(mine.cell)}) == index({false,static_cast<int>(n.cell)})+1);
            // let go while it is still closing: it lies outside, not back inside
            app.OpenFolder(folderAt(box2)); Pump(app,500); auto last = app.m_placed[0];
            down(at(last)); move(out); Pump(app,330); up(out); Pump(app,700);
            assert(app.m_openFolder < 0 && app.m_layout.FolderFor(1,app.m_cells[1][last.cell].item.launch,kShortcuts)==-1);
            // given up half way: nothing changed
            auto same = app.m_sequence; down(tile(box1)); move(at(app.m_placed[4])); Pump(app,260); SendMessageW(app.Hwnd(),WM_CANCELMODE,0,0);
            assert(same == app.m_sequence && !app.m_reflow.active); Pump(app,60);
            // the minus takes an app off; it is offered again and comes back; an app without a shortcut can be put there
            auto victim = app.m_placed[0]; auto name = app.CellOf(victim).item.name; auto launch = app.CellOf(victim).item.launch; size_t total = app.m_placed.size();
            auto minus = mousePoint(app.GridLeft()+victim.x+app.Px((app.kCellW-app.kIcon*app.kArt)/2+3), app.GridTop()+victim.y+app.Px(app.kIconTop+app.kIcon*(1-app.kArt)/2+3));
            Pump(app,60); assert(app.CellOf(victim).badge && app.CellOf(victim).badge.IsVisible());
            down(minus); up(minus); Pump(app,60);
            assert(app.m_placed.size()==total-1 && !app.m_cells[1][victim.cell].present && std::filesystem::exists(launch));
            auto add = app.ToolbarBounds().add; click(mousePoint((add.left+add.right)/2,(add.top+add.bottom)/2));
            assert(app.m_adding && !app.m_placed.empty() && !app.m_addButton.IsVisible());
            auto offered = [&](std::wstring const& what) { for (size_t i=0;i<app.m_placed.size();++i) if (app.CellOf(app.m_placed[i]).item.launch==what) return static_cast<int>(i); return -1; };
            for (wchar_t ch : name) SendMessageW(app.Hwnd(),WM_CHAR,ch,0);
            assert(offered(launch) >= 0); key(VK_ESCAPE); assert(app.m_adding && app.m_query.empty());
            app.AddOffer(offered(launch)); assert(app.m_cells[1][victim.cell].present && offered(launch) < 0);
            int plain = -1; for (size_t i=0;i<app.m_placed.size();++i) if (app.m_placed[i].tab==0 && app.m_placed[i].page==0) { plain=static_cast<int>(i); break; }
            assert(plain >= 0); auto extra2 = app.CellOf(app.m_placed[plain]).item.launch; click(at(app.m_placed[plain])); assert(app.m_adding);
            key(VK_ESCAPE); assert(!app.m_adding && app.m_editing && app.FolderMode());
            auto here = [&] { for (auto const& cell : app.m_cells[1]) if (cell.present && cell.item.launch==extra2) return true; return false; };
            assert(here());
            auto again = LoadDesktopItems(); AppSync::Get().Merge(again, app.KnownApps()); // the next scan agrees
            assert(std::any_of(again.begin(),again.end(),[&](auto const& i){return i.launch==extra2;}) && std::any_of(again.begin(),again.end(),[&](auto const& i){return i.launch==launch;}));
            for (size_t i=0;i<app.m_cells[1].size();++i) if (app.m_cells[1][i].item.launch==extra2) app.RemoveFromDesktop(i);
            assert(!here()); again = LoadDesktopItems(); AppSync::Get().Merge(again, app.KnownApps());
            assert(std::none_of(again.begin(),again.end(),[&](auto const& i){return i.launch==extra2;}));
            // resting on another app makes a collection of the two, open, in one movement
            app.ApplyFilter(); Pump(app,60);
            auto f0 = app.m_placed[0], f1 = app.m_placed[1]; int before = index({false,static_cast<int>(f1.cell)});
            down(at(f0)); move(at(f1)); Pump(app,1300);
            assert(app.m_autoFolder >= 100 && app.m_openFolder >= 0 && app.m_editDrag.active && app.m_dragPreview.Scale().x < 0.8f);
            int made2 = app.m_autoFolder; auto middle = mousePoint((app.m_panelRect.left+app.m_panelRect.right)/2,(app.m_panelRect.top+app.m_panelRect.bottom)/2);
            move(middle); up(middle); Pump(app,200);
            assert(app.m_autoFolder < 0 && app.GroupOrder(made2).size() == 2 && app.m_openFolder >= 0);
            app.CloseFolder(); Pump(app,600); assert(std::abs(index({true,made2})-before) <= 1);
            // taken out again before letting go: no collection of one is left
            app.m_layout.Dissolve(1,made2); app.ApplyFilter(); f0 = app.m_placed[0]; f1 = app.m_placed[1];
            down(at(f0)); move(at(f1)); Pump(app,1300); int made3 = app.m_autoFolder; assert(made3 >= 100);
            move(out); Pump(app,1000); assert(app.m_openFolder < 0); up(out); Pump(app,300);
            assert(app.m_autoFolder < 0 && !app.m_layout.Find(1,made3) && app.m_layout.FolderFor(1,app.m_cells[1][f1.cell].item.launch,kShortcuts) == -1 && index({false,static_cast<int>(f1.cell)}) < static_cast<int>(app.m_sequence.size()));
            // given up by the system: the same
            f0 = app.m_placed[0]; f1 = app.m_placed[1];
            down(at(f0)); move(at(f1)); Pump(app,1300); int made4 = app.m_autoFolder; SendMessageW(app.Hwnd(),WM_CANCELMODE,0,0); Pump(app,100);
            assert(made4 >= 100 && !app.m_layout.Find(1,made4) && app.m_openFolder < 0);
            // a file the scans do not find
            wchar_t sys[MAX_PATH]{}; GetSystemDirectoryW(sys,MAX_PATH); std::wstring picked = std::wstring(sys)+L"\\where.exe";
            app.SetAdding(true); app.AddFiles({picked}); assert(!app.m_adding);
            auto has = [&](std::vector<CatalogItem> const& v) { return std::any_of(v.begin(),v.end(),[&](auto const& i){return i.launch==picked && i.name==L"where" && i.group==kShortcuts;}); };
            auto list = LoadDesktopItems(); AppSync::Get().Merge(list, app.KnownApps()); assert(has(list));
            { AppSync reread; list = LoadDesktopItems(); reread.Merge(list, app.KnownApps()); assert(has(list)); }
            for (size_t i=0;i<app.m_cells[1].size();++i) if (app.m_cells[1][i].item.launch==picked) app.RemoveFromDesktop(i);
            list = LoadDesktopItems(); AppSync::Get().Merge(list, app.KnownApps()); assert(!has(list) && std::filesystem::exists(picked));
            app.ApplyFilter(); for (auto const& p : app.m_placed) if (p.cell == victim.cell) victim = p;
            // a list read before an edit does not undo it
            auto early = AppSync::Get().Generation(); auto old = std::make_unique<std::vector<CatalogItem>>(LoadDesktopItems());
            app.RemoveFromDesktop(victim.cell); app.SetEditing(false);
            app.m_pendingGeneration = early; app.m_pendingDesktop = std::move(old); app.ReconcileDesktop();
            assert(!app.m_cells[1][victim.cell].present && app.m_rescanWanted);
            Pump(app,6000); assert(!app.m_cells[1][victim.cell].present && !app.m_rescanWanted); // nor does the next scan
            AppSync::Get().Show(launch); app.Rescan(); Pump(app,6000); assert(app.m_cells[1][victim.cell].present);
            // a placed collection moves by its menu as well
            app.SetEditing(true); Pump(app,60);
            auto where = index({true,box1}); auto swapped = app.m_sequence; std::swap(swapped[where],swapped[where+1]); app.StoreSequence(swapped); app.ApplyFilter();
            assert(index({true,box1}) == where+1);
            // a name still being typed: a drag first keeps it
            app.RenameFolder(box1); app.m_query = L"Named"; auto p0 = app.m_placed[0];
            down(at(p0)); assert(app.m_renameFolder < 0 && app.m_layout.Find(1,box1)->name == L"Named"); up(at(p0)); Pump(app,60);
            // the open collection stays itself when another appears or goes before it
            app.OpenFolder(folderAt(box2)); Pump(app,300); int third = app.m_layout.Create(1,L"Third"); std::rotate(app.m_layout.folders.begin(),app.m_layout.folders.end()-1,app.m_layout.folders.end());
            app.Replace(); assert(app.m_folders[app.m_openFolder].group == box2);
            app.m_layout.Dissolve(1,third); app.Replace(); assert(app.m_folders[app.m_openFolder].group == box2);
            app.CloseFolder(); Pump(app,600);
            app.SetEditing(false); app.m_layout.Dissolve(1,box1); app.m_layout.Dissolve(1,box2); app.ApplyFilter();
            puts("PASS collections dragged, spring open and close, one movement in and out, cancel");
        }
        // ---- tabs, collection materials, plates, the layout of a new PC
        app.SwitchTab(0); Pump(app,40);
        { int frames=0; auto from=GetTickCount64(); while(!app.m_tabSlide.Settled() && GetTickCount64()-from<300 && frames<6){ app.Tick(); ++frames; } double took=double(GetTickCount64()-from)/std::max(1,frames); printf("tab change: %.1f ms a frame on this thread\n",took); fflush(stdout); assert(took<25); }
        assert(app.m_pillRight.value - app.m_pillLeft.value > 1.05f); // stretched on its way
        Pump(app,1400);
        assert(app.m_tabSlide.Settled() && app.m_pillLeft.Settled() && app.m_pillLeft.target == 1 && app.TabFade() == 1);
        size_t inBoxes = 0, apps = 0;
        for (size_t i = 0; i < app.m_folderCount; ++i) inBoxes += app.m_folders[i].items.size();
        for (auto const& cell : app.m_cells[0]) apps += cell.present;
        assert(app.m_placed.empty() && inBoxes == apps); // every installed app is in a collection by itself
        LauncherLayout fresh;
        assert(fresh.folders.size() == 11 && fresh.folders[0].name == L"Productivity" && fresh.folders[9].name == L"Other" && fresh.folders[10].name == L"Files");
        assert(fresh.FolderFor(1,L"x.docx",kDocuments) == LauncherLayout::kFilesFolder && fresh.FolderFor(1,L"d",kFolders) == LauncherLayout::kFilesFolder &&
               fresh.FolderFor(1,L"a.lnk",kShortcuts) == -1);
        int one = app.m_folders[0].group;
        app.SetCollectionMaterial(one,true,false);
        assert(app.m_folders[0].clear && !app.m_folders[1].clear);
        app.OpenFolder(0); Pump(app,400); assert(app.m_panelClear);
        app.CloseFolder(); Pump(app,600);
        app.SetCollectionMaterial(one,false,true);
        assert(!app.m_folders[0].clear && !app.m_folders[1].clear);
        app.SwitchTab(1); Pump(app,900);
        { RECT at{}; IconPixels p; p.width = p.height = 64; p.bgra.assign(4096, 0); auto set = [&](int x, int y) { p.bgra[y*64+x] = 0xFF3060A0; };
          for (int y=4;y<60;++y) for (int x=4;x<60;++x) set(x,y);
          assert(SquareTile(p,at) && at.left==4 && at.right==60);
          p.bgra.assign(4096, 0); for (int y=0;y<64;++y) for (int x=0;x<64;++x) if (std::hypot(x-31.5,y-31.5)<32) set(x,y);
          assert(!SquareTile(p,at)); // a circle
          p.bgra.assign(4096, 0); for (int y=0;y<64;++y) for (int x=0;x<64;++x) { double ax=std::max(0.0,std::fabs(x-31.5)-17), ay=std::max(0.0,std::fabs(y-31.5)-17); if (std::hypot(ax,ay)<15) set(x,y); }
          assert(!SquareTile(p,at)); } // a rounded square
        { RECT at{}; IconPixels p; p.width = p.height = 128; p.bgra.assign(128*128, 0);
          for (int y=20;y<108;++y) for (int x=20;x<108;++x) p.bgra[y*128+x] = 0xFFFFFFFF;
          assert(ArtBounds(p,at) && at.left==19 && at.top==19 && at.right==109 && at.bottom==109);
          p.bgra.assign(128*128, 0); for (int y=60;y<68;++y) for (int x=60;x<68;++x) p.bgra[y*128+x] = 0xFFFFFFFF;
          assert(ArtBounds(p,at) && at.right-at.left >= 68); } // a dot is not blown up
        IconPixels tile; tile.width = tile.height = 32; tile.bgra.assign(1024, 0xFF3060A0);
        assert(ChooseIconPlate(tile,L"auto",L"auto") == IconPlate::None && ChooseIconPlate(tile,L"none",L"dark") == IconPlate::Dark &&
               ChooseIconPlate(tile,L"auto",L"light") == IconPlate::Light && ChooseIconPlate(tile,L"light",L"none") == IconPlate::None);
        auto& plated = app.CellOf(app.m_placed.front());
        auto identity = LaunchPlateIdentity(plated.item.launch);
        auto wait = [&](auto ready) { auto end = GetTickCount64() + 6000; while (!ready() && GetTickCount64() < end) Pump(app,25); assert(ready()); };
        for (auto want : {L"light", L"none", L"dark"}) {
            assert(SetOwnIconPlate(app.Hwnd(),identity,want) && OwnIconPlate(identity) == want);
            app.ReloadIconPreferences();
            wait([&] {
                bool framed = wcscmp(want, L"none") != 0;
                return framed ? plated.framedIcon && !plated.rawIcon : plated.rawIcon && !plated.framedIcon;
            });
        }
        assert(SetOwnIconPlate(app.Hwnd(),identity,L"auto") && OwnIconPlate(identity) == L"auto");
        AppEntry packaged; packaged.appId = L"Pkg_abc!App"; packaged.targetPath = L"C:\\Windows\\System32\\ApplicationFrameHost.exe";
        AppEntry entry2; entry2.appId = L"Pkg_abc!App"; entry2.launchPath = L"shell:AppsFolder\\Pkg_abc!App";
        assert(AppPlateIdentity(packaged) == AppPlateIdentity(entry2)); // Dock's window and Apps' entry: one app
        AppEntry run; run.targetPath = L"c:\\x\\App.exe"; AppEntry pin = run; pin.launchPath = L"c:\\pins\\App.lnk";
        assert(AppPlateIdentity(run) == AppPlateIdentity(pin));
        // The second menu opens after the first has closed.
        POINT mid{static_cast<LONG>(app.GridLeft()+app.m_placed.front().x+app.Px(app.kCellW/2)), static_cast<LONG>(app.GridTop()+app.m_placed.front().y+app.Px(50))};
        app.ContextMenu(mid); Pump(app,200); assert(app.m_menu->Visible());
        app.Then([&]{ app.PlateMenu(mid,1,static_cast<int>(app.m_placed.front().cell)); }); app.m_menu->Close(); Pump(app,300);
        assert(app.m_menu->Visible() && app.m_contextMenu && app.Visible());
        app.m_menu->Close(); Pump(app,300); assert(!app.m_contextMenu && app.Visible());
        puts("PASS tab motion, collection materials, own plates, second menu, fresh layout");
        app.Hide(); Pump(app,1000);
        assert(!app.m_backdrop->Drawn()); // closed: nothing kept on the GPU
        puts("PASS keys, search in both tabs, pinyin, gap while dragging, cancel, flick, backdrop");
        app.onVisibility = {};
        printf("PASS: initial show, unmatched release, stale activation, default desktop shortcuts, virtual grouping, installed tab, fast reopen\n");
    }
};
}
int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    ydesk::LabSettingsPath() = (std::filesystem::path(ydesk::LogPath()).parent_path()/L"launcher-test-settings.ini").wstring();
    DispatcherQueueOptions options{sizeof(options),DQTYPE_THREAD_CURRENT,DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(options,reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(queue))));
    winrt::Windows::UI::Composition::Compositor compositor;
    ydesk::Gpu gpu(compositor);
    ydesk::WallpaperSource wallpaper(gpu);
    std::wstring_view test = argc > 1 ? argv[1] : L"";
    if (test == L"--closed-focus-timer" || test == L"--icon-retry" || test == L"--icon-surfaces") {
        auto emptyCatalog = std::async(std::launch::deferred, [] { return ydesk::MenuCatalog{}; }).share();
        ydesk::Launchpad app(gpu, wallpaper, GetModuleHandleW(nullptr), std::move(emptyCatalog));
        bool passed;
        if (test == L"--closed-focus-timer") passed = ydesk::LaunchpadInteractionTest::ClosedFocusTimerIsIdle(app);
        else if (test == L"--icon-retry") passed = ydesk::LaunchpadInteractionTest::IconRetriesOnNextOpening(app);
        else passed = ydesk::LaunchpadInteractionTest::IconSurfacesFollowPlate(app);
        return passed ? 0 : 1;
    }
    wallpaper.Start();
    { ydesk::Launchpad app(gpu,wallpaper,GetModuleHandleW(nullptr));
      if (argc > 1) { app.Show(); ydesk::LaunchpadInteractionTest::Pump(app,60000); app.Hide(); }
      else ydesk::LaunchpadInteractionTest::Run(app);
      wallpaper.Stop(); }
}
