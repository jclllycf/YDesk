#pragma once
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace ydesk::folderpicker_rules {
inline std::wstring ConfigPath() {
    PWSTR local = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)))
        path = std::wstring(local) + L"\\YDesk\\inject\\mods.ini";
    CoTaskMemFree(local);
    return path;
}

inline std::vector<std::wstring> Split(std::wstring_view text, std::wstring_view delimiters) {
    std::vector<std::wstring> entries;
    while (!text.empty()) {
        auto end = text.find_first_of(delimiters);
        auto part = text.substr(0, end);
        auto first = part.find_first_not_of(L" \t");
        if (first != part.npos) entries.emplace_back(part.substr(first, part.find_last_not_of(L" \t") - first + 1));
        if (end == text.npos) break;
        text.remove_prefix(end + 1);
    }
    return entries;
}

inline std::vector<std::wstring> Read(std::wstring const& path, wchar_t const* section, wchar_t const* key,
                                     wchar_t const* fallback = L"") {
    std::wstring buffer(512, L'\0');
    for (;;) {
        DWORD size = GetPrivateProfileStringW(section, key, fallback, buffer.data(), static_cast<DWORD>(buffer.size()), path.c_str());
        if (size < buffer.size() - 1) return Split(std::wstring_view(buffer.data(), size), L";");
        if (buffer.size() >= 65536) return {};
        buffer.resize(buffer.size() * 2);
    }
}

inline bool Match(std::wstring_view pattern, std::wstring_view text) {
    size_t pi = 0, ti = 0, star = pattern.npos, mark = 0;
    while (ti < text.size()) {
        if (pi < pattern.size() && (pattern[pi] == L'?' ||
            CompareStringOrdinal(pattern.data() + pi, 1, text.data() + ti, 1, TRUE) == CSTR_EQUAL)) {
            ++pi;
            ++ti;
        } else if (pi < pattern.size() && pattern[pi] == L'*') {
            star = pi++;
            mark = ti;
        } else if (star != pattern.npos) {
            pi = star + 1;
            ti = ++mark;
        } else return false;
    }
    while (pi < pattern.size() && pattern[pi] == L'*') ++pi;
    return pi == pattern.size();
}

inline bool Matches(std::vector<std::wstring> const& rules, std::wstring_view name, std::wstring_view path) {
    return std::any_of(rules.begin(), rules.end(), [&](auto const& pattern) {
        if (pattern.find_first_of(L"\\/") == pattern.npos) return Match(pattern, name);
        std::wstring normalized = pattern;
        std::replace(normalized.begin(), normalized.end(), L'/', L'\\');
        return Match(normalized, path);
    });
}
}  // namespace ydesk::folderpicker_rules
