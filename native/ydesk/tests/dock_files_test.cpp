// The dock's file end and its app menus, against this machine (2026-11-06):
//  - which minimized windows are documents (by their titles),
//  - File Explorer windows' folders, a file type's icon,
//  - the taskbar's app IDs and the recent items Windows lists for them.
#include <windows.h>
#include "../src/shell_apps.h"
#include <cassert>
#include <cstdio>
using namespace ydesk;

static HWND Titled(wchar_t const* title) {
    return CreateWindowExW(0, L"STATIC", title, WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
}

int wmain() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    struct Case {
        wchar_t const* title;
        wchar_t const* name;  // nullptr: not a document
        wchar_t const* ext;
    } cases[] = {
        {L"report.pdf - Adobe Acrobat Reader (64-bit)", L"report.pdf", L".pdf"},
        {L"*notes.txt - Notepad", L"notes.txt", L".txt"},
        {L"\x25CF README.md - YDesk - Visual Studio Code", L"README.md", L".md"},
        {L"Budget 2026.XLSX - Excel", L"Budget 2026.XLSX", L".xlsx"},
        {L"IMG_0042.HEIC \x2013 Photos", L"IMG_0042.HEIC", L".heic"},
        {L"Google Chrome", nullptr, nullptr},
        {L"YDesk - Microsoft Edge", nullptr, nullptr},
        {L"v1.2 release notes - Notepad", nullptr, nullptr},
        {L"Downloads - File Explorer", nullptr, nullptr},
        {L"main.cpp - YDesk", nullptr, nullptr},  // (.cpp is not in the list: code windows are the editor's)
    };
    int failures = 0;
    for (auto const& c : cases) {
        HWND w = Titled(c.title);
        auto [name, ext] = DocumentInTitle(w);
        bool ok = c.name ? name == c.name && ext == c.ext : name.empty();
        if (!ok) failures++;
        wprintf(L"%ls  title=\"%ls\" -> \"%ls\" %ls\n", ok ? L"ok  " : L"FAIL", c.title, name.c_str(), ext.c_str());
        DestroyWindow(w);
    }
    for (auto ext : {L".pdf", L".txt", L".docx", L".png"}) {
        HBITMAP icon = LoadFileTypeIcon(ext, 256);
        BITMAP info{};
        if (icon) GetObjectW(icon, sizeof(info), &info);
        wprintf(L"%ls  type icon %ls %dx%d\n", icon ? L"ok  " : L"FAIL", ext, info.bmWidth, info.bmHeight);
        if (!icon) failures++;
        DeleteObject(icon);
    }
    // File Explorer windows open now, if any.
    for (HWND w = FindWindowExW(nullptr, nullptr, L"CabinetWClass", nullptr); w; w = FindWindowExW(nullptr, w, L"CabinetWClass", nullptr)) {
        std::wstring folder = ExplorerFolder(w);
        wprintf(L"%ls  explorer %p -> \"%ls\"\n", folder.empty() ? L"FAIL" : L"ok  ", static_cast<void*>(w), folder.c_str());
        if (folder.empty()) failures++;
    }
    AppEntry notepad;
    notepad.targetPath = L"C:\\Windows\\System32\\notepad.exe";
    AppEntry npp;
    npp.targetPath = L"C:\\Program Files\\Notepad++\\notepad++.exe";
    AppEntry own;
    own.appId = L"Microsoft.Windows.Explorer";
    own.targetPath = L"C:\\Windows\\explorer.exe";
    wprintf(L"id   %ls\nid   %ls\nid   %ls\n", TaskbarAppId(notepad).c_str(), TaskbarAppId(npp).c_str(), TaskbarAppId(own).c_str());
    if (TaskbarAppId(npp) != L"{6D809377-6AF0-444B-8957-A3773F02200E}\\Notepad++\\notepad++.exe") failures++;
    if (TaskbarAppId(own) != L"Microsoft.Windows.Explorer") failures++;
    // What Windows lists (informational: depends on what was opened on this machine).
    std::wstring notepadId = TaskbarAppId(notepad);
    for (auto id : {L"Microsoft.Windows.Explorer", notepadId.c_str(), L"Microsoft.WindowsNotepad_8wekyb3d8bbwe!App",
                    L"Microsoft.Windows.Photos_8wekyb3d8bbwe!App", L"MSEdge", L"Chrome", L"Microsoft.Office.WINWORD.EXE.15"}) {
        bool frequent = false;
        auto items = RecentItems(id, 8, &frequent);
        wprintf(L"list %ls: %u %ls\n", id, static_cast<unsigned>(items.size()), frequent ? L"frequent" : L"recent");
        for (auto const& item : items) wprintf(L"       %ls  (%ls)\n", item.name.c_str(), item.path.c_str());
    }
    wprintf(failures ? L"FAILED %d\n" : L"PASS\n", failures);
    return failures ? 1 : 0;
}
