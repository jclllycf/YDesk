#include "../../inject/game_process_policy.h"
#include <cassert>
#include <filesystem>
#include <fstream>

using namespace ydesk::game_policy;
namespace fs = std::filesystem;

int wmain() {
    assert(NormalizeImagePath(LR"(\\?\D:\Games\TERRARIA.EXE)") == LR"(d:\games\terraria.exe)");
    assert(NormalizeImagePath(LR"(\\?\UNC\SERVER\Share\Runner.exe)") == LR"(\\server\share\runner.exe)");
    assert(NormalizeImagePath(L"D:/Games/Runner.EXE") == LR"(d:\games\runner.exe)");

    assert(HasGameIdentity(LR"(D:\Library\steamapps\common\tModLoader\dotnet\dotnet.exe)"));
    assert(HasGameIdentity(LR"(D:\Portable\tModLoader\dotnet\dotnet.exe)"));
    assert(HasGameIdentity(LR"(D:\XboxGames\Game\Content\Run.exe)"));
    assert(HasGameIdentity(LR"(D:\Library\Indie\Binaries\Win64\Indie-Win64-Shipping.exe)"));
    assert(HasGameIdentity(LR"(D:\Portable\Beservice_x64.exe)"));
    assert(HasGameIdentity(LR"(D:\Portable\Terraria.exe)"));
    assert(!HasGameIdentity(LR"(C:\Program Files\dotnet\dotnet.exe)"));
    assert(!HasGameIdentity(LR"(D:\Library\steamapps\common\Blender\blender.exe)"));
    assert(!HasGameIdentity(LR"(D:\Library\steamapps\common\OBS Studio\bin\64bit\obs64.exe)"));
    assert(!HasGameIdentity(LR"(D:\Library\steamapps\common\ShareX\ShareX.exe)"));
    assert(!HasGameIdentity(LR"(D:\Library\steamapps\common\Lossless Scaling\LosslessScaling.exe)"));
    assert(!HasGameIdentity(LR"(D:\Library\steamapps\common\wallpaper_engine\bin\webwallpaper32.exe)"));
    assert(!HasGameIdentity(LR"(D:\Library\steamapps\common\Example\updater.exe)"));
    assert(!HasGameIdentity(LR"(D:\Library\SteamApps\Commonplace\ordinary.exe)"));
    assert(!HasGameIdentity(LR"(D:\BattleyeReporting\ordinary.exe)"));
    assert(!HasGameIdentity(LR"(D:\Riot Games\Riot Client\RiotClientServices.exe)"));
    assert(!HasGameIdentity(LR"(D:\Epic Games\Launcher\Portal\Binaries\Win64\EpicGamesLauncher.exe)"));
    assert(!HasGameIdentity(LR"(\\server\share\ordinary.exe)"));

    auto root = fs::temp_directory_path() /
        (L"ydesk-game-policy-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    assert(fs::create_directory(root));

    auto unity = root / L"Unity Fixture";
    fs::create_directories(unity / L"Fixture_Data");
    std::ofstream(unity / L"UnityPlayer.dll") << "fixture";
    assert(HasGameIdentity((unity / L"Fixture.exe").wstring()));
    assert(!HasGameIdentity((unity / L"Unrelated.exe").wstring()));

    auto epic = root / L"Custom Epic Install";
    fs::create_directories(epic / L".egstore");
    fs::create_directories(epic / L"runtime" / L"bin");
    assert(HasGameIdentity((epic / L"runtime" / L"bin" / L"Player.exe").wstring()));

    auto gog = root / L"Custom GOG Install";
    fs::create_directories(gog / L"engine");
    std::ofstream(gog / L"goggame-note.info") << "fixture";
    assert(!HasGameIdentity((gog / L"engine" / L"Player.exe").wstring()));
    std::ofstream(gog / L"goggame-1207658904.info") << "fixture";
    assert(HasGameIdentity((gog / L"engine" / L"Player.exe").wstring()));

    auto rpg = root / L"RPG Maker Fixture";
    fs::create_directories(rpg / L"www" / L"js");
    fs::create_directories(rpg / L"www" / L"data");
    std::ofstream(rpg / L"www" / L"js" / L"rpg_core.js") << "fixture";
    assert(!HasGameIdentity((rpg / L"Game.exe").wstring()));
    std::ofstream(rpg / L"www" / L"data" / L"System.json") << "{}";
    assert(HasGameIdentity((rpg / L"Game.exe").wstring()));
    fs::remove_all(root);

    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"GLFW30";
    cls.lpfnWndProc = DefWindowProcW;
    assert(RegisterClassW(&cls));
    HWND window = CreateWindowExW(0, cls.lpszClassName, L"Minecraft 1.21", WS_OVERLAPPED,
                                  0, 0, 100, 100, nullptr, nullptr, cls.hInstance, nullptr);
    assert(window);
    assert(WindowImagePid(window) == GetCurrentProcessId());
    assert(ImageName(NormalizeImagePath(WindowImagePath(window))) == L"game_process_policy_test.exe");
    assert(HasGameWindowIdentity(window, LR"(C:\Program Files\Java\bin\javaw.exe)"));
    assert(!HasGameWindowIdentity(window, LR"(C:\Program Files\dotnet\dotnet.exe)"));
    SetWindowTextW(window, L"Minecraft Documentation Browser");
    assert(!HasGameWindowIdentity(window, LR"(C:\Tools\msedge.exe)"));
    SetWindowTextW(window, L"Java Application");
    assert(!HasGameWindowIdentity(window, LR"(C:\Program Files\Java\bin\javaw.exe)"));
    DestroyWindow(window);
    return 0;
}
