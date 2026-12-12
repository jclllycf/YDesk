#include "../src/tool_app_exclusions.h"
#include <cassert>
#include <filesystem>
#include <fstream>

namespace exclusions = ydesk::app_exclusions;
namespace rules = ydesk::folderpicker_rules;
namespace fs = std::filesystem;

namespace {
void Write(std::wstring const& path, std::string_view data) {
    std::ofstream file(fs::path(path), std::ios::binary | std::ios::trunc);
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    file.close();
    assert(file);
}

std::string Read(std::wstring const& path) {
    std::string data;
    assert(exclusions::detail::ReadFileBytes(path, data));
    return data;
}

void CheckLists(std::string const& json, exclusions::NativeTool const& tool,
                exclusions::Entries const& manual, exclusions::Entries const& automatic) {
    exclusions::Entries observedManual, observedAutomatic;
    assert(exclusions::detail::GetLists(json, tool, observedManual, observedAutomatic));
    assert(observedManual == manual);
    assert(observedAutomatic == automatic);

    std::string property, value;
    std::wstring decoded;
    assert(ydesk::JsonReadProperty(json, tool.list, property));
    assert(ydesk::JsonReadRootProperty(property, "value", value) && exclusions::detail::Unquote(value, decoded));
    auto effective = manual;
    effective.insert(effective.end(), automatic.begin(), automatic.end());
    assert(rules::Split(decoded, L"\r\n") == effective);
}
}

int wmain() {
    using exclusions::NormalizeEntry;
    assert(NormalizeEntry(L"  MEDIA.exe \t") == L"MEDIA.exe");
    assert(NormalizeEntry(L"  \"D:/Games/游戏 工具.exe\" ") == LR"(D:\Games\游戏 工具.exe)");
    assert(NormalizeEntry(LR"(\\server\share\Game.exe)") == LR"(\\server\share\Game.exe)");
    assert(NormalizeEntry(L"*.exe").empty());
    assert(NormalizeEntry(L"script.bat").empty());
    assert(NormalizeEntry(LR"(D:Relative.exe)").empty());
    assert(NormalizeEntry(LR"(Relative\Game.exe)").empty());
    assert(NormalizeEntry(L"good.exe\nanother.exe").empty());

    std::wstring quoted = L"D:\\游戏\\🚀.exe\r\nLegacy=\"Keep\"";
    auto encoded = exclusions::detail::Quote(quoted);
    std::wstring decoded;
    assert(encoded.find("\\u6e38\\u620f") != encoded.npos);
    assert(encoded.find("\\ud83d\\ude80") != encoded.npos);
    assert(exclusions::detail::Unquote(encoded, decoded) && decoded == quoted);
    assert(exclusions::detail::Unquote(R"("游戏.exe")", decoded) && decoded == L"游戏.exe");
    assert(!exclusions::detail::Unquote(R"("\u6g38")", decoded));

    auto root = fs::temp_directory_path() /
        (L"ydesk-exclusion-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    assert(fs::create_directory(root));
    auto grabPath = (root / L"grab-settings.json").wstring();
    auto grab = *exclusions::Find(L"grabandmove");
    auto modifier = *exclusions::Find(L"grabandmove.modifier");
    // Match both native settings properties without signalling a live module's refresh event.
    grab.id = L"test-grabandmove";
    auto original = std::string("\xef\xbb\xbf") + R"json({
  "name":"GrabAndMove", "version":"1.0",
  "properties":{
    "excluded_apps": {"value":"User.exe\r\nTool (legacy)","annotation":"keep"},
    "excluded_apps_for_modifier": {"value":"D:\\Apps\\用户.exe"},
    "doNotActivateOnGameMode": {"value":true},
    "preserveThisOption": { "value": [1,true,"other"] }
  },
  "unknown": {"value":23}
})json";
    Write(grabPath, original);

    std::wstring game = LR"(d:\library\steamapps\common\tmodloader\dotnet\dotnet.exe)";
    exclusions::Entries grabManual{L"User.exe", L"Tool (legacy)"};
    exclusions::Entries modifierManual{LR"(D:\Apps\用户.exe)"};
    assert(exclusions::UpdateAutomatic(grab, grabPath, game));
    auto updated = Read(grabPath);
    assert(updated.starts_with("\xef\xbb\xbf"));
    CheckLists(updated, grab, grabManual, {game});
    CheckLists(updated, modifier, modifierManual, {game});
    assert(updated.find(R"("annotation":"keep")") != updated.npos);
    assert(updated.find(R"("preserveThisOption": { "value": [1,true,"other"] })") != updated.npos);
    assert(updated.find(R"("unknown": {"value":23})") != updated.npos);
    assert(exclusions::UpdateAutomatic(grab, grabPath, LR"(D:\Library\SteamApps\Common\tModLoader\dotnet\dotnet.exe)"));
    assert(Read(grabPath) == updated);

    assert(ydesk::JsonPatchProperty(updated, grab.gameOption, R"({"value":false})"));
    Write(grabPath, updated);
    assert(exclusions::UpdateAutomatic(grab, grabPath, game));
    updated = Read(grabPath);
    CheckLists(updated, grab, grabManual, {});
    CheckLists(updated, modifier, modifierManual, {});
    assert(!exclusions::detail::GameProtection(updated, grab));

    auto quick = *exclusions::Find(L"quickaccent");
    auto quickPath = (root / L"quick" / L"settings.json").wstring();
    assert(exclusions::UpdateAutomatic(quick, quickPath, L""));
    assert(!fs::exists(quickPath));
    assert(exclusions::UpdateAutomatic(quick, quickPath, game));
    updated = Read(quickPath);
    CheckLists(updated, quick, {}, {game});
    assert(exclusions::detail::GameProtection(updated, quick));

    // Native settings can already contain the same absolute executable as a manual row.
    exclusions::Entries quickManual{LR"(D:\Library\SteamApps\Common\tModLoader\dotnet\dotnet.exe)", L"Existing.exe"};
    assert(exclusions::detail::SetLists(updated, quick, quickManual, {game}));
    Write(quickPath, updated);
    assert(exclusions::UpdateAutomatic(quick, quickPath, game));
    assert(Read(quickPath) == updated);
    CheckLists(updated, quick, quickManual, {});

    exclusions::Entries history;
    for (size_t index = 0; index < 128; ++index) history.push_back(L"D:\\Fixtures\\Game" + std::to_wstring(index) + L".exe");
    assert(exclusions::detail::SetLists(updated, quick, quickManual, history));
    Write(quickPath, updated);
    std::wstring next = LR"(D:\Fixtures\NewGame.exe)";
    assert(exclusions::UpdateAutomatic(quick, quickPath, next));
    history.erase(history.begin());
    history.push_back(next);
    CheckLists(Read(quickPath), quick, quickManual, history);
    assert(exclusions::UpdateAutomatic(quick, quickPath, L"", true));
    CheckLists(Read(quickPath), quick, quickManual, {});

    auto pickerIni = (root / L"mods.ini").wstring();
    Write(pickerIni, "\xff\xfe");
    std::wstring pickerValue = LR"(legacy*.exe;C:/游戏/Game.exe)";
    for (size_t index = 0; index < 80; ++index) pickerValue += L";entry" + std::to_wstring(index) + L".exe";
    assert(WritePrivateProfileStringW(L"folderpicker", L"exclude", pickerValue.c_str(), pickerIni.c_str()));
    auto picker = rules::Read(pickerIni, L"folderpicker", L"exclude");
    assert(picker.size() == 82);
    assert(rules::Matches(picker, L"LEGACY01.EXE", LR"(D:\Other\LEGACY01.EXE)"));
    assert(rules::Matches(picker, L"Game.exe", LR"(c:\游戏\game.exe)"));
    assert(!rules::Matches(picker, L"Game.exe", LR"(D:\游戏\game.exe)"));
    assert(rules::Matches(picker, L"entry79.exe", LR"(D:\Other\entry79.exe)"));
    assert(!rules::Matches(picker, L"Game.exe", LR"(C:\游戏\game.exe.backup)"));
    fs::remove_all(root);
    return 0;
}
