// Helpers for the hosted Peek: the selected file in Explorer, and a file-info tooltip that appears only after
// the pointer rests on Peek's top bar for 1.5 s (the original shows a large tooltip anywhere over the preview;
// YDesk switches that off in Peek's settings and shows this one instead).
#pragma once
#include <windows.h>
#include <commctrl.h>
#include <exdisp.h>
#include <servprov.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <winrt/base.h>

namespace ydesk {
// Path of the first selected item in the Explorer window / desktop that is `foreground`. Empty if none.
inline std::wstring ExplorerSelectedPath(HWND foreground) {
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::wstring result;
    {
        winrt::com_ptr<IShellWindows> windows;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(windows.put())))) {
            wchar_t cls[64]{}; GetClassNameW(foreground, cls, 64);
            std::wstring c = cls;
            winrt::com_ptr<IDispatch> found;
            if (c == L"Progman" || c == L"WorkerW") {
                VARIANT empty{}; VariantInit(&empty); long hwnd = 0;
                windows->FindWindowSW(&empty, &empty, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, found.put());
            } else {
                long count = 0; windows->get_Count(&count);
                for (long i = 0; i < count && !found; ++i) {
                    VARIANT index{}; index.vt = VT_I4; index.lVal = i;
                    winrt::com_ptr<IDispatch> dispatch;
                    if (FAILED(windows->Item(index, dispatch.put())) || !dispatch) continue;
                    winrt::com_ptr<IWebBrowserApp> browser;
                    if (FAILED(dispatch->QueryInterface(IID_PPV_ARGS(browser.put())))) continue;
                    SHANDLE_PTR h = 0; browser->get_HWND(&h);
                    if (reinterpret_cast<HWND>(static_cast<LONG_PTR>(h)) == foreground) found = dispatch;
                }
            }
            if (found) {
                winrt::com_ptr<IServiceProvider> provider; winrt::com_ptr<IShellBrowser> shellBrowser; winrt::com_ptr<IShellView> view;
                if (SUCCEEDED(found->QueryInterface(IID_PPV_ARGS(provider.put()))) &&
                    SUCCEEDED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(shellBrowser.put()))) &&
                    SUCCEEDED(shellBrowser->QueryActiveShellView(view.put()))) {
                    winrt::com_ptr<IDataObject> data;
                    if (SUCCEEDED(view->GetItemObject(SVGIO_SELECTION, IID_PPV_ARGS(data.put())))) {
                        winrt::com_ptr<IShellItemArray> items;
                        if (SUCCEEDED(SHCreateShellItemArrayFromDataObject(data.get(), IID_PPV_ARGS(items.put())))) {
                            winrt::com_ptr<IShellItem> item;
                            if (SUCCEEDED(items->GetItemAt(0, item.put()))) {
                                PWSTR path = nullptr;
                                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) result = path;
                                CoTaskMemFree(path);
                            }
                        }
                    }
                }
            }
        }
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}

class PeekHoverInfo {
public:
    static PeekHoverInfo& Instance() { static PeekHoverInfo h; return h; }
    void SetFile(std::wstring path) { std::lock_guard<std::mutex> lock(m_mutex); m_path = std::move(path); }
    // `pid` of the running Peek process; the watcher ends when it exits.
    void Watch(DWORD pid) {
        if (m_running.exchange(true)) { m_pid = pid; return; }
        m_pid = pid;
        if (m_thread.joinable()) m_thread.join();
        m_thread = std::thread([this] { Loop(); m_running = false; });
    }
    void Stop() { m_stop = true; if (m_thread.joinable()) m_thread.join(); m_stop = false; m_running = false; }

private:
    struct Find { DWORD pid; HWND hwnd; };
    static HWND PeekWindow(DWORD pid) {
        Find find{pid, nullptr};
        EnumWindows([](HWND h, LPARAM p) -> BOOL {
            auto* f = reinterpret_cast<Find*>(p);
            DWORD owner = 0; GetWindowThreadProcessId(h, &owner);
            if (owner != f->pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
            RECT r{}; GetWindowRect(h, &r);
            if (r.right - r.left < 200 || r.bottom - r.top < 150) return TRUE;
            f->hwnd = h; return FALSE;
        }, reinterpret_cast<LPARAM>(&find));
        return find.hwnd;
    }
    std::wstring Describe() {
        std::wstring path; { std::lock_guard<std::mutex> lock(m_mutex); path = m_path; }
        if (path.empty()) return L"";
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return L"";
        bool zh = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
        SHFILEINFOW info{}; SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_TYPENAME);
        FILETIME local{}; SYSTEMTIME st{}; FileTimeToLocalFileTime(&data.ftLastWriteTime, &local); FileTimeToSystemTime(&local, &st);
        wchar_t date[64]{}; GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &st, nullptr, date, 64, nullptr);
        wchar_t time[64]{}; GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, nullptr, time, 64);
        std::wstring name = path.substr(path.find_last_of(L'\\') + 1);
        std::wstring size;
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            ULONGLONG bytes = (static_cast<ULONGLONG>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
            wchar_t buf[64]{}; StrFormatByteSizeW(static_cast<LONGLONG>(bytes), buf, 64);
            size = buf;
        }
        std::wstring text = std::wstring(zh ? L"文件名: " : L"Name: ") + name + L"\n" + (zh ? L"项目类型: " : L"Type: ") + info.szTypeName + L"\n" +
                            (zh ? L"修改日期: " : L"Date modified: ") + date + L" " + time;
        if (!size.empty()) text += std::wstring(L"\n") + (zh ? L"大小: " : L"Size: ") + size;
        return text;
    }
    void Loop() {
        INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_WIN95_CLASSES}; InitCommonControlsEx(&icc);
        HWND tip = nullptr; TOOLINFOW ti{}; std::wstring shown; ULONGLONG enteredAt = 0; bool active = false;
        auto hide = [&] { if (active && tip) SendMessageW(tip, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&ti)); active = false; enteredAt = 0; };
        std::wstring text;
        while (!m_stop) {
            DWORD pid = m_pid;
            HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
            bool alive = process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
            if (process) CloseHandle(process);
            if (!alive) break;
            HWND window = PeekWindow(pid);
            bool inBar = false; POINT cursor{};
            if (window) {
                RECT r{}; GetWindowRect(window, &r); GetCursorPos(&cursor);
                UINT dpi = GetDpiForWindow(window); int bar = MulDiv(48, dpi ? dpi : 96, 96);
                inBar = cursor.y >= r.top && cursor.y < r.top + bar && cursor.x >= r.left && cursor.x < r.left + (r.right - r.left) * 6 / 10;
            }
            if (!inBar) { hide(); Sleep(window ? 100 : 400); MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg); continue; }
            ULONGLONG now = GetTickCount64();
            if (!enteredAt) enteredAt = now;
            if (!active && now - enteredAt >= 1500) {
                text = Describe();
                if (!text.empty()) {
                    if (!tip) {
                        tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
                        ti = TOOLINFOW{sizeof(ti)}; ti.uFlags = TTF_TRACK | TTF_ABSOLUTE; ti.hwnd = nullptr; ti.uId = 1;
                        SendMessageW(tip, TTM_SETMAXTIPWIDTH, 0, 600);
                        SendMessageW(tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
                    }
                    ti.lpszText = text.data();
                    SendMessageW(tip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
                    SendMessageW(tip, TTM_TRACKPOSITION, 0, MAKELPARAM(cursor.x + 14, cursor.y + 22));
                    SendMessageW(tip, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&ti));
                    active = true;
                }
            }
            MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
            Sleep(100);
        }
        hide();
        if (tip) DestroyWindow(tip);
    }
    std::mutex m_mutex; std::wstring m_path; std::thread m_thread; std::atomic<bool> m_running{false}, m_stop{false}; DWORD m_pid{};
};
} // namespace ydesk
