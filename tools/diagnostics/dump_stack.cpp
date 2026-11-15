// Offline minidump stack reader. Never attaches to or changes a live process.
#include <windows.h>
#include <dbghelp.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

static BYTE* data;
struct Range { DWORD64 start, size, offset; };
static std::vector<Range> ranges;
struct Image { DWORD64 base; std::vector<BYTE> bytes; };
static std::vector<Image> images;
static BOOL CALLBACK ReadDump(HANDLE, DWORD64 at, PVOID out, DWORD n, LPDWORD read) {
    for (auto r : ranges) if (at >= r.start && at - r.start < r.size) {
        *read = static_cast<DWORD>(std::min<DWORD64>(n, r.size - (at - r.start)));
        memcpy(out, data + r.offset + at - r.start, *read); return *read == n;
    }
    for (auto const& im : images) if (at >= im.base && at-im.base < im.bytes.size()) {
        *read=static_cast<DWORD>(std::min<DWORD64>(n,im.bytes.size()-(at-im.base)));
        memcpy(out,im.bytes.data()+at-im.base,*read);return *read==n;
    }
    *read = 0; return FALSE;
}
static DWORD64 CALLBACK ModuleBase(HANDLE, DWORD64 pc) { for(auto const& i:images)if(pc>=i.base&&pc-i.base<i.bytes.size())return i.base;return 0; }
static PVOID CALLBACK FunctionTable(HANDLE, DWORD64 pc) {
    for(auto& im:images)if(pc>=im.base&&pc-im.base<im.bytes.size()){
        auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(im.bytes.data());auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(im.bytes.data()+dos->e_lfanew);
        auto d=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];if(!d.VirtualAddress)return nullptr;
        auto table=reinterpret_cast<RUNTIME_FUNCTION*>(im.bytes.data()+d.VirtualAddress);
        for(size_t i=0;i<d.Size/sizeof(RUNTIME_FUNCTION);++i)if(pc-im.base>=table[i].BeginAddress&&pc-im.base<table[i].EndAddress)return &table[i];
    }
    return nullptr;
}
template<class T> T* Stream(ULONG kind) {
    MINIDUMP_DIRECTORY* dir = nullptr; void* p = nullptr; ULONG n = 0;
    return MiniDumpReadDumpStream(data, kind, &dir, &p, &n) ? static_cast<T*>(p) : nullptr;
}
int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    HANDLE file = CreateFileW(argv[1], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 3;
    HANDLE map = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    data = static_cast<BYTE*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0));
    if (!data || reinterpret_cast<MINIDUMP_HEADER*>(data)->Signature != MINIDUMP_SIGNATURE) return 4;
    if (auto m = Stream<MINIDUMP_MEMORY_LIST>(MemoryListStream))
        for (ULONG i = 0; i < m->NumberOfMemoryRanges; ++i) ranges.push_back({m->MemoryRanges[i].StartOfMemoryRange,m->MemoryRanges[i].Memory.DataSize,m->MemoryRanges[i].Memory.Rva});
    if (auto m = Stream<MINIDUMP_MEMORY64_LIST>(Memory64ListStream)) {
        auto offset = m->BaseRva;
        for (ULONG64 i = 0; i < m->NumberOfMemoryRanges; ++i) { auto r=m->MemoryRanges[i]; ranges.push_back({r.StartOfMemoryRange,r.DataSize,offset}); offset += r.DataSize; }
    }
    if (auto t = Stream<MINIDUMP_THREAD_LIST>(ThreadListStream))
        for (ULONG i = 0; i < t->NumberOfThreads; ++i) { auto r=t->Threads[i].Stack; ranges.push_back({r.StartOfMemoryRange,r.Memory.DataSize,r.Memory.Rva}); }
    HANDLE session = reinterpret_cast<HANDLE>(0x59444B59);
    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS | SYMOPT_IGNORE_NT_SYMPATH);
    if (!SymInitializeW(session, argv[2], FALSE)) return 5;
    auto mods=Stream<MINIDUMP_MODULE_LIST>(ModuleListStream);
    for (ULONG i=0; mods && i<mods->NumberOfModules; ++i) {
        auto& m=mods->Modules[i]; auto s=reinterpret_cast<MINIDUMP_STRING*>(data+m.ModuleNameRva);
        std::filesystem::path path(std::wstring(s->Buffer,s->Length/2));
        if (!std::filesystem::exists(path)) { auto alt=std::filesystem::path(argv[2])/path.filename(); if(std::filesystem::exists(alt))path=alt; }
        if(FILE* f=_wfopen(path.c_str(),L"rb")) {
            fseek(f,0,SEEK_END);auto size=ftell(f);rewind(f);std::vector<BYTE> raw(size);fread(raw.data(),1,size,f);fclose(f);
            auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(raw.data());auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(raw.data()+dos->e_lfanew);
            if(nt->OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC && nt->OptionalHeader.SizeOfImage==m.SizeOfImage && nt->FileHeader.TimeDateStamp==m.TimeDateStamp){
                Image im{m.BaseOfImage,std::vector<BYTE>(m.SizeOfImage)};memcpy(im.bytes.data(),raw.data(),nt->OptionalHeader.SizeOfHeaders);
                auto sec=IMAGE_FIRST_SECTION(nt);for(unsigned j=0;j<nt->FileHeader.NumberOfSections;++j)if(sec[j].SizeOfRawData)memcpy(im.bytes.data()+sec[j].VirtualAddress,raw.data()+sec[j].PointerToRawData,sec[j].SizeOfRawData);
                images.push_back(std::move(im));
            }
        }
        SymLoadModuleExW(session,nullptr,path.c_str(),nullptr,m.BaseOfImage,m.SizeOfImage,nullptr,0);
    }
    auto e=Stream<MINIDUMP_EXCEPTION_STREAM>(ExceptionStream);
    if(!e) return 6;
    CONTEXT ctx{}; memcpy(&ctx,data+e->ThreadContext.Rva,std::min<size_t>(sizeof ctx,e->ThreadContext.DataSize));
    printf("thread=%u exception=0x%08x RIP=0x%llx RSP=0x%llx; matching PE images=%zu\n",e->ThreadId,e->ExceptionRecord.ExceptionCode,ctx.Rip,ctx.Rsp,images.size());
    STACKFRAME64 frame{};frame.AddrPC={ctx.Rip,0,AddrModeFlat};frame.AddrStack={ctx.Rsp,0,AddrModeFlat};frame.AddrFrame={ctx.Rbp,0,AddrModeFlat};
    for(unsigned i=0;i<320;++i) {
        if(!StackWalk64(IMAGE_FILE_MACHINE_AMD64,session,nullptr,&frame,&ctx,ReadDump,FunctionTable,ModuleBase,nullptr)||!frame.AddrPC.Offset)break;
        DWORD64 pc=frame.AddrPC.Offset; std::wstring name=L"?";DWORD64 base=0;
        for(ULONG j=0;mods && j<mods->NumberOfModules;++j){auto& m=mods->Modules[j];if(pc>=m.BaseOfImage&&pc<m.BaseOfImage+m.SizeOfImage){auto s=reinterpret_cast<MINIDUMP_STRING*>(data+m.ModuleNameRva);name=std::filesystem::path(std::wstring(s->Buffer,s->Length/2)).filename().wstring();base=m.BaseOfImage;break;}}
        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO)+2048]{};auto sym=reinterpret_cast<SYMBOL_INFO*>(buffer);sym->SizeOfStruct=sizeof(SYMBOL_INFO);sym->MaxNameLen=2047;DWORD64 disp=0;
        bool found=SymFromAddr(session,pc,&disp,sym);
        printf("%02u %ls+0x%llx %s+0x%llx [sp=%llx]\n",i,name.c_str(),pc-base,found?sym->Name:"?",disp,frame.AddrStack.Offset);
    }
    SymCleanup(session);UnmapViewOfFile(data);CloseHandle(map);CloseHandle(file);
}
