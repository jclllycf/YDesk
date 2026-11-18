// YDesk shell adapter mods (folder picker, resource redirect, Explorer file sizes): features that live inside
// other programs. YDesk itself never injects: the separate ydesk-inject.exe controller (native/inject) loads
// Mods\ydmod-<id>.dll into the user's own processes according to %LOCALAPPDATA%\YDesk\inject\mods.ini.
// This module only writes that file and makes sure the controller runs (started with YDesk's pid, so it unloads
// every mod and exits when YDesk ends; switching the last mod off also ends it).
#pragma once
#include "module_manager.h"
#include <shlobj.h>
#include <string>

namespace ydesk {
class ShellAdapterMod : public Module {
public:
    ShellAdapterMod(std::wstring id, std::wstring title, std::wstring controllerExe, std::wstring defaultInclude = L"*") : m_id(std::move(id)), m_title(std::move(title)), m_exe(std::move(controllerExe)), m_include(std::move(defaultInclude)) {}
    std::wstring Id() const override { return m_id; }
    std::wstring Title() const override { return m_title; }
    std::wstring DefaultChord() const override { return L""; }
    bool Enable(std::wstring& error) override {
        std::wstring dll = m_exe.substr(0, m_exe.find_last_of(L'\\')) + L"\\Mods\\ydmod-" + m_id + L".dll";
        if (GetFileAttributesW(m_exe.c_str()) == INVALID_FILE_ATTRIBUTES || GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES) { error = L"shell adapter files are not installed"; return false; }
        std::wstring ini = IniPath(); if (ini.empty()) { error = L"no data folder"; return false; }
        for (size_t i = ini.find(L'\\', 3); i != std::wstring::npos; i = ini.find(L'\\', i + 1)) CreateDirectoryW(ini.substr(0, i).c_str(), nullptr);
        wchar_t has[8]{}; GetPrivateProfileStringW(m_id.c_str(), L"include", L"", has, 8, ini.c_str());
        if (!has[0]) WritePrivateProfileStringW(m_id.c_str(), L"include", m_include.c_str(), ini.c_str());  // editable in the file; the controller's safety filters always apply
        if (m_id == L"filesizes") DeleteFileW((ini.substr(0, ini.find_last_of(L'\\')) + L"\\filesizes-guard.ini").c_str());  // switching it on again clears the crash guard
        WritePrivateProfileStringW(m_id.c_str(), L"enabled", L"1", ini.c_str());
        StartController();
        m_on = true; return true;
    }
    void Disable() override {
        std::wstring ini = IniPath();
        if (!ini.empty()) WritePrivateProfileStringW(m_id.c_str(), L"enabled", L"0", ini.c_str());  // the controller unloads this mod's instances
        m_on = false;
    }
    void Shutdown() override {}  // YDesk exit: the controller notices and unloads everything; the setting stays on for the next start
    ModuleState State() const override { return m_on ? ModuleState::Running : ModuleState::Off; }
    std::wstring Detail() const override { return m_on ? L"loaded into allowed processes by ydesk-inject" : L""; }

private:
    static std::wstring IniPath() {
        PWSTR local = nullptr; std::wstring p;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) p = std::wstring(local) + L"\\YDesk\\inject\\mods.ini";
        CoTaskMemFree(local); return p;
    }
    void StartController() {
        if (HANDLE running = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\YDesk.Inject")) { CloseHandle(running); return; }
        std::wstring command = L"\"" + m_exe + L"\" --parent " + std::to_wstring(GetCurrentProcessId());
        STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
        if (CreateProcessW(m_exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    }
    std::wstring m_id, m_title, m_exe, m_include; bool m_on{};
};
}  // namespace ydesk
