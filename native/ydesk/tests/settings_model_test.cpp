#include "../src/settings_model.h"
#include <cassert>
#include <cstdio>

int wmain(int argc, wchar_t** argv) {
    using namespace ydesk;
    assert(argc == 2); // caller-owned temporary directory; never installed settings
    std::wstring directory = argv[1];
    assert(CreateDirectoryW(directory.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS);
    auto path = directory + L"\\settings-model-test.ini";
    assert(GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES);
    SettingsModel model(path);
    assert(model.Value(L"glass.strength") == L"100" && !model.Dirty());
    assert(model.Value(kNativeVoiceGlassId) == L"1");
    for (auto const& widget : kBarWidgets) {
        assert(model.Value(widget.id) == (widget.enabled ? L"1" : L"0"));
        assert(!model.Set(widget.id, L"true"));
    }
    assert(!model.Set(L"unknown.key", L"1"));
    assert(model.Set(L"awake.mode", L"timed") && !model.Set(L"awake.mode", L"on") && model.Set(L"awake.minutes", L"90") && !model.Set(L"awake.minutes", L"0") && !model.Set(L"awake.minutes", L"9999") && model.Set(L"awake.display", L"1") && !model.RestartNeeded());
    assert(model.Set(L"awake.mode", L"passive") && model.Set(L"awake.minutes", L"60") && model.Set(L"awake.display", L"0"));
    for (auto bad : {L"-1", L"201", L"001", L"x", L"1\n[section]", L"1.5"}) assert(!model.Set(L"glass.strength", bad));
    assert(!model.Set(L"glass.rainbow", L"301"));
    assert(!model.Set(L"statusbar.tray", L"true"));
    assert(!model.Set(L"ui.language", L"../settings"));
    assert(model.Set(L"glass.mode", L"1") && !model.RestartNeeded());
    assert(model.Set(L"skin.quicksettings", L"0") && model.RestartNeeded());
    assert(model.Set(L"glass.strength", L"145"));
    std::vector<std::wstring> changed; DWORD error{};
    assert(model.Save(changed, error)); assert(error == 0 && changed.size() == 3 && !model.Dirty());
    assert(model.Value(L"skin.quicksettings") == L"0");
    assert(WritePrivateProfileStringW(L"winkeys", L"h", L"0", path.c_str()));
    assert(model.Set(kNativeVoiceGlassId, L"0") && !model.RestartNeeded());
    assert(model.Save(changed, error) && changed.size() == 1 && changed[0] == kNativeVoiceGlassId);
    auto receiver = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    assert(receiver && !PublishNativeVoiceGlassSetting(receiver, path.c_str()) && !NativeVoiceGlassEnabled(receiver));
    assert(model.Set(kNativeVoiceGlassId, L"1") && model.Save(changed, error));
    assert(PublishNativeVoiceGlassSetting(receiver, path.c_str()) && NativeVoiceGlassEnabled(receiver));
    assert(GetPrivateProfileIntW(L"winkeys", L"h", 1, path.c_str()) == 0);
    DestroyWindow(receiver);
    assert(WritePrivateProfileStringW(L"unrelated", L"custom", L"preserve me", path.c_str()));
    assert(WritePrivateProfileStringW(L"glass", L"engine", L"field", path.c_str()));
    assert(model.Set(L"dock.maximized", L"keep"));
    assert(model.Save(changed, error)); assert(changed.size() == 1 && changed[0] == L"dock.maximized");
    wchar_t value[64]{};
    GetPrivateProfileStringW(L"unrelated", L"custom", L"", value, 64, path.c_str()); assert(std::wstring(value) == L"preserve me");
    GetPrivateProfileStringW(L"glass", L"engine", L"", value, 64, path.c_str()); assert(std::wstring(value) == L"field");
    puts("PASS validated ranges, persisted values, unknown keys and sections preserved");
    assert(model.Set(L"glass.strength", L"150"));
    assert(WritePrivateProfileStringW(L"glass", L"strength", L"155", path.c_str()));
    assert(!model.Save(changed, error) && error == ERROR_SHARING_VIOLATION);
    GetPrivateProfileStringW(L"glass", L"strength", L"", value, 64, path.c_str()); assert(std::wstring(value) == L"155");
    model.Reload(); assert(model.Value(L"glass.strength") == L"155" && !model.Dirty());
    assert(model.Set(L"ui.language", L"zh-CN") && model.RestartNeeded()); model.Discard(); assert(!model.Dirty());
    assert(model.Set(L"productivity.enabled", L"1") && model.RestartNeeded());
    assert(model.Save(changed, error));
    assert(model.Set(L"glass.mode", L"2"));
    assert(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY));
    assert(!model.Save(changed, error) && model.Dirty());
    assert(SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL));
    GetPrivateProfileStringW(L"glass", L"mode", L"", value, 64, path.c_str()); assert(std::wstring(value) == L"1");
    assert(model.Save(changed, error));
    assert(model.Set(L"statusbar.cpu", L"0") && model.Set(L"statusbar.download", L"0") && !model.RestartNeeded());
    assert(model.Save(changed, error) && changed.size() == 2);
    assert(model.Value(L"statusbar.cpu") == L"0" && model.Value(L"statusbar.download") == L"0");
    assert(model.Value(L"statusbar.upload") == L"1" && model.Value(L"statusbar.clock") == L"1");
    assert(DeleteFileW(path.c_str()));
    puts("PASS same-key conflict, reload/discard, restart flags and failed-write preservation");
}

