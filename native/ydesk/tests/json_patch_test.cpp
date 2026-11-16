#include "../src/json_patch.h"
#include <cstdio>
static int g_failed = 0;
static void Check(char const* n, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", n); if (!ok) ++g_failed; }
int wmain() {
    using namespace ydesk;
    std::string j = "{\n  \"properties\": {\n    \"ActivationShortcut\": {\"win\": true, \"code\": 67},\n    \"changecursor\": {\"value\": false},\n    \"copiedcolorrepresentation\": \"HE}X\\\"\",\n    \"colorhistory\": null\n  },\n  \"name\": \"ColorPicker\",\n  \"version\": \"1.2\"\n}";
    std::string raw;
    Check("read string with braces/quotes", JsonReadProperty(j, "copiedcolorrepresentation", raw) && raw == "\"HE}X\\\"\"");
    Check("read object", JsonReadProperty(j, "changecursor", raw) && raw == "{\"value\": false}");
    Check("replace object value", JsonPatchProperty(j, "changecursor", "{\"value\":true}") && j.find("\"changecursor\": {\"value\":true}") != std::string::npos);
    Check("replace string", JsonPatchProperty(j, "copiedcolorrepresentation", "\"RGB\"") && j.find("\"copiedcolorrepresentation\": \"RGB\"") != std::string::npos);
    Check("add missing int key inside properties", JsonPatchProperty(j, "colorhistorylimit", "30") && JsonReadProperty(j, "colorhistorylimit", raw) && raw == "30");
    Check("outer keys untouched", j.find("\"name\": \"ColorPicker\"") != std::string::npos && j.find("\"version\": \"1.2\"") != std::string::npos);
    Check("null value replaced", JsonPatchProperty(j, "colorhistory", "[]") && JsonReadProperty(j, "colorhistory", raw) && raw == "[]");
    Check("shortcut object replaced", JsonPatchProperty(j, "ActivationShortcut", "{\"win\":false,\"code\":69}") && j.find("{\"win\":false,\"code\":69}") != std::string::npos);
    Check("name key outside properties is not matched", !JsonReadProperty(j, "version", raw));
    std::string empty = "{\"properties\":{}}";
    Check("add into empty properties", JsonPatchProperty(empty, "a", "1") && empty == "{\"properties\":{\"a\":1}}");
    std::string bad = "not json";
    Check("bad input rejected", !JsonPatchProperty(bad, "a", "1"));
    std::printf("%s\n", g_failed ? "RESULT FAILED" : "RESULT OK");
    return g_failed;
}
