#include "../src/jump_list.h"
#include "../src/dock_pins.h"
#include <cassert>
#include <cstdio>
using namespace ydesk;
int wmain() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    winrt::com_ptr<IShellLinkW> link;
    winrt::check_hresult(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(link.put())));
    link->SetPath(L"C:\\Windows\\notepad.exe");
    link->SetArguments(L"/fixture \"Case Sensitive\"");
    link->SetDescription(L"Tooltip is not the menu label");
    auto store = link.as<IPropertyStore>();
    PROPVARIANT title{}; title.vt = VT_LPWSTR; title.pwszVal = const_cast<PWSTR>(L"Fixture task");
    store->SetValue(PKEY_Title, title);
    auto item = ReadJumpDestination(link.get());
    assert(item.name == L"Fixture task" && item.link && !item.data.empty());
    auto restored = RestoreJumpObject(item).as<IShellLinkW>();
    auto values = ReadRecentLink(restored.get());
    assert(values.arguments == L"/fixture \"Case Sensitive\"");
    PROPVARIANT separator{}; separator.vt = VT_BOOL; separator.boolVal = VARIANT_TRUE;
    store->SetValue(PKEY_AppUserModel_IsDestListSeparator, separator);
    assert(ReadJumpDestination(link.get()).separator);
    JumpDestination a; a.name=L"a"; a.identity=L"a";
    JumpDestination b; b.name=L"b"; b.identity=L"b";
    JumpDestination sep; sep.separator=true;
    JumpListSnapshot fixture;
    fixture.groups = {{JumpGroupKind::Pinned,L"Pinned",{a}}, {JumpGroupKind::Tasks,L"Tasks",{sep,b,sep,sep}},
                      {JumpGroupKind::Recent,L"Recent",{a,b,a}}};
    NormalizeJumpList(fixture,1);
    assert(fixture.groups.size()==3 && fixture.groups[1].kind==JumpGroupKind::Recent);
    assert(fixture.groups[1].items.size()==1 && fixture.groups[1].items[0].name==L"b");
    assert(fixture.groups.back().items.size()==1 && fixture.groups.back().kind==JumpGroupKind::Tasks);
    for (auto id : {L"Chrome", L"MSEdge", L"Microsoft.Windows.Explorer", L"Steam", L"not.a.real.app.ydesk.fixture"}) {
        auto start = GetTickCount64();
        auto list = ReadJumpList(id);
        wprintf(L"%ls: custom=%d automatic=%d groups=%zu elapsed=%llu ms\n", id, list.nativeCustom, list.nativeAutomatic,
                list.groups.size(), GetTickCount64()-start);
        for (auto const& group : list.groups) {
            wprintf(L"  group=%d count=%zu\n", static_cast<int>(group.kind), group.items.size());
            // Only public app tasks, not personal destination names/paths, in diagnostics.
            if (group.kind == JumpGroupKind::Tasks) for (auto const& entry : group.items) wprintf(L"    %ls\n", entry.name.c_str());
            for (auto const& entry : group.items) if (!entry.separator) assert(RestoreJumpObject(entry));
        }
    }
    puts("PASS: labels, arguments, persistence, pinned dedup, task order/separators and native read-back");
    auto pins = LoadTaskbarPins();
    std::vector<AppEntry> dockPins;
    LoadDockPins(dockPins); pins.insert(pins.end(), dockPins.begin(), dockPins.end());
    for (auto const& app : pins) {
        auto id = ResolveJumpAppId(app);
        auto list = ReadJumpList(id);
        size_t count = 0; for (auto const& group : list.groups) count += group.items.size();
        wprintf(L"Pin %ls: groups=%zu entries=%zu resolved=%d\n", app.name.c_str(), list.groups.size(), count, id != TaskbarAppId(app));
        for (auto const& group : list.groups) for (auto const& entry : group.items) if (!entry.separator) {
            auto object = RestoreJumpObject(entry);
            assert(object);
            auto context = object.try_as<IContextMenu>();
            if (!context) if (auto shell = object.try_as<IShellItem>()) shell->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(context.put()));
            assert(context);
            HMENU menu = CreatePopupMenu();
            HRESULT hr = context->QueryContextMenu(menu,0,1,0x7fff,CMF_DEFAULTONLY);
            bool defaultVerb = SUCCEEDED(hr) && GetMenuDefaultItem(menu,FALSE,0) != UINT(-1);
            DestroyMenu(menu);
            assert(defaultVerb); // Inspect invocation capability, never launch users' apps in this test.
        }
    }
}
