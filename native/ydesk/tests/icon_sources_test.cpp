#define YDESK_PREVIEW 1
#include "../src/apps_catalog.h"
#include <cassert>
#include <fstream>
#include <cstdio>
using namespace ydesk;
void WriteIco(std::filesystem::path const& path,std::vector<int> sizes,uint32_t color) {
    std::vector<std::vector<BYTE>> images;
    for(int size:sizes) {
        int mask=((size+31)/32)*4*size;
        std::vector<BYTE> image(40+size*size*4+mask,0);
        BITMAPINFOHEADER h{40,size,size*2,1,32,BI_RGB};memcpy(image.data(),&h,40);
        for(int n=0;n<size*size;++n)memcpy(image.data()+40+n*4,&color,4);
        images.push_back(std::move(image));
    }
    WORD type=1,count=static_cast<WORD>(sizes.size());
    DWORD offset=6+16*count;std::vector<BYTE> bytes(offset,0);
    memcpy(bytes.data()+2,&type,2);memcpy(bytes.data()+4,&count,2);
    for(size_t i=0;i<sizes.size();++i) {
        auto p=bytes.data()+6+i*16; p[0]=p[1]=static_cast<BYTE>(sizes[i]);WORD planes=1,bits=32;
        DWORD size=static_cast<DWORD>(images[i].size());memcpy(p+4,&planes,2);memcpy(p+6,&bits,2);memcpy(p+8,&size,4);memcpy(p+12,&offset,4);offset+=size;
    }
    std::ofstream out(path,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<char*>(bytes.data()),bytes.size());
    for(auto const& image:images)out.write(reinterpret_cast<char const*>(image.data()),image.size());
}
int wmain() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto root=YDeskDataDir();auto icon=root/L"quality-fixture.ico";
    LabSettingsPath() = (root / L"icon-test-settings.ini").wstring();
    WriteIco(icon,{16,256,48},0x8000FF00);
    auto b=LoadNativeIconArtwork(icon.wstring());assert(IconResolution(b)==256);
    auto px=ReadIconPixels(b);auto center=px.At(128,128);DeleteObject(b);
    assert((center>>24)==128 && ((center>>8)&255)>=127 && ((center>>8)&255)<=129); // premultiplied alpha
    winrt::com_ptr<IShellLinkW> link;winrt::check_hresult(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(link.put())));
    wchar_t self[32768]{};GetModuleFileNameW(nullptr,self,ARRAYSIZE(self));link->SetPath(self);link->SetIconLocation(icon.c_str(),0);
    auto shortcut=root/L"quality-fixture.lnk";winrt::check_hresult(link.as<IPersistFile>()->Save(shortcut.c_str(),TRUE));
    auto app=PinFromShortcut(shortcut); auto key=AppIconCacheKey(app,256);
    b=LoadAppIcon(app,256);assert(IconResolution(b)==256);DeleteObject(b);
    // All three callers share the provider and preserve the explicitly chosen shortcut icon.
    b=LoadShellIcon(shortcut.wstring(),256);assert(IconResolution(b)==256);DeleteObject(b);
    WriteIco(icon,{32},0xFF0000FF);
    auto time=std::filesystem::last_write_time(icon);std::filesystem::last_write_time(icon,time+std::chrono::seconds(5));
    assert(AppIconCacheKey(app,256)!=key);
    b=LoadShellIcon(shortcut.wstring(),256);assert(IconResolution(b)==32);px=ReadIconPixels(b);assert(px.At(16,16)==0xFF0000FF);DeleteObject(b);
    auto broken=root/L"broken.ico";{std::ofstream out(broken);out<<"not an image";}
    assert(!LoadNativeIconArtwork(broken.wstring()));
    WriteIco(icon,{256},0xFFFFFFFF);b=LoadNativeIconArtwork(icon.wstring());px=ReadIconPixels(b);assert(px.At(16,16)==0xFFFFFFFF);DeleteObject(b);
    auto custom = root / L"custom-fixture.ico";
    WriteIco(custom, {48, 256}, 0xFF00FFFF);
    auto keyName = AppIconOverrideKey(app);
    assert(WritePrivateProfileStringW(L"artwork", keyName.c_str(), custom.c_str(), AppIconOverridePath().c_str()));
    for (auto iconSource : {L"auto", L"shell"}) {
        assert(WritePrivateProfileStringW(L"icons", L"source", iconSource, SettingsPath().c_str()));
        b = LoadAppIcon(app, 256);
        assert(IconResolution(b) == 256);
        px = ReadIconPixels(b); DeleteObject(b);
        assert(px.At(128, 128) == 0xFF00FFFF);
    }
    assert(WritePrivateProfileStringW(L"artwork", keyName.c_str(), nullptr, AppIconOverridePath().c_str()));
    assert(WritePrivateProfileStringW(L"icons", L"source", L"auto", SettingsPath().c_str()));
    b = LoadAppIcon(app, 256);
    px = ReadIconPixels(b); DeleteObject(b);
    assert(px.At(128, 128) == 0xFFFFFFFF);
    puts("PASS original largest ICO frame, premultiplied alpha, explicit shortcut artwork, shared provider, source-change invalidation, malformed input, legitimate white artwork");
    puts("PASS user artwork overrides both source modes and reset returns to automatic artwork");
    winrt::uninit_apartment();
}
