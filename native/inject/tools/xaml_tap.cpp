// Development tool: a XAML diagnostics tap. Loaded into a XAML process by xamldump.exe through
// InitializeXamlDiagnosticsEx; writes every element that appears in the process's visual tree (type, name, parent)
// to %LOCALAPPDATA%\YDesk\inject\xaml-dump-<pid>.txt, so we can see which controls Windows' own flyouts are made of.
#include <windows.h>
#include <ocidl.h>
#include <shlobj.h>
#include <xamlom.h>
#include <string>
#include <cstdio>

static const CLSID CLSID_YdXamlTap = {0x9d7e1b10, 0x3c4a, 0x4e55, {0x8a, 0x61, 0x59, 0x44, 0x65, 0x73, 0x6b, 0x01}};
static const GUID kIidService = {0xa593b11a, 0xd17f, 0x48bb, {0x8f, 0x66, 0x83, 0x91, 0x07, 0x31, 0xc8, 0xa5}};
static const GUID kIidCallback = {0xaa7a8931, 0x80e4, 0x4fec, {0x8f, 0x3b, 0x55, 0x3f, 0x87, 0xb4, 0x96, 0x6e}};
static FILE* g_out = nullptr;
static HMODULE g_module = nullptr;
static void TapLog(char const* text, long a = 0) {
    PWSTR local = nullptr; SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local);
    wchar_t path[MAX_PATH * 2]; wsprintfW(path, L"C:/Users/Public/ydxaml-log.txt"); CoTaskMemFree(local);
    if (FILE* f = _wfopen(path, L"a")) { fprintf(f, "pid=%lu %s %ld\n", GetCurrentProcessId(), text, a); fclose(f); }
}

static void Open() {
    PWSTR local = nullptr; SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local);
    wchar_t path[MAX_PATH * 2]; wsprintfW(path, L"C:/Users/Public/ydxaml-dump-%lu.txt", GetCurrentProcessId());
    CoTaskMemFree(local);
    g_out = _wfopen(path, L"w");
}

struct Callback : IVisualTreeServiceCallback {
    ULONG refs = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** o) override {
        if (r == IID_IUnknown || r == kIidCallback) { *o = static_cast<IVisualTreeServiceCallback*>(this); AddRef(); return S_OK; }
        *o = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation rel, VisualElement el, VisualMutationType type) override {
        if (g_out) {
            fwprintf(g_out, L"%ls h=%llx parent=%llx idx=%u type=%ls name=%ls\n", type == Add ? L"+" : L"-", static_cast<unsigned long long>(el.Handle),
                     static_cast<unsigned long long>(rel.Parent), rel.ChildIndex, el.Type ? el.Type : L"", el.Name ? el.Name : L"");
            fflush(g_out);
        }
        return S_OK;
    }
};

struct Tap : IObjectWithSite {
    ULONG refs = 1; IUnknown* site = nullptr; Callback* callback = nullptr;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** o) override {
        if (r == IID_IUnknown || r == IID_IObjectWithSite) { *o = static_cast<IObjectWithSite*>(this); AddRef(); return S_OK; }
        *o = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* s) override {
        TapLog("SetSite", s != nullptr);
        site = s; if (s) s->AddRef();
        if (!s) return S_OK;
        IVisualTreeService* service = nullptr;
        if (SUCCEEDED(s->QueryInterface(kIidService, reinterpret_cast<void**>(&service))) && service) {
            Open();
            callback = new Callback();
            if (g_out) fwprintf(g_out, L"# attached\n");
            service->AdviseVisualTreeChange(callback);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSite(REFIID r, void** o) override { return site ? site->QueryInterface(r, o) : E_FAIL; }
};

struct Factory : IClassFactory {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** o) override { if (r == IID_IUnknown || r == IID_IClassFactory) { *o = this; return S_OK; } *o = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID r, void** o) override { TapLog("CreateInstance"); if (outer) return CLASS_E_NOAGGREGATION; auto* t = new Tap(); return t->QueryInterface(r, o); }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }
};
static Factory g_factory;

extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
    TapLog("DllGetClassObject");
    if (clsid == CLSID_YdXamlTap) return g_factory.QueryInterface(iid, out);
    return CLASS_E_CLASSNOTAVAILABLE;
}
extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllCanUnloadNow() { return S_FALSE; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) { if (reason == DLL_PROCESS_ATTACH) { g_module = h; DisableThreadLibraryCalls(h); } return TRUE; }
