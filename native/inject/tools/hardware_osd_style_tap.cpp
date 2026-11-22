#include <windows.h>
#include <ocidl.h>
#include <xamlom.h>

#include "hardware_osd_style.h"
#include <atomic>
#include <cstdio>
#include <memory>
#include <string_view>
#include <thread>

namespace {
using namespace ydesk::hardware_osd;
constexpr CLSID kClass{0xc736c087,0x4910,0x4c4e,{0x91,0xf0,0xeb,0x92,0x04,0x56,0x9c,0xb2}};
HMODULE module = nullptr;

void Log(wchar_t const* phase, wchar_t const* detail = L"") {
    wchar_t path[MAX_PATH * 2]{};
    auto count = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    auto end = count && count < ARRAYSIZE(path) ? wcsrchr(path, L'\\') : nullptr;
    if (!end) return;
    wcscpy_s(end + 1, ARRAYSIZE(path) - (end + 1 - path), L"native-osd-host.log");
    if (auto file = _wfopen(path, L"a, ccs=UTF-8")) {
        fwprintf(file, L"%llu %lu %ls %ls\n", GetTickCount64(), GetCurrentThreadId(), phase, detail);
        fclose(file);
    }
}

bool Explorer() {
    wchar_t image[MAX_PATH]{}, windows[MAX_PATH]{};
    UINT size = GetWindowsDirectoryW(windows, ARRAYSIZE(windows));
    return size && size < ARRAYSIZE(windows) && GetModuleFileNameW(nullptr, image, ARRAYSIZE(image)) > size &&
        !_wcsnicmp(windows, image, size) && !_wcsicmp(image + size, L"\\explorer.exe");
}

struct Lease {
    HWND receiver = nullptr;
    DWORD receiverPid = 0;
    ULONGLONG deadline = 0;
    bool apply = false;
    std::atomic_bool active = true;

    bool Alive() const {
        DWORD pid = 0;
        GetWindowThreadProcessId(receiver, &pid);
        return active && pid == receiverPid && GetTickCount64() < deadline;
    }
};

bool Watch(controls::Grid const& grid, std::shared_ptr<Lease> const& lease) {
    if (!HardwareRoot(grid)) return false;
    auto style = std::make_shared<Style>(Style{.trace = Log});
    auto token = std::make_shared<winrt::event_token>();
    xaml::DispatcherTimer timer;
    timer.Interval(std::chrono::milliseconds{40});
    *token = timer.Tick([weak = winrt::make_weak(grid), lease, style, token](auto const& sender, auto const&) {
        auto grid = weak.get();
        bool done = !grid || !lease->Alive();
        try {
            if (!done) style->Tick(grid, lease->apply);
        } catch (...) {
            Log(L"Style error", L"leaving the native brush active");
            done = true;
        }
        if (!done) return;
        try { style->Stop(); } catch (...) {}
        if (auto timer = sender.template try_as<xaml::DispatcherTimer>()) {
            timer.Stop();
            timer.Tick(*token);
        }
    });
    timer.Start();
    Log(L"Identified native hardware OSD root");
    if (auto brush = grid.Background()) Log(L"Original brush", winrt::get_class_name(brush).c_str());
    return true;
}

struct Tap : winrt::implements<Tap, IObjectWithSite, IVisualTreeServiceCallback> {
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* site) noexcept override try {
        if (m_lease) m_lease->active = false;
        if (!site || !Explorer()) return site ? E_ACCESSDENIED : S_OK;
        winrt::check_hresult(site->QueryInterface(__uuidof(IXamlDiagnostics), m_diagnostics.put_void()));
        winrt::com_ptr<IVisualTreeService> service;
        winrt::check_hresult(site->QueryInterface(__uuidof(IVisualTreeService), service.put_void()));
        BSTR data = nullptr;
        auto status = m_diagnostics->GetInitializationData(&data);
        unsigned long long handle = 0, deadline = 0;
        unsigned apply = 0;
        bool valid = SUCCEEDED(status) && data && swscanf(data, L"%llx %llu %u", &handle, &deadline, &apply) == 3;
        SysFreeString(data);
        auto now = GetTickCount64();
        if (!valid || deadline <= now || deadline - now > 180000 || apply > 1) return E_INVALIDARG;
        auto lease = std::make_shared<Lease>();
        lease->receiver = reinterpret_cast<HWND>(static_cast<UINT_PTR>(handle));
        lease->deadline = deadline;
        lease->apply = apply != 0;
        wchar_t cls[80]{};
        if (!GetWindowThreadProcessId(lease->receiver, &lease->receiverPid) ||
            !GetClassNameW(lease->receiver, cls, ARRAYSIZE(cls)) || wcscmp(cls, kTrialWindow)) return E_ACCESSDENIED;
        m_lease = lease;
        auto self = get_strong();
        std::thread([self, service, lease] {
            if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
            auto result = service->AdviseVisualTreeChange(self.get());
            if (SUCCEEDED(result)) {
                Log(L"XAML observer started");
                while (lease->Alive()) Sleep(60);
                service->UnadviseVisualTreeChange(self.get());
                Log(L"XAML observer stopped");
            } else {
                Log(L"XAML view unavailable");
            }
            CoUninitialize();
        }).detach();
        return S_OK;
    } catch (...) { return winrt::to_hresult(); }

    HRESULT STDMETHODCALLTYPE GetSite(REFIID id, void** value) noexcept override {
        return m_diagnostics ? m_diagnostics->QueryInterface(id, value) : E_FAIL;
    }

    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation, VisualElement element, VisualMutationType kind) noexcept override try {
        if (kind != Add || !m_lease || !m_lease->Alive() || !element.Name || wcscmp(element.Name, kRoot))
            return S_OK;
        winrt::com_ptr<::IInspectable> object;
        if (FAILED(m_diagnostics->GetIInspectableFromHandle(element.Handle, object.put()))) return S_OK;
        winrt::Windows::Foundation::IInspectable projected{nullptr};
        winrt::copy_from_abi(projected, object.get());
        if (auto grid = projected.try_as<controls::Grid>(); grid && m_grid.get() != grid && Watch(grid, m_lease))
            m_grid = winrt::make_weak(grid);
        return S_OK;
    } catch (...) { return S_OK; }

    winrt::com_ptr<IXamlDiagnostics> m_diagnostics;
    std::shared_ptr<Lease> m_lease;
    winrt::weak_ref<controls::Grid> m_grid;
};

struct Factory : winrt::implements<Factory, IClassFactory> {
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** result) noexcept override try {
        if (outer) return CLASS_E_NOAGGREGATION;
        return winrt::make_self<Tap>()->QueryInterface(iid, result);
    } catch (...) { return winrt::to_hresult(); }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) noexcept override { return S_OK; }
};
}

extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllGetClassObject(REFCLSID clsid, REFIID iid, void** result) {
    if (clsid != kClass) return CLASS_E_CLASSNOTAVAILABLE;
    return winrt::make_self<Factory>()->QueryInterface(iid, result);
}
extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllCanUnloadNow() { return S_FALSE; }
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) module = instance;
    return TRUE;
}
