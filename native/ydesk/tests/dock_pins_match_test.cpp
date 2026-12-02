// Every running app lands on exactly one dock icon (user, 2026-11-07: "务必确保固定栏和临时栏中只能有一个
// 应用icon的存在"): the dock's pins against what runs now, on this machine, plus fixed cases.
#include <windows.h>
#include "../src/shell_apps.h"
#include "../src/dock_pins.h"
#include <cstdio>
using namespace ydesk;

int wmain() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    int failures = 0;
    auto check = [&](bool ok, wchar_t const* what) {
        if (!ok) failures++;
        wprintf(L"%ls  %ls\n", ok ? L"ok  " : L"FAIL", what);
    };
    // Fixed cases.
    AppEntry claudePin{L"Claude", L"shell:AppsFolder\\Claude_pzs8sxrjxfjjc!Claude",
                       L"c:\\program files\\windowsapps\\claude_4.16336.0.0_x64__pzs8sxrjxfjjc\\app\\claude.exe", L"YDesk.Claude.Original"};
    AppEntry claudeRun{};
    claudeRun.appId = L"Claude_pzs8sxrjxfjjc!Claude";
    claudeRun.targetPath = claudePin.targetPath;
    check(SameApp(claudePin, claudeRun), L"a pin with its own ID, launched as the package's app: the package's window");
    AppEntry chromePin{L"Chrome", L"C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\Google Chrome.lnk", L"c:\\program files\\google\\chrome\\application\\chrome.exe", L"Chrome"};
    AppEntry pwaRun{};
    pwaRun.appId = L"Chrome._crx_agimnkijcaahngcdmfeangaknmldooml";
    pwaRun.targetPath = chromePin.targetPath;
    check(!SameApp(chromePin, pwaRun), L"Chrome's pin is not a web app Chrome runs (its own ID)");
    AppEntry chromeRun{};
    chromeRun.appId = L"Chrome";
    chromeRun.targetPath = chromePin.targetPath;
    check(SameApp(chromePin, chromeRun), L"Chrome's pin: Chrome's window");
    // A saved Steam WebHelper pin must repair itself from the same install
    // without relying on a Steam process or rewriting the pins file.
    auto steamRoot = std::filesystem::temp_directory_path() /
        (L"YDesk-Steam-pin-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directory(steamRoot);
    auto steamExe = steamRoot / L"steam.exe";
    std::ofstream(steamExe).close();
    AppEntry steam{L"Steam Client WebHelper"};
    steam.appId = kSteamClientId;
    steam.targetPath = steam.launchPath = steam.iconPath =
        (steamRoot / L"bin\\cef\\cef.win64\\steamwebhelper.exe").wstring();
    check(RepairSteamClient(steam) && steam.name == L"Steam" && steam.targetPath == Lower(steamExe.wstring()) &&
          steam.iconPath == steam.targetPath && !Lower(steam.launchPath).ends_with(L"steamwebhelper.exe"),
          L"legacy Steam WebHelper pin resolves to the installed client");
    check(SteamClientImage((steamRoot / L"steamwebhelper.exe").wstring()).empty(),
          L"unrelated helper outside the Steam layout is not reassigned");
    std::filesystem::remove(steamExe);
    std::filesystem::remove(steamRoot);
    // This machine: each running app matched by at most one pin, and listed.
    std::vector<AppEntry> pins;
    LoadDockPins(pins);
    auto running = ScanRunningApps();
    for (auto const& r : running) {
        int matches = 0;
        std::wstring which;
        for (auto const& p : pins)
            if (SameApp(p, r)) {
                matches++;
                which += L" [" + p.name + L"]";
            }
        if (!matches)  // (the dock's second pass)
            for (auto const& p : pins)
                if (SameProgram(p, r)) {
                    matches = 1;
                    which = L" [" + p.name + L"] by program";
                    break;
                }
        // Not on a pin, though a pin runs the same program: two icons for it (the 2026-11-07 Claude).
        std::wstring twin;
        if (!matches)
            for (auto const& p : pins)
                if (!p.targetPath.empty() && _wcsicmp(p.targetPath.c_str(), r.targetPath.c_str()) == 0) twin = p.name;
        wprintf(L"%ls running %ls | %ls -> %d pin(s)%ls%ls\n", twin.empty() && matches <= 1 ? L"    " : L"FAIL", r.appId.c_str(), r.targetPath.c_str(),
                matches, which.c_str(), twin.empty() ? L"" : (L"  (shown twice: same program as pin " + twin + L")").c_str());
        if (matches > 1 || !twin.empty()) failures++;
    }
    wprintf(failures ? L"FAILED %d\n" : L"PASS\n", failures);
    return failures ? 1 : 0;
}
