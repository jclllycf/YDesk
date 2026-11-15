// Read-only sparse-package location audit; no registration or app activation.
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Management.Deployment.h>
#include <winrt/Windows.Storage.h>
#include <cstdio>
#include <string>
int wmain() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    try {
        winrt::Windows::Management::Deployment::PackageManager manager;
        wprintf(L"Name\tExternalLocation\tInstalledLocation\tPackageFullName\n");
        for (auto const& package : manager.FindPackagesForUser(L"")) {
            std::wstring name(package.Id().Name());
            if (!name.starts_with(L"Microsoft.PowerToys.") && name != L"Microsoft.CommandPalette") continue;
            std::wstring external;
            try { auto location = package.EffectiveExternalLocation(); if (location) external = location.Path(); } catch (...) {}
            wprintf(L"%ls\t%ls\t%ls\t%ls\n", name.c_str(), external.c_str(), package.InstalledLocation().Path().c_str(), package.Id().FullName().c_str());
        }
    } catch (winrt::hresult_error const& e) { fwprintf(stderr,L"Package inspection failed: %08X\n",static_cast<unsigned>(e.code())); return 1; }
}
