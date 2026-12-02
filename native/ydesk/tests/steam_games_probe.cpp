#define YDESK_PREVIEW 1
#include <DispatcherQueue.h>
#include <inspectable.h>
#include <winrt/Windows.System.h>
#include "../src/apps_catalog.h"
#include <cassert>
#include <cstdio>
int wmain() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto lib = ydesk::ReadSteamLibrary();
    printf("steam read %d, %zu games\n", lib.read, lib.games.size());
    auto apps = ydesk::LoadInstalledApps();
    static wchar_t const* groups[] = {L"Productivity", L"Internet", L"AI", L"Developer", L"Creative", L"Media", L"Games", L"Utilities", L"System", L"Other"};
    for (auto const& a : apps) if (a.group == ydesk::kGames || ydesk::SteamId(a.launch).size() || a.launch.find(L"steam://") != std::wstring::npos)
        wprintf(L"%-10ls %ls | %ls | icon %ls\n", groups[a.group], a.name.c_str(), a.launch.c_str(), a.iconSource.c_str());
    auto find = [&](wchar_t const* n) { for (auto const& a : apps) if (ydesk::Lower(a.name).find(ydesk::Lower(n)) != std::wstring::npos) return a.group; return -1; };
    printf("checks: mahjong %d yog %d obs %d sharex %d wallpaper %d terraria %d\n", find(L"雀魂"), find(L"依盖之书"), find(L"OBS Studio"), find(L"ShareX"), find(L"Wallpaper Engine"), find(L"Terraria"));
    assert(find(L"雀魂") < 0 && find(L"依盖之书") == ydesk::kGames && find(L"OBS Studio") == ydesk::kCreative && find(L"ShareX") == ydesk::kCreative &&
           find(L"Wallpaper Engine") == ydesk::kCreative && find(L"Terraria") == ydesk::kGames);
    for (auto const& a : apps) if (ydesk::SteamId(a.launch).size() || a.launch.starts_with(L"steam://")) {
        HBITMAP b = ydesk::LoadLauncherIcon(a.iconSource, 256);
        wprintf(L"icon %ls: %d px\n", a.name.c_str(), ydesk::IconResolution(b));
        if (b) DeleteObject(b);
    }
    printf("%zu apps\n", apps.size());
}
