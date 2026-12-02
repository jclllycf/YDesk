#include "../src/desktop_files.h"
#include "../src/desktop_watch.h"
#include "../src/pt_glass_protocol.h"
#include "../src/settings_model.h"

#include <cassert>
#include <fstream>
#include <iostream>

using namespace ydesk;

int wmain(int argc, wchar_t** argv) {
    assert(argc == 2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto root = std::filesystem::absolute(argv[1]);
    root.make_preferred();
    auto desktop = root / L"Desktop";
    auto stack = root / L"Desktop Files";
    std::filesystem::create_directories(desktop);
    std::filesystem::create_directories(stack);
    LabSettingsPath() = (root / L"settings.ini").wstring();
    LabLogPath() = (root / L"test.log").wstring();

    SettingsModel settings(SettingsPath());
    assert(!ShowFilesOnWindowsDesktop());
    assert(!ShowAppsOnWindowsDesktop());
    assert(settings.Value(L"desktop.files_on_desktop") == L"0");
    assert(settings.Value(L"icons.source") == L"auto");
    assert(settings.Value(L"apps.icon_plate") == L"auto");
    assert(settings.Value(L"dock.icon_plate") == L"auto");
    auto file = desktop / L"Notes.txt";
    auto folder = desktop / L"Folder";
    std::filesystem::create_directory(folder);
    std::ofstream(file) << "Desktop content";
    std::ofstream(folder / L"Nested.txt") << "Nested content";
    auto mirrored = LoadDesktopStackItems({desktop.wstring()});
    assert(mirrored.size() == 2 && std::filesystem::exists(file));
    {
        SetLastError(ERROR_SUCCESS);
        HANDLE created = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        assert(created);
        auto newFile = desktop / L"Created while open.txt";
        {
            DesktopWatch watch({desktop.wstring()}, [&] {
                auto items = LoadDesktopStackItems({desktop.wstring()});
                if (std::any_of(items.begin(), items.end(), [&](auto const& item) { return item.launch == newFile.wstring(); })) SetEvent(created);
            }, false, false);
            std::ofstream(newFile) << "Created after enumeration";
            assert(WaitForSingleObject(created, 5000) == WAIT_OBJECT_0);
        }
        CloseHandle(created);
        assert(DeleteFileW(newFile.c_str()));
    }
    assert(WritePrivateProfileStringW(L"dock", L"unify_icons", L"0", SettingsPath().c_str()));
    settings.Reload();
    assert(settings.Value(L"apps.icon_plate") == L"none" && IconPlateChoice(false) == L"none");
    assert(settings.Value(L"dock.icon_plate") == L"none" && IconPlateChoice(true) == L"none");
    assert(settings.Set(L"desktop.files_on_desktop", L"1"));
    assert(settings.Set(L"icons.source", L"shell"));
    assert(settings.Set(L"apps.icon_plate", L"dark"));
    assert(!settings.Set(L"dock.icon_plate", L"invalid"));
    std::vector<std::wstring> changed;
    DWORD error = 0;
    assert(settings.Save(changed, error) && changed.size() == 3);
    assert(ShowFilesOnWindowsDesktop() && !PreferNativeIconArtwork() && IconPlateChoice(false) == L"dark");

    assert(LoadDesktopStackItems({desktop.wstring()}).empty());
    std::vector<CatalogItem> iconItems{{L"Z File", L"z.txt", L"", kDocuments},
        {L"Application", L"app.lnk", L"", kShortcuts}, {L"A Folder", L"folder", L"", kFolders}};
    assert(SelectDesktopIcons(iconItems, false, false).empty());
    auto files = SelectDesktopIcons(iconItems, false, true);
    assert(files.size() == 2 && files[0].name == L"A Folder");
    auto programs = SelectDesktopIcons(iconItems, true, false);
    assert(programs.size() == 1 && programs[0].name == L"Application");
    assert(SelectDesktopIcons(iconItems, true, true).size() == 3);
    assert(settings.Set(L"desktop.apps_on_desktop", L"1"));
    assert(settings.Save(changed, error) && changed.size() == 1);
    assert(ShowAppsOnWindowsDesktop() && ShowFilesOnWindowsDesktop());
    std::ofstream(stack / file.filename()) << "Earlier content";
    assert(CanStoreDesktopFile(file.wstring(), desktop));
    assert(!CanStoreDesktopFile((folder / L"Nested.txt").wstring(), desktop));
    assert(!CanStoreDesktopFile((stack / L"Notes.txt").wstring(), desktop));
    assert(!CanStoreDesktopFile((desktop / L"..").wstring(), desktop));
    // Exercise the same Shell IDataObject and drag/drop callbacks as Explorer.
    PIDLIST_ABSOLUTE members[2]{};
    assert(SUCCEEDED(SHParseDisplayName(file.c_str(), nullptr, &members[0], 0, nullptr)));
    assert(SUCCEEDED(SHParseDisplayName(folder.c_str(), nullptr, &members[1], 0, nullptr)));
    PCIDLIST_ABSOLUTE selection[]{members[0], members[1]};
    assert(members[0] && members[1]);
    winrt::com_ptr<IShellItemArray> array;
    assert(SUCCEEDED(SHCreateShellItemArrayFromIDLists(ARRAYSIZE(selection), selection, array.put())));
    for (auto pidl : members) CoTaskMemFree(pidl);
    winrt::com_ptr<IDataObject> data;
    assert(SUCCEEDED(array->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(data.put()))));
    bool highlighted = false, completed = false;
    auto drop = winrt::make_self<DesktopFileDrop>(nullptr, [](POINT at) { return at.x == 12; },
        [&](POINT, bool over) { highlighted = over; }, [&] { completed = true; }, desktop, stack);
    DWORD effect = DROPEFFECT_MOVE | DROPEFFECT_COPY;
    assert(SUCCEEDED(drop->DragEnter(data.get(), MK_LBUTTON, {5, 0}, &effect)) && effect == DROPEFFECT_NONE);
    effect = DROPEFFECT_MOVE | DROPEFFECT_COPY;
    assert(SUCCEEDED(drop->DragOver(MK_LBUTTON | MK_CONTROL, {12, 0}, &effect)) && !highlighted);
    effect = DROPEFFECT_MOVE | DROPEFFECT_COPY;
    assert(SUCCEEDED(drop->DragOver(MK_LBUTTON, {12, 0}, &effect)) && effect == DROPEFFECT_MOVE && highlighted);
    effect = DROPEFFECT_MOVE | DROPEFFECT_COPY;
    assert(SUCCEEDED(drop->Drop(data.get(), 0, {12, 0}, &effect)) && effect == DROPEFFECT_NONE && !highlighted && completed);
    assert(!std::filesystem::exists(file) && !std::filesystem::exists(folder));
    assert(std::filesystem::exists(stack / L"Folder" / L"Nested.txt"));
    std::string value;
    std::getline(std::ifstream(stack / file.filename()), value);
    assert(value == "Earlier content");
    auto stored = LoadDesktopStackItems();
    assert(stored.size() == 3);
    auto moved = std::find_if(stored.begin(), stored.end(), [&](auto const& item) { return item.group == kDocuments && item.name != L"Notes.txt"; });
    assert(moved != stored.end());
    std::getline(std::ifstream(std::filesystem::path(moved->launch)), value);
    assert(value == "Desktop content");
    assert(MoveDesktopStackFiles(nullptr, {moved->launch, (stack / L"Folder").wstring()}, false, desktop, stack));
    assert(std::filesystem::exists(folder / L"Nested.txt"));
    assert(LoadDesktopItems({desktop.wstring()}, false).size() == 2);

    IconPixels glyph{64, 64, std::vector<uint32_t>(64 * 64, 0)};
    for (int y = 24; y < 40; ++y) for (int x = 24; x < 40; ++x) glyph.bgra[y * 64 + x] = 0x80808080;
    assert(ChooseIconPlate(glyph, L"auto") == IconPlate::Dark);
    assert(ChooseIconPlate(glyph, L"none") == IconPlate::None);
    assert(ChooseIconPlate(glyph, L"light") == IconPlate::Light);
    for (auto& p : glyph.bgra) if (p) p = 0xFF343434;
    assert(ChooseIconPlate(glyph, L"auto") == IconPlate::Light);
    assert(ChooseIconPlate(glyph, L"dark") == IconPlate::Dark);
    std::fill(glyph.bgra.begin(), glyph.bgra.end(), 0xFFF8F8F8);
    assert(ChooseIconPlate(glyph, L"auto") == IconPlate::None);

    for (auto const& path : {folder, stack / L"Notes.txt", folder / L"Nested.txt"}) {
        for (int size : {64, 92}) {
            HBITMAP icon = LoadStackIcon(path.wstring(), size);
            assert(icon && IconResolution(icon) >= 32 && !IsFramedJumbo(icon));
            std::wcout << path.filename().wstring() << L" requested " << size << L", artwork " << IconResolution(icon) << L" px\n";
            DeleteObject(icon);
        }
    }

    std::cout << "Desktop settings, collision-safe moves, restoration, and stack icon rendering inputs passed.\n";

    WNDCLASSW receiverClass{};
    receiverClass.lpfnWndProc = DefWindowProcW;
    receiverClass.hInstance = GetModuleHandleW(nullptr);
    receiverClass.lpszClassName = pt_glass::kReceiverClass;
    // The receiver class is private to the test process, and the message-only
    // receiver is only created by this test when YDesk is absent on this desktop.
    if (!pt_glass::FindReceiver()) {
        assert(RegisterClassW(&receiverClass));
        HWND receiver = CreateWindowExW(0, receiverClass.lpszClassName, L"", 0, 0, 0, 0, 0,
            HWND_MESSAGE, nullptr, receiverClass.hInstance, nullptr);
        HWND source = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 400, 300,
            nullptr, nullptr, receiverClass.hInstance, nullptr);
        assert(receiver && source && pt_glass::FindReceiver() == receiver);
        pt_glass::WindowLayout panel{1, {400, 300}, 1, {{{{15, 20, 100, 95}, 20}}}};
        pt_glass::Publish(source, panel);
        MSG notice{};
        assert(PeekMessageW(&notice, receiver, pt_glass::kUpdateMessage, pt_glass::kUpdateMessage, PM_REMOVE));
        assert(notice.wParam == 1 && notice.lParam == reinterpret_cast<LPARAM>(source));
        assert(pt_glass::Read(source).cards[0].rect.left == 15);
        pt_glass::Clear(source);
        assert(PeekMessageW(&notice, receiver, pt_glass::kUpdateMessage, pt_glass::kUpdateMessage, PM_REMOVE) && !notice.wParam);
        DestroyWindow(source);
        DestroyWindow(receiver);
        std::cout << "PowerToys surface publication and clearing reached the message-only host.\n";
    }
    winrt::uninit_apartment();
}
