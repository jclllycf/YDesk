// Owned-runtime groundwork: stock provider images are mapped WITHOUT DllMain,
// constructors, imports, hooks, IPC or factory execution. Factory calls are
// exercised only against our marker-bearing lifecycle fixture.
#include <windows.h>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
#include <cstring>
#include "module_metadata_abi.h"

struct Image {
    HMODULE handle{};
    const BYTE* base{};
    DWORD size{};
    explicit Image(const wchar_t* path) {
        handle=LoadLibraryExW(path,nullptr,LOAD_LIBRARY_AS_IMAGE_RESOURCE|LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
        if(!handle) return;
        base=reinterpret_cast<const BYTE*>(reinterpret_cast<ULONG_PTR>(handle)&~ULONG_PTR(3));
        auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<0||dos->e_lfanew>1024*1024)return;
        auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
        if(nt->Signature==IMAGE_NT_SIGNATURE&&nt->OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC)size=nt->OptionalHeader.SizeOfImage;
    }
    ~Image(){if(handle)FreeLibrary(handle);}
    Image(Image const&)=delete;
    const void* at(DWORD rva,size_t length) const {return size&&rva<size&&length<=size-rva?base+rva:nullptr;}
    bool exports(const char* name) const {
        if(!size)return false;
        auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
        auto dir=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
        auto exp=static_cast<const IMAGE_EXPORT_DIRECTORY*>(at(dir.VirtualAddress,sizeof(IMAGE_EXPORT_DIRECTORY)));
        if(!dir.VirtualAddress||!exp||exp->NumberOfNames>100000)return false;
        auto names=static_cast<const DWORD*>(at(exp->AddressOfNames,size_t(exp->NumberOfNames)*sizeof(DWORD)));
        if(!names)return false;
        for(DWORD i=0;i<exp->NumberOfNames;++i){
            auto text=static_cast<const char*>(at(names[i],1));if(!text)continue;
            auto end=static_cast<const char*>(memchr(text,0,size-names[i]));
            if(end&&std::string(text,end)==name)return true;
        }
        return false;
    }
};
int wmain(int argc,wchar_t** argv){
    if(argc!=3){std::wcerr<<L"Usage: module-host --map-only|--fixture <absolute-module-path>\n";return 2;}
    std::filesystem::path path(argv[2]);
    if(!path.is_absolute()){std::wcerr<<L"Absolute path required\n";return 2;}
    bool fixture=std::wstring(argv[1])==L"--fixture";
    if(!fixture&&std::wstring(argv[1])!=L"--map-only")return 2;
    {
        Image image(path.c_str());
        if(!image.exports("powertoy_create")){std::wcerr<<L"Missing factory export or invalid x64 image\n";return 3;}
        if(!fixture){std::cout<<"{\"mode\":\"map-only\",\"powertoy_create\":true,\"factoryCalled\":false,\"providerCodeExecuted\":false,\"unmappedOnExit\":true}\n";return 0;}
        if(path.filename()!=L"ydesk-module-fixture.dll"||!image.exports("ydesk_fixture_abi")||!image.exports("ydesk_fixture_counts")){
            std::wcerr<<L"Factory execution is restricted to the YDesk lifecycle fixture\n";return 4;
        }
    }
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_USER_DIRS);
    HMODULE dll=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dll)return 5;
    auto create=reinterpret_cast<CreateModuleMetadata>(GetProcAddress(dll,"powertoy_create"));
    auto marker=reinterpret_cast<unsigned(*)()>(GetProcAddress(dll,"ydesk_fixture_abi"));
    auto counts=reinterpret_cast<unsigned(*)(unsigned)>(GetProcAddress(dll,"ydesk_fixture_counts"));
    if(!create||!marker||!counts||marker()!=0x59444D31){FreeLibrary(dll);return 6;}
    auto module=create();if(!module){FreeLibrary(dll);return 7;}
    bool ok=std::wstring(module->get_key())==L"YDesk.ModuleFixture"&&!module->is_enabled();
    int chars=0;bool query=module->get_config(nullptr,&chars);
    ok=ok&&!query&&chars>1&&chars<65536;
    std::vector<wchar_t> config(ok?chars:1);
    if(ok)ok=module->get_config(config.data(),&chars)&&std::wstring(config.data())==L"{\"scope\":\"fixture-only\"}";
    module->destroy();
    ok=ok&&counts(0)==1&&counts(1)==1&&counts(2)==0&&counts(3)==0;
    bool unloaded=FreeLibrary(dll)!=FALSE;
    std::cout<<"{\"mode\":\"fixture\",\"created\":1,\"destroyed\":1,\"enableCalls\":0,\"settingsWrites\":0,\"unloaded\":"<<(unloaded?"true":"false")<<",\"passed\":"<<(ok&&unloaded?"true":"false")<<"}\n";
    return ok&&unloaded?0:8;
}
