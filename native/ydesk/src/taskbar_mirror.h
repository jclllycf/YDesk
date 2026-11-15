// Reads the native taskbar's app buttons (pinned + running, in the user's
// order) through UI Automation. The dock uses it once, to start out with
// exactly the apps the user had pinned. Each button exposes its
// AppUserModelID as "Appid: <id>".
#pragma once

#include "tray_bridge.h"

#include "shell_apps.h"

#include <knownfolders.h>
#include <uiautomation.h>

#include <map>
#include <string>
#include <vector>

namespace ydesk {

struct TaskbarButton {
    std::wstring appId;
    std::wstring uiaName;
};

inline constexpr CLSID kCLSID_CUIAutomation{0xff48dba4, 0x60ef, 0x4201, {0xaa, 0x87, 0x54, 0x10, 0x3e, 0xef, 0x59, 0x4e}};
inline constexpr IID kIID_IUIAutomation{0x30cbe57d, 0xd9d0, 0x452a, {0xab, 0x13, 0x7a, 0xc5, 0xac, 0x48, 0x25, 0xee}};

// Reads the primary taskbar's app buttons. Empty if the taskbar or UI
// Automation is unavailable (the caller then falls back to the pin folder).
inline std::vector<TaskbarButton> ReadTaskbarButtons() {
    std::vector<TaskbarButton> buttons;
    HWND tray = ExplorerTaskbar();
    if (!tray) return buttons;
    // One client per thread, kept: creating UI Automation clients is costly.
    thread_local winrt::com_ptr<IUIAutomation> automation;
    if (!automation && FAILED(CoCreateInstance(kCLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, kIID_IUIAutomation, automation.put_void()))) return buttons;
    winrt::com_ptr<IUIAutomationElement> root;
    if (FAILED(automation->ElementFromHandle(tray, root.put())) || !root) return buttons;
    VARIANT cls;
    VariantInit(&cls);
    cls.vt = VT_BSTR;
    cls.bstrVal = SysAllocString(L"Taskbar.TaskListButtonAutomationPeer");
    winrt::com_ptr<IUIAutomationCondition> condition;
    automation->CreatePropertyCondition(UIA_ClassNamePropertyId, cls, condition.put());
    VariantClear(&cls);
    winrt::com_ptr<IUIAutomationElementArray> found;
    if (!condition || FAILED(root->FindAll(TreeScope_Descendants, condition.get(), found.put())) || !found) return buttons;
    int count = 0;
    found->get_Length(&count);
    for (int i = 0; i < count; i++) {
        winrt::com_ptr<IUIAutomationElement> element;
        if (FAILED(found->GetElement(i, element.put()))) continue;
        BSTR id = nullptr, name = nullptr;
        element->get_CurrentAutomationId(&id);
        element->get_CurrentName(&name);
        std::wstring automationId = id ? id : L"";
        constexpr std::wstring_view prefix = L"Appid: ";
        if (automationId.rfind(prefix, 0) == 0) {
            buttons.push_back({automationId.substr(prefix.size()), name ? name : L""});
        }
        SysFreeString(id);
        SysFreeString(name);
    }
    return buttons;
}

// Start menu shortcuts by lower-case name, both the machine's and the user's.
inline std::map<std::wstring, std::wstring> const& StartMenuShortcuts() {
    static std::map<std::wstring, std::wstring> shortcuts;
    static ULONGLONG builtAt = 0;
    if (builtAt && GetTickCount64() - builtAt < 5 * 60 * 1000) return shortcuts;
    shortcuts.clear();
    for (auto folderId : {FOLDERID_CommonPrograms, FOLDERID_Programs}) {
        wchar_t* base = nullptr;
        if (FAILED(SHGetKnownFolderPath(folderId, 0, nullptr, &base))) continue;
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(base, std::filesystem::directory_options::skip_permission_denied, ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            if (Lower(it->path().extension().wstring()) == L".lnk") shortcuts.emplace(Lower(it->path().stem().wstring()), it->path().wstring());
        }
        CoTaskMemFree(base);
    }
    builtAt = GetTickCount64();
    return shortcuts;
}

// Dock apps in taskbar order with their running windows attached. Each gets
// the best source for its icon and launch: the Apps folder entry, the exe
// path, a pinned/Start menu shortcut, or (last) its running window's exe.
inline std::vector<AppEntry> BuildAppsFromTaskbar(std::vector<TaskbarButton> const& buttons) {
    auto pins = LoadTaskbarPins();
    std::vector<AppEntry> apps;
    for (auto const& b : buttons) {
        AppEntry app;
        app.appId = b.appId;
        app.targetPath = ResolveAppIdPath(b.appId);
        app.pinned = b.uiaName.find(L"pinned") != std::wstring::npos || b.uiaName.find(L"已固定") != std::wstring::npos;
        std::wstring label = b.uiaName.substr(0, b.uiaName.find(L" - "));
        if (label.size() > 7 && label.ends_with(L" pinned")) label.resize(label.size() - 7);

        std::wstring appsFolder = L"shell:AppsFolder\\" + b.appId;
        auto pin = std::find_if(pins.begin(), pins.end(), [&](AppEntry const& p) {
            return (!p.appId.empty() && Lower(p.appId) == Lower(b.appId)) || (!app.targetPath.empty() && p.targetPath == app.targetPath);
        });
        if (pin != pins.end()) {
            app.pinned = true;  // running pinned apps do not say "pinned" in their name
            app.launchPath = app.iconPath = pin->launchPath;
            if (app.targetPath.empty()) app.targetPath = pin->targetPath;
        } else if (ShellItemExists(appsFolder)) {
            app.launchPath = app.iconPath = appsFolder;
        } else if (!app.targetPath.empty()) {
            app.launchPath = app.iconPath = app.targetPath;
        } else {
            auto const& start = StartMenuShortcuts();
            auto found = start.find(Lower(label));
            if (found != start.end()) app.launchPath = app.iconPath = found->second;
        }
        app.name = ShellDisplayName(app.launchPath.empty() ? appsFolder : app.launchPath);
        if (app.name.empty() || app.launchPath.empty() || app.launchPath.ends_with(L".lnk")) app.name = label;
        apps.push_back(std::move(app));
    }
    EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
        auto& list = *reinterpret_cast<std::vector<AppEntry>*>(param);
        if (!IsAppWindow(hwnd)) return TRUE;
        std::wstring id = Lower(WindowAppId(hwnd));
        std::wstring exe = id.empty() ? WindowExe(hwnd) : std::wstring();
        for (auto& app : list) {
            if ((!id.empty() && Lower(app.appId) == id) || (!exe.empty() && app.targetPath == exe)) {
                app.windows.push_back(hwnd);
                // Nothing better known: the running window's own program.
                if (app.iconPath.empty()) {
                    app.iconPath = WindowExe(hwnd);
                    if (app.launchPath.empty()) app.launchPath = app.iconPath;
                }
                break;
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&apps));
    return apps;
}

}  // namespace ydesk
