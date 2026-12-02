// Unit test for ResolveToolSettingsPage mapping across all PowerToys SettingsWindow names and YDesk tool ids.
#include <cassert>
#include <cstdio>
#include "../src/module_language_sync.h"

int wmain() {
    using ydesk::ResolveToolSettingsPage;
    assert(ResolveToolSettingsPage(L"ColorPicker") == 101);
    assert(ResolveToolSettingsPage(L"color-picker") == 101);
    assert(ResolveToolSettingsPage(L"Awake") == 100);
    assert(ResolveToolSettingsPage(L"Peek") == 400);
    assert(ResolveToolSettingsPage(L"FancyZones") == 102);
    assert(ResolveToolSettingsPage(L"AlwaysOnTop") == 103);
    assert(ResolveToolSettingsPage(L"CropAndLock") == 104);
    assert(ResolveToolSettingsPage(L"GrabAndMove") == 105);
    assert(ResolveToolSettingsPage(L"MouseUtils") == 106);
    assert(ResolveToolSettingsPage(L"FindMyMouse") == 106);
    assert(ResolveToolSettingsPage(L"MouseHighlighter") == 107);
    assert(ResolveToolSettingsPage(L"PowerAccent") == 108);
    assert(ResolveToolSettingsPage(L"QuickAccent") == 108);
    assert(ResolveToolSettingsPage(L"PowerOcr") == 109);
    assert(ResolveToolSettingsPage(L"PowerOCR") == 109);
    assert(ResolveToolSettingsPage(L"TextExtractor") == 109);
    assert(ResolveToolSettingsPage(L"AdvancedPaste") == 110);
    assert(ResolveToolSettingsPage(L"ShortcutGuide") == 111);
    assert(ResolveToolSettingsPage(L"MeasureTool") == 112);
    assert(ResolveToolSettingsPage(L"ScreenRuler") == 112);
    assert(ResolveToolSettingsPage(L"FileExplorer") == 113);
    assert(ResolveToolSettingsPage(L"PowerPreview") == 113);
    assert(ResolveToolSettingsPage(L"EnvironmentVariables") == 114);
    assert(ResolveToolSettingsPage(L"envvars") == 114);
    assert(ResolveToolSettingsPage(L"RegistryPreview") == 115);
    assert(ResolveToolSettingsPage(L"FileLocksmith") == 200);
    assert(ResolveToolSettingsPage(L"ImageResizer") == 201);
    assert(ResolveToolSettingsPage(L"PowerRename") == 202);
    assert(ResolveToolSettingsPage(L"NewPlus") == 203);
    assert(ResolveToolSettingsPage(L"CmdPal") == 204);
    assert(ResolveToolSettingsPage(L"Dashboard") == 4);
    assert(ResolveToolSettingsPage(L"Overview") == 4);

    // Root-level JSON patching for Command Palette settings.json ("Language": "zh-CN" / "en-US").
    std::string sample = "{\n  \"Hotkey\": {\"Win\": false},\n  \"Language\": \"\",\n  \"Nested\": {\"Language\": \"keep\"}\n}";
    std::string raw;
    assert(ydesk::JsonReadRootProperty(sample, "Language", raw) && raw == "\"\"");
    assert(ydesk::JsonPatchRootProperty(sample, "Language", "\"zh-CN\""));
    assert(ydesk::JsonReadRootProperty(sample, "Language", raw) && raw == "\"zh-CN\"");
    assert(sample.find("\"Nested\": {\"Language\": \"keep\"}") != std::string::npos);

    std::string missingKey = "{\n  \"AllowExternalReload\": true\n}";
    assert(ydesk::JsonPatchRootProperty(missingKey, "Language", "\"en-US\""));
    assert(ydesk::JsonReadRootProperty(missingKey, "Language", raw) && raw == "\"en-US\"");

    std::puts("pt_settings_mapping_test: ALL 38 ASSERTIONS PASSED");
    return 0;
}
