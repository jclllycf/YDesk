// Classic context menu on Windows 11, without any injection: the per-user COM override that Windows' own
// "File Explorer Context Menu" class ({86ca1aa0-34aa-4e8b-a509-50c905bae2a2}, Windows.UI.FileExplorer.dll,
// read from HKCR on this PC) honours: an empty HKCU ...\InprocServer32 default makes Explorer fall back to
// the classic menu. Switching the tool off removes exactly that key. Restarting YDesk leaves it as it is.
// Explorer windows opened before the change keep the old menu until Explorer is restarted (YDesk never
// restarts Explorer by itself). Every change is journaled in %LOCALAPPDATA%\YDesk\package-journal.jsonl.
#pragma once
#include "module_manager.h"
#include <string>

namespace ydesk {
class ClassicMenuModule : public Module {
public:
    static constexpr wchar_t kClsidKey[] = L"Software\\Classes\\CLSID\\{86ca1aa0-34aa-4e8b-a509-50c905bae2a2}";
    static constexpr wchar_t kServerKey[] = L"Software\\Classes\\CLSID\\{86ca1aa0-34aa-4e8b-a509-50c905bae2a2}\\InprocServer32";
    std::wstring Id() const override { return L"classicmenu"; }
    std::wstring Title() const override { return L"Classic context menu"; }
    std::wstring DefaultChord() const override { return L""; }
    bool Enable(std::wstring& error) override {
        if (Present()) { m_detail = L"classic menu active"; return true; }  // already there: keep it
        HKEY key{};
        LONG rc = RegCreateKeyExW(HKEY_CURRENT_USER, kServerKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
        if (rc != ERROR_SUCCESS) { error = L"could not write the per-user override (" + std::to_wstring(rc) + L")"; return false; }
        rc = RegSetValueExW(key, nullptr, 0, REG_SZ, reinterpret_cast<BYTE const*>(L""), sizeof(wchar_t));
        RegCloseKey(key);
        if (rc != ERROR_SUCCESS) { error = L"could not write the per-user override (" + std::to_wstring(rc) + L")"; return false; }
        m_detail = L"classic menu set; open Explorer windows need Explorer restarted to pick it up";
        Journal(L"classicmenu-on");
        return true;
    }
    void Disable() override {  // the user switched it off
        if (Present()) {
            RegDeleteKeyW(HKEY_CURRENT_USER, kServerKey);
            RegDeleteKeyW(HKEY_CURRENT_USER, kClsidKey);  // only succeeds when empty
            Journal(L"classicmenu-off");
        }
        m_detail = L"Windows 11 menu (Explorer restart needed for open windows)";
    }
    void Shutdown() override {}  // YDesk exit/restart: leave it as it is
    ModuleState State() const override { return Present() ? ModuleState::Running : ModuleState::Off; }
    std::wstring Detail() const override { return m_detail; }

private:
    static bool Present() {
        HKEY key{};
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kServerKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
        RegCloseKey(key); return true;
    }
    static void Journal(wchar_t const* action) {
        wchar_t local[MAX_PATH]{};
        if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) return;
        std::wstring path = std::wstring(local) + L"\\YDesk\\package-journal.jsonl";
        HANDLE f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return;
        SYSTEMTIME t; GetLocalTime(&t); wchar_t line[256];
        swprintf_s(line, L"{\"time\":\"%04d-%02d-%02dT%02d:%02d:%02d\",\"action\":\"%ls\",\"target\":\"HKCU CLSID {86ca1aa0-34aa-4e8b-a509-50c905bae2a2} InprocServer32\",\"result\":\"ok\"}\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, action);
        char utf8[512]; int len = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, sizeof(utf8), nullptr, nullptr);
        DWORD w; if (len > 1) WriteFile(f, utf8, static_cast<DWORD>(len - 1), &w, nullptr);
        CloseHandle(f);
    }
    std::wstring m_detail;
};
}  // namespace ydesk
