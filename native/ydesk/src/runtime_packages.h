// Retain upstream signed packages and repair missing per-user registrations.
// Called only by a short-lived runtime helper, after duplicate-owner checks.
#pragma once
#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Management.Deployment.h>
#include <winrt/Windows.Storage.h>
#include <string>

namespace ydesk {
inline DWORD PreparePowerRuntimePackages(std::wstring const& root) {
    HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(apartment)) return static_cast<DWORD>(apartment);
    struct Apartment { ~Apartment() { CoUninitialize(); } } cleanup;
    try {
        namespace deployment = winrt::Windows::Management::Deployment;
        struct Spec { wchar_t const* name; wchar_t const* file; bool sparse; };
        Spec specs[] = {
            {L"Microsoft.PowerToys.SparseApp", L"PowerToysSparse.msix", true},
            {L"Microsoft.PowerToys.FileLocksmithContextMenu", L"WinUI3Apps\\FileLocksmithContextMenuPackage.msix", true},
            {L"Microsoft.PowerToys.ImageResizerContextMenu", L"WinUI3Apps\\ImageResizerContextMenuPackage.msix", true},
            {L"Microsoft.PowerToys.PowerRenameContextMenu", L"WinUI3Apps\\PowerRenameContextMenuPackage.msix", true},
            {L"Microsoft.PowerToys.NewPlusContextMenu", L"WinUI3Apps\\NewPlusPackage.msix", true},
            {L"Microsoft.CommandPalette", L"WinUI3Apps\\CmdPal\\Microsoft.CmdPal.UI_0.13.13096.0_x64.msix", false}
        };
        deployment::PackageManager manager;
        auto expected = root + L"WinUI3Apps";
        for (auto const& spec : specs) {
            bool found = false;
            for (auto const& package : manager.FindPackagesForUser(L"")) {
                if (package.Id().Name() != spec.name) continue;
                if (spec.sparse) {
                    auto external = package.EffectiveExternalLocation();
                    // A changed owner is a conflict, never silently remove a
                    // different installation on a normal YDesk startup.
                    if (!external || _wcsicmp(external.Path().c_str(), expected.c_str())) return ERROR_ALREADY_ASSIGNED;
                }
                found = true; break;
            }
            if (found) continue;
            auto file = root + spec.file;
            if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) return ERROR_FILE_NOT_FOUND;
            deployment::AddPackageOptions options;
            if (spec.sparse) options.ExternalLocationUri(winrt::Windows::Foundation::Uri(expected));
            options.ForceUpdateFromAnyVersion(true);
            auto result = manager.AddPackageByUriAsync(winrt::Windows::Foundation::Uri(file), options).get();
            if (result.ExtendedErrorCode().value < 0) return static_cast<DWORD>(result.ExtendedErrorCode().value);
        }
        return 0;
    } catch (winrt::hresult_error const& error) { return static_cast<DWORD>(error.code().value); }
    catch (...) { return ERROR_UNHANDLED_EXCEPTION; }
}
} // namespace ydesk
