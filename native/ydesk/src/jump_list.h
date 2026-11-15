// Read the Shell's saved Jump List, without rebuilding or editing another app's list.
// Windows 10/11 private read interfaces are capability-tested. Protocol references
// and compatibility limits are recorded in docs/INTERACTION_R6_2026-11-11.md.
#pragma once
#include "shell_apps.h"
#include "strings.h"
#include <shlwapi.h>
#include <mutex>
#include <memory>
#include <thread>

namespace ydesk {
namespace jump_shell {
// ABI declarations only: no third-party implementation is embedded.
struct Category {
    int type = 0;
    union { PWSTR name; int known; } value{};
    UINT count = 0;
    int reserved[10]{};
};
struct Custom : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE SetMinItems(UINT) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetApplicationID(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSlotCount(UINT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCategoryCount(UINT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCategory(UINT, int, Category*) = 0;
    virtual HRESULT STDMETHODCALLTYPE DeleteCategory(UINT, int) = 0; // never called
    virtual HRESULT STDMETHODCALLTYPE EnumerateCategoryDestinations(UINT, REFIID, void**) = 0;
};
struct Automatic : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Initialize(PCWSTR, PCWSTR, PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE HasList(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetList(int, UINT, UINT, REFIID, void**) = 0;
};
struct Resolver : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Shortcut(IShellItem*, PWSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE ShortcutObject(IShellLinkW*, IShellItem*, PWSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Window(HWND, PWSTR*, BOOL*, BOOL*, BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Process(DWORD, PWSTR*, BOOL*, BOOL*, BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE ProcessShortcut(DWORD, IShellItem**) = 0;
    virtual HRESULT STDMETHODCALLTYPE BestShortcut(PCWSTR, IShellItem**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Path(PCWSTR, IShellItem**, PWSTR*) = 0;
};
inline GUID Guid(PCWSTR text) { GUID g{}; CLSIDFromString(text, &g); return g; }
inline winrt::com_ptr<Custom> CustomList(std::wstring const& id) {
    winrt::com_ptr<Custom> list;
    auto iid = Guid(L"{507101CD-F6AD-46C8-8E20-EEB9E6BAC47F}");
    if (FAILED(CoCreateInstance(CLSID_DestinationList, nullptr, CLSCTX_INPROC_SERVER, iid, list.put_void())) ||
        FAILED(list->SetApplicationID(id.c_str()))) return {};
    return list;
}
inline winrt::com_ptr<Automatic> AutoList(std::wstring const& id) {
    winrt::com_ptr<Automatic> list;
    auto cls = Guid(L"{F0AE1542-F497-484B-A175-A20DB09144BA}");
    auto iid = Guid(L"{E9C5EF8D-FD41-4F72-BA87-EB03BAD5817C}");
    if (FAILED(CoCreateInstance(cls, nullptr, CLSCTX_INPROC_SERVER, iid, list.put_void())) ||
        FAILED(list->Initialize(id.c_str(), nullptr, nullptr))) return {};
    return list;
}
inline std::wstring Localized(std::wstring text) {
    if (!text.empty() && text.front() == L'@') {
        wchar_t value[4096]{};
        if (SUCCEEDED(SHLoadIndirectString(text.c_str(), value, ARRAYSIZE(value), nullptr))) return value;
    }
    return text;
}
} // namespace jump_shell

inline std::wstring ResolveJumpAppId(AppEntry const& app) {
    if (!app.appId.empty() && !IsImplicitAppId(app.appId)) return app.appId;
    winrt::com_ptr<jump_shell::Resolver> resolver;
    auto cls = jump_shell::Guid(L"{660B90C8-73A9-4B58-8CAE-355B7F55341B}");
    auto iid = jump_shell::Guid(L"{DE25675A-72DE-44B4-9373-05170450C140}");
    if (FAILED(CoCreateInstance(cls, nullptr, CLSCTX_INPROC_SERVER, iid, resolver.put_void()))) return TaskbarAppId(app);
    auto read = [](PWSTR value) { std::wstring id = value ? value : L""; CoTaskMemFree(value); return id; };
    // A running profile/window is more specific than the executable path.
    for (HWND window : app.windows) if (IsWindow(window)) {
        PWSTR value = nullptr;
        resolver->Window(window, &value, nullptr, nullptr, nullptr);
        auto id = read(value); if (!id.empty()) return id;
    }
    winrt::com_ptr<IShellItem> shortcut;
    if (!app.launchPath.empty() && SUCCEEDED(SHCreateItemFromParsingName(app.launchPath.c_str(), nullptr, IID_PPV_ARGS(shortcut.put())))) {
        PWSTR value = nullptr; resolver->Shortcut(shortcut.get(), &value);
        auto id = read(value); if (!id.empty()) return id;
    }
    if (!app.targetPath.empty()) {
        winrt::com_ptr<IShellItem> best;
        PWSTR value = nullptr; resolver->Path(app.targetPath.c_str(), best.put(), &value);
        auto id = read(value); if (!id.empty()) return id;
    }
    return TaskbarAppId(app);
}

enum class JumpGroupKind { Pinned, Recent, Frequent, Custom, Tasks };
struct JumpDestination {
    std::wstring name, identity;
    std::vector<BYTE> data; // Shell-link persistence or an absolute PIDL; no apartment-bound pointers
    bool link = false, separator = false;
};
struct JumpGroup {
    JumpGroupKind kind;
    std::wstring title;
    std::vector<JumpDestination> items;
};
struct JumpListSnapshot {
    std::vector<JumpGroup> groups;
    bool nativeCustom = false, nativeAutomatic = false;
};

inline JumpDestination ReadJumpDestination(IUnknown* object) {
    JumpDestination out;
    winrt::com_ptr<IShellLinkW> link;
    if (SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(link.put())))) {
        out.link = true;
        auto store = link.try_as<IPropertyStore>();
        if (store) {
            PROPVARIANT value{};
            if (SUCCEEDED(store->GetValue(PKEY_AppUserModel_IsDestListSeparator, &value)))
                out.separator = value.vt == VT_BOOL && value.boolVal != VARIANT_FALSE;
            PropVariantClear(&value);
            if (out.separator) return out;
            out.name = jump_shell::Localized(PropertyString(store.get(), PKEY_Title));
        }
        auto fallback = ReadRecentLink(link.get());
        if (out.name.empty()) out.name = fallback.name;
        // Arguments are case-sensitive (URLs, profile names), paths are not.
        out.identity = L"link|" + Lower(fallback.path) + L"|" + fallback.arguments;
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED(link->GetIDList(&pidl)) && pidl) {
            PWSTR name = nullptr;
            if (SUCCEEDED(SHGetNameFromIDList(pidl, SIGDN_DESKTOPABSOLUTEPARSING, &name)) && name) {
                out.identity = L"link|" + Lower(name) + L"|" + fallback.arguments;
                CoTaskMemFree(name);
            }
            CoTaskMemFree(pidl);
        }
        auto persist = link.try_as<IPersistStream>();
        winrt::com_ptr<IStream> stream;
        if (!persist || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.put())) || FAILED(persist->Save(stream.get(), FALSE))) return {};
        STATSTG stat{};
        if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) || stat.cbSize.QuadPart > 4 * 1024 * 1024) return {};
        out.data.resize(static_cast<size_t>(stat.cbSize.QuadPart));
        stream->Seek({}, STREAM_SEEK_SET, nullptr);
        ULONG read = 0;
        if (FAILED(stream->Read(out.data.data(), static_cast<ULONG>(out.data.size()), &read)) || read != out.data.size()) return {};
    } else {
        winrt::com_ptr<IShellItem> item;
        if (FAILED(object->QueryInterface(IID_PPV_ARGS(item.put())))) return {};
        PWSTR value = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &value)) && value) { out.name = value; CoTaskMemFree(value); }
        value = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &value)) && value) {
            out.identity = L"item|" + Lower(value); CoTaskMemFree(value);
        }
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (SUCCEEDED(SHGetIDListFromObject(item.get(), &pidl)) && pidl) {
            auto size = ILGetSize(pidl);
            auto bytes = reinterpret_cast<BYTE const*>(pidl);
            out.data.assign(bytes, bytes + size);
            CoTaskMemFree(pidl);
        }
    }
    return out;
}

inline std::vector<JumpDestination> ReadJumpArray(IObjectArray* array) {
    std::vector<JumpDestination> items;
    UINT count = 0;
    if (!array || FAILED(array->GetCount(&count))) return items;
    for (UINT i = 0; i < std::min(count, 256u); ++i) {
        winrt::com_ptr<IUnknown> object;
        if (FAILED(array->GetAt(i, IID_PPV_ARGS(object.put())))) continue;
        auto entry = ReadJumpDestination(object.get());
        if (entry.separator || (!entry.name.empty() && !entry.data.empty())) items.push_back(std::move(entry));
    }
    return items;
}

inline void NormalizeJumpList(JumpListSnapshot& list, size_t ordinaryLimit) {
    std::vector<std::wstring> pinned;
    for (auto const& group : list.groups) if (group.kind == JumpGroupKind::Pinned)
        for (auto const& item : group.items) if (!item.identity.empty()) pinned.push_back(item.identity);
    for (auto& group : list.groups) {
        std::vector<JumpDestination> keep;
        for (auto& item : group.items) {
            if (item.separator) {
                if (!keep.empty() && !keep.back().separator) keep.push_back(std::move(item));
                continue;
            }
            bool ordinary = group.kind != JumpGroupKind::Pinned && group.kind != JumpGroupKind::Tasks;
            if (ordinary && (ordinaryLimit == 0 || std::find(pinned.begin(), pinned.end(), item.identity) != pinned.end())) continue;
            if (ordinary) --ordinaryLimit;
            keep.push_back(std::move(item));
        }
        if (!keep.empty() && keep.back().separator) keep.pop_back();
        group.items = std::move(keep);
    }
    std::erase_if(list.groups, [](auto const& group) { return group.items.empty(); });
    std::stable_partition(list.groups.begin(), list.groups.end(), [](auto const& group) { return group.kind != JumpGroupKind::Tasks; });
}

inline JumpListSnapshot ReadJumpList(std::wstring const& id) {
    JumpListSnapshot result;
    if (id.empty()) return result;
    auto automatic = jump_shell::AutoList(id);
    auto custom = jump_shell::CustomList(id);
    result.nativeAutomatic = static_cast<bool>(automatic);
    result.nativeCustom = static_cast<bool>(custom);
    auto getKnown = [&](int type) {
        winrt::com_ptr<IObjectArray> array;
        if (automatic) automatic->GetList(type, 256, 1, IID_PPV_ARGS(array.put()));
        else if (type != 0) {
            winrt::com_ptr<IApplicationDocumentLists> publicList;
            if (SUCCEEDED(CoCreateInstance(CLSID_ApplicationDocumentLists, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(publicList.put()))) &&
                SUCCEEDED(publicList->SetAppID(id.c_str())))
                publicList->GetList(type == 1 ? ADLT_RECENT : ADLT_FREQUENT, 256, IID_PPV_ARGS(array.put()));
        }
        return ReadJumpArray(array.get());
    };
    result.groups.push_back({JumpGroupKind::Pinned, Ui().pinnedItems, getKnown(0)});
    UINT count = 0;
    if (custom && FAILED(custom->GetCategoryCount(&count))) count = 0;
    for (UINT i = 0; custom && i < std::min(count, 64u); ++i) {
        jump_shell::Category category{};
        if (FAILED(custom->GetCategory(i, 1, &category))) continue;
        JumpGroup group{JumpGroupKind::Custom, {}, {}};
        if (category.type == 0 || category.type == 2) {
            group.kind = category.type == 2 ? JumpGroupKind::Tasks : JumpGroupKind::Custom;
            if (category.type == 0 && category.value.name) {
                group.title = jump_shell::Localized(category.value.name);
                CoTaskMemFree(category.value.name);
            } else group.title = Ui().appTasks;
            winrt::com_ptr<IObjectArray> array;
            if (SUCCEEDED(custom->EnumerateCategoryDestinations(i, IID_PPV_ARGS(array.put())))) group.items = ReadJumpArray(array.get());
        } else if (category.type == 1 && (category.value.known == 1 || category.value.known == 2)) {
            bool frequent = category.value.known == 1;
            group.kind = frequent ? JumpGroupKind::Frequent : JumpGroupKind::Recent;
            group.title = frequent ? Ui().frequentItems : Ui().recentItems;
            group.items = getKnown(frequent ? 2 : 1);
        }
        if (!group.items.empty()) result.groups.push_back(std::move(group));
    }
    // A custom list explicitly decides whether Recent/Frequent should appear.
    if (!count) result.groups.push_back({JumpGroupKind::Recent, Ui().recentItems, getKnown(1)});
    DWORD limit = 10, size = sizeof(limit);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"JumpListItems_Maximum",
                 RRF_RT_REG_DWORD, nullptr, &limit, &size);
    NormalizeJumpList(result, std::clamp<DWORD>(limit, 1, 60));
    return result;
}

inline winrt::com_ptr<IUnknown> RestoreJumpObject(JumpDestination const& item) {
    if (item.data.empty()) return {};
    if (!item.link) {
        winrt::com_ptr<IShellItem> shell;
        if (SUCCEEDED(SHCreateItemFromIDList(reinterpret_cast<PCIDLIST_ABSOLUTE>(item.data.data()), IID_PPV_ARGS(shell.put())))) return shell.as<IUnknown>();
        return {};
    }
    winrt::com_ptr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(link.put())))) return {};
    winrt::com_ptr<IStream> stream;
    stream.attach(SHCreateMemStream(item.data.data(), static_cast<UINT>(item.data.size())));
    auto persist = link.try_as<IPersistStream>();
    if (!stream || !persist || FAILED(persist->Load(stream.get()))) return {};
    return link.as<IUnknown>();
}

inline bool InvokeJumpDestination(JumpDestination const& item, HWND owner) {
    auto object = RestoreJumpObject(item);
    if (!object) return false;
    winrt::com_ptr<IContextMenu> context = object.try_as<IContextMenu>();
    if (!context) if (auto shell = object.try_as<IShellItem>())
        shell->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(context.put()));
    if (!context) return false;
    HMENU menu = CreatePopupMenu();
    if (!menu) return false;
    HRESULT hr = context->QueryContextMenu(menu, 0, 1, 0x7fff, CMF_DEFAULTONLY);
    UINT command = SUCCEEDED(hr) ? GetMenuDefaultItem(menu, FALSE, 0) : UINT(-1);
    if (command != UINT(-1) && command >= 1) {
        CMINVOKECOMMANDINFOEX invoke{sizeof(invoke)};
        invoke.fMask = CMIC_MASK_UNICODE;
        invoke.hwnd = owner;
        invoke.lpVerb = MAKEINTRESOURCEA(command - 1);
        invoke.lpVerbW = MAKEINTRESOURCEW(command - 1);
        invoke.nShow = SW_SHOWNORMAL;
        hr = context->InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO*>(&invoke));
    } else hr = E_FAIL;
    DestroyMenu(menu);
    return SUCCEEDED(hr);
}

// No Shell calls on the Dock UI thread, and no detached worker owns a Dock/window pointer.
class JumpListRequest {
    struct State {
        std::mutex mutex;
        bool ready = false, running = false, stop = false;
        unsigned generation = 0;
        AppEntry app;
        JumpListSnapshot result;
    };
    std::shared_ptr<State> m_state = std::make_shared<State>();
public:
    ~JumpListRequest() { std::lock_guard lock(m_state->mutex); m_state->stop = true; }
    void Start(AppEntry app) {
        std::lock_guard lock(m_state->mutex);
        m_state->app = std::move(app); ++m_state->generation; m_state->ready = false;
        if (m_state->running) return; // one Shell request worker, even during repeated right-clicks
        m_state->running = true;
        std::thread([state = m_state] {
            while (true) {
                AppEntry app; unsigned generation;
                {
                    std::lock_guard lock(state->mutex);
                    if (state->stop) { state->running = false; return; }
                    app = state->app; generation = state->generation;
                }
                JumpListSnapshot result;
                HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                if (SUCCEEDED(initialized)) {
                    try { result = ReadJumpList(ResolveJumpAppId(app)); } catch (...) {}
                    CoUninitialize();
                }
                std::lock_guard lock(state->mutex);
                if (generation != state->generation && !state->stop) continue;
                state->result = std::move(result); state->ready = true; state->running = false;
                return;
            }
        }).detach();
    }
    bool Take(JumpListSnapshot& result) {
        if (!m_state) return false;
        std::lock_guard lock(m_state->mutex);
        if (!m_state->ready) return false;
        result = std::move(m_state->result);
        return true;
    }
};
} // namespace ydesk
