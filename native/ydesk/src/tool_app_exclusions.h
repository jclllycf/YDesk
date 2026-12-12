#pragma once
#include "../../inject/folderpicker_rules.h"
#include "../../inject/game_process_policy.h"
#include "json_patch.h"

namespace ydesk::app_exclusions {
using Entries = std::vector<std::wstring>;

struct NativeTool {
    std::wstring_view id;
    wchar_t const* folder;
    char const* name;
    char const* version;
    char const* list;
    char const* gameOption;
};
inline constexpr NativeTool kNativeTools[] = {
    {L"quickaccent", L"QuickAccent", "QuickAccent", "1.0", "excluded_apps", "do_not_activate_on_game_mode"},
    {L"grabandmove", L"GrabAndMove", "GrabAndMove", "1.0", "excluded_apps", "doNotActivateOnGameMode"},
    {L"grabandmove.modifier", L"GrabAndMove", "GrabAndMove", "1.0", "excluded_apps_for_modifier", "doNotActivateOnGameMode"},
    {L"findmymouse", L"FindMyMouse", "FindMyMouse", "1.1", "excluded_apps", "do_not_activate_on_game_mode"},
    {L"fancyzones", L"FancyZones", "FancyZones", "1.0", "fancyzones_excluded_apps", ""},
    {L"alwaysontop", L"AlwaysOnTop", "AlwaysOnTop", "0.0.1", "excluded-apps", "do-not-activate-on-game-mode"},
};

inline NativeTool const* Find(std::wstring_view tool) {
    for (auto const& item : kNativeTools) if (tool == item.id) return &item;
    return nullptr;
}

inline bool Equal(std::wstring_view a, std::wstring_view b) {
    return a.size() == b.size() && (a.empty() ||
        CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL);
}

inline bool Contains(Entries const& entries, std::wstring_view value) {
    return std::any_of(entries.begin(), entries.end(), [&](auto const& entry) { return Equal(entry, value); });
}

inline std::wstring NormalizeEntry(std::wstring_view input) {
    auto first = input.find_first_not_of(L" \t");
    if (first == input.npos) return {};
    input = input.substr(first, input.find_last_not_of(L" \t") - first + 1);
    if (input.size() >= 2 && input.front() == L'"' && input.back() == L'"') input = input.substr(1, input.size() - 2);
    if (input.size() <= 4 || !Equal(input.substr(input.size() - 4), L".exe") ||
        input.find_first_of(L"\"<>|*?\r\n\t") != input.npos) return {};
    std::wstring text(input);
    std::replace(text.begin(), text.end(), L'/', L'\\');
    auto colon = text.find(L':');
    if (colon != text.npos && (colon != 1 || text.size() < 7 || text[2] != L'\\' ||
        !((text[0] >= L'A' && text[0] <= L'Z') || (text[0] >= L'a' && text[0] <= L'z')) ||
        text.find(L':', colon + 1) != text.npos)) return {};
    if (text.find(L'\\') != text.npos && colon == text.npos && !text.starts_with(L"\\\\")) return {};
    return text;
}

namespace detail {
inline std::wstring FromBytes(std::string_view bytes, UINT page = CP_UTF8) {
    if (bytes.empty()) return {};
    int size = MultiByteToWideChar(page, page == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    MultiByteToWideChar(page, page == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, bytes.data(), static_cast<int>(bytes.size()), value.data(), size);
    return value;
}

inline std::string Quote(std::wstring_view value) {
    std::string result = "\"";
    constexpr char hex[] = "0123456789abcdef";
    for (wchar_t c : value) {
        if (c == L'"' || c == L'\\') { result += '\\'; result += static_cast<char>(c); }
        else if (c == L'\n') result += "\\n";
        else if (c >= 0x20 && c <= 0x7e) result += static_cast<char>(c);
        else {
            result += "\\u";
            for (int shift : {12, 8, 4, 0}) result += hex[(c >> shift) & 15];
        }
    }
    return result + '"';
}

inline bool Unquote(std::string_view raw, std::wstring& value) {
    if (raw.size() < 2 || raw.front() != '"' || raw.back() != '"') return false;
    raw = raw.substr(1, raw.size() - 2);
    value.clear();
    while (!raw.empty()) {
        auto escape = raw.find('\\');
        auto bytes = raw.substr(0, escape);
        auto decoded = FromBytes(bytes);
        if (!bytes.empty() && decoded.empty()) return false;
        value += decoded;
        if (escape == raw.npos) break;
        raw.remove_prefix(escape + 1);
        if (raw.empty()) return false;
        char code = raw.front();
        raw.remove_prefix(1);
        switch (code) {
        case '"': case '\\': case '/': value += static_cast<wchar_t>(code); break;
        case 'n': value += L'\n'; break;
        case 'r': value += L'\r'; break;
        case 't': value += L'\t'; break;
        case 'b': value += L'\b'; break;
        case 'f': value += L'\f'; break;
        case 'u': {
            if (raw.size() < 4) return false;
            unsigned unit = 0;
            for (char c : raw.substr(0, 4)) {
                unsigned number = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                    c >= 'A' && c <= 'F' ? c - 'A' + 10 : 16;
                if (number == 16) return false;
                unit = 16 * unit + number;
            }
            value += static_cast<wchar_t>(unit);
            raw.remove_prefix(4);
            break;
        }
        default: return false;
        }
    }
    return true;
}

inline std::wstring Join(Entries const& entries, wchar_t delimiter) {
    std::wstring value;
    for (auto const& entry : entries) {
        if (!value.empty()) value += delimiter;
        value += entry;
    }
    return value;
}

inline bool GetLists(std::string const& json, NativeTool const& tool, Entries& manual, Entries& automatic) {
    std::string raw, member;
    std::wstring value;
    if (JsonReadProperty(json, tool.list, raw)) {
        if (!JsonReadRootProperty(raw, "value", member) || !Unquote(member, value)) return false;
        manual = folderpicker_rules::Split(value, L"\r\n");
    }
    if (JsonReadRootProperty(json, std::string("ydeskAutomatic_") + tool.list, raw)) {
        if (!Unquote(raw, value)) return false;
        automatic = folderpicker_rules::Split(value, L"\r\n");
        std::erase_if(automatic, [&](std::wstring const& entry) { return !Contains(manual, entry); });
        std::erase_if(manual, [&](std::wstring const& entry) { return Contains(automatic, entry); });
    }
    return true;
}

inline bool SetLists(std::string& json, NativeTool const& tool, Entries const& manual, Entries automatic) {
    std::erase_if(automatic, [&](std::wstring const& entry) { return Contains(manual, entry); });
    Entries effective = manual;
    effective.insert(effective.end(), automatic.begin(), automatic.end());
    std::string property;
    if (!JsonReadProperty(json, tool.list, property)) property = "{}";
    if (!JsonPatchRootProperty(property, "value", Quote(Join(effective, L'\n'))) || !JsonPatchProperty(json, tool.list, property)) return false;
    std::string key = std::string("ydeskAutomatic_") + tool.list;
    std::string previous;
    return (automatic.empty() && !JsonReadRootProperty(json, key, previous)) ||
        JsonPatchRootProperty(json, key, Quote(Join(automatic, L'\n')));
}

inline bool GameProtection(std::string const& json, NativeTool const& tool) {
    std::string raw, member;
    if (!*tool.gameOption || !JsonReadProperty(json, tool.gameOption, raw)) return true;
    if (JsonReadRootProperty(raw, "value", member)) raw = member;
    return raw != "false";
}

inline std::string Defaults(NativeTool const& tool) {
    return std::string("{\"name\":\"") + tool.name + "\",\"version\":\"" + tool.version + "\",\"properties\":{}}";
}

inline bool ReadFileBytes(std::wstring const& path, std::string& data) {
    data.clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    }
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart >= 0 && size.QuadPart <= 4 * 1024 * 1024;
    if (ok && size.QuadPart) {
        data.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        ok = ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr) && read == data.size();
    }
    CloseHandle(file);
    return ok;
}

inline bool EnsureDirectory(std::wstring const& path) {
    auto parent = path.substr(0, path.find_last_of(L'\\'));
    int result = SHCreateDirectoryExW(nullptr, parent.c_str(), nullptr);
    return result == ERROR_SUCCESS || result == ERROR_ALREADY_EXISTS || result == ERROR_FILE_EXISTS;
}

inline bool ReplaceFile(std::wstring const& path, std::string const& expected, std::string const& data) {
    std::string current;
    if (!ReadFileBytes(path, current) || current != expected || !EnsureDirectory(path)) return false;
    std::wstring temp = path + L".ydesk-exclusions.tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size();
    CloseHandle(file);
    if (ok) ok = ReadFileBytes(path, current) && current == expected &&
        MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) { DeleteFileW(temp.c_str()); return false; }

    // PowerToys watches LastWrite and does not reload on rename alone.
    file = CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        FILETIME now{};
        GetSystemTimeAsFileTime(&now);
        SetFileTime(file, nullptr, nullptr, &now);
        CloseHandle(file);
    }
    return true;
}

struct WriteLock {
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\YDesk.ToolAppExclusions");
    bool acquired = false;
    WriteLock() {
        if (!mutex) return;
        DWORD wait = WaitForSingleObject(mutex, 1000);
        acquired = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    }
    ~WriteLock() { if (acquired) ReleaseMutex(mutex); if (mutex) CloseHandle(mutex); }
};

inline void Notify(NativeTool const& tool) {
    if (tool.id != L"grabandmove" && tool.id != L"grabandmove.modifier") return;
    if (HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE,
        L"Local\\PowerToysGrabAndMove-RefreshSettingsEvent-a7b3c1d2-4e5f-6a7b-8c9d-0e1f2a3b4c5d")) {
        SetEvent(event);
        CloseHandle(event);
    }
}
}  // namespace detail

inline std::wstring NativePath(NativeTool const& tool) {
    PWSTR local = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)))
        path = std::wstring(local) + L"\\Microsoft\\PowerToys\\" + tool.folder + L"\\settings.json";
    CoTaskMemFree(local);
    return path;
}

inline bool Read(std::wstring_view id, Entries& entries) {
    entries.clear();
    if (id == L"folderpicker") {
        auto path = folderpicker_rules::ConfigPath();
        if (path.empty()) return false;
        entries = folderpicker_rules::Read(path, L"folderpicker", L"exclude");
        return true;
    }
    auto tool = Find(id);
    if (!tool) return false;
    auto path = NativePath(*tool);
    std::string json;
    Entries automatic;
    return !path.empty() && detail::ReadFileBytes(path, json) && detail::GetLists(json, *tool, entries, automatic);
}

inline bool Save(std::wstring_view id, Entries const& requested, Entries const* expected = nullptr) {
    Entries entries;
    for (auto const& entry : requested) if (!entry.empty() && !Contains(entries, entry)) entries.push_back(entry);
    detail::WriteLock lock;
    if (!lock.acquired) return false;
    if (id == L"folderpicker") {
        auto path = folderpicker_rules::ConfigPath();
        auto text = detail::Join(entries, L';');
        if (path.empty() || text.size() >= 32767 || !detail::EnsureDirectory(path) ||
            std::any_of(entries.begin(), entries.end(), [](auto const& entry) { return entry.find(L';') != entry.npos; })) return false;
        auto current = folderpicker_rules::Read(path, L"folderpicker", L"exclude");
        if (expected && current != *expected) return false;
        if (current == entries) return true;
        std::string bytes;
        if (!detail::ReadFileBytes(path, bytes)) return false;
        if (!bytes.starts_with("\xff\xfe")) {
            auto previous = detail::FromBytes(bytes, CP_ACP);
            std::string unicode = "\xff\xfe";
            unicode.append(reinterpret_cast<char const*>(previous.data()), previous.size() * sizeof(wchar_t));
            if (!detail::ReplaceFile(path, bytes, unicode)) return false;
        }
        return WritePrivateProfileStringW(L"folderpicker", L"exclude", text.c_str(), path.c_str());
    }
    auto tool = Find(id);
    if (!tool) return false;
    auto path = NativePath(*tool);
    std::string before;
    Entries manual, automatic;
    if (path.empty() || !detail::ReadFileBytes(path, before) || !detail::GetLists(before, *tool, manual, automatic)) return false;
    if (expected && manual != *expected) return false;
    if (manual == entries) return true;
    std::string json = before.empty() ? detail::Defaults(*tool) : before;
    if (!detail::SetLists(json, *tool, entries, automatic) || !detail::ReplaceFile(path, before, json)) return false;
    detail::Notify(*tool);
    return true;
}

// Persist only executable identities supported by application evidence. The original tool consumes the effective list.
// The metadata and the effective list are replaced together so the editor can always recover the manual rows.
inline bool UpdateAutomatic(NativeTool const& tool, std::wstring const& path, std::wstring const& image, bool clear = false) {
    detail::WriteLock lock;
    if (!lock.acquired) return false;
    std::string before;
    if (!detail::ReadFileBytes(path, before)) return false;
    if (before.empty() && image.empty()) return true;
    std::string json = before.empty() ? detail::Defaults(tool) : before;
    for (auto const& entry : kNativeTools) {
        if (std::wstring_view(entry.folder) != tool.folder) continue;
        Entries manual, automatic;
        if (!detail::GetLists(before, entry, manual, automatic)) return false;
        auto desired = automatic;
        if (clear || !detail::GameProtection(before, entry)) desired.clear();
        else if (!image.empty() && !Contains(manual, image) && !Contains(automatic, image)) {
            constexpr size_t maxAutomatic = 128;
            if (desired.size() >= maxAutomatic) desired.erase(desired.begin(), desired.end() - (maxAutomatic - 1));
            desired.push_back(image);
        }
        if (desired != automatic && !detail::SetLists(json, entry, manual, desired)) return false;
    }
    if (json == before) return true;
    if (!detail::ReplaceFile(path, before, json)) return false;
    detail::Notify(tool);
    return true;
}
}  // namespace ydesk::app_exclusions
