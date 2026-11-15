// Tests the actual owned source contract, without loading a provider DLL.
#include "../../../.local/modules-r18-2026-11-13/source/PowerToys/src/common/utils/ydesk_module_context.h"
#include <cstdio>

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2) return 90;
    int failures = 0;
    auto check = [&](bool value, const char* name) { printf("%s %s\n", value ? "PASS" : "FAIL", name); if (!value) ++failures; };
    auto rejectsPath = [](std::wstring_view path) { try { YDeskModule::Path(path); return false; } catch (...) { return true; } };
    check(!YDeskModule::Ready() && rejectsPath(L"settings.json"), "factory data context fails closed before explicit initialization");
    constexpr auto event = L"Local\\YDesk.FindMyMouse.test-user.session-1";
    check(FAILED(YDeskModule::Initialize(nullptr, event)), "reject null root");
    check(FAILED(YDeskModule::Initialize(L"relative\\YDesk\\Modules\\FindMyMouse", event)), "reject relative root");
    check(FAILED(YDeskModule::Initialize(L"\\\\server\\share\\YDesk\\Modules\\FindMyMouse", event)), "reject network root");
    check(FAILED(YDeskModule::Initialize(L"C:\\Users\\test\\Microsoft\\PowerToys\\YDesk\\Modules\\FindMyMouse", event)), "reject provider-root component");
    check(FAILED(YDeskModule::Initialize(argv[1], L"PowerToys.FindMyMouse")), "reject foreign trigger namespace");
    check(FAILED(YDeskModule::Initialize(argv[1], L"Local\\YDesk.FindMyMouse.bad\\name")), "reject nested trigger namespace");
    check(SUCCEEDED(YDeskModule::Initialize(argv[1], event)), "initialize project-local owned root");
    check(YDeskModule::Ready() && YDeskModule::EventName() == event, "explicit event identity retained");
    check(SUCCEEDED(YDeskModule::Initialize(argv[1], event)), "same context initialization is idempotent");
    check(FAILED(YDeskModule::Initialize(argv[1], L"Local\\YDesk.FindMyMouse.another")), "initialized context cannot be replaced");
    check(rejectsPath(L"..\\settings.json"), "reject traversal child");
    check(rejectsPath(L"C:\\settings.json"), "reject absolute child");
    check(rejectsPath(L"settings.json:secret"), "reject alternate data stream child");
    check(YDeskModule::Path(L"settings.json").parent_path() == YDeskModule::Path(), "settings stay directly in owned module root");
    check(YDeskModule::Path(L"ModuleInterface\\Logs\\v1\\log.log").wstring().starts_with(YDeskModule::Path().wstring()), "logger path stays inside owned module root");
    printf("RESULT failures=%d\n", failures);
    return failures ? 1 : 0;
}
