#pragma once
#include <windows.h>
#include <algorithm>
#include <cwchar>
#include <string>
#include <string_view>

namespace ydesk::game_policy {

inline std::wstring NormalizeImagePath(std::wstring_view image) {
    std::wstring path(image);
    std::replace(path.begin(), path.end(), L'/', L'\\');
    if (!path.empty()) CharLowerBuffW(path.data(), static_cast<DWORD>(path.size()));
    if (path.starts_with(L"\\\\?\\unc\\")) path.replace(0, 8, L"\\\\");
    else if (path.starts_with(L"\\\\?\\") && path.size() > 6 && path[5] == L':') path.erase(0, 4);
    return path;
}

inline std::wstring_view ImageName(std::wstring_view image) {
    auto split = image.find_last_of(L"\\/");
    return split == image.npos ? image : image.substr(split + 1);
}

inline std::wstring ProcessImagePath(DWORD pid) {
    if (!pid) return {};
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    std::wstring path(1024, L'\0');
    for (;;) {
        DWORD count = static_cast<DWORD>(path.size());
        if (QueryFullProcessImageNameW(process, 0, path.data(), &count)) {
            path.resize(count);
            break;
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || path.size() == 32768) {
            path.clear();
            break;
        }
        path.resize(path.size() * 2);
    }
    CloseHandle(process);
    return path;
}

inline DWORD WindowImagePid(HWND hwnd) {
    DWORD pid = 0;
    wchar_t windowClass[32]{};
    if (GetClassNameW(hwnd, windowClass, 32) && !wcscmp(windowClass, L"ApplicationFrameWindow")) {
        // A packaged app may have its actual input window inside ApplicationFrameHost.
        HWND content = FindWindowExW(hwnd, nullptr, L"Windows.UI.Core.CoreWindow", nullptr);
        if (content && GetWindowThreadProcessId(content, &pid) && pid) return pid;
    }
    GetWindowThreadProcessId(hwnd, &pid);
    return pid;
}

inline std::wstring WindowImagePath(HWND hwnd) {
    return ProcessImagePath(WindowImagePid(hwnd));
}

namespace detail {
inline bool LocalMarker(std::wstring const& path, bool directory = false) {
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) == directory;
}

inline bool GogGameManifest(std::wstring const& directory) {
    WIN32_FIND_DATAW data{};
    HANDLE scan = FindFirstFileExW((directory + L"\\goggame-*.info").c_str(), FindExInfoBasic, &data,
                                   FindExSearchNameMatch, nullptr, 0);
    if (scan == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    do {
        std::wstring_view name(data.cFileName);
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || name.size() <= 13) continue;
        auto id = name.substr(8, name.size() - 8 - 5);
        found = id.find_first_not_of(L"0123456789") == id.npos;
    } while (!found && FindNextFileW(scan, &data));
    FindClose(scan);
    return found;
}

inline bool HasLocalGameMarkers(std::wstring_view executable, std::wstring_view normalized) {
    // Ignore UNC and mapped network drives when looking for local installation markers.
    if (normalized.size() <= 3 || normalized[1] != L':' || normalized[2] != L'\\') return false;
    std::wstring drive(normalized.substr(0, 3));
    if (GetDriveTypeW(drive.c_str()) != DRIVE_FIXED) return false;

    std::wstring path(executable);
    std::replace(path.begin(), path.end(), L'/', L'\\');
    if (!path.starts_with(L"\\\\?\\")) path.insert(0, L"\\\\?\\");
    auto split = path.find_last_of(L'\\');
    if (split == path.npos || split <= 6) return false;

    auto directory = path.substr(0, split);
    DWORD attributes = GetFileAttributesW(directory.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    auto filename = std::wstring_view(path).substr(split + 1);
    auto extension = filename.rfind(L'.');
    auto stem = filename.substr(0, extension);
    auto unityData = directory + L"\\" + std::wstring(stem) + L"_Data";
    if (LocalMarker(unityData, true) &&
        (LocalMarker(directory + L"\\UnityPlayer.dll") || LocalMarker(unityData + L"\\globalgamemanagers"))) return true;
    if (LocalMarker(directory + L"\\" + std::wstring(stem) + L".pck")) return true;
    if (LocalMarker(directory + L"\\www\\js\\rpg_core.js") && LocalMarker(directory + L"\\www\\data\\System.json")) return true;
    if (LocalMarker(directory + L"\\js\\rmmz_core.js") && LocalMarker(directory + L"\\data\\System.json")) return true;

    // Installed games can launch from a nested engine or bundled runtime directory.
    for (int level = 0; level < 5; ++level) {
        if (LocalMarker(directory + L"\\.egstore", true) || LocalMarker(directory + L"\\MicrosoftGame.config") ||
            GogGameManifest(directory)) return true;
        auto parent = directory.find_last_of(L'\\');
        if (parent == directory.npos || parent <= 6) break;
        directory.resize(parent);
        attributes = GetFileAttributesW(directory.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) break;
    }
    return false;
}
}  // namespace detail

// Use on discovery of an executable, not on each keyboard or mouse event.
inline bool HasGameIdentity(std::wstring_view executablePath) {
    auto path = NormalizeImagePath(executablePath);
    auto name = ImageName(path);
    if (!name.ends_with(L".exe")) return false;
    for (auto client : {
        L"unity.exe", L"unrealeditor.exe", L"ue4editor.exe", L"steam.exe", L"steamwebhelper.exe",
        L"epicgameslauncher.exe", L"epicwebhelper.exe", L"battle.net.exe", L"battle.net launcher.exe",
        L"galaxyclient.exe", L"ubisoftconnect.exe", L"riotclientservices.exe", L"riotclientux.exe",
        L"chrome.exe", L"msedge.exe", L"firefox.exe", L"brave.exe", L"opera.exe", L"vivaldi.exe",
        L"blender.exe", L"obs64.exe", L"obs32.exe", L"aseprite.exe", L"wallpaper32.exe", L"wallpaper64.exe",
        L"wallpaperui.exe", L"update.exe", L"updater.exe", L"setup.exe", L"unins000.exe"
    }) {
        if (name == client) return false;
    }
    for (auto known : {
        L"easyanticheat.exe", L"easyanticheat_eos.exe", L"beservice.exe", L"beservice_x64.exe", L"battleye.exe",
        L"vgc.exe", L"vgtray.exe", L"faceit.exe", L"eac_launcher.exe", L"xigncode.exe", L"gameguard.exe",
        L"sguard.exe", L"sguard64.exe", L"ace-service.exe", L"pnkbstra.exe", L"pnkbstrb.exe",
        L"terraria.exe", L"tmodloader.exe", L"tmodloaderserver.exe", L"minecraft.windows.exe", L"minecraftlauncher.exe",
        L"robloxplayerbeta.exe", L"robloxplayerlauncher.exe", L"cs2.exe", L"csgo.exe", L"valorant-win64-shipping.exe",
        L"league of legends.exe", L"lor.exe", L"overwatch.exe", L"wow.exe", L"wowclassic.exe", L"hearthstone.exe",
        L"diablo iv.exe", L"sc2_x64.exe", L"genshinimpact.exe", L"yuanshen.exe", L"starrail.exe",
        L"zenlesszonezero.exe", L"fortniteclient-win64-shipping.exe", L"eldenring.exe"
    }) {
        if (name == known) return true;
    }
    constexpr std::wstring_view steamLibrary = L"\\steamapps\\common\\";
    if (auto offset = path.find(steamLibrary); offset != path.npos) {
        auto installPath = std::wstring_view(path).substr(offset + steamLibrary.size());
        auto folder = installPath.substr(0, installPath.find(L'\\'));
        for (auto utility : {
            L"obs studio", L"blender", L"sharex", L"wallpaper_engine", L"soundpad", L"lossless scaling",
            L"bongocat", L"vpet", L"steamworks shared"
        }) {
            if (folder == utility) return false;
        }
        return installPath.find(L'\\') != installPath.npos;
    }
    for (auto folder : {
        L"\\riot games\\league of legends\\game\\", L"\\riot games\\valorant\\live\\",
        L"\\riot games\\legends of runeterra\\live\\", L"\\ubisoft game launcher\\games\\", L"\\ubisoft connect\\games\\",
        L"\\ea games\\", L"\\origin games\\", L"\\gog games\\", L"\\gog galaxy\\games\\", L"\\xboxgames\\",
        L"\\wegameapps\\", L"\\.minecraft\\runtime\\", L"\\minecraft launcher\\runtime\\",
        L"\\modrinth app\\meta\\java_versions\\", L"\\prismlauncher\\java\\", L"\\tmodloader\\dotnet\\",
        L"\\easyanticheat\\", L"\\easyanticheat_eos\\", L"\\battleye\\", L"\\xigncode\\", L"\\gameguard\\", L"\\anticheatexpert\\"
    }) {
        if (path.find(folder) != path.npos) return true;
    }
    if ((name.ends_with(L"-win64-shipping.exe") || name.ends_with(L"-win64-test.exe")) &&
        path.find(L"\\binaries\\win64\\") != path.npos) return true;

    return detail::HasLocalGameMarkers(executablePath, path);
}

inline bool HasGameWindowIdentity(HWND hwnd, std::wstring_view executablePath) {
    if (!hwnd || executablePath.empty()) return false;
    if (HasGameIdentity(executablePath)) return true;
    auto name = ImageName(executablePath);
    if (name.size() != 8 && name.size() != 9) return false;
    if (CompareStringOrdinal(name.data(), static_cast<int>(name.size()), L"java.exe", 8, TRUE) != CSTR_EQUAL &&
        CompareStringOrdinal(name.data(), static_cast<int>(name.size()), L"javaw.exe", 9, TRUE) != CSTR_EQUAL) return false;

    // A Minecraft instance can use an arbitrary system-wide Java runtime.
    wchar_t windowClass[32]{}, title[48]{};
    GetClassNameW(hwnd, windowClass, 32);
    if (wcscmp(windowClass, L"GLFW30") != 0 && wcscmp(windowClass, L"LWJGL") != 0) return false;
    GetWindowTextW(hwnd, title, 48);
    std::wstring_view caption(title);
    return caption == L"Minecraft" || caption.starts_with(L"Minecraft ") || caption.starts_with(L"Minecraft*");
}

}  // namespace ydesk::game_policy
