// Validated, transactional edits to YDesk's own preferences. Unrelated keys and
// provider files are never rewritten from a canned configuration.
#pragma once
#include <windows.h>
#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <vector>
#include "awake_module.h"
#include "module_manager.h"
#include "colorpicker_options.h"
#include "voice_glass_settings.h"
#include "status_bar_layout.h"

namespace ydesk {
struct SettingDefinition {
    wchar_t const *id, *section, *key, *fallback;
    bool restart;
};
inline constexpr SettingDefinition kBaseYDeskSettings[] = {
    {L"glass.mode", L"glass", L"mode", L"0", false},
    {L"glass.material", L"glass", L"material", L"jelly_clear", false},  // 果冻玻璃 · 澄澈/氤氲/朦胧, 光学玻璃 · 晶莹/剔透/柔雾 (launchpad_material.h, glass_studio.h)
    {L"text.color", L"text", L"color", L"white", false},
    {L"input.adapt", L"input", L"adapt", L"text", false},  // the input panels: the words adapt ("text", default), or the "glass" does
    {L"input.theme", L"input", L"theme", L"light", false},  // the input panels: light (black words), or dark (white words)
    {L"glass.strength", L"glass", L"strength", L"100", true},
    {L"glass.adaptive", L"glass", L"adaptive", L"1", true},
    {L"glass.rainbow", L"glass", L"rainbow", L"100", true},
    {L"desktop.syncnew", L"desktop", L"syncnew", L"1", false},
    {L"dock.maximized", L"dock", L"maximized", L"shrink", false},
    {L"dock.middleclose", L"dock", L"middleclose", L"1", false},
    {L"dock.middlekill", L"dock", L"middlekill", L"1", false},
    {L"dock.volumewheel", L"dock", L"volumewheel", L"1", false},
    {L"browser.tabwheel", L"browser", L"tabwheel", L"0", false},
    {L"browser.tabmiddleclose", L"browser", L"tabmiddleclose", L"1", false},
    {L"statusbar.enabled", L"statusbar", L"enabled", L"1", true},
    {L"statusbar.reserve", L"statusbar", L"reserve", L"1", true},
    {L"statusbar.tray", L"statusbar", L"tray", L"1", true},
    {L"winkeys.space", L"winkeys", L"space", L"1", true},
    {kNativeVoiceGlassId, kVoiceSettingsSection, kVoiceGlassKey, L"1", false},
    {L"start.own", L"start", L"own", L"1", true},
    {L"desktop.cover", L"desktop", L"cover", L"1", true},
    {L"desktop.files_on_desktop", L"desktop", L"files_on_desktop", L"0", false},
    {L"desktop.apps_on_desktop", L"desktop", L"apps_on_desktop", L"0", false},
    {L"icons.source", L"icons", L"source", L"auto", false},
    {L"apps.icon_plate", L"apps", L"icon_plate", L"auto", false},
    {L"dock.icon_plate", L"dock", L"icon_plate", L"auto", false},
    {L"skin.quicksettings", L"skin", L"quicksettings", L"1", true},
    {L"ui.language", L"ui", L"language", L"en-US", true},
    {L"productivity.enabled", L"productivity", L"enabled", L"0", true},
    // YDesk-owned Awake module (awake_module.h). Applies live, no restart.
    {L"awake.mode", L"awake", L"mode", L"passive", false},
    {L"awake.display", L"awake", L"display", L"0", false},
    {L"awake.minutes", L"awake", L"minutes", L"60", false},
    {L"awake.until", L"awake", L"until", L"", false},
    {L"fileexplorer.enabled", L"fileexplorer", L"enabled", L"0", false},
    {L"fancyzones.enabled", L"fancyzones", L"enabled", L"0", false},
    {L"fancyzones.hotkey.0", L"fancyzones", L"hotkey.0", L"", false},
    {L"fancyzones.restoresize", L"fancyzones", L"restoresize", L"1", false},
    {L"fancyzones.hotkey.ex", L"fancyzones", L"hotkey.ex", L"", false},
    {L"alwaysontop.enabled", L"alwaysontop", L"enabled", L"0", false},
    {L"alwaysontop.hotkey.0", L"alwaysontop", L"hotkey.0", L"", false},
    {L"alwaysontop.hotkey.1", L"alwaysontop", L"hotkey.1", L"", false},
    {L"alwaysontop.hotkey.2", L"alwaysontop", L"hotkey.2", L"", false},
    {L"alwaysontop.hotkey.ex", L"alwaysontop", L"hotkey.ex", L"", false},
    {L"cropandlock.enabled", L"cropandlock", L"enabled", L"0", false},
    {L"cropandlock.hotkey.0", L"cropandlock", L"hotkey.0", L"", false},
    {L"cropandlock.hotkey.1", L"cropandlock", L"hotkey.1", L"", false},
    {L"cropandlock.hotkey.2", L"cropandlock", L"hotkey.2", L"", false},
    {L"cropandlock.hotkey.ex", L"cropandlock", L"hotkey.ex", L"", false},
    {L"grabandmove.enabled", L"grabandmove", L"enabled", L"0", false},
    {L"grabandmove.hotkey.0", L"grabandmove", L"hotkey.0", L"", false},
    {L"grabandmove.hotkey.1", L"grabandmove", L"hotkey.1", L"", false},
    {L"grabandmove.hotkey.2", L"grabandmove", L"hotkey.2", L"", false},
    {L"grabandmove.hotkey.ex", L"grabandmove", L"hotkey.ex", L"", false},
    {L"findmymouse.enabled", L"findmymouse", L"enabled", L"0", false},
    {L"findmymouse.hotkey.0", L"findmymouse", L"hotkey.0", L"", false},
    {L"findmymouse.hotkey.1", L"findmymouse", L"hotkey.1", L"", false},
    {L"findmymouse.hotkey.2", L"findmymouse", L"hotkey.2", L"", false},
    {L"findmymouse.hotkey.ex", L"findmymouse", L"hotkey.ex", L"", false},
    {L"mousehighlighter.enabled", L"mousehighlighter", L"enabled", L"0", false},
    {L"mousehighlighter.hotkey.0", L"mousehighlighter", L"hotkey.0", L"", false},
    {L"mousehighlighter.hotkey.1", L"mousehighlighter", L"hotkey.1", L"", false},
    {L"mousehighlighter.hotkey.2", L"mousehighlighter", L"hotkey.2", L"", false},
    {L"mousehighlighter.hotkey.ex", L"mousehighlighter", L"hotkey.ex", L"", false},
    {L"quickaccent.enabled", L"quickaccent", L"enabled", L"0", false},
    {L"quickaccent.hotkey.0", L"quickaccent", L"hotkey.0", L"", false},
    {L"quickaccent.hotkey.1", L"quickaccent", L"hotkey.1", L"", false},
    {L"quickaccent.hotkey.2", L"quickaccent", L"hotkey.2", L"", false},
    {L"quickaccent.hotkey.ex", L"quickaccent", L"hotkey.ex", L"", false},
    {L"textextractor.enabled", L"textextractor", L"enabled", L"0", false},
    {L"textextractor.hotkey.0", L"textextractor", L"hotkey.0", L"", false},
    {L"textextractor.hotkey.1", L"textextractor", L"hotkey.1", L"", false},
    {L"textextractor.hotkey.2", L"textextractor", L"hotkey.2", L"", false},
    {L"textextractor.hotkey.ex", L"textextractor", L"hotkey.ex", L"", false},
    {L"advancedpaste.enabled", L"advancedpaste", L"enabled", L"0", false},
    {L"advancedpaste.hotkey.0", L"advancedpaste", L"hotkey.0", L"", false},
    {L"advancedpaste.hotkey.1", L"advancedpaste", L"hotkey.1", L"", false},
    {L"advancedpaste.hotkey.2", L"advancedpaste", L"hotkey.2", L"", false},
    {L"advancedpaste.hotkey.ex", L"advancedpaste", L"hotkey.ex", L"", false},
    {L"shortcutguide.enabled", L"shortcutguide", L"enabled", L"0", false},
    {L"shortcutguide.hotkey.0", L"shortcutguide", L"hotkey.0", L"", false},
    {L"shortcutguide.hotkey.1", L"shortcutguide", L"hotkey.1", L"", false},
    {L"shortcutguide.hotkey.2", L"shortcutguide", L"hotkey.2", L"", false},
    {L"shortcutguide.hotkey.ex", L"shortcutguide", L"hotkey.ex", L"", false},
    {L"measure.enabled", L"measure", L"enabled", L"0", false},
    {L"measure.hotkey.0", L"measure", L"hotkey.0", L"", false},
    {L"measure.hotkey.1", L"measure", L"hotkey.1", L"", false},
    {L"measure.hotkey.2", L"measure", L"hotkey.2", L"", false},
    {L"measure.hotkey.ex", L"measure", L"hotkey.ex", L"", false},
    {L"envvars.enabled", L"envvars", L"enabled", L"0", false},
    {L"envvars.hotkey.0", L"envvars", L"hotkey.0", L"", false},
    {L"envvars.hotkey.1", L"envvars", L"hotkey.1", L"", false},
    {L"envvars.hotkey.2", L"envvars", L"hotkey.2", L"", false},
    {L"envvars.hotkey.ex", L"envvars", L"hotkey.ex", L"", false},
    {L"registrypreview.enabled", L"registrypreview", L"enabled", L"0", false},
    {L"registrypreview.hotkey.0", L"registrypreview", L"hotkey.0", L"", false},
    {L"registrypreview.hotkey.1", L"registrypreview", L"hotkey.1", L"", false},
    {L"registrypreview.hotkey.2", L"registrypreview", L"hotkey.2", L"", false},
    {L"registrypreview.hotkey.ex", L"registrypreview", L"hotkey.ex", L"", false},
    {L"filelocksmith.enabled", L"filelocksmith", L"enabled", L"0", false},
    {L"imageresizer.enabled", L"imageresizer", L"enabled", L"0", false},
    {L"powerrename.enabled", L"powerrename", L"enabled", L"0", false},
    {L"newplus.enabled", L"newplus", L"enabled", L"0", false},
    {L"cmdpal.enabled", L"cmdpal", L"enabled", L"0", false},
    {L"cmdpal.hotkey", L"cmdpal", L"hotkey", L"Win+Alt+Space", false},
    {L"cmdpal.autostart", L"cmdpal", L"autostart", L"0", false},
    {L"classicmenu.enabled", L"classicmenu", L"enabled", L"0", false},
    {L"folderpicker.enabled", L"folderpicker", L"enabled", L"0", false},
    {L"resredirect.enabled", L"resredirect", L"enabled", L"0", false},
    {L"filesizes.enabled", L"filesizes", L"enabled", L"0", false},
    {L"windowarrange.enabled", L"windowarrange", L"enabled", L"0", false},
    {L"windowarrange.snap", L"windowarrange", L"snap", L"1", false},
    {L"windowarrange.slide", L"windowarrange", L"slide", L"1", false},
    {L"windowarrange.grab", L"windowarrange", L"grab", L"1", false},
    {L"windowarrange.center", L"windowarrange", L"center", L"1", false},
    {L"windowarrange.slowdown", L"windowarrange", L"slowdown", L"20", false},
    {L"peek.enabled", L"peek", L"enabled", L"0", false},
    {L"peek.hotkey", L"peek", L"hotkey", L"Ctrl+Space", false},
    {L"peek.space", L"peek", L"space", L"1", false},
    {L"colorpicker.enabled", L"colorpicker", L"enabled", L"0", false},
    {L"colorpicker.hotkey", L"colorpicker", L"hotkey", L"Win+Shift+C", false},
    {L"colorpicker.changecursor", L"colorpicker", L"changecursor", L"1", false},
    {L"colorpicker.showname", L"colorpicker", L"showname", L"0", false},
    {L"colorpicker.activation", L"colorpicker", L"activation", L"picker", false},
    {L"colorpicker.primary", L"colorpicker", L"primary", L"editor", false},
    {L"colorpicker.middle", L"colorpicker", L"middle", L"copy", false},
    {L"colorpicker.secondary", L"colorpicker", L"secondary", L"close", false},
    {L"colorpicker.format", L"colorpicker", L"format", L"HEX", false},
    {L"colorpicker.history", L"colorpicker", L"history", L"20", false},
};
inline constexpr auto kYDeskSettings = [] {
    std::array<SettingDefinition, std::size(kBaseYDeskSettings) + std::size(kBarWidgets)> settings{};
    auto next = std::copy(std::begin(kBaseYDeskSettings), std::end(kBaseYDeskSettings), settings.begin());
    for (auto const& widget : kBarWidgets)
        *next++ = {widget.id, L"statusbar", widget.key, widget.enabled ? L"1" : L"0", false};
    return settings;
}();
inline SettingDefinition const* FindYDeskSetting(std::wstring const& id) {
    for (auto const& setting : kYDeskSettings) if (id == setting.id) return &setting;
    return nullptr;
}
inline bool ValidYDeskSetting(std::wstring const& id, std::wstring const& value) {
    if (!FindYDeskSetting(id)) return false;
    if (id == L"text.color") return value == L"white" || value == L"black";
    if (id == L"input.theme") return value == L"light" || value == L"dark";
    if (id == L"input.adapt") return value == L"glass" || value == L"text";
    if (id == L"ui.language") return value == L"en-US" || value == L"zh-CN";
    if (id == L"awake.mode") return ValidAwakeMode(value);
    if (id == L"awake.minutes") return ValidAwakeMinutes(value);
    if (id.find(L".hotkey.") != std::wstring::npos) return value.empty() || (ParseChordText(value).Valid() && FormatChord(ParseChordText(value)) == value);  // empty = the module's own default
    if (id == L"awake.until") return ValidAwakeUntil(value);
    if (id == L"colorpicker.activation") return value == L"picker" || value == L"editor";
    if (id == L"colorpicker.primary" || id == L"colorpicker.middle" || id == L"colorpicker.secondary") return ValidClickAction(value);
    if (id == L"colorpicker.format") return ValidColorFormat(value);
    if (id == L"colorpicker.history") return ValidColorHistory(value);
    if (id == L"colorpicker.hotkey" || id == L"peek.hotkey" || id == L"cmdpal.hotkey") return ParseChordText(value).Valid() && FormatChord(ParseChordText(value)) == value;
    if (id == L"windowarrange.slowdown") return value == L"40" || value == L"28" || value == L"20" || value == L"14" || value == L"9";
    if (id == L"dock.maximized") return value == L"shrink" || value == L"keep";
    if (id == L"icons.source") return value == L"auto" || value == L"shell";
    if (id == L"apps.icon_plate" || id == L"dock.icon_plate")
        return value == L"auto" || value == L"none" || value == L"light" || value == L"dark";
    if (id == L"glass.mode") return value == L"0" || value == L"1" || value == L"2";
    if (id == L"glass.material") return value == L"jelly" || value == L"jelly_clear" || value == L"jelly_volumetric" || value == L"frosted" ||
                                       value == L"optical_liquid" || value == L"optical_bright" || value == L"optical_soft";
    if (id == L"glass.strength" || id == L"glass.rainbow") {
        if (value.empty() || value.size() > 3 || (value.size() > 1 && value.front() == L'0')) return false;
        int n = 0;
        for (wchar_t ch : value) { if (ch < L'0' || ch > L'9') return false; n = n * 10 + ch - L'0'; }
        return n <= (id == L"glass.strength" ? 200 : 300);
    }
    return value == L"0" || value == L"1";
}

class SettingsModel {
public:
    enum class Load { Now, OnFirstShow };
    explicit SettingsModel(std::wstring path, Load load = Load::Now) : m_path(std::move(path)) {
        if (load == Load::Now) Reload();
    }
    void Reload() {
        m_saved.clear();
        for (auto const& setting : kYDeskSettings) m_saved[setting.id] = Read(m_path, setting);
        m_draft = m_saved;
    }
    std::wstring Value(std::wstring const& id) const {
        auto it = m_draft.find(id); return it == m_draft.end() ? L"" : it->second;
    }
    bool Set(std::wstring const& id, std::wstring value) {
        if (!ValidYDeskSetting(id, value)) return false;
        m_draft[id] = std::move(value); return true;
    }
    bool Dirty() const { return m_saved != m_draft; }
    // Whether `id` has an unsaved value, and how many have.
    bool Changed(std::wstring const& id) const {
        auto saved = m_saved.find(id), draft = m_draft.find(id);
        return saved != m_saved.end() && draft != m_draft.end() && saved->second != draft->second;
    }
    int ChangedCount() const {
        int n = 0;
        for (auto const& [id, value] : m_draft) if (auto it = m_saved.find(id); it != m_saved.end() && it->second != value) ++n;
        return n;
    }
    void Discard() { m_draft = m_saved; }
    bool RestartNeeded() const {
        for (auto const& setting : kYDeskSettings)
            if (setting.restart && m_saved.at(setting.id) != m_draft.at(setting.id)) return true;
        return false;
    }
    // Saves only changed values. A same-key external edit is a conflict; other
    // changes are merged from the latest disk file immediately before saving.
    bool Save(std::vector<std::wstring>& changed, DWORD& error) {
        changed.clear(); error = ERROR_SUCCESS;
        for (auto const& setting : kYDeskSettings) {
            auto const& value = m_draft.at(setting.id);
            if (value == m_saved.at(setting.id)) continue;
            if (!ValidYDeskSetting(setting.id, value)) { error = ERROR_INVALID_DATA; return false; }
            if (Read(m_path, setting) != m_saved.at(setting.id)) { error = ERROR_SHARING_VIOLATION; return false; }
            changed.emplace_back(setting.id);
        }
        if (changed.empty()) return true;
        auto temp = m_path + L".settings-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L".tmp";
        WIN32_FILE_ATTRIBUTE_DATA before{};
        bool exists = GetFileAttributesExW(m_path.c_str(), GetFileExInfoStandard, &before) != FALSE;
        if (exists) {
            if (!CopyFileW(m_path.c_str(), temp.c_str(), TRUE)) { error = GetLastError(); return false; }
        } else {
            DWORD absent = GetLastError();
            if (absent != ERROR_FILE_NOT_FOUND) { error = absent; return false; }
            HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE) { error = GetLastError(); return false; }
            const wchar_t bom = 0xFEFF; DWORD written{};
            bool ok = WriteFile(file, &bom, sizeof(bom), &written, nullptr) && written == sizeof(bom);
            if (!ok) error = GetLastError();
            CloseHandle(file);
            if (!ok) { DeleteFileW(temp.c_str()); return false; }
        }
        auto fail = [&](DWORD code) {
            error = code;
            // CopyFile preserves the source's read-only attribute. It must not
            // prevent cleanup of our private failed-write snapshot.
            SetFileAttributesW(temp.c_str(), FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(temp.c_str()); changed.clear(); return false;
        };
        // CopyFile may have observed a newer file than the first conflict check.
        // Revalidate the snapshot we are actually editing before touching it.
        for (auto const& id : changed)
            if (Read(temp, *FindYDeskSetting(id)) != m_saved.at(id)) return fail(ERROR_SHARING_VIOLATION);
        for (auto const& id : changed) {
            auto const& setting = *FindYDeskSetting(id);
            if (!WritePrivateProfileStringW(setting.section, setting.key, m_draft.at(id).c_str(), temp.c_str())) return fail(GetLastError());
            if (Read(temp, setting) != m_draft.at(id)) return fail(ERROR_WRITE_FAULT);
        }
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, temp.c_str());
        WIN32_FILE_ATTRIBUTE_DATA current{};
        bool nowExists = GetFileAttributesExW(m_path.c_str(), GetFileExInfoStandard, &current) != FALSE;
        if (exists != nowExists || (exists && (CompareFileTime(&before.ftLastWriteTime, &current.ftLastWriteTime) ||
                before.nFileSizeHigh != current.nFileSizeHigh || before.nFileSizeLow != current.nFileSizeLow))) return fail(ERROR_SHARING_VIOLATION);
        if (!MoveFileExW(temp.c_str(), m_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return fail(GetLastError());
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, m_path.c_str());
        Reload(); return true;
    }
private:
    static std::wstring Read(std::wstring const& path, SettingDefinition const& setting) {
        wchar_t value[1024]{};
        auto fallback = setting.fallback;
        if (std::wstring_view(setting.key) == L"icon_plate") {
            auto dock = GetPrivateProfileIntW(L"dock", L"unify_icons", 1, path.c_str());
            auto on = std::wstring_view(setting.section) == L"dock" ? dock :
                GetPrivateProfileIntW(L"apps", L"icon_frames", dock, path.c_str());
            fallback = on ? L"auto" : L"none";
        }
        GetPrivateProfileStringW(setting.section, setting.key, fallback, value, ARRAYSIZE(value), path.c_str());
        return value;
    }
    std::wstring m_path;
    std::map<std::wstring, std::wstring> m_saved, m_draft;
};
} // namespace ydesk
