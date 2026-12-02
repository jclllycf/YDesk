#pragma once

#include "apps_catalog.h"

#include <ole2.h>
#include <functional>
#include <iterator>

namespace ydesk {

inline bool ShowFilesOnWindowsDesktop() {
    return GetPrivateProfileIntW(L"desktop", L"files_on_desktop", 0, SettingsPath().c_str()) != 0;
}

inline bool ShowAppsOnWindowsDesktop() {
    const auto path = SettingsPath();
    return GetPrivateProfileIntW(L"desktop", L"apps_on_desktop", 0, path.c_str()) != 0;
}

inline bool IsDesktopApplication(CatalogItem const& item) { return item.group == kShortcuts; }

inline std::vector<CatalogItem> SelectDesktopIcons(std::vector<CatalogItem> items, bool apps, bool files) {
    std::erase_if(items, [=](CatalogItem const& item) { return IsDesktopApplication(item) ? !apps : !files; });
    std::stable_sort(items.begin(), items.end(), [](CatalogItem const& a, CatalogItem const& b) {
        int order = StrCmpLogicalW(a.name.c_str(), b.name.c_str());
        return order != 0 ? order < 0 : _wcsicmp(a.launch.c_str(), b.launch.c_str()) < 0;
    });
    return items;
}

inline std::filesystem::path DesktopStackFolder() {
    return std::filesystem::path(SettingsPath()).parent_path() / L"Desktop Files";
}

inline std::filesystem::path PersonalDesktopFolder() {
    PWSTR path = nullptr;
    std::filesystem::path folder;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, KF_FLAG_DEFAULT, nullptr, &path))) folder = path;
    CoTaskMemFree(path);
    return folder;
}

inline bool DirectChildOf(std::filesystem::path const& path, std::filesystem::path const& folder) {
    if (folder.empty() || !path.is_absolute() || path.filename().empty()) return false;
    auto parent = path.parent_path().wstring();
    return CompareStringOrdinal(parent.c_str(), -1, folder.c_str(), -1, TRUE) == CSTR_EQUAL &&
        path.filename() != L"." && path.filename() != L"..";
}

inline bool CanStoreDesktopFile(std::wstring const& file, std::filesystem::path const& desktop) {
    if (!DirectChildOf(std::filesystem::path(file), desktop)) return false;
    DWORD attr = GetFileAttributesW(file.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM));
}

inline std::vector<CatalogItem> LoadDesktopStackItems(std::vector<std::wstring> const& folders = DesktopFolders()) {
    auto items = LoadDesktopItems({DesktopStackFolder().wstring()}, false);
    if (!ShowFilesOnWindowsDesktop()) {
        auto desktop = LoadDesktopItems(folders, false);
        std::erase_if(desktop, IsDesktopApplication);
        items.insert(items.end(), std::make_move_iterator(desktop.begin()), std::make_move_iterator(desktop.end()));
    }
    std::stable_sort(items.begin(), items.end(), [](CatalogItem const& a, CatalogItem const& b) {
        if (a.group != b.group) return a.group < b.group;
        return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    return items;
}

inline bool MoveDesktopStackFiles(HWND owner, std::vector<std::wstring> const& files, bool toStack,
                                 std::filesystem::path const& desktop = PersonalDesktopFolder(),
                                 std::filesystem::path const& shelf = DesktopStackFolder()) {
    if (desktop.empty() || files.empty()) return false;
    if (toStack && !CreateDirectoryW(shelf.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    DWORD attr = GetFileAttributesW(shelf.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    auto const& destination = toStack ? shelf : desktop;
    auto const& source = toStack ? desktop : shelf;
    winrt::com_ptr<IFileOperation> operation;
    winrt::com_ptr<IShellItem> folder;
    if (FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(operation.put()))) ||
        FAILED(SHCreateItemFromParsingName(destination.c_str(), nullptr, IID_PPV_ARGS(folder.put()))) ||
        FAILED(operation->SetOwnerWindow(owner)) ||
        FAILED(operation->SetOperationFlags(FOF_RENAMEONCOLLISION | FOF_NOCONFIRMMKDIR))) return false;
    for (auto const& path : files) {
        winrt::com_ptr<IShellItem> item;
        if (!CanStoreDesktopFile(path, source) ||
            FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(item.put()))) ||
            FAILED(operation->MoveItem(item.get(), folder.get(), nullptr, nullptr))) return false;
    }
    if (FAILED(operation->PerformOperations())) return false;
    BOOL aborted = FALSE;
    if (FAILED(operation->GetAnyOperationsAborted(&aborted)) || aborted) return false;
    return std::none_of(files.begin(), files.end(), [](auto const& path) {
        return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    });
}

// The registered targets accept Windows desktop items only, and offer a move only
// while the pointer is over the folder. The source retains ownership until Drop.
class DesktopFileDrop : public winrt::implements<DesktopFileDrop, ::IDropTarget> {
public:
    using Hit = std::function<bool(POINT)>;
    using Highlight = std::function<void(POINT, bool)>;
    using Moved = std::function<void()>;

    DesktopFileDrop(HWND owner, Hit hit, Highlight highlight, Moved moved,
                    std::filesystem::path desktop = PersonalDesktopFolder(), std::filesystem::path shelf = DesktopStackFolder())
        : m_owner(owner), m_hit(std::move(hit)), m_highlight(std::move(highlight)), m_moved(std::move(moved)),
          m_desktop(std::move(desktop)), m_shelf(std::move(shelf)) {}

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) noexcept override {
        try { m_files = Paths(data); }
        catch (...) { m_files.clear(); }
        return DragOver(keys, at, effect);
    }

    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL at, DWORD* effect) noexcept override {
        POINT pos{at.x, at.y};
        try {
            bool accepts = (*effect & DROPEFFECT_MOVE) && !(keys & (MK_CONTROL | MK_ALT)) && !m_files.empty() && m_hit(pos);
            *effect = accepts ? DROPEFFECT_MOVE : DROPEFFECT_NONE;
            m_highlight(pos, accepts);
        } catch (...) { *effect = DROPEFFECT_NONE; }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragLeave() noexcept override {
        m_files.clear();
        try { m_highlight({}, false); } catch (...) {}
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) noexcept override {
        DragOver(keys, at, effect);
        auto files = std::move(m_files);
        DragLeave();
        if (*effect != DROPEFFECT_MOVE) return S_OK;
        // The target performs the entire move. The source must never delete the
        // old paths after the operation, even if only part of the drop succeeded.
        *effect = DROPEFFECT_NONE;
        SetDropEffect(data, CFSTR_PERFORMEDDROPEFFECT, DROPEFFECT_NONE);
        bool success = false;
        try {
            success = MoveDesktopStackFiles(m_owner, files, true, m_desktop, m_shelf);
            m_moved();
        } catch (...) {}
        if (success) SetDropEffect(data, CFSTR_LOGICALPERFORMEDDROPEFFECT, DROPEFFECT_MOVE);
        else {
            MessageBoxW(m_owner, ToolText(L"Some items could not be moved. Check the desktop and the status bar folder.",
                L"部分项目无法移动。请查看桌面和状态栏文件栏。"), L"YDesk", MB_OK | MB_ICONWARNING);
        }
        return S_OK;
    }

private:
    static void SetDropEffect(IDataObject* data, wchar_t const* name, DWORD effect) noexcept {
        CLIPFORMAT type = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(name));
        if (!data || !type) return;
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(effect));
        if (!memory) return;
        if (auto bytes = GlobalLock(memory)) {
            memcpy(bytes, &effect, sizeof(effect));
            GlobalUnlock(memory);
            FORMATETC format{type, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
            STGMEDIUM medium{};
            medium.tymed = TYMED_HGLOBAL;
            medium.hGlobal = memory;
            if (SUCCEEDED(data->SetData(&format, &medium, TRUE))) return;
        }
        GlobalFree(memory);
    }

    std::vector<std::wstring> Paths(IDataObject* data) const {
        FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM medium{};
        if (!data || FAILED(data->GetData(&format, &medium))) return {};
        struct Release { STGMEDIUM& value; ~Release() { ReleaseStgMedium(&value); } } release{medium};
        auto drop = static_cast<HDROP>(medium.hGlobal);
        std::vector<std::wstring> result;
        UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            UINT size = DragQueryFileW(drop, i, nullptr, 0);
            if (!size) return {};
            std::wstring path(size + 1, L'\0');
            if (DragQueryFileW(drop, i, path.data(), size + 1) != size) return {};
            path.resize(size);
            if (!CanStoreDesktopFile(path, m_desktop)) return {};
            result.push_back(std::move(path));
        }
        return result;
    }

    HWND m_owner;
    Hit m_hit;
    Highlight m_highlight;
    Moved m_moved;
    std::filesystem::path m_desktop, m_shelf;
    std::vector<std::wstring> m_files;
};

}  // namespace ydesk
