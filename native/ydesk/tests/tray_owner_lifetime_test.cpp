// Isolated message-only windows. Never register a shell tray or broadcast.
#define YDESK_PREVIEW 1
#include "../src/tray_bridge.h"

#include <cassert>
#include <cstdio>

using namespace ydesk;

static HWND Owner() {
    HWND hwnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    assert(hwnd);
    return hwnd;
}

static TrayIcon MakeIcon(HWND owner, UINT id, bool guid, bool hidden) {
    TrayIcon icon;
    icon.hwnd = owner;
    icon.uid = id;
    icon.hasGuid = guid;
    icon.guid.Data1 = id;
    icon.hidden = hidden;
    icon.CopyPicture(LoadIconW(nullptr, IDI_APPLICATION));
    assert(icon.Icon());
    return icon;
}

int wmain() {
    auto live = Owner();
    std::vector<TrayIcon> icons{MakeIcon(live, 1, false, false), MakeIcon(live, 2, true, true)};
    assert(!PruneDeadTrayOwners(icons));
    auto cycle = [&] {
        auto dead = Owner();
        icons.push_back(MakeIcon(dead, 3, true, false));
        icons.push_back(MakeIcon(dead, 4, false, true));
        auto snapshot = icons.back();
        auto unshared = icons[2].Icon();
        auto shared = snapshot.Icon();
        assert(DestroyWindow(dead));
        assert(PruneDeadTrayOwners(icons));
        assert(icons.size() == 2 && icons[0].uid == 1 && icons[1].hasGuid && icons[1].hidden && icons[1].uid == 2);
        assert(!PruneDeadTrayOwners(icons));
        ICONINFO info{};
        assert(!GetIconInfo(unshared, &info));
        assert(GetIconInfo(shared, &info));
        if (info.hbmColor) DeleteObject(info.hbmColor);
        if (info.hbmMask) DeleteObject(info.hbmMask);
        snapshot.picture.reset();
        assert(!GetIconInfo(shared, &info));
    };
    cycle(); // Warm up standard controls and shared icon resources.
    auto resources = [](DWORD type) { return GetGuiResources(GetCurrentProcess(), type); };
    auto user = resources(GR_USEROBJECTS), gdi = resources(GR_GDIOBJECTS);
    for (int i = 0; i < 2000; ++i) cycle();
    auto finalUser = resources(GR_USEROBJECTS), finalGdi = resources(GR_GDIOBJECTS);
    assert(finalUser == user && finalGdi == gdi);
    assert(DestroyWindow(live));
    assert(PruneDeadTrayOwners(icons) && icons.empty());
    std::printf("PASS 2000 vanished owners, 4000 icons, live/hidden GUID and open snapshot retained, USER %lu->%lu, GDI %lu->%lu\n",
                user, finalUser, gdi, finalGdi);
    return 0;
}
