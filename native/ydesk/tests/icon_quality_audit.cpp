#define YDESK_PREVIEW 1
#include "../src/apps_catalog.h"
#include <wincodec.h>
#include <cstdio>
bool Save(HBITMAP b,std::filesystem::path const& path) {
    winrt::com_ptr<IWICImagingFactory> w; if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(w.put()))))return false;
    winrt::com_ptr<IWICBitmap> source; if(FAILED(w->CreateBitmapFromHBITMAP(b,nullptr,WICBitmapUsePremultipliedAlpha,source.put())))return false;
    winrt::com_ptr<IWICStream> stream; w->CreateStream(stream.put()); if(FAILED(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE)))return false;
    winrt::com_ptr<IWICBitmapEncoder> encoder; w->CreateEncoder(GUID_ContainerFormatPng,nullptr,encoder.put());
    if(FAILED(encoder->Initialize(stream.get(),WICBitmapEncoderNoCache)))return false;
    winrt::com_ptr<IWICBitmapFrameEncode> frame; encoder->CreateNewFrame(frame.put(),nullptr); frame->Initialize(nullptr);
    if(FAILED(frame->WriteSource(source.get(),nullptr)))return false;
    return SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}
int wmain(int argc,wchar_t**) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    auto root=ydesk::YDeskDataDir();
    for(auto const& item:argc>1?ydesk::LoadInstalledApps():ydesk::LoadDesktopItems()) {
        auto name=ydesk::Lower(item.name);
        bool chosen=false; for(auto term:{L"bongo",L"balatro",L"comfy",L"clash",L"cheat",L"chatgpt",L"blender",L"imdisk",L"ds bot",L"chrome",L"claude"})if(name.find(term)!=std::wstring::npos)chosen=true;
        if(!chosen)continue;
        HBITMAP b=ydesk::LoadShellIconUncached(item.iconSource,256); auto px=ydesk::ReadIconPixels(b);
        printf("%s\t%dx%d\n",ydesk::Utf8(item.name).c_str(),px.width,px.height);
        if(b){Save(b,root/(item.name+L".png"));DeleteObject(b);}
    }
    winrt::uninit_apartment();
}
