// Read original icon artwork without executing the application or resampling a Shell thumbnail.
#pragma once
#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <winrt/base.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>
namespace ydesk {
inline int IconResolution(HBITMAP bitmap) {
    BITMAP bm{};
    return bitmap && GetObjectW(bitmap,sizeof(bm),&bm) ? std::min(bm.bmWidth,bm.bmHeight) : 0;
}
inline HBITMAP DecodeIconArtwork(IWICImagingFactory* factory,IWICBitmapDecoder* decoder) {
    UINT count=0; if(FAILED(decoder->GetFrameCount(&count)))return nullptr;
    winrt::com_ptr<IWICBitmapFrameDecode> best; UINT bestSize=0;
    for(UINT i=0;i<std::min(count,256u);++i) {
        winrt::com_ptr<IWICBitmapFrameDecode> frame; UINT w=0,h=0;
        if(FAILED(decoder->GetFrame(i,frame.put())) || FAILED(frame->GetSize(&w,&h)) || !w || !h || w>4096 || h>4096)continue;
        if(std::min(w,h)>bestSize){bestSize=std::min(w,h);best=std::move(frame);}
    }
    if(!best)return nullptr;
    UINT w=0,h=0; best->GetSize(&w,&h);
    winrt::com_ptr<IWICBitmapSource> source=best.as<IWICBitmapSource>();
    if(std::max(w,h)>512) {
        UINT largest=std::max(w,h);w=std::max(1u,w*512/largest);h=std::max(1u,h*512/largest);
        winrt::com_ptr<IWICBitmapScaler> scaler;
        if(FAILED(factory->CreateBitmapScaler(scaler.put())) || FAILED(scaler->Initialize(source.get(),w,h,WICBitmapInterpolationModeFant)))return nullptr;
        source=scaler.as<IWICBitmapSource>();
    }
    winrt::com_ptr<IWICFormatConverter> convert;
    if(FAILED(factory->CreateFormatConverter(convert.put())) || FAILED(convert->Initialize(source.get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return nullptr;
    UINT side=std::max(w,h);
    BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),static_cast<LONG>(side),-static_cast<LONG>(side),1,32,BI_RGB};
    void* pixels=nullptr;auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(bitmap) {
        std::vector<BYTE> decoded(w*h*4);
        if(FAILED(convert->CopyPixels(nullptr,w*4,w*h*4,decoded.data()))){DeleteObject(bitmap);return nullptr;}
        memset(pixels,0,side*side*4);
        for(UINT y=0;y<h;++y)memcpy(static_cast<BYTE*>(pixels)+(((side-h)/2+y)*side+(side-w)/2)*4,decoded.data()+y*w*4,w*4);
    }
    return bitmap;
}
#pragma pack(push,2)
struct IconGroupHeader { WORD reserved,type,count; };
struct IconGroupEntry { BYTE width,height,colors,reserved; WORD planes,bits; DWORD bytes; WORD id; };
#pragma pack(pop)
static_assert(sizeof(IconGroupEntry)==14);
struct IconGroupSelection { int remaining=0; std::wstring name; WORD id=0; bool found=false; };
inline BOOL CALLBACK SelectIconGroup(HMODULE,LPCWSTR,LPWSTR name,LONG_PTR context) {
    auto& selection=*reinterpret_cast<IconGroupSelection*>(context);
    if(selection.remaining-->0)return TRUE;
    if(IS_INTRESOURCE(name))selection.id=LOWORD(reinterpret_cast<ULONG_PTR>(name));else selection.name=name;
    selection.found=true;return FALSE;
}
inline HBITMAP LoadNativeIconArtwork(std::wstring const& path,int index=0) {
    // No network traversal, directory scan, arbitrary sibling assets or executable code.
    if(path.empty() || path.rfind(L"\\\\",0)==0)return nullptr;
    auto ext=std::filesystem::path(path).extension().wstring();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](wchar_t c){return static_cast<wchar_t>(towlower(c));});
    if(ext!=L".ico" && ext!=L".png" && ext!=L".exe" && ext!=L".dll" && ext!=L".icl")return nullptr;
    winrt::com_ptr<IWICImagingFactory> factory;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.put()))))return nullptr;
    if(ext==L".ico" || ext==L".png") {
        winrt::com_ptr<IWICBitmapDecoder> decoder;
        if(FAILED(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,decoder.put())))return nullptr;
        return DecodeIconArtwork(factory.get(),decoder.get());
    }
    HMODULE module=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_AS_DATAFILE|LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if(!module)return nullptr;
    IconGroupSelection selection; selection.remaining=index;
    if(index<0 && index>=-65535){selection.id=static_cast<WORD>(-index);selection.found=true;}
    else if(index>=0)EnumResourceNamesW(module,RT_GROUP_ICON,SelectIconGroup,reinterpret_cast<LONG_PTR>(&selection));
    HBITMAP best=nullptr;
    if(selection.found) {
        auto name=selection.name.empty()?MAKEINTRESOURCEW(selection.id):selection.name.c_str();
        HRSRC group=FindResourceW(module,name,RT_GROUP_ICON);
        DWORD bytes=group?SizeofResource(module,group):0;
        auto data=group?static_cast<BYTE const*>(LockResource(LoadResource(module,group))):nullptr;
        IconGroupHeader header{};
        if(data && bytes>=sizeof(header)) {
            memcpy(&header,data,sizeof(header));
            if(header.reserved==0 && header.type==1 && header.count<=256 && bytes>=sizeof(header)+header.count*sizeof(IconGroupEntry)) {
                std::vector<IconGroupEntry> entries(header.count);
                memcpy(entries.data(),data+sizeof(header),entries.size()*sizeof(IconGroupEntry));
                std::stable_sort(entries.begin(),entries.end(),[](auto const& a,auto const& b){
                    auto rank=[](auto const& e){return std::min(e.width?e.width:256,e.height?e.height:256)*64+std::min<WORD>(32,e.bits);};
                    return rank(a)>rank(b);
                });
                for(auto const& entry:entries) {
                    HRSRC resource=FindResourceW(module,MAKEINTRESOURCEW(entry.id),RT_ICON);
                    DWORD size=resource?SizeofResource(module,resource):0;
                    auto content=resource?static_cast<BYTE const*>(LockResource(LoadResource(module,resource))):nullptr;
                    if(!content || !size || size>16*1024*1024)continue;
                    // WIC's ICO decoder handles PNG and legacy DIB+mask frames consistently.
                    std::vector<BYTE> ico(22+size,0); WORD type=1,count=1;DWORD offset=22;
                    memcpy(ico.data()+2,&type,2);memcpy(ico.data()+4,&count,2);
                    memcpy(ico.data()+6,&entry,8);memcpy(ico.data()+14,&size,4);memcpy(ico.data()+18,&offset,4);
                    memcpy(ico.data()+22,content,size);
                    winrt::com_ptr<IStream> stream;stream.attach(SHCreateMemStream(ico.data(),static_cast<UINT>(ico.size())));
                    winrt::com_ptr<IWICBitmapDecoder> decoder;
                    if(stream && SUCCEEDED(factory->CreateDecoderFromStream(stream.get(),nullptr,WICDecodeMetadataCacheOnLoad,decoder.put())))
                        best=DecodeIconArtwork(factory.get(),decoder.get());
                    if(best)break;
                }
            }
        }
    }
    FreeLibrary(module);return best;
}
struct ShortcutIconSource { std::wstring path; int index=0; bool explicitIcon=false; };
inline ShortcutIconSource ResolveShortcutIcon(std::wstring const& path) {
    ShortcutIconSource source;
    winrt::com_ptr<IShellLinkW> link;
    if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(link.put()))))return source;
    auto persist=link.as<IPersistFile>();if(FAILED(persist->Load(path.c_str(),STGM_READ)))return source;
    wchar_t raw[32768]{},expanded[32768]{};
    if(SUCCEEDED(link->GetIconLocation(raw,ARRAYSIZE(raw),&source.index)) && raw[0])source.explicitIcon=true;
    else {source.index=0;link->GetPath(raw,ARRAYSIZE(raw),nullptr,SLGP_RAWPATH);}
    if(raw[0] && ExpandEnvironmentStringsW(raw,expanded,ARRAYSIZE(expanded))<=ARRAYSIZE(expanded))source.path=expanded;
    return source;
}
}
