// Read-only live Shell icon probe; never launches targets or changes Shell caches.
#include "../src/dock_pins.h"
#include <cstdio>
using namespace ydesk;
int wmain() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    std::vector<AppEntry> pins;
    LoadDockPins(pins);
    wchar_t* downloads = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads,0,nullptr,&downloads))) {
        AppEntry item; item.name=L"Downloads"; item.launchPath=item.iconPath=downloads; pins.push_back(item);
        CoTaskMemFree(downloads);
    }
    int failed=0;
    for (auto const& app : pins) {
        auto source = !app.iconPath.empty() ? app.iconPath : app.launchPath;
        winrt::com_ptr<IShellItemImageFactory> factory;
        HRESULT create = SHCreateItemFromParsingName(source.c_str(),nullptr,IID_PPV_ARGS(factory.put()));
        HBITMAP legacy=nullptr;
        HRESULT jumbo = SUCCEEDED(create) ? factory->GetImage({256,256},SIIGBF_ICONONLY|SIIGBF_BIGGERSIZEOK,&legacy) : create;
        HBITMAP unified=LoadAppIcon(app,256);
        auto pixels=ReadIconPixels(unified);
        wprintf(L"%ls: create=%08lX legacy256=%08lX candidate=%dx%d\n",app.name.c_str(),create,jumbo,pixels.width,pixels.height);
        if (!unified) ++failed;
        if (legacy) DeleteObject(legacy);
        if (unified) DeleteObject(unified);
    }
    printf("%s: %d entries, %d candidate icon failures\n",failed?"FAIL":"PASS",static_cast<int>(pins.size()),failed);
    return failed?1:0;
}
