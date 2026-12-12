// YDesk mod: Modern folder picker. Programs that still call the classic "Browse For Folder" tree dialog
// (SHBrowseForFolderW) get the modern folder picker (IFileOpenDialog with FOS_PICKFOLDERS) instead.
// Written from the behaviour only. Compatibility points handled here:
//  - the program's BROWSEINFO callback is called with BFFM_INITIALIZED so that programs which set their start folder
//    with BFFM_SETSELECTION keep working (a hidden window receives those messages);
//  - the display name buffer and the returned item id list are filled like the original;
//  - anything this dialog cannot represent (computers/printers/files, hosted edit-box options we cannot honour,
//    any failure) falls through to the original dialog.
#include "../mod_runtime.h"
#include "../folderpicker_rules.h"
#include "../game_process_policy.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <string>

namespace {
using SHBrowseForFolderW_t = PIDLIST_ABSOLUTE(WINAPI*)(LPBROWSEINFOW);
SHBrowseForFolderW_t g_original = nullptr;
thread_local bool t_inside = false;
std::wstring g_config, g_image;

struct Fake { std::wstring selection; };

LRESULT CALLBACK FakeProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    auto* fake = reinterpret_cast<Fake*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (message) {
    case BFFM_SETSELECTIONW: // wParam TRUE: lParam is a path string; FALSE: lParam is an item id list
        if (fake && wp && lp) fake->selection = reinterpret_cast<wchar_t const*>(lp); else if (fake && lp) {
            wchar_t path[MAX_PATH]{}; if (SHGetPathFromIDListW(reinterpret_cast<PCIDLIST_ABSOLUTE>(lp), path)) fake->selection = path; }
        return 1;
    case BFFM_SETSELECTIONA: if (fake && wp && lp) { int n = MultiByteToWideChar(CP_ACP, 0, reinterpret_cast<char const*>(lp), -1, nullptr, 0); std::wstring w(n > 0 ? n - 1 : 0, L'\0'); if (n > 1) MultiByteToWideChar(CP_ACP, 0, reinterpret_cast<char const*>(lp), -1, w.data(), n); fake->selection = w; }
        return 1;
    case BFFM_ENABLEOK: case BFFM_SETSTATUSTEXTW: case BFFM_SETSTATUSTEXTA: case BFFM_SETOKTEXT: case BFFM_SETEXPANDED: return 0;
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}

PIDLIST_ABSOLUTE WINAPI Hook(LPBROWSEINFOW bi) {
    if (!bi || t_inside || !g_original) return g_original ? g_original(bi) : nullptr;
    // Respect a newly saved exclusion even when this application already has the adapter loaded.
    if (ydesk::folderpicker_rules::Matches(ydesk::folderpicker_rules::Read(g_config, L"folderpicker", L"exclude"),
        ydesk::game_policy::ImageName(g_image), g_image)) return g_original(bi);
    // Options the folder picker cannot do: leave them to the classic dialog.
    constexpr UINT unsupported = BIF_BROWSEFORCOMPUTER | BIF_BROWSEFORPRINTER | BIF_BROWSEINCLUDEFILES | BIF_SHAREABLE | BIF_BROWSEINCLUDEURLS;
    if (bi->ulFlags & unsupported) return g_original(bi);
    t_inside = true;
    struct Reset { ~Reset() { t_inside = false; } } reset;

    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool uninit = SUCCEEDED(init);
    PIDLIST_ABSOLUTE result = nullptr; bool fallback = false, cancelled = false;
    {
        IFileOpenDialog* dialog = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))) || !dialog) fallback = true;
        else {
            // The program's start folder, as it would set it from its callback.
            Fake fake; HWND helper = nullptr;
            if (bi->lpfn) {
                WNDCLASSW wc{}; wc.lpfnWndProc = FakeProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"YDeskFolderPickerHelper"; RegisterClassW(&wc);
                helper = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, bi->hwndOwner, nullptr, wc.hInstance, nullptr);
                if (helper) { SetWindowLongPtrW(helper, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&fake)); bi->lpfn(helper, BFFM_INITIALIZED, 0, bi->lParam); }
            }
            DWORD options = 0; dialog->GetOptions(&options);
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
            if (bi->lpszTitle && *bi->lpszTitle) dialog->SetTitle(bi->lpszTitle);
            if (!fake.selection.empty()) {
                IShellItem* start = nullptr;
                if (SUCCEEDED(SHCreateItemFromParsingName(fake.selection.c_str(), nullptr, IID_PPV_ARGS(&start))) && start) { dialog->SetFolder(start); dialog->SetFileName(L""); start->Release(); }
            } else if (bi->pidlRoot) {
                IShellItem* root = nullptr;
                if (SUCCEEDED(SHCreateItemFromIDList(bi->pidlRoot, IID_PPV_ARGS(&root))) && root) { dialog->SetFolder(root); root->Release(); }
            }
            HRESULT hr = dialog->Show(bi->hwndOwner);
            if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) cancelled = true;
            else if (FAILED(hr)) fallback = true;
            else {
                IShellItem* item = nullptr;
                if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                    PWSTR path = nullptr, name = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                        result = ILCreateFromPathW(path);
                        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && name && bi->pszDisplayName) lstrcpynW(bi->pszDisplayName, name, MAX_PATH);
                        CoTaskMemFree(name);
                    }
                    CoTaskMemFree(path);
                    item->Release();
                }
                if (!result) fallback = true;
            }
            if (helper) DestroyWindow(helper);
            dialog->Release();
        }
    }
    if (uninit) CoUninitialize();
    if (cancelled) return nullptr;
    if (fallback) return g_original(bi);
    return result;
}

bool Init() {
    g_config = ydesk::folderpicker_rules::ConfigPath();
    g_image = ydesk::game_policy::NormalizeImagePath(ydesk::game_policy::ProcessImagePath(GetCurrentProcessId()));
    HMODULE shell32 = GetModuleHandleW(L"shell32.dll"); if (!shell32) shell32 = LoadLibraryW(L"shell32.dll");
    auto* target = shell32 ? GetProcAddress(shell32, "SHBrowseForFolderW") : nullptr;
    if (!target) return false;
    return MH_CreateHook(reinterpret_cast<void*>(target), reinterpret_cast<void*>(&Hook), reinterpret_cast<void**>(&g_original)) == MH_OK;
}
void Shutdown() {}
}  // namespace

YD_DEFINE_MOD(L"folderpicker", Init, Shutdown)
