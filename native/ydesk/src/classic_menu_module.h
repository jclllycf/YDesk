// Classic context menu on Windows 11, without any injection. Empty per-user InprocServer32 defaults
// make Explorer fall back to the classic menu. Newer Windows builds register a second context-menu
// class, so apply the same override there when Windows registers it. Restarting YDesk leaves them set.
// Explorer windows opened before the change keep the old menu until Explorer is restarted (YDesk never
// restarts Explorer by itself). Every change is journaled in %LOCALAPPDATA%\YDesk\package-journal.jsonl.
#pragma once
#include "module_manager.h"
#include <array>
#include <string>
#include <vector>

namespace ydesk {
class ClassicMenuModule : public Module {
public:
    static constexpr wchar_t kClsidKey[] = L"Software\\Classes\\CLSID\\{86ca1aa0-34aa-4e8b-a509-50c905bae2a2}";
    static constexpr wchar_t kServerKey[] = L"Software\\Classes\\CLSID\\{86ca1aa0-34aa-4e8b-a509-50c905bae2a2}\\InprocServer32";
    std::wstring Id() const override { return L"classicmenu"; }
    std::wstring Title() const override { return L"Classic context menu"; }
    std::wstring DefaultChord() const override { return L""; }
    bool Enable(std::wstring& error) override {
        size_t count = 0;
        LONG rc = RequiredOverrideCount(count);
        if (rc != ERROR_SUCCESS) { error = L"could not read the Explorer context-menu registration (" + std::to_wstring(rc) + L")"; return false; }
        std::array<RegistryValue, kOverrides.size()> original;
        for (size_t i = 0; i < count; ++i) {
            rc = ReadOverride(kOverrides[i], original[i]);
            if (rc != ERROR_SUCCESS) { error = L"could not read the per-user override (" + std::to_wstring(rc) + L")"; return false; }
        }

        bool changed = false;
        for (size_t i = 0; i < count; ++i) {
            if (original[i].IsOverride()) continue;
            rc = WriteDefault(kOverrides[i], REG_SZ, reinterpret_cast<BYTE const*>(L""), sizeof(wchar_t));
            if (rc != ERROR_SUCCESS) {
                error = L"could not write the per-user override (" + std::to_wstring(rc) + L")";
                for (size_t j = 0; j < i; ++j) {
                    if (original[j].IsOverride()) continue;
                    LONG restore = RestoreDefault(kOverrides[j], original[j]);
                    if (restore != ERROR_SUCCESS) error += L"; could not restore the previous value (" + std::to_wstring(restore) + L")";
                }
                return false;
            }
            changed = true;
        }
        m_enabled = true;
        m_detail = changed ? L"classic menu set; open Explorer windows need Explorer restarted to pick it up" : L"classic menu active";
        if (changed) Journal(L"classicmenu-on");
        return true;
    }
    void Disable() override {  // the user switched it off
        if (!m_enabled) return;  // ModuleManager also calls Disable after an unsuccessful Enable.
        m_enabled = false;
        LONG error = RemoveOverrides();
        m_detail = error == ERROR_SUCCESS ? L"Windows 11 menu (Explorer restart needed for open windows)" :
            L"could not remove the per-user override (" + std::to_wstring(error) + L")";
    }
    void Shutdown() override {}  // YDesk exit/restart: leave it as it is
    ModuleState State() const override {
        bool match = false;
        return OverridesMatch(true, match) == ERROR_SUCCESS && match ? ModuleState::Running : ModuleState::Off;
    }
    std::wstring Detail() const override { return m_detail; }

    static LONG RemoveOverrides() {
        bool changed = false;
        LONG error = ERROR_SUCCESS;
        for (auto const& key : kOverrides) {
            bool removed = false;
            LONG rc = RemoveOverride(key, true, removed);
            changed |= removed;
            if (rc != ERROR_SUCCESS) error = rc;
        }
        if (changed) Journal(L"classicmenu-off");
        return error;
    }

    static LONG OverridesMatch(bool enabled, bool& match) {
        match = false;
        size_t count = 0;
        if (enabled) {
            LONG rc = RequiredOverrideCount(count);
            if (rc != ERROR_SUCCESS) return rc;
        } else {
            count = kOverrides.size();
        }
        for (size_t i = 0; i < count; ++i) {
            RegistryValue value;
            LONG rc = ReadOverride(kOverrides[i], value);
            if (rc != ERROR_SUCCESS) return rc;
            if (value.IsOverride() != enabled) return ERROR_SUCCESS;
        }
        match = true;
        return ERROR_SUCCESS;
    }

private:
    struct OverrideKey { wchar_t const* clsid; wchar_t const* server; };
    static constexpr std::array kOverrides{
        OverrideKey{kClsidKey, kServerKey},
        OverrideKey{L"Software\\Classes\\CLSID\\{51668040-5e31-4023-bbe3-149163bd80f1}",
                    L"Software\\Classes\\CLSID\\{51668040-5e31-4023-bbe3-149163bd80f1}\\InprocServer32"},
    };
    struct RegistryValue {
        bool keyExists = false;
        bool exists = false;
        DWORD type = REG_NONE;
        std::vector<BYTE> bytes;
        bool IsOverride() const {
            return exists && type == REG_SZ && (bytes.empty() ||
                (bytes.size() == sizeof(wchar_t) && bytes[0] == 0 && bytes[1] == 0));
        }
    };

    static LONG RequiredOverrideCount(size_t& count) {
        HKEY key{};
        LONG rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE, kOverrides[1].server, 0, KEY_QUERY_VALUE, &key);
        if (rc == ERROR_FILE_NOT_FOUND) { count = 1; return ERROR_SUCCESS; }
        if (rc != ERROR_SUCCESS) return rc;
        RegCloseKey(key);
        count = kOverrides.size();
        return ERROR_SUCCESS;
    }
    static LONG ReadDefault(HKEY key, RegistryValue& value) {
        DWORD size = 0;
        LONG rc = RegQueryValueExW(key, nullptr, nullptr, &value.type, nullptr, &size);
        if (rc == ERROR_FILE_NOT_FOUND) return ERROR_SUCCESS;
        if (rc != ERROR_SUCCESS) return rc;
        value.bytes.resize(size);
        if (size) {
            rc = RegQueryValueExW(key, nullptr, nullptr, &value.type, value.bytes.data(), &size);
            if (rc != ERROR_SUCCESS) return rc;
            value.bytes.resize(size);
        }
        value.exists = true;
        return ERROR_SUCCESS;
    }
    static LONG ReadOverride(OverrideKey const& path, RegistryValue& value) {
        HKEY key{};
        LONG rc = RegOpenKeyExW(HKEY_CURRENT_USER, path.server, 0, KEY_QUERY_VALUE, &key);
        if (rc == ERROR_FILE_NOT_FOUND) return ERROR_SUCCESS;
        if (rc != ERROR_SUCCESS) return rc;
        value.keyExists = true;
        rc = ReadDefault(key, value);
        RegCloseKey(key);
        return rc;
    }
    static void RemoveEmptyKey(wchar_t const* path) {
        HKEY key{};
        if (RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS, &key) != ERROR_SUCCESS) return;
        DWORD subkeys = 0;
        DWORD values = 0;
        LONG rc = RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values, nullptr, nullptr, nullptr, nullptr);
        RegCloseKey(key);
        if (rc == ERROR_SUCCESS && !subkeys && !values) RegDeleteKeyW(HKEY_CURRENT_USER, path);
    }
    static LONG WriteDefault(OverrideKey const& path, DWORD type, BYTE const* bytes, DWORD size) {
        HKEY key{};
        DWORD disposition = 0;
        LONG rc = RegCreateKeyExW(HKEY_CURRENT_USER, path.server, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, &disposition);
        if (rc != ERROR_SUCCESS) return rc;
        rc = RegSetValueExW(key, nullptr, 0, type, bytes, size);
        RegCloseKey(key);
        if (rc != ERROR_SUCCESS && disposition == REG_CREATED_NEW_KEY) {
            RemoveEmptyKey(path.server);
            RemoveEmptyKey(path.clsid);
        }
        return rc;
    }
    static LONG RemoveOverride(OverrideKey const& path, bool removeKeys, bool& removed) {
        HKEY key{};
        LONG rc = RegOpenKeyExW(HKEY_CURRENT_USER, path.server, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
        if (rc == ERROR_FILE_NOT_FOUND) return ERROR_SUCCESS;
        if (rc != ERROR_SUCCESS) return rc;
        RegistryValue value;
        rc = ReadDefault(key, value);
        if (rc == ERROR_SUCCESS && value.IsOverride()) {
            rc = RegDeleteValueW(key, nullptr);
            removed = rc == ERROR_SUCCESS;
        }
        RegCloseKey(key);
        if (removeKeys && removed) {
            RemoveEmptyKey(path.server);
            RemoveEmptyKey(path.clsid);
        }
        return rc;
    }
    static LONG RestoreDefault(OverrideKey const& path, RegistryValue const& value) {
        if (value.exists) return WriteDefault(path, value.type, value.bytes.data(), static_cast<DWORD>(value.bytes.size()));
        bool removed = false;
        return RemoveOverride(path, !value.keyExists, removed);
    }
    static void Journal(wchar_t const* action) {
        wchar_t local[MAX_PATH]{};
        if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) return;
        std::wstring path = std::wstring(local) + L"\\YDesk\\package-journal.jsonl";
        HANDLE f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) return;
        SYSTEMTIME t; GetLocalTime(&t); wchar_t line[256];
        swprintf_s(line, L"{\"time\":\"%04d-%02d-%02dT%02d:%02d:%02d\",\"action\":\"%ls\",\"target\":\"HKCU Explorer context-menu InprocServer32 defaults\",\"result\":\"ok\"}\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, action);
        char utf8[512]; int len = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, sizeof(utf8), nullptr, nullptr);
        DWORD w; if (len > 1) WriteFile(f, utf8, static_cast<DWORD>(len - 1), &w, nullptr);
        CloseHandle(f);
    }
    bool m_enabled = false;
    std::wstring m_detail;
};
}  // namespace ydesk
