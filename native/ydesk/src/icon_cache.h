// Bounded disk cache of normalized icon pixels; no resident decoded-image cache.
#pragma once
#include "app_icons.h"
#include <filesystem>
#include <fstream>
#include <mutex>
#include <chrono>
namespace ydesk {
class IconDiskCache {
public:
    explicit IconDiskCache(std::filesystem::path root) : m_root(std::move(root)) {}
    static std::wstring Key(std::wstring const& source,int size) {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        GetFileAttributesExW(source.c_str(),GetFileExInfoStandard,&data);
        // Namespace targets/shortcut target changes have no reliable file stamp:
        // expire within a day even when the shortcut itself did not change.
        auto day=std::chrono::duration_cast<std::chrono::hours>(std::chrono::system_clock::now().time_since_epoch()).count()/24;
        return source+L"|"+std::to_wstring(size)+L"|"+std::to_wstring(data.ftLastWriteTime.dwHighDateTime)+L":"+
            std::to_wstring(data.ftLastWriteTime.dwLowDateTime)+L"|"+std::to_wstring(day);
    }
    HBITMAP Read(std::wstring const& key) {
        std::lock_guard lock(m_lock);
        std::ifstream in(Path(key),std::ios::binary);
        Header h{};
        if(!in.read(reinterpret_cast<char*>(&h),sizeof(h)) || h.magic!=0x59494331 || h.chars!=key.size() ||
           h.chars>32768 || h.width<1 || h.height<1 || h.width>512 || h.height>512) return nullptr;
        std::wstring stored(h.chars,L'\0');
        if(!in.read(reinterpret_cast<char*>(stored.data()),h.chars*sizeof(wchar_t)) || stored!=key) return nullptr;
        BITMAPINFO info{}; info.bmiHeader={sizeof(BITMAPINFOHEADER),static_cast<LONG>(h.width),-static_cast<LONG>(h.height),1,32,BI_RGB};
        void* bits=nullptr;
        HBITMAP bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(bitmap && !in.read(static_cast<char*>(bits),static_cast<size_t>(h.width)*h.height*4)) {DeleteObject(bitmap);return nullptr;}
        return bitmap;
    }
    void Write(std::wstring const& key,HBITMAP bitmap) {
        auto px=ReadIconPixels(bitmap);
        if(px.width<1 || px.height<1 || px.width>512 || px.height>512 || key.size()>32768) return;
        std::lock_guard lock(m_lock);
        std::error_code ec; std::filesystem::create_directories(m_root,ec); if(ec)return;
        auto path=Path(key), tmp=path; tmp+=L".tmp";
        Header h{0x59494331,static_cast<uint32_t>(key.size()),static_cast<uint32_t>(px.width),static_cast<uint32_t>(px.height)};
        std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
        out.write(reinterpret_cast<char*>(&h),sizeof(h));
        out.write(reinterpret_cast<char const*>(key.data()),key.size()*sizeof(wchar_t));
        out.write(reinterpret_cast<char const*>(px.bgra.data()),px.bgra.size()*4);
        out.close(); if(!out.good())return;
        MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING);
        // Only our .yic files under the dedicated cache directory are pruned.
        if(++m_writes%16!=1)return;
        struct Entry { std::wstring name; uint64_t written, size; };
        std::vector<Entry> entries;
        uint64_t bytes = 0;
        WIN32_FIND_DATAW data{};
        auto search = FindFirstFileW((m_root / L"*.yic").c_str(), &data);
        if (search == INVALID_HANDLE_VALUE) return;
        do {
            if ((data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
                !std::wstring_view(data.cFileName).ends_with(L".yic")) continue;
            auto size = static_cast<uint64_t>(data.nFileSizeHigh) << 32 | data.nFileSizeLow;
            auto written = static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32 | data.ftLastWriteTime.dwLowDateTime;
            bytes += size;
            entries.push_back({data.cFileName, written, size});
        } while (FindNextFileW(search, &data));
        FindClose(search);
        constexpr uint64_t maxBytes = 64 * 1024 * 1024;
        size_t left = entries.size();
        if (left <= 256 && bytes <= maxBytes) return;
        std::sort(entries.begin(), entries.end(), [](auto const& a, auto const& b) { return a.written < b.written; });
        for (auto const& entry : entries) {
            if (left <= 256 && bytes <= maxBytes) break;
            if (std::filesystem::remove(m_root / entry.name, ec)) { bytes -= entry.size; --left; }
        }
    }
private:
    struct Header { uint32_t magic,chars,width,height; };
    std::filesystem::path Path(std::wstring const& key) const {
        uint64_t hash=14695981039346656037ull;
        for(wchar_t ch:key){hash^=static_cast<uint16_t>(ch);hash*=1099511628211ull;}
        return m_root/(std::to_wstring(hash)+L".yic");
    }
    std::filesystem::path m_root;
    std::mutex m_lock;
    unsigned m_writes=0;
};
}
