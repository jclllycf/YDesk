#include "../src/launcher_layout.h"
#include "../src/native_input_anchor.h"
#include "../src/tray_bridge.h"
#include "../src/apps_catalog.h"
#include <cassert>
#include <cstdio>
using namespace ydesk;
int wmain(int argc, wchar_t** argv) {
    assert(argc == 2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    winrt::com_ptr<IShellLinkW> link;
    assert(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(link.put()))));
    link->SetPath(L"C:\\Windows\\notepad.exe");
    link->SetArguments(L"--profile=\"Work profile\" \"D:\\资料.txt\"");
    link->SetWorkingDirectory(L"C:\\Windows");
    link->SetDescription(L"Recent link fixture");
    link->SetShowCmd(SW_SHOWMAXIMIZED);
    auto destination = ReadRecentLink(link.get());
    assert(destination.shellLink && destination.arguments == L"--profile=\"Work profile\" \"D:\\资料.txt\"");
    assert(destination.directory == L"C:\\Windows" && destination.show == SW_SHOWMAXIMIZED);
    std::filesystem::path file = argv[1];
    LabSettingsPath() = (file.parent_path() / L"test-settings.ini").wstring();
    LauncherLayout layout;
    assert(layout.FolderFor(1,L"desktop-app.lnk",kShortcuts) == -1);
    assert(layout.FolderFor(1,L"report.docx",kDocuments) == LauncherLayout::kFilesFolder);
    assert(layout.FolderFor(1,L"folder",kFolders) == LauncherLayout::kFilesFolder);
    for (int group = 1; group < kDesktopGroupCount; ++group)
        assert(layout.FolderFor(1,L"automatic-file",group) == LauncherLayout::kFilesFolder);
    assert(layout.FolderFor(0,L"app-id",kDeveloper) == kDeveloper);
    int custom = layout.Create(1,L"工作 \"资料\" 文件夹");
    layout.Assign(1,L"D:\\桌面\\应用.lnk",custom);
    layout.items[{1,L"D:\\桌面\\应用.lnk"}].order = 2;
    assert(layout.Save(file));
    LauncherLayout loaded;
    assert(loaded.Load(file));
    assert(loaded.Find(1,custom)->name == L"工作 \"资料\" 文件夹");
    assert(loaded.FolderFor(1,L"D:\\桌面\\应用.lnk",kShortcuts) == custom);
    assert(loaded.Order(1,L"D:\\桌面\\应用.lnk") == 2);
    loaded.Dissolve(1,custom);
    assert(loaded.FolderFor(1,L"D:\\桌面\\应用.lnk",kShortcuts) == -1);
    loaded.Dissolve(0,kDeveloper);
    assert(loaded.FolderFor(0,L"new-app",kDeveloper) == -1);
    assert(loaded.Save(file));
    LauncherLayout again; assert(again.Load(file));
    assert(again.FolderFor(0,L"new-app",kDeveloper) == -1);
    // Legacy automatic categories merge once; manual loose/custom assignments survive.
    { std::ofstream legacy(file, std::ios::binary); legacy << "YDeskLauncher 1\nF 1 1 1 \"Folders\"\nF 1 2 1 \"Documents\"\n"
        "F 1 105 1 \"Work\"\nI 1 \"report\" 2 7 \"Custom name\"\nI 1 \"loose\" -1 3 \"\"\n"
        "I 1 \"custom\" 105 2 \"\"\nF 0 0 1 \"System\"\n"; }
    LauncherLayout migrated; assert(migrated.Load(file) && migrated.migrated);
    assert(migrated.FolderFor(1,L"report",kDocuments) == LauncherLayout::kFilesFolder);
    assert(migrated.Order(1,L"report") == 7);
    assert((migrated.items[{1,L"report"}].name == L"Custom name"));
    assert(migrated.FolderFor(1,L"loose",kDocuments) == -1);
    assert(migrated.FolderFor(1,L"custom",kDocuments) == 105);
    assert(!migrated.Find(1,1) && !migrated.Find(1,2));
    assert(migrated.Find(0,0) && migrated.Find(1,105));
    migrated.Find(1,LauncherLayout::kFilesFolder)->name = L"My files";
    assert(migrated.Save(file));
    LauncherLayout persisted; assert(persisted.Load(file) && !persisted.migrated);
    assert(persisted.Find(1,LauncherLayout::kFilesFolder)->name == L"My files");
    persisted.Dissolve(1,LauncherLayout::kFilesFolder); assert(persisted.Save(file));
    LauncherLayout dissolved; assert(dissolved.Load(file) && !dissolved.migrated);
    assert(dissolved.FolderFor(1,L"new-file",kPictures) == -1);
    puts("PASS Files migration, manual assignments, rename and dissolve persistence");
    { std::ofstream corrupt(file); corrupt << "YDeskLauncher 1\nF 99 1 1 broken\n"; }
    assert(!again.Load(file));
    assert(again.FolderFor(0,L"new-app",kDeveloper) == -1); // transactional parse
    auto pos = InputSwitcherPosition({-1920,51,0,1080},{-400,500,0,800},-250,63);
    assert(pos.x == -650 && pos.y == 63);
    pos = InputSwitcherPosition({0,51,1280,720},{0,0,1600,1000},1100,63);
    assert(pos.x == 0 && pos.y == 51);
    TrayIcon icon; icon.hasGuid = true;
    CLSIDFromString(L"{7820AE76-23E3-4229-82C1-E41CB67D5B9C}",&icon.guid);
    assert(RedundantSystemTrayIcon(icon));
    CLSIDFromString(L"{025A5937-A6BE-4686-A844-36FE4BEC8B6D}",&icon.guid);
    assert(RedundantSystemTrayIcon(icon));
    for (auto guid : {L"{7820AE78-23E3-4229-82C1-E41CB67D5B9C}", L"{6DA68F06-00F1-4E6E-8158-7F1FFD4F9DB9}"}) {
        CLSIDFromString(guid,&icon.guid); assert(!RedundantSystemTrayIcon(icon));
    }
    icon.hasGuid = false; icon.uid = 1124; assert(!RedundantSystemTrayIcon(icon));
    icon.CopyPicture(LoadIconW(nullptr, IDI_APPLICATION));
    HICON original = icon.Icon();
    assert(original);
    {
        auto snapshot = icon;
        icon.CopyPicture(LoadIconW(nullptr, IDI_WARNING));
        assert(icon.Icon() && icon.Icon() != original);
        icon.CopyPicture(nullptr);
        assert(!icon.Icon() && snapshot.Icon() == original);
        ICONINFO info{};
        assert(GetIconInfo(snapshot.Icon(), &info));
        if (info.hbmColor) DeleteObject(info.hbmColor);
        if (info.hbmMask) DeleteObject(info.hbmMask);
    }
    ICONINFO released{};
    assert(!GetIconInfo(original, &released));
    puts("PASS tray picture survives update and removal while a UI snapshot holds it");
    auto catalog = LoadInstalledApps();
    int checked = 0;
    for (auto const& item : catalog) {
        if (Lower(item.name).find(L"chatgpt") == std::wstring::npos && Lower(item.name).find(L"imdisk") == std::wstring::npos) continue;
        AppEntry app; app.launchPath = item.launch; app.appId = item.launch.substr(std::wstring(L"shell:AppsFolder\\").size());
        HBITMAP a = LoadAppIcon(app,256), b = LoadShellIcon(item.iconSource,256);
        assert(a && b);
        auto pa = ReadIconPixels(a), pb = ReadIconPixels(b);
        assert(pa.width == pb.width && pa.height == pb.height && pa.bgra == pb.bgra);
        assert(!IsFramedJumbo(a));
        wprintf(L"PASS shared icon: %ls (%dx%d)\n",item.name.c_str(),pa.width,pa.height);
        DeleteObject(a); DeleteObject(b); ++checked;
    }
    wprintf(L"PASS layout persistence, malformed input, manual overrides, tray identities, monitor bounds; %d live icon comparisons\n",checked);
}
