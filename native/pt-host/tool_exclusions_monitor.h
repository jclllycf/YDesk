#pragma once
#include "../ydesk/src/tool_app_exclusions.h"
#include <map>

namespace ydesk {
class ToolExclusionsMonitor {
public:
    explicit ToolExclusionsMonitor(std::wstring_view dll) {
        struct Module { wchar_t const* dll; wchar_t const* id; };
        static constexpr Module modules[] = {
            {L"PowerToys.PowerAccentModuleInterface.dll", L"quickaccent"},
            {L"PowerToys.GrabAndMoveModuleInterface.dll", L"grabandmove"},
            {L"PowerToys.FindMyMouse.dll", L"findmymouse"},
            {L"PowerToys.FancyZonesModuleInterface.dll", L"fancyzones"},
            {L"PowerToys.AlwaysOnTopModuleInterface.dll", L"alwaysontop"},
        };
        for (auto const& module : modules) if (app_exclusions::Equal(dll, module.dll)) {
            m_tool = app_exclusions::Find(module.id);
            m_path = app_exclusions::NativePath(*m_tool);
            break;
        }
    }

    bool NeedsMonitoring() const { return !m_path.empty() && m_tool->id != L"alwaysontop"; }

    void Refresh(HWND window, bool force = false) {
        if (!NeedsMonitoring()) return;
        auto stamp = SettingsStamp();
        if (window != m_window || force) SelectWindow(window);
        if (!force && !m_retry && stamp == m_stamp && (m_gameImage.empty() || m_gameImage == m_processedImage)) return;
        if (!app_exclusions::UpdateAutomatic(*m_tool, m_path, m_gameImage)) {
            m_retry = true;
            return;
        }
        m_retry = false;
        m_processedImage = m_gameImage;
        m_stamp = SettingsStamp();
    }

    void Stop() {
        if (NeedsMonitoring()) app_exclusions::UpdateAutomatic(*m_tool, m_path, L"", true);
    }

    void ApplyFindMyMouse(auto&& apply) {
        if (!m_tool || m_tool->id != L"findmymouse" || m_path.empty() || m_retry || m_appliedStamp == m_stamp) return;
        std::string json;
        if (!app_exclusions::detail::ReadFileBytes(m_path, json)) return;
        auto wide = app_exclusions::detail::FromBytes(json);
        if (!wide.empty() && wide.front() == 0xfeff) wide.erase(0, 1);
        if (!wide.empty()) apply(wide.c_str());
        m_appliedStamp = m_stamp;
    }

    bool SkipAlwaysOnTop(HWND window) {
        if (!m_tool || m_tool->id != L"alwaysontop" || !window || m_path.empty()) return false;
        auto path = game_policy::WindowImagePath(window);
        if (path.empty()) return false;
        std::string json;
        return app_exclusions::detail::ReadFileBytes(m_path, json) && app_exclusions::detail::GameProtection(json, *m_tool) &&
            (IsGameExecutable(path) || game_policy::HasGameWindowIdentity(window, path));
    }

private:
    ULONGLONG SettingsStamp() const {
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if (!GetFileAttributesExW(m_path.c_str(), GetFileExInfoStandard, &info)) return 0;
        return (static_cast<ULONGLONG>(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime;
    }

    bool IsGameExecutable(std::wstring const& image) {
        auto normalized = game_policy::NormalizeImagePath(image);
        if (auto found = m_classified.find(normalized); found != m_classified.end()) return found->second;
        if (m_classified.size() >= 256) m_classified.clear();
        bool game = game_policy::HasGameIdentity(image);
        m_classified.emplace(std::move(normalized), game);
        return game;
    }

    void SelectWindow(HWND window) {
        m_window = window;
        auto path = window ? game_policy::WindowImagePath(window) : std::wstring{};
        m_gameImage = !path.empty() && IsGameExecutable(path) ? game_policy::NormalizeImagePath(path) : std::wstring{};
    }

    app_exclusions::NativeTool const* m_tool{};
    std::wstring m_path, m_gameImage, m_processedImage;
    std::map<std::wstring, bool> m_classified;
    HWND m_window{};
    ULONGLONG m_stamp{}, m_appliedStamp{};
    bool m_retry{};
};
}  // namespace ydesk
