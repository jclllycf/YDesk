#define YDESK_PREVIEW 1
#include "../src/apps_catalog.h"
#include <cstdio>
#include <cassert>
int wmain(int argc,wchar_t** argv) {
    using namespace ydesk;
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    CatalogItem reference;
    for(auto const& item:LoadDesktopItems())if(Lower(item.name)==L"chatgpt")reference=item;
    assert(!reference.iconSource.empty());
    auto bitmap=LoadShellIconUncached(reference.iconSource,256);auto expected=ReadIconPixels(bitmap);DeleteObject(bitmap);assert(!expected.bgra.empty());
    printf("Apps reference: %s (%dx%d)\n",Utf8(reference.iconSource).c_str(),expected.width,expected.height);
    auto referenceApp=PinFromShortcut(reference.iconSource);
    printf("Reference identity: id=%s target=%s\n",Utf8(referenceApp.appId).c_str(),Utf8(referenceApp.targetPath).c_str());
    bool audit=argc>1 && std::wstring(argv[1])==L"--audit";
    bool installed=argc>1 && std::wstring(argv[1])==L"--installed";
    unsigned checked=0;
    for(auto const& app:ScanRunningApps()) {
        if(Lower(app.name)!=L"chatgpt" && Lower(app.appId).find(L"openai.")==std::wstring::npos)continue;
        auto resolved=ResolveIconApp(app);
        printf("Dock: name=%s id=%s target=%s launch=%s\n",Utf8(app.name).c_str(),Utf8(app.appId).c_str(),Utf8(app.targetPath).c_str(),Utf8(app.launchPath).c_str());
        bitmap=LoadAppIconUncached(resolved,256);auto actual=ReadIconPixels(bitmap);DeleteObject(bitmap);
        bool equal=actual.width==expected.width && actual.height==expected.height && actual.bgra==expected.bgra;
        printf("Dock matches Apps pixels: %s\n",equal?"yes":"no");
        if(!audit)assert(equal);
        auto pinned=resolved;pinned.pinned=true;
        bitmap=LoadAppIcon(pinned,256);actual=ReadIconPixels(bitmap);DeleteObject(bitmap);
        if(!audit)assert(actual.bgra==expected.bgra && actual.width==expected.width && actual.height==expected.height);
        if(installed) {
            wchar_t* local=nullptr;winrt::check_hresult(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&local));
            IconDiskCache production(std::filesystem::path(local)/L"YDesk"/L"icon-cache-v2");CoTaskMemFree(local);
            bitmap=production.Read(AppIconCacheKey(resolved,256));assert(bitmap);
            actual=ReadIconPixels(bitmap);DeleteObject(bitmap);
            assert(actual.bgra==expected.bgra && actual.width==expected.width && actual.height==expected.height);
            puts("PASS installed Dock cache contains the same Apps artwork");
        }
        ++checked;
    }
    assert(checked>0);
    if(!audit)puts("PASS running and pinned ChatGPT use pixel-identical Apps artwork, including cached load");
    winrt::uninit_apartment();
}
