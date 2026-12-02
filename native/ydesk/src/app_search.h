// How well an app's name answers what was typed in Apps: lower is better, -1 not at all.
//   0 the name begins with it            1 a later word begins with it
//   2 the pinyin initials begin with it  3 the words' initials begin with it
//   4 the name contains it               5 the pinyin initials contain it
#pragma once

#include <windows.h>

#include <string>
#include <string_view>
#include <vector>

namespace ydesk {

// The first letter of a common Chinese character's pinyin (GB 2312's first level is ordered by it), 0 for anything else.
inline wchar_t PinyinInitial(wchar_t c) {
    if (c < 0x4E00 || c > 0x9FFF) return 0;
    char bytes[4]{};
    BOOL missing = FALSE;
    if (WideCharToMultiByte(936, 0, &c, 1, bytes, 4, "?", &missing) != 2 || missing) return 0;
    unsigned code = (static_cast<unsigned char>(bytes[0]) << 8) | static_cast<unsigned char>(bytes[1]);
    static constexpr struct { unsigned from; wchar_t letter; } starts[] = {
        {0xB0A1, L'a'}, {0xB0C5, L'b'}, {0xB2C1, L'c'}, {0xB4EE, L'd'}, {0xB6EA, L'e'}, {0xB7A2, L'f'}, {0xB8C1, L'g'}, {0xB9FE, L'h'},
        {0xBBF7, L'j'}, {0xBFA6, L'k'}, {0xC0AC, L'l'}, {0xC2E8, L'm'}, {0xC4C3, L'n'}, {0xC5B6, L'o'}, {0xC5BE, L'p'}, {0xC6DA, L'q'},
        {0xC8BB, L'r'}, {0xC8F6, L's'}, {0xCBFA, L't'}, {0xCDDA, L'w'}, {0xCEF4, L'x'}, {0xD1B9, L'y'}, {0xD4D1, L'z'}};
    if (code < 0xB0A1 || code > 0xD7F9) return 0;
    wchar_t letter = 0;
    for (auto const& s : starts) if (code >= s.from) letter = s.letter;
    return letter;
}

inline int AppMatch(std::wstring const& name, std::wstring const& typed) {
    auto trimmed = [](std::wstring_view s) {
        while (!s.empty() && iswspace(s.front())) s.remove_prefix(1);
        while (!s.empty() && iswspace(s.back())) s.remove_suffix(1);
        return std::wstring(s);
    };
    auto fold = [](std::wstring const& s) {
        if (s.empty()) return s;
        std::wstring out(s.size() * 2 + 2, L'\0');
        int n = LCMapStringEx(LOCALE_NAME_USER_DEFAULT, LCMAP_LOWERCASE | LCMAP_HALFWIDTH, s.c_str(), static_cast<int>(s.size()), out.data(),
                              static_cast<int>(out.size()), nullptr, nullptr, 0);
        out.resize(n > 0 ? n : 0);
        return n > 0 ? out : s;
    };
    std::wstring query = fold(trimmed(typed)), lower = fold(name);
    if (query.empty()) return 0;
    if (lower.starts_with(query)) return 0;
    std::wstring initials, words;
    bool chinese = false, boundary = true;
    for (size_t i = 0; i < lower.size(); ++i) {
        wchar_t c = lower[i];
        bool word = IsCharAlphaNumericW(c) != FALSE;
        // "ComfyUI", "ChatGPT": a capital after a small letter begins a word too (the case is in the name itself).
        bool hump = lower.size() == name.size() && i > 0 && IsCharUpperW(name[i]) && IsCharLowerW(name[i - 1]);
        if (wchar_t letter = PinyinInitial(c)) { initials.push_back(letter); chinese = true; }
        else if (word) initials.push_back(c);
        if (word && (boundary || hump)) {
            words.push_back(c);
            if (i > 0 && lower.compare(i, query.size(), query) == 0) return 1;
        }
        boundary = !word;
    }
    std::wstring tight;
    for (wchar_t c : query) if (!iswspace(c)) tight.push_back(c);
    if (chinese && initials.starts_with(tight)) return 2;
    if (tight.size() > 1 && words.starts_with(tight)) return 3;
    if (FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | NORM_IGNOREWIDTH | NORM_IGNOREKANATYPE, name.c_str(), -1,
                        query.c_str(), -1, nullptr, nullptr, nullptr, 0) >= 0) return 4;
    if (chinese && tight.size() > 1 && initials.find(tight) != std::wstring::npos) return 5;
    return -1;
}

}  // namespace ydesk
