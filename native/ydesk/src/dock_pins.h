// The apps kept in the dock, in the user's order, stored in
// %LOCALAPPDATA%\YDesk\dock.tsv (UTF-8, one app per line: AppUserModelID,
// program, launch, icon, name; tab-separated). Started once from the
// taskbar's pins; after that the dock owns the list (drag to reorder, Keep in
// Dock / Remove from Dock). Shortcut files the pins point at are copied to
// %LOCALAPPDATA%\YDesk\Pins so they keep working on their own.
#pragma once

#include "log.h"
#include "shell_apps.h"

#include <fstream>
#include <sstream>

namespace ydesk {

inline std::filesystem::path YDeskDataDir() {
    return std::filesystem::path(LogPath()).parent_path();
}

inline std::string Utf8(std::wstring const& text) {
    int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

inline std::wstring Wide(std::string const& text) {
    int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n);
    return out;
}

inline bool LoadDockPins(std::vector<AppEntry>& pins) {
    std::ifstream file(YDeskDataDir() / L"dock.tsv", std::ios::binary);
    if (!file) return false;
    pins.clear();
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::wstring> fields;
        std::stringstream parts(line);
        std::string field;
        while (std::getline(parts, field, '\t')) fields.push_back(Wide(field));
        fields.resize(5);
        AppEntry app;
        app.appId = fields[0];
        app.targetPath = fields[1];
        app.launchPath = fields[2];
        app.iconPath = fields[3];
        app.name = fields[4];
        RepairSteamClient(app);
        app.name = PreferredName(app);
        app.pinned = true;
        if (!app.launchPath.empty() || !app.appId.empty()) pins.push_back(std::move(app));
    }
    return true;
}

inline void SaveDockPins(std::vector<AppEntry> const& pins) {
    auto clean = [](std::wstring s) {
        for (auto& c : s) if (c == L'\t' || c == L'\r' || c == L'\n') c = L' ';
        return Utf8(s);
    };
    auto path = YDeskDataDir() / L"dock.tsv";
    auto temp = path;
    temp += L".new";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file) return;
        file << "# YDesk dock: AppUserModelID\tprogram\tlaunch\ticon\tname\n";
        for (auto const& p : pins) {
            file << clean(p.appId) << '\t' << clean(p.targetPath) << '\t' << clean(p.launchPath) << '\t' << clean(p.iconPath) << '\t'
                 << clean(p.name) << '\n';
        }
    }
    MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

// Pins that point at the taskbar's own shortcut files get private copies, so
// they keep their arguments (browser profiles...) even if the taskbar's
// files go away.
inline void KeepShortcutCopies(std::vector<AppEntry>& pins) {
    auto folder = YDeskDataDir() / L"Pins";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    for (auto& p : pins) {
        RepairSteamClient(p);
        if (Lower(std::filesystem::path(p.launchPath).extension().wstring()) != L".lnk") continue;
        auto copy = folder / std::filesystem::path(p.launchPath).filename();
        if (CopyFileW(p.launchPath.c_str(), copy.c_str(), FALSE)) {
            if (p.iconPath == p.launchPath) p.iconPath = copy.wstring();
            p.launchPath = copy.wstring();
        }
    }
}

}  // namespace ydesk
