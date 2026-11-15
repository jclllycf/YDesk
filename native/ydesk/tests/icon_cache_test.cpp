#define YDESK_PREVIEW 1
#include "../src/apps_catalog.h"
#include <cassert>
#include <cstdio>
int wmain() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto root=ydesk::YDeskDataDir()/L"cache-fixture";
    ydesk::IconDiskCache cache(root);
    auto items=ydesk::LoadDesktopItems();
    assert(!items.empty());
    std::vector<std::wstring> keys;
    auto start=std::chrono::steady_clock::now(); unsigned loaded=0;
    for(auto const& item:items) {
        if(loaded==32)break;
        auto bitmap=ydesk::LoadShellIconUncached(item.iconSource,256);
        if(!bitmap)continue;
        auto key=ydesk::IconDiskCache::Key(item.iconSource,256);
        auto original=ydesk::ReadIconPixels(bitmap);
        cache.Write(key,bitmap); DeleteObject(bitmap);
        auto hit=cache.Read(key); assert(hit);
        auto read=ydesk::ReadIconPixels(hit); DeleteObject(hit);
        assert(read.width==original.width && read.height==original.height && read.bgra==original.bgra);
        assert(!cache.Read(key+L"different"));
        keys.push_back(key);++loaded;
    }
    auto cold=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();start=std::chrono::steady_clock::now();
    for(auto const& key:keys){auto hit=cache.Read(key);assert(hit);DeleteObject(hit);}
    auto warm=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    // Damaged cache files are misses, never partially initialized icon pixels.
    for(auto const& entry:std::filesystem::directory_iterator(root)) {
        std::ofstream broken(entry.path(),std::ios::binary|std::ios::trunc);broken<<"bad";
    }
    for(auto const& key:keys)assert(!cache.Read(key));
    printf("PASS %u pixel-identical cached icons, key isolation, truncated-file rejection; extraction+write=%.3f ms, warm reads=%.3f ms\n",loaded,cold,warm);
    winrt::uninit_apartment();
}
