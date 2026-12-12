#pragma once

#include "strings.h"
#include "tool_app_exclusions.h"
#include <shobjidl.h>
#include <algorithm>
#include <functional>
#include <string_view>
#include <utility>
#include <vector>
#include <winrt/base.h>

namespace ydesk {
class ToolAppExclusionsDialog {
public:
    using Entries = std::vector<std::wstring>;
    using Save = std::function<std::wstring(Entries const&)>;

    static void Show(HWND owner, HINSTANCE instance, std::wstring title, Entries const& entries, Save save) {
        ToolAppExclusionsDialog dialog{entries, std::move(save)};
        auto form = Template(std::move(title));
        if (DialogBoxIndirectParamW(instance, reinterpret_cast<DLGTEMPLATE const*>(form.data()), owner, Proc,
                                    reinterpret_cast<LPARAM>(&dialog)) == -1) {
            MessageBoxW(owner, ToolText(L"Could not open the excluded apps editor.", L"无法打开排除应用编辑器。"),
                        L"YDesk", MB_OK | MB_ICONERROR);
        }
    }

private:
    static constexpr int kEdit = 100, kBrowse = 101, kError = 102;
    Entries const& m_original;
    Save m_save;

    ToolAppExclusionsDialog(Entries const& entries, Save save) : m_original(entries), m_save(std::move(save)) {}

    static std::vector<WORD> Template(std::wstring title) {
        std::vector<WORD> form;
        auto dword = [&form](DWORD value) {
            form.push_back(LOWORD(value));
            form.push_back(HIWORD(value));
        };
        auto text = [&form](std::wstring_view value) {
            form.insert(form.end(), value.begin(), value.end());
            form.push_back(0);
        };
        auto item = [&](WORD type, WORD id, WORD x, WORD y, WORD w, WORD h, DWORD style, DWORD ex, wchar_t const* label) {
            if (form.size() % 2) form.push_back(0);
            dword(WS_CHILD | WS_VISIBLE | style);
            dword(ex);
            form.insert(form.end(), {x, y, w, h, id, 0xFFFF, type});
            text(label);
            form.push_back(0);
        };
        dword(WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT);
        dword(0);
        form.insert(form.end(), {6, 0, 0, 342, 174, 0, 0});
        text(title);
        form.push_back(9);
        text(L"Segoe UI");
        item(0x82, 0xFFFF, 10, 10, 322, 25, SS_LEFT, 0,
             ToolText(L"Enter one .exe name or full path per line, for example game.exe.\nDelete a line to remove that exclusion.",
                      L"每行输入一个 .exe 文件名或完整路径，例如 game.exe。\n删除对应行即可取消排除。"));
        item(0x81, kEdit, 10, 38, 322, 85, WS_TABSTOP | WS_VSCROLL | WS_HSCROLL |
             ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN, WS_EX_CLIENTEDGE, L"");
        item(0x82, kError, 10, 126, 322, 18, SS_LEFT | SS_NOPREFIX, 0, L"");
        item(0x80, kBrowse, 10, 148, 80, 16, WS_TABSTOP | BS_PUSHBUTTON, 0,
             ToolText(L"&Browse…", L"浏览(&B)…"));
        item(0x80, IDOK, 212, 148, 57, 16, WS_TABSTOP | BS_DEFPUSHBUTTON, 0,
             ToolText(L"&Save", L"保存(&S)"));
        item(0x80, IDCANCEL, 275, 148, 57, 16, WS_TABSTOP | BS_PUSHBUTTON, 0,
             ToolText(L"Cancel", L"取消"));
        return form;
    }

    static std::wstring EditText(HWND edit) {
        std::wstring value(static_cast<size_t>(GetWindowTextLengthW(edit)) + 1, L'\0');
        value.resize(GetWindowTextW(edit, value.data(), static_cast<int>(value.size())));
        return value;
    }

    void Apply(HWND window) const {
        HWND edit = GetDlgItem(window, kEdit);
        auto value = EditText(edit);
        Entries entries;
        for (size_t at = 0, line = 1; at < value.size(); ++line) {
            size_t end = value.find_first_of(L"\r\n", at);
            if (end == std::wstring::npos) end = value.size();
            auto part = std::wstring_view(value).substr(at, end - at);
            if (part.find_first_not_of(L" \t") != std::wstring_view::npos) {
                auto original = std::find(m_original.begin(), m_original.end(), part);
                auto entry = original == m_original.end() ? app_exclusions::NormalizeEntry(part) : *original;
                if (entry.empty()) {
                    auto error = ToolText(L"Enter an .exe name or full path on line ", L"请在第 ") + std::to_wstring(line) + ToolText(L".", L" 行输入 .exe 文件名或完整路径。");
                    SetDlgItemTextW(window, kError, error.c_str());
                    SetFocus(edit);
                    SendMessageW(edit, EM_SETSEL, at, end);
                    SendMessageW(edit, EM_SCROLLCARET, 0, 0);
                    return;
                }
                entries.push_back(std::move(entry));
            }
            at = end + 1;
            if (at < value.size() && value[end] == L'\r' && value[at] == L'\n') ++at;
        }
        auto error = entries == m_original ? std::wstring{} : m_save(entries);
        if (error.empty()) EndDialog(window, IDOK);
        else SetDlgItemTextW(window, kError, error.c_str());
    }

    static void Browse(HWND window) {
        winrt::com_ptr<IFileOpenDialog> picker;
        auto failed = [&] { SetDlgItemTextW(window, kError, ToolText(L"Could not open the app picker.", L"无法打开应用文件选择器。")); };
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(picker.put())))) { failed(); return; }
        COMDLG_FILTERSPEC type{ToolText(L"Applications", L"应用程序"), L"*.exe"};
        picker->SetFileTypes(1, &type);
        picker->SetTitle(ToolText(L"Choose an app to exclude", L"选择要排除的应用"));
        picker->SetOptions(FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
        HRESULT result = picker->Show(window);
        if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
        winrt::com_ptr<IShellItem> item;
        PWSTR path = nullptr;
        if (FAILED(result) || FAILED(picker->GetResult(item.put())) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) { failed(); return; }
        auto entry = app_exclusions::NormalizeEntry(path);
        CoTaskMemFree(path);
        if (entry.empty()) {
            SetDlgItemTextW(window, kError, ToolText(L"Choose an .exe file.", L"请选择 .exe 文件。"));
            return;
        }
        HWND edit = GetDlgItem(window, kEdit);
        auto value = EditText(edit);
        if (!value.empty() && !value.ends_with(L'\n') && !value.ends_with(L'\r')) entry.insert(0, L"\r\n");
        SendMessageW(edit, EM_SETSEL, value.size(), value.size());
        SendMessageW(edit, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(entry.c_str()));
        SetFocus(edit);
        SendMessageW(edit, EM_SCROLLCARET, 0, 0);
    }

    static INT_PTR CALLBACK Proc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
        if (message == WM_INITDIALOG) {
            auto* dialog = reinterpret_cast<ToolAppExclusionsDialog*>(lp);
            SetWindowLongPtrW(window, DWLP_USER, lp);
            std::wstring value;
            for (auto const& entry : dialog->m_original) {
                if (!value.empty()) value += L"\r\n";
                value += entry;
            }
            HWND edit = GetDlgItem(window, kEdit);
            SendMessageW(edit, EM_SETLIMITTEXT, 0, 0);
            SetWindowTextW(edit, value.c_str());
            SetFocus(edit);
            SendMessageW(edit, EM_SETSEL, value.size(), value.size());
            return FALSE;
        }
        if (message != WM_COMMAND) return FALSE;
        auto* dialog = reinterpret_cast<ToolAppExclusionsDialog*>(GetWindowLongPtrW(window, DWLP_USER));
        switch (LOWORD(wp)) {
        case IDOK: dialog->Apply(window); return TRUE;
        case IDCANCEL: EndDialog(window, IDCANCEL); return TRUE;
        case kBrowse: Browse(window); return TRUE;
        case kEdit:
            if (HIWORD(wp) == EN_CHANGE) SetDlgItemTextW(window, kError, L"");
            return TRUE;
        }
        return FALSE;
    }
};
}  // namespace ydesk
