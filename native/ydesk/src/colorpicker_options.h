// Color Picker options owned by YDesk (settings.ini [colorpicker]); the original app's settings.json
// is the app's *view* of them: YDesk writes it before the app starts and whenever an option changes
// (the original watches the file). First run imports the user's existing PowerToys values.
// Names, defaults and enum values are those of PowerToys v0.102.3101 ColorPickerProperties.
#pragma once
#include "json_patch.h"
#include "module_manager.h"
#include <functional>
#include <string>
#include <vector>

namespace ydesk {
inline std::vector<std::wstring> const& ColorFormats() {
    static std::vector<std::wstring> f{L"HEX", L"RGB", L"HSL", L"HSV", L"CMYK", L"HSB", L"HSI", L"HWB", L"NCol", L"CIEXYZ", L"CIELAB", L"Oklab", L"Oklch", L"VEC4", L"Decimal", L"HEX Int"};
    return f;
}
inline bool ValidColorFormat(std::wstring const& v) { for (auto const& f : ColorFormats()) if (f == v) return true; return false; }
inline bool ValidClickAction(std::wstring const& v) { return v == L"editor" || v == L"copy" || v == L"close"; }
inline bool ValidColorHistory(std::wstring const& v) {
    if (v.empty() || v.size() > 3 || v.front() == L'0') return false;
    for (wchar_t c : v) if (c < L'0' || c > L'9') return false;
    return _wtoi(v.c_str()) >= 1 && _wtoi(v.c_str()) <= 100;
}
inline std::string Narrow8(std::wstring const& t) {
    std::string o(WideCharToMultiByte(CP_UTF8, 0, t.c_str(), -1, nullptr, 0, nullptr, nullptr), 0);
    if (!o.empty()) { WideCharToMultiByte(CP_UTF8, 0, t.c_str(), -1, o.data(), static_cast<int>(o.size()), nullptr, nullptr); o.pop_back(); }
    return o;
}
inline std::wstring Widen8(std::string const& t) {
    std::wstring o(MultiByteToWideChar(CP_UTF8, 0, t.c_str(), -1, nullptr, 0), 0);
    if (!o.empty()) { MultiByteToWideChar(CP_UTF8, 0, t.c_str(), -1, o.data(), static_cast<int>(o.size())); o.pop_back(); }
    return o;
}
inline int ClickActionValue(std::wstring const& v) { return v == L"copy" ? 1 : v == L"close" ? 2 : 0; }
inline std::wstring ClickActionName(int v) { return v == 1 ? L"copy" : v == 2 ? L"close" : L"editor"; }

// ini -> the original's JSON text (pure; returns false if the JSON cannot be patched).
inline bool ApplyColorPickerOptions(std::string& json, std::function<std::wstring(std::wstring const&, std::wstring const&)> const& get) {
    bool ok = true;
    auto chord = ParseChordText(get(L"hotkey", L"Win+Shift+C"));
    if (chord.Valid()) {
        char buf[160];
        snprintf(buf, sizeof(buf), "{\"win\":%s,\"ctrl\":%s,\"alt\":%s,\"shift\":%s,\"code\":%u,\"key\":\"\"}", (chord.modifiers & MOD_WIN) ? "true" : "false", (chord.modifiers & MOD_CONTROL) ? "true" : "false",
                 (chord.modifiers & MOD_ALT) ? "true" : "false", (chord.modifiers & MOD_SHIFT) ? "true" : "false", chord.key);
        ok = JsonPatchProperty(json, "ActivationShortcut", buf) && ok;
    }
    auto boolObj = [&](wchar_t const* k, wchar_t const* fb) { return get(k, fb) == L"1" ? "{\"value\":true}" : "{\"value\":false}"; };
    ok = JsonPatchProperty(json, "changecursor", boolObj(L"changecursor", L"1")) && ok;
    ok = JsonPatchProperty(json, "showcolorname", boolObj(L"showname", L"0")) && ok;
    ok = JsonPatchProperty(json, "activationaction", get(L"activation", L"picker") == L"editor" ? "0" : "1") && ok;
    ok = JsonPatchProperty(json, "primaryclickaction", std::to_string(ClickActionValue(get(L"primary", L"editor")))) && ok;
    ok = JsonPatchProperty(json, "middleclickaction", std::to_string(ClickActionValue(get(L"middle", L"copy")))) && ok;
    ok = JsonPatchProperty(json, "secondaryclickaction", std::to_string(ClickActionValue(get(L"secondary", L"close")))) && ok;
    auto format = get(L"format", L"HEX"); if (!ValidColorFormat(format)) format = L"HEX";
    ok = JsonPatchProperty(json, "copiedcolorrepresentation", "\"" + Narrow8(format) + "\"") && ok;
    auto history = get(L"history", L"20"); if (!ValidColorHistory(history)) history = L"20";
    ok = JsonPatchProperty(json, "colorhistorylimit", Narrow8(history)) && ok;
    return ok;
}
// The original's JSON -> ini values (first-run import of the user's existing PowerToys settings).
inline void ImportColorPickerOptions(std::string const& json, std::function<void(std::wstring const&, std::wstring const&)> const& put) {
    std::string raw;
    auto flag = [&](char const* key) { return JsonReadProperty(json, key, raw) ? (raw.find("true") != std::string::npos ? L"1" : L"0") : nullptr; };
    if (auto v = flag("changecursor")) put(L"changecursor", v);
    if (auto v = flag("showcolorname")) put(L"showname", v);
    if (JsonReadProperty(json, "activationaction", raw)) put(L"activation", atoi(raw.c_str()) == 0 ? L"editor" : L"picker");
    if (JsonReadProperty(json, "primaryclickaction", raw)) put(L"primary", ClickActionName(atoi(raw.c_str())));
    if (JsonReadProperty(json, "middleclickaction", raw)) put(L"middle", ClickActionName(atoi(raw.c_str())));
    if (JsonReadProperty(json, "secondaryclickaction", raw)) put(L"secondary", ClickActionName(atoi(raw.c_str())));
    if (JsonReadProperty(json, "copiedcolorrepresentation", raw) && raw.size() > 2) { auto f = Widen8(raw.substr(1, raw.size() - 2)); if (ValidColorFormat(f)) put(L"format", f); }
    if (JsonReadProperty(json, "colorhistorylimit", raw)) { auto h = Widen8(raw); if (ValidColorHistory(h)) put(L"history", h); }
    std::string shortcut;
    if (JsonReadProperty(json, "ActivationShortcut", shortcut)) {
        auto has = [&](char const* k) { auto p = shortcut.find(std::string("\"") + k + "\""); return p != std::string::npos && shortcut.find("true", p) < shortcut.find(',', p); };
        ChordSpec c; c.modifiers = (has("win") ? MOD_WIN : 0) | (has("ctrl") ? MOD_CONTROL : 0) | (has("alt") ? MOD_ALT : 0) | (has("shift") ? MOD_SHIFT : 0);
        auto p = shortcut.find("\"code\""); if (p != std::string::npos) { p = shortcut.find(':', p); c.key = p == std::string::npos ? 0 : static_cast<UINT>(atoi(shortcut.c_str() + p + 1)); }
        if (c.Valid() && c.modifiers) put(L"hotkey", FormatChord(c));
    }
}
} // namespace ydesk
