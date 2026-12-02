// User-owned virtual organization. This file never moves or edits a launch target.
#pragma once
#include "dock_pins.h"
#include "strings.h"
#include <iomanip>
#include <map>

namespace ydesk {
struct LauncherFolder { int tab, id; std::wstring name; bool enabled = true; int columns = 1, rows = 1;
    int place = -1; };  // among the loose apps and the other collections of its tab; -1: before them all
struct LauncherItemLayout { int folder = -1, order = 1000000; std::wstring name; };
class LauncherLayout {
public:
    static constexpr int kFilesFolder = 50;
    bool migrated = false;
    std::vector<LauncherFolder> folders;
    std::map<std::pair<int, std::wstring>, LauncherItemLayout> items;
    LauncherLayout() {
        // A new PC starts with exactly the layout the user lives in (2026-11-30): these ten, sorted by themselves, and Files.
        static constexpr wchar_t const* names[kAppGroupCount] = {L"Productivity", L"Internet & Social", L"AI", L"Developer Tools", L"Creative",
            L"Music & Video", L"Games", L"Utilities", L"System", L"Other"};
        for (int g = 0; g < kAppGroupCount; ++g) folders.push_back({0, g, names[g]});
        // Desktop app shortcuts start loose; only files/folders get automatic boxes.
        folders.push_back({1, kFilesFolder, LauncherText().files});
    }
    LauncherFolder* Find(int tab, int id) {
        for (auto& f : folders) if (f.tab == tab && f.id == id && f.enabled) return &f;
        return nullptr;
    }
    int FolderFor(int tab, std::wstring const& launch, int group) {
        auto it = items.find({tab, launch});
        int id = it == items.end() ? (tab == 1 ? (group == 0 ? -1 : kFilesFolder) : group) : it->second.folder;
        return Find(tab, id) ? id : -1;
    }
    int Order(int tab, std::wstring const& launch) const {
        auto it = items.find({tab, launch});
        return it == items.end() ? 1000000 : it->second.order;
    }
    void Assign(int tab, std::wstring const& launch, int folder) {
        items[{tab, launch}].folder = Find(tab, folder) ? folder : -1;
    }
    int Create(int tab, std::wstring name) {
        int id = 100;
        for (auto const& f : folders) id = std::max(id, f.id + 1);
        folders.push_back({tab, id, std::move(name)});
        return id;
    }
    void Dissolve(int tab, int id) {
        if (auto f = Find(tab, id)) f->enabled = false;
        for (auto& [key, item] : items) if (key.first == tab && item.folder == id) item.folder = -1;
    }
    void MoveFolder(int tab, int id, int direction) {
        for (int i = 0; i < static_cast<int>(folders.size()); ++i) if (folders[i].tab == tab && folders[i].id == id) {
            for (int j = i + direction; j >= 0 && j < static_cast<int>(folders.size()); j += direction)
                if (folders[j].tab == tab && folders[j].enabled) { std::swap(folders[i], folders[j]); return; }
            return;
        }
    }
    bool Save(std::filesystem::path const& path) const {
        auto tmp = path; tmp += L".new";
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << "YDeskLauncher 1\n";
        for (auto const& f : folders) out << "F " << f.tab << ' ' << f.id << ' ' << f.enabled << ' ' << std::quoted(Utf8(f.name)) << ' ' << f.columns << ' ' << f.rows << ' ' << f.place << '\n';
        for (auto const& [key, item] : items)
            out << "I " << key.first << ' ' << std::quoted(Utf8(key.second)) << ' ' << item.folder << ' ' << item.order << ' ' << std::quoted(Utf8(item.name)) << '\n';
        out.flush();
        if (!out.good()) return false;
        out.close();
        return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
    }
    bool Load(std::filesystem::path const& path) {
        std::ifstream in(path, std::ios::binary);
        std::string line;
        if (!std::getline(in, line) || line != "YDeskLauncher 1") return false;
        auto candidate = *this;
        candidate.folders.clear(); candidate.items.clear();
        while (std::getline(in, line)) {
            std::istringstream row(line); char type; int tab;
            if (!(row >> type >> tab) || tab < 0 || tab > 1) return false;
            if (type == 'F') {
                int id; bool enabled; std::string name;
                if (!(row >> id >> enabled >> std::quoted(name)) || id < 0) return false;
                for (auto const& f : candidate.folders) if (f.tab == tab && f.id == id) return false;
                candidate.folders.push_back({tab, id, Wide(name), enabled});
                row >> std::ws;
                if (!row.eof()) {
                    int columns, rows;
                    if (!(row >> columns >> rows) || columns < 1 || columns > 2 || rows < 1 || rows > 2) return false;
                    candidate.folders.back().columns = columns;
                    candidate.folders.back().rows = rows;
                    row >> std::ws;  // (older files end here, and older builds stop reading here)
                    if (!row.eof()) {
                        int place;
                        if (!(row >> place) || place < -1 || place > 100000) return false;
                        candidate.folders.back().place = place;
                    }
                }
            } else if (type == 'I') {
                std::string launch, name; LauncherItemLayout item;
                if (!(row >> std::quoted(launch) >> item.folder >> item.order >> std::quoted(name))) return false;
                item.name = Wide(name); candidate.items[{tab, Wide(launch)}] = item;
            } else return false;
        }
        if (in.bad()) return false;
        // A reserved definition, including a disabled one, is the migration marker.
        // Keep the v1 format readable by older builds and preserve manual overrides.
        candidate.migrated = false;
        bool hasFiles = false;
        for (auto const& f : candidate.folders) if (f.tab == 1 && f.id == kFilesFolder) hasFiles = true;
        if (!hasFiles) {
            std::erase_if(candidate.folders, [](auto const& f) { return f.tab == 1 && f.id >= 1 && f.id < kDesktopGroupCount; });
            candidate.folders.insert(candidate.folders.begin(), {1, kFilesFolder, LauncherText().files});
            for (auto& [key, item] : candidate.items)
                if (key.first == 1 && item.folder >= 1 && item.folder < kDesktopGroupCount) item.folder = kFilesFolder;
            candidate.migrated = true;
        }
        *this = std::move(candidate);
        return true;
    }
};
} // namespace ydesk
