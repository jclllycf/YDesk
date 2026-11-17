// ydesk-pkg.exe: YDesk's registrar for the signed sparse packages of the PowerToys shell extensions.
// Same Windows API the original modules use (PackageManager.AddPackageByUriAsync with an external
// location), run by YDesk instead of the Runner, and journaled so uninstall/update can undo it.
//   ydesk-pkg register <package.msix> <external location dir>
//   ydesk-pkg remove   <package name>        (e.g. Microsoft.PowerToys.ImageResizerContextMenu)
//   ydesk-pkg status   <package name>
// Exit codes: 0 ok, 1 usage, 2 failed. Output is one line of text; journal: %LOCALAPPDATA%\YDesk\package-journal.jsonl
#include <windows.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Management.Deployment.h>
#include <winrt/Windows.ApplicationModel.h>
#include <cstdio>
#include <string>
#include <fstream>

using namespace winrt;
using namespace Windows::Management::Deployment;

static void Journal(std::wstring const& action, std::wstring const& what, std::wstring const& result) {
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH)) return;
    std::wstring dir = std::wstring(base) + L"\\YDesk"; CreateDirectoryW(dir.c_str(), nullptr);
    SYSTEMTIME t; GetLocalTime(&t);
    wchar_t stamp[40]; swprintf(stamp, 40, L"%04u-%02u-%02uT%02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::wofstream out(dir + L"\\package-journal.jsonl", std::ios::app);
    auto esc = [](std::wstring s) { for (auto& c : s) if (c == L'"' || c == L'\\') c = L'/'; return s; };
    out << L"{\"time\":\"" << stamp << L"\",\"action\":\"" << action << L"\",\"target\":\"" << esc(what) << L"\",\"result\":\"" << esc(result) << L"\"}\n";
}

int wmain(int argc, wchar_t** argv) {
    init_apartment();
    if (argc < 3) { wprintf(L"usage: register <msix> <dir> | remove <name> | status <name>\n"); return 1; }
    std::wstring cmd = argv[1];
    try {
        PackageManager pm;
        if (cmd == L"register" && argc == 4) {
            Windows::Foundation::Uri pkg{argv[2]}, ext{argv[3]};
            AddPackageOptions options;
            options.ExternalLocationUri(ext);
            options.ForceUpdateFromAnyVersion(true);
            auto op = pm.AddPackageByUriAsync(pkg, options);
            auto result = op.get();
            if (op.Status() != Windows::Foundation::AsyncStatus::Completed || !result.IsRegistered()) {
                std::wstring text = result.ErrorText().c_str();
                wprintf(L"failed: %ls\n", text.c_str()); Journal(L"register-failed", argv[2], text); return 2;
            }
            wprintf(L"registered\n"); Journal(L"register", argv[2], std::wstring(L"external=") + argv[3]); return 0;
        }
        if (cmd == L"install" && argc == 3) {  // a complete signed package (no external location), e.g. Command Palette
            Windows::Foundation::Uri pkg{argv[2]};
            AddPackageOptions options;
            options.ForceUpdateFromAnyVersion(true);
            auto op = pm.AddPackageByUriAsync(pkg, options);
            auto result = op.get();
            if (op.Status() != Windows::Foundation::AsyncStatus::Completed || !result.IsRegistered()) {
                std::wstring text = result.ErrorText().c_str();
                wprintf(L"failed: %ls\n", text.c_str()); Journal(L"install-failed", argv[2], text); return 2;
            }
            wprintf(L"registered\n"); Journal(L"install", argv[2], L"full package"); return 0;
        }
        if (cmd == L"remove") {
            bool found = false;
            for (auto const& p : pm.FindPackagesForUser(L"")) {
                std::wstring name = p.Id().Name().c_str();
                if (name != argv[2]) continue;
                found = true;
                std::wstring full = p.Id().FullName().c_str();
                auto op = pm.RemovePackageAsync(p.Id().FullName(), RemovalOptions::None);
                auto result = op.get();
                if (op.Status() != Windows::Foundation::AsyncStatus::Completed) { std::wstring text = result.ErrorText().c_str(); wprintf(L"failed: %ls\n", text.c_str()); Journal(L"remove-failed", full, text); return 2; }
                Journal(L"remove", full, L"ok");
            }
            wprintf(found ? L"removed\n" : L"not registered\n");
            return 0;
        }
        if (cmd == L"status") {
            for (auto const& p : pm.FindPackagesForUser(L"")) {
                std::wstring name = p.Id().Name().c_str();
                if (name == argv[2]) { wprintf(L"registered %ls\n", p.Id().FullName().c_str()); return 0; }
            }
            wprintf(L"not registered\n"); return 0;
        }
    } catch (hresult_error const& e) {
        wprintf(L"error %08X %ls\n", static_cast<unsigned>(e.code()), e.message().c_str());
        Journal(L"error", cmd, e.message().c_str());
        return 2;
    }
    wprintf(L"usage error\n"); return 1;
}
