// The Explorer adapter only reads size results and submits requests. Directory scanning and
// cache serialization belong to ydesk-filesizes-worker.exe, outside the shell process.
#include "../mod_runtime.h"
#include "../filesizes_ipc.h"

#include <propsys.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <string.h>
#include <wchar.h>

namespace {
using namespace ydesk::filesizes;
using GetSize = HRESULT(WINAPI*)(void*, ITEMID_CHILD const*, void const*, PROPVARIANT*);
using FormatSize = HRESULT(STDMETHODCALLTYPE*)(IPropertyDescription*, REFPROPVARIANT, PROPDESC_FORMAT_FLAGS, LPWSTR*);

GetSize g_original = nullptr;
FormatSize g_originalFormat = nullptr;
HMODULE g_propertySystem = nullptr;
void* g_formatTarget = nullptr;
Shared* g_shared = nullptr;
HANDLE g_pending = nullptr, g_cancel = nullptr, g_worker = nullptr;
volatile LONG g_stopping = 1, g_calls = 0;
SRWLOCK g_workerLock = SRWLOCK_INIT;
wchar_t g_cacheFile[kPathSize]{};

struct Callback {
    Callback() noexcept { InterlockedIncrement(&g_calls); }
    ~Callback() { InterlockedDecrement(&g_calls); }
};

bool FolderPath(void* folder, ITEMID_CHILD const* child, wchar_t (&path)[kPathSize]) noexcept {
    auto* unknown = static_cast<IUnknown*>(folder);
    IPersistFolder2* persist = nullptr;
    if (FAILED(unknown->QueryInterface(IID_IPersistFolder2, reinterpret_cast<void**>(&persist))) || !persist) return false;
    PIDLIST_ABSOLUTE parent = nullptr;
    auto folderResult = persist->GetCurFolder(&parent);
    persist->Release();
    if (FAILED(folderResult) || !parent) { CoTaskMemFree(parent); return false; }

    PIDLIST_ABSOLUTE full = ILCombine(parent, child);
    CoTaskMemFree(parent);
    if (!full) return false;
    bool ok = SHGetPathFromIDListEx(full, path, ARRAYSIZE(path), GPFIDL_DEFAULT) && path[0];
    ILFree(full);
    return ok;
}

unsigned PathHash(wchar_t const* path) noexcept {
    unsigned hash = 2166136261u;
    for (; *path; ++path) hash = (hash ^ *path) * 16777619u;
    return hash;
}

void RequestSize(wchar_t const (&path)[kPathSize], PROPVARIANT& out) noexcept {
    constexpr unsigned probes = 16;
    auto start = PathHash(path) % kSlots;
    auto now = GetTickCount64();
    Slot* available = nullptr;
    ULONGLONG oldest = now;
    for (unsigned i = 0; i < probes; ++i) {
        auto& slot = g_shared->slots[(start + i) % kSlots];
        if (!TryLock(slot)) continue;
        if (slot.state != Empty && !wcscmp(slot.path, path)) {
            if (slot.known) {
                out.vt = VT_UI8;
                out.uhVal.QuadPart = slot.bytes;
            }
            slot.touchedAt = now;
            if (slot.state >= Ready && now - slot.measuredAt >= kFreshMs) {
                const auto oldState = slot.state;
                slot.state = Requested;
                if (!ReleaseSemaphore(g_pending, 1, nullptr)) slot.state = oldState;
            }
            Unlock(slot);
            return;
        }
        if ((slot.state == Empty || slot.state >= Ready) && slot.touchedAt < oldest) {
            available = &slot;
            oldest = slot.touchedAt;
        }
        Unlock(slot);
    }

    if (!available || !TryLock(*available)) return;
    if ((available->state == Empty || available->state >= Ready) && available->touchedAt == oldest) {
        wcscpy_s(available->path, ARRAYSIZE(available->path), path);
        available->known = FALSE;
        available->touchedAt = now;
        available->state = Requested;
        if (!ReleaseSemaphore(g_pending, 1, nullptr)) available->state = Empty;
    }
    Unlock(*available);
}

HRESULT WINAPI HookGetSize(void* folder, ITEMID_CHILD const* child, void const* idFolder, PROPVARIANT* value) {
    Callback hold;
    auto hr = g_original(folder, child, idFolder, value);
    if (hr == S_OK && folder && child && value && value->vt == VT_EMPTY &&
        InterlockedCompareExchange(&g_stopping, 0, 0) == 0) {
        wchar_t path[kPathSize]{};
        if (FolderPath(folder, child, path) && TryAcquireSRWLockShared(&g_workerLock)) {
            if (g_shared) RequestSize(path, *value);
            ReleaseSRWLockShared(&g_workerLock);
        }
    }
    return hr;
}

// System.Size keeps its byte value for sorting and is scaled only for display.
constexpr PROPERTYKEY kSizeKey{{0xB725F130, 0x47EF, 0x101A, {0xA5, 0xF1, 0x02, 0x60, 0x8C, 0x9E, 0xEB, 0xAC}}, 12};

HRESULT STDMETHODCALLTYPE HookFormatSize(IPropertyDescription* property, REFPROPVARIANT value,
                                         PROPDESC_FORMAT_FLAGS flags, LPWSTR* out) noexcept {
    Callback hold;
    if (out && (value.vt == VT_UI8 || value.vt == VT_UI4) && InterlockedCompareExchange(&g_stopping, 0, 0) == 0) {
        PROPERTYKEY key{};
        if (SUCCEEDED(property->GetPropertyKey(&key)) && IsEqualPropertyKey(key, kSizeKey)) {
            const ULONGLONG bytes = value.vt == VT_UI8 ? value.uhVal.QuadPart : value.ulVal;
            wchar_t text[64]{};
            bool formatted = true;
            if (bytes < 1024) {
                wcscpy_s(text, ARRAYSIZE(text), bytes ? L"1 KB" : L"0 KB");
            } else {
                formatted = SUCCEEDED(StrFormatByteSizeEx(bytes, SFBS_FLAGS_ROUND_TO_NEAREST_DISPLAYED_DIGIT,
                                                           text, ARRAYSIZE(text)));
            }
            if (formatted) {
                const size_t length = (wcslen(text) + 1) * sizeof(wchar_t);
                if (auto copy = static_cast<LPWSTR>(CoTaskMemAlloc(length))) {
                    memcpy(copy, text, length);
                    *out = copy;
                    return S_OK;
                }
            }
        }
    }
    return g_originalFormat(property, value, flags, out);
}

void InstallSizeFormatter() noexcept {
    using GetDescription = decltype(&PSGetPropertyDescription);
    auto module = LoadLibraryExW(L"propsys.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return;
    auto get = reinterpret_cast<GetDescription>(GetProcAddress(module, "PSGetPropertyDescription"));
    auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IPropertyDescription* description = nullptr;
    if (get && (SUCCEEDED(initialized) || initialized == RPC_E_CHANGED_MODE) &&
        SUCCEEDED(get(kSizeKey, IID_IPropertyDescription, reinterpret_cast<void**>(&description))) && description) {
        constexpr unsigned formatForDisplaySlot = 22;  // IPropertyDescription::FormatForDisplay
        auto target = (*reinterpret_cast<void***>(description))[formatForDisplaySlot];
        HMODULE owner = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(target), &owner) && owner == module &&
            MH_CreateHook(target, reinterpret_cast<void*>(&HookFormatSize), reinterpret_cast<void**>(&g_originalFormat)) == MH_OK) {
            g_propertySystem = module;
            g_formatTarget = target;
        }
        description->Release();
    }
    if (SUCCEEDED(initialized)) CoUninitialize();
    if (!g_formatTarget) FreeLibrary(module);
}

bool OwnWorkerPath(wchar_t (&path)[kPathSize]) noexcept {
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&OwnWorkerPath), &self)) return false;
    auto n = GetModuleFileNameW(self, path, ARRAYSIZE(path));
    auto* file = n && n < ARRAYSIZE(path) ? wcsrchr(path, L'\\') : nullptr;
    if (!file) return false;
    constexpr wchar_t worker[] = L"ydesk-filesizes-worker.exe";
    return wcscpy_s(file + 1, ARRAYSIZE(path) - (file + 1 - path), worker) == 0;
}

bool StartWorker(wchar_t const* cache) noexcept {
    wchar_t path[kPathSize]{};
    if (!OwnWorkerPath(path)) return false;

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &inherit, PAGE_READWRITE, 0, sizeof(Shared), nullptr);
    if (!mapping) return false;
    g_shared = static_cast<Shared*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
    if (g_shared) {
        g_shared->protocol = kProtocol;
        wcscpy_s(g_shared->cachePath, ARRAYSIZE(g_shared->cachePath), cache);
    }
    g_pending = CreateSemaphoreW(&inherit, 0, kSlots, nullptr);
    g_cancel = CreateEventW(&inherit, TRUE, FALSE, nullptr);
    HANDLE parent = nullptr;
    DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &parent, SYNCHRONIZE, TRUE, 0);
    HANDLE send[]{mapping, g_pending, parent, g_cancel};

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    auto attributes = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(), 0, size));
    if (attributes && InitializeProcThreadAttributeList(attributes, 1, 0, &size)) {
        startup.lpAttributeList = attributes;
        if (g_shared && g_pending && g_cancel && parent &&
            UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, send, sizeof(send), nullptr, nullptr)) {
            wchar_t command[kPathSize + 100]{};
            int written = swprintf(command, ARRAYSIZE(command), L"\"%ls\" %llx %llx %llx %llx", path,
                static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(mapping)),
                static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(g_pending)),
                static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(parent)),
                static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(g_cancel)));
            PROCESS_INFORMATION pi{};
            if (written > 0 && CreateProcessW(path, command, nullptr, nullptr, TRUE,
                EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr, &startup.StartupInfo, &pi)) {
                CloseHandle(pi.hThread);
                g_worker = pi.hProcess;
            }
        }
        DeleteProcThreadAttributeList(attributes);
    }
    if (attributes) HeapFree(GetProcessHeap(), 0, attributes);
    if (parent) CloseHandle(parent);
    CloseHandle(mapping);
    if (g_pending) SetHandleInformation(g_pending, HANDLE_FLAG_INHERIT, 0);
    if (g_cancel) SetHandleInformation(g_cancel, HANDLE_FLAG_INHERIT, 0);
    return g_worker != nullptr;
}

void StopWorker() noexcept {
    if (g_cancel) SetEvent(g_cancel);
    if (g_worker) {
        if (WaitForSingleObject(g_worker, 1500) == WAIT_TIMEOUT) {
            TerminateProcess(g_worker, ERROR_TIMEOUT);
            WaitForSingleObject(g_worker, 500);
        }
        CloseHandle(g_worker);
    }
    if (g_shared) UnmapViewOfFile(g_shared);
    if (g_pending) CloseHandle(g_pending);
    if (g_cancel) CloseHandle(g_cancel);
    g_shared = nullptr;
    g_worker = g_pending = g_cancel = nullptr;
}

bool RuntimePath(wchar_t (&out)[kPathSize], wchar_t const* file) noexcept {
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) return false;
    int n = swprintf(out, ARRAYSIZE(out), L"%ls\\YDesk\\inject\\%ls", local, file);
    CoTaskMemFree(local);
    return n > 0;
}

void WaitForUnload(HANDLE unload) noexcept {
    unsigned restarts = 0;
    while (g_worker) {
        HANDLE signals[]{unload, g_worker};
        auto began = GetTickCount64();
        if (WaitForMultipleObjects(ARRAYSIZE(signals), signals, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) return;
        if (GetTickCount64() - began >= 30000) restarts = 0;
        AcquireSRWLockExclusive(&g_workerLock);
        StopWorker();
        ReleaseSRWLockExclusive(&g_workerLock);
        while (!g_worker && restarts < 3 && WaitForSingleObject(unload, 1000) == WAIT_TIMEOUT) {
            ++restarts;
            AcquireSRWLockExclusive(&g_workerLock);
            if (!StartWorker(g_cacheFile)) StopWorker();
            ReleaseSRWLockExclusive(&g_workerLock);
        }
    }
    WaitForSingleObject(unload, INFINITE);
}

void Shutdown() noexcept {
    InterlockedExchange(&g_stopping, 1);
    while (InterlockedCompareExchange(&g_calls, 0, 0) != 0) Sleep(5);
    if (g_formatTarget) {
        MH_RemoveHook(g_formatTarget);
        FreeLibrary(g_propertySystem);
    }
    StopWorker();
}

void* ResolveTarget() noexcept {
    wchar_t symbols[kPathSize]{};
    if (!RuntimePath(symbols, L"symbols.ini")) return nullptr;
    auto module = GetModuleHandleW(L"windows.storage.dll");
    if (!module) module = LoadLibraryExW(L"windows.storage.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return nullptr;
    auto* base = reinterpret_cast<BYTE*>(module);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    constexpr wchar_t section[] = L"windows.storage";
    wchar_t stamp[16]{}, size[16]{}, rvaText[16]{}, bytes[32]{};
    GetPrivateProfileStringW(section, L"stamp", L"", stamp, ARRAYSIZE(stamp), symbols);
    GetPrivateProfileStringW(section, L"size", L"", size, ARRAYSIZE(size), symbols);
    GetPrivateProfileStringW(section, L"getsize", L"", rvaText, ARRAYSIZE(rvaText), symbols);
    GetPrivateProfileStringW(section, L"bytes", L"", bytes, ARRAYSIZE(bytes), symbols);
    auto imageSize = nt->OptionalHeader.SizeOfImage;
    if (wcstoul(stamp, nullptr, 16) != nt->FileHeader.TimeDateStamp ||
        wcstoul(size, nullptr, 16) != imageSize || wcslen(bytes) != 24) return nullptr;
    auto rva = wcstoul(rvaText, nullptr, 16);
    if (!rva || imageSize < 12 || rva > imageSize - 12) return nullptr;
    for (int i = 0; i < 12; ++i) {
        wchar_t pair[]{bytes[i * 2], bytes[i * 2 + 1], L'\0'};
        if (base[rva + i] != static_cast<BYTE>(wcstoul(pair, nullptr, 16))) return nullptr;
    }
    return base + rva;
}

bool Init() noexcept {
    auto target = ResolveTarget();
    if (!target || MH_CreateHook(target, reinterpret_cast<void*>(&HookGetSize), reinterpret_cast<void**>(&g_original)) != MH_OK)
        return false;
    if (!RuntimePath(g_cacheFile, L"filesizes-cache.txt") || !StartWorker(g_cacheFile)) { Shutdown(); return false; }
    InstallSizeFormatter();
    InterlockedExchange(&g_stopping, 0);
    return true;
}
}  // namespace

YD_DEFINE_MOD_WITH_WAIT(L"filesizes", Init, Shutdown, WaitForUnload)
