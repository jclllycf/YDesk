#include "../src/productivity_tools.h"
#include "../src/win_key_routing.h"
#include <cassert>
#include <cstdio>
#include <set>

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring(argv[1]) == L"--activate")
        return ydesk::RunProductivityTool(argv[2], false, true);
    std::set<std::wstring> ids;
    for (auto const& tool : ydesk::kProductivityTools) {
        assert(ids.insert(tool.id).second);
        assert(tool.group >= 1 && tool.group <= 4);
        assert(ydesk::FindProductivityTool(tool.id) == &tool);
    }
    assert(!ydesk::FindProductivityTool(L"../PowerToys.exe --arbitrary"));
    assert(ydesk::RunProductivityTool(L"invalid", false, true) == ERROR_INVALID_PARAMETER);
    // Simple Win+V is owned only when enabled. Modified V/T stay with providers.
    for (bool enabled : {false, true}) for (unsigned win : {ydesk::WinKeyRouting::Left, ydesk::WinKeyRouting::Right})
        for (bool modified : {false, true}) for (unsigned key : {'V', 'T'}) {
            ydesk::WinKeyRouting route;
            if (enabled) route.Take('V');
            unsigned bit = win == ydesk::WinKeyRouting::Left ? 1 : 2;
            assert(!route.Route(win, true, false, 0, modified, true).consume);
            auto down = route.Route(key, true, false, bit, modified, true);
            bool take = enabled && !modified && key == 'V';
            assert(down.consume == take && down.winX == take);
            assert(!route.Route(key, true, false, bit, modified, true).winX);
            assert(route.Route(key, false, false, bit, modified, true).consume == take);
            auto up = route.Route(win, false, false, bit, modified, true);
            assert(!up.consume && !up.start);
        }
    // Missing events must stay missing: signalling cannot create a false-ready endpoint.
    auto missing = L"Local\\YDesk.Test.Absent.Productivity.Event";
    assert(!ydesk::SignalProductivityEvent(missing));
    assert(!OpenEventW(EVENT_MODIFY_STATE, FALSE, missing));
    auto name = L"Local\\YDesk.Test.Productivity.Event";
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, name);
    assert(event && ydesk::SignalProductivityEvent(name));
    assert(WaitForSingleObject(event, 0) == WAIT_OBJECT_0);
    CloseHandle(event);
    wprintf(L"Productivity routing/IPC/catalog tests passed. Provider: %ls\n", ydesk::PowerToysDirectory().c_str());
    return 0;
}
