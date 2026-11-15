// The controls behind YDesk's control centre and calendar, from Windows'
// public APIs (no Windows panel opened, no injection):
//  - Wi-Fi and Bluetooth radios on/off (WinRT Windows.Devices.Radios);
//  - the Wi-Fi networks in range, connecting to a saved one, disconnecting
//    (the Native Wifi API, wlanapi);
//  - the built-in screen's brightness (WMI WmiMonitorBrightness, laptops);
//  - the notifications Windows holds (UserNotificationListener; only when
//    Windows grants YDesk access);
//  - the input languages (keyboard layouts) to choose from.
// Everything slow runs on one worker thread (MTA); each change posts
// `message` with a StatusPart (Radios, WifiList, Brightness, Notifications)
// to the owner, which reads Snapshot().
#pragma once

#include "log.h"
#include "status_services.h"

#include <wbemidl.h>
#include <wlanapi.h>

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Notifications.Management.h>
#include <winrt/Windows.UI.Notifications.h>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ydesk {

struct WifiNetwork {
    std::wstring ssid, profile;
    int quality = 0;  // 0..100
    bool secured = false, connected = false, saved = false;
};

struct Notice {
    unsigned id = 0;
    std::wstring app, title, body;
    long long when = 0;  // FILETIME ticks (100 ns)
};

struct Clip {
    std::wstring id, text;
    bool image = false;
};

struct KeyboardChoice {
    HKL layout = nullptr;
    std::wstring name;
};

struct ControlsSnapshot {
    int wifi = -1, bluetooth = -1;  // -1 no radio, 0 off, 1 on
    std::vector<WifiNetwork> networks;
    bool scanning = false;
    int brightness = -1;  // 0..100, -1: not adjustable here
    int notices = -1;     // -1: no access (yet), else how many
    std::vector<Notice> notes;
    int clips = -1;  // -1: clipboard history off or not readable
    std::vector<Clip> clipList;
};

// The input languages installed, by their display names (main thread is fine).
inline std::vector<KeyboardChoice> KeyboardChoices() {
    std::vector<KeyboardChoice> out;
    int n = GetKeyboardLayoutList(0, nullptr);
    std::vector<HKL> layouts(std::max(n, 0));
    if (n > 0) GetKeyboardLayoutList(n, layouts.data());
    for (HKL hkl : layouts) {
        LANGID lang = LOWORD(reinterpret_cast<UINT_PTR>(hkl));
        wchar_t locale[LOCALE_NAME_MAX_LENGTH]{}, name[128]{};
        std::wstring text;
        if (LCIDToLocaleName(MAKELCID(lang, SORT_DEFAULT), locale, LOCALE_NAME_MAX_LENGTH, 0) && GetLocaleInfoEx(locale, LOCALE_SLOCALIZEDDISPLAYNAME, name, 128))
            text = name;
        wchar_t ime[128]{};
        if (ImmGetDescriptionW(hkl, ime, 128) > 0) text += std::wstring(L" \x00B7 ") + ime;
        if (text.empty()) text = L"?";
        out.push_back({hkl, text});
    }
    return out;
}

class SystemControls {
public:
    SystemControls(HWND owner, UINT message) : m_owner(owner), m_message(message) {
        m_worker = std::thread([this] { Work(); });
        Ask({Job::Radios});
        Ask({Job::Brightness});
    }
    ~SystemControls() {
        {
            std::lock_guard lock(m_mutex);
            m_stop = true;
        }
        m_wake.notify_all();
        if (m_worker.joinable()) m_worker.join();
    }

    ControlsSnapshot Snapshot() const {
        std::lock_guard lock(m_mutex);
        return m_state;
    }

    void SetWifi(bool on) { Ask({Job::SetWifi, on}); }
    void SetBluetooth(bool on) { Ask({Job::SetBluetooth, on}); }
    void ScanWifi() { Ask({Job::Scan}); }
    void Connect(WifiNetwork const& n) {
        Job job{Job::Connect};
        job.text = n.profile;
        Ask(job);
    }
    void Disconnect() { Ask({Job::Disconnect}); }
    // While a slider moves only the latest value is applied.
    void SetBrightness(int value) {
        {
            std::lock_guard lock(m_mutex);
            m_brightnessWanted = std::clamp(value, 0, 100);
            m_state.brightness = m_brightnessWanted;
        }
        Ask({Job::ApplyBrightness});
    }
    void RefreshBrightness() { Ask({Job::Brightness}); }
    void RefreshNotices(bool askAccess) { Ask({Job::Notices, askAccess}); }
    void ClearNotices() { Ask({Job::ClearNotices}); }
    // Clipboard history (Win+V): read it; put one item back and paste it into the window in front
    // (Ctrl+V once YDesk's panel has handed the keyboard back); delete one; clear.
    void RefreshClips() { Ask({Job::Clips}); }
    void PasteClip(std::wstring const& id) {
        Job job{Job::PasteClip};
        job.text = id;
        Ask(job);
    }
    void DeleteClip(std::wstring const& id) {
        Job job{Job::DeleteClip};
        job.text = id;
        Ask(job);
    }
    void ClearClips() { Ask({Job::ClearClips}); }
    void Dismiss(unsigned id) {
        Job job{Job::Dismiss};
        job.id = id;
        Ask(job);
    }

private:
    struct Job {
        enum Kind { Radios, SetWifi, SetBluetooth, Scan, Connect, Disconnect, Brightness, ApplyBrightness, Notices, ClearNotices, Dismiss, Clips, PasteClip, DeleteClip, ClearClips } kind;
        bool on = false;
        std::wstring text;
        unsigned id = 0;
    };

    void Ask(Job job) {
        {
            std::lock_guard lock(m_mutex);
            // Coalesce repeats (a dragged slider, a burst of radio events).
            if (job.kind == Job::ApplyBrightness || job.kind == Job::Radios || job.kind == Job::Brightness) {
                for (auto const& j : m_jobs)
                    if (j.kind == job.kind) return;
            }
            m_jobs.push_back(std::move(job));
        }
        m_wake.notify_one();
    }
    void Post(StatusPart part) { PostMessageW(m_owner, m_message, static_cast<WPARAM>(part), 0); }

    void Work() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        namespace radios = winrt::Windows::Devices::Radios;
        std::vector<radios::Radio> found;
        std::vector<winrt::event_token> tokens;
        bool radiosRead = false;
        while (true) {
            Job job{Job::Radios};
            {
                std::unique_lock lock(m_mutex);
                m_wake.wait(lock, [&] { return m_stop || !m_jobs.empty(); });
                if (m_stop) break;
                job = m_jobs.front();
                m_jobs.pop_front();
            }
            try {
                switch (job.kind) {
                    case Job::Radios: {
                        if (!radiosRead) {
                            radiosRead = true;
                            radios::Radio::RequestAccessAsync().get();
                            for (auto const& r : radios::Radio::GetRadiosAsync().get()) {
                                if (r.Kind() != radios::RadioKind::WiFi && r.Kind() != radios::RadioKind::Bluetooth) continue;
                                found.push_back(r);
                                tokens.push_back(r.StateChanged([this](auto&&, auto&&) { Ask({Job::Radios}); }));
                            }
                        }
                        int wifi = -1, bt = -1;
                        for (auto const& r : found) {
                            int on = r.State() == radios::RadioState::On ? 1 : 0;
                            if (r.Kind() == radios::RadioKind::WiFi) wifi = std::max(wifi, on);
                            else bt = std::max(bt, on);
                        }
                        {
                            std::lock_guard lock(m_mutex);
                            m_state.wifi = wifi;
                            m_state.bluetooth = bt;
                        }
                        Post(StatusPart::Radios);
                        break;
                    }
                    case Job::SetWifi:
                    case Job::SetBluetooth: {
                        auto kind = job.kind == Job::SetWifi ? radios::RadioKind::WiFi : radios::RadioKind::Bluetooth;
                        for (auto const& r : found)
                            if (r.Kind() == kind) r.SetStateAsync(job.on ? radios::RadioState::On : radios::RadioState::Off).get();
                        Ask({Job::Radios});
                        if (job.kind == Job::SetWifi && job.on) Ask({Job::Scan});
                        break;
                    }
                    case Job::Scan: ScanNetworks(); break;
                    case Job::Connect: Wlan(job.text, false); break;
                    case Job::Disconnect: Wlan(L"", true); break;
                    case Job::Brightness: ReadBrightness(); break;
                    case Job::ApplyBrightness: ApplyBrightness(); break;
                    case Job::Notices: ReadNotices(job.on); break;
                    case Job::ClearNotices:
                        winrt::Windows::UI::Notifications::Management::UserNotificationListener::Current().ClearNotifications();
                        ReadNotices(false);
                        break;
                    case Job::Clips: ReadClips(); break;
                    case Job::PasteClip: UseClip(job.text); break;
                    case Job::DeleteClip:
                    case Job::ClearClips: {
                        namespace dt = winrt::Windows::ApplicationModel::DataTransfer;
                        if (job.kind == Job::ClearClips) dt::Clipboard::ClearHistory();
                        else if (auto item = FindClip(job.text)) dt::Clipboard::DeleteItemFromHistory(item);
                        ReadClips();
                        break;
                    }
                    case Job::Dismiss:
                        winrt::Windows::UI::Notifications::Management::UserNotificationListener::Current().RemoveNotification(job.id);
                        ReadNotices(false);
                        break;
                }
            } catch (winrt::hresult_error const& e) {
                Log(L"Controls: job %d failed %08X %ls", static_cast<int>(job.kind), static_cast<unsigned>(e.code()), e.message().c_str());
                if (job.kind == Job::Notices) {
                    {
                        std::lock_guard lock(m_mutex);
                        m_state.notices = -1;
                    }
                    Post(StatusPart::Notifications);
                }
            } catch (...) {
            }
        }
        try {
            for (size_t i = 0; i < found.size() && i < tokens.size(); i++) found[i].StateChanged(tokens[i]);
        } catch (...) {
        }
        if (m_wlan) WlanCloseHandle(m_wlan, nullptr);
    }

    // ---- Wi-Fi networks ------------------------------------------------------------------------
    bool OpenWlan() {
        if (m_wlan) return true;
        DWORD version = 0;
        if (WlanOpenHandle(2, nullptr, &version, &m_wlan) != ERROR_SUCCESS) {
            m_wlan = nullptr;
            return false;
        }
        PWLAN_INTERFACE_INFO_LIST list = nullptr;
        if (WlanEnumInterfaces(m_wlan, nullptr, &list) == ERROR_SUCCESS && list && list->dwNumberOfItems > 0) {
            m_interface = list->InterfaceInfo[0].InterfaceGuid;
            m_haveInterface = true;
        }
        if (list) WlanFreeMemory(list);
        return m_haveInterface;
    }
    void ScanNetworks() {
        {
            std::lock_guard lock(m_mutex);
            m_state.scanning = true;
        }
        Post(StatusPart::WifiList);
        std::vector<WifiNetwork> nets;
        if (OpenWlan()) {
            WlanScan(m_wlan, &m_interface, nullptr, nullptr, nullptr);
            Sleep(1800);  // the scan settles (Windows asks drivers to finish within 4 s)
            PWLAN_AVAILABLE_NETWORK_LIST list = nullptr;
            if (WlanGetAvailableNetworkList(m_wlan, &m_interface, 0, nullptr, &list) == ERROR_SUCCESS && list) {
                for (DWORD i = 0; i < list->dwNumberOfItems; i++) {
                    auto const& a = list->Network[i];
                    if (!a.dot11Ssid.uSSIDLength) continue;
                    std::string raw(reinterpret_cast<char const*>(a.dot11Ssid.ucSSID), a.dot11Ssid.uSSIDLength);
                    int n = MultiByteToWideChar(CP_UTF8, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
                    std::wstring ssid(n, L'\0');
                    MultiByteToWideChar(CP_UTF8, 0, raw.data(), static_cast<int>(raw.size()), ssid.data(), n);
                    WifiNetwork net{ssid, a.strProfileName, static_cast<int>(a.wlanSignalQuality), a.bSecurityEnabled != FALSE,
                                    (a.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED) != 0, (a.dwFlags & WLAN_AVAILABLE_NETWORK_HAS_PROFILE) != 0};
                    auto same = std::find_if(nets.begin(), nets.end(), [&](WifiNetwork const& w) { return w.ssid == net.ssid; });
                    if (same == nets.end()) {
                        nets.push_back(net);
                    } else {
                        same->connected |= net.connected;
                        if (net.saved && !same->saved) {
                            same->saved = true;
                            same->profile = net.profile;
                        }
                        same->quality = std::max(same->quality, net.quality);
                    }
                }
                WlanFreeMemory(list);
            }
        }
        std::sort(nets.begin(), nets.end(), [](WifiNetwork const& a, WifiNetwork const& b) {
            if (a.connected != b.connected) return a.connected;
            if (a.saved != b.saved) return a.saved;
            return a.quality > b.quality;
        });
        if (nets.size() > 10) nets.resize(10);
        {
            std::lock_guard lock(m_mutex);
            m_state.networks = std::move(nets);
            m_state.scanning = false;
        }
        Post(StatusPart::WifiList);
    }
    void Wlan(std::wstring const& profile, bool disconnect) {
        if (!OpenWlan()) return;
        if (disconnect) {
            WlanDisconnect(m_wlan, &m_interface, nullptr);
        } else if (!profile.empty()) {
            WLAN_CONNECTION_PARAMETERS p{};
            p.wlanConnectionMode = wlan_connection_mode_profile;
            p.strProfile = profile.c_str();
            p.dot11BssType = dot11_BSS_type_any;
            DWORD r = WlanConnect(m_wlan, &m_interface, &p, nullptr);
            Log(L"Controls: Wi-Fi connect to a saved network: %lu", r);
        }
        Sleep(2500);
        ScanNetworks();
    }

    // ---- brightness (WMI) -------------------------------------------------------------------
    bool OpenWmi() {
        if (m_wmi) return true;
        if (m_wmiFailed) return false;
        winrt::com_ptr<IWbemLocator> locator;
        BSTR ns = SysAllocString(L"ROOT\\WMI");
        bool ok = SUCCEEDED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator, locator.put_void())) &&
                  SUCCEEDED(locator->ConnectServer(ns, nullptr, nullptr, nullptr, 0, nullptr, nullptr, m_wmi.put()));
        SysFreeString(ns);
        if (ok) {
            CoSetProxyBlanket(m_wmi.get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
        } else {
            m_wmi = nullptr;
            m_wmiFailed = true;
        }
        return ok;
    }
    winrt::com_ptr<IWbemClassObject> First(wchar_t const* query) {
        winrt::com_ptr<IWbemClassObject> object;
        winrt::com_ptr<IEnumWbemClassObject> e;
        BSTR wql = SysAllocString(L"WQL"), q = SysAllocString(query);
        if (SUCCEEDED(m_wmi->ExecQuery(wql, q, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, e.put())) && e) {
            ULONG got = 0;
            e->Next(2000, 1, object.put(), &got);
            if (!got) object = nullptr;
        }
        SysFreeString(wql);
        SysFreeString(q);
        return object;
    }
    void ReadBrightness() {
        int value = -1;
        if (OpenWmi()) {
            if (auto o = First(L"SELECT CurrentBrightness FROM WmiMonitorBrightness WHERE Active=TRUE")) {
                VARIANT v;
                VariantInit(&v);
                if (SUCCEEDED(o->Get(L"CurrentBrightness", 0, &v, nullptr, nullptr))) value = v.vt == VT_UI1 ? v.bVal : v.vt == VT_I4 ? v.lVal : -1;
                VariantClear(&v);
            }
        }
        {
            std::lock_guard lock(m_mutex);
            m_state.brightness = value;
        }
        Post(StatusPart::Brightness);
    }
    void ApplyBrightness() {
        int want = 0;
        {
            std::lock_guard lock(m_mutex);
            want = m_brightnessWanted;
        }
        if (!OpenWmi()) return;
        auto target = First(L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active=TRUE");
        if (!target) return;
        VARIANT path;
        VariantInit(&path);
        target->Get(L"__PATH", 0, &path, nullptr, nullptr);
        winrt::com_ptr<IWbemClassObject> cls, inDef, in;
        BSTR className = SysAllocString(L"WmiMonitorBrightnessMethods"), method = SysAllocString(L"WmiSetBrightness");
        if (path.vt == VT_BSTR && SUCCEEDED(m_wmi->GetObject(className, 0, nullptr, cls.put(), nullptr)) && SUCCEEDED(cls->GetMethod(method, 0, inDef.put(), nullptr)) &&
            SUCCEEDED(inDef->SpawnInstance(0, in.put()))) {
            VARIANT timeout, level;
            VariantInit(&timeout);
            VariantInit(&level);
            timeout.vt = VT_I4;
            timeout.lVal = 0;
            level.vt = VT_UI1;
            level.bVal = static_cast<BYTE>(want);
            in->Put(L"Timeout", 0, &timeout, 0);
            in->Put(L"Brightness", 0, &level, 0);
            m_wmi->ExecMethod(path.bstrVal, method, 0, nullptr, in.get(), nullptr, nullptr);
        }
        SysFreeString(className);
        SysFreeString(method);
        VariantClear(&path);
    }

    // ---- clipboard history -----------------------------------------------------------------
    winrt::Windows::ApplicationModel::DataTransfer::ClipboardHistoryItem FindClip(std::wstring const& id) {
        namespace dt = winrt::Windows::ApplicationModel::DataTransfer;
        auto result = dt::Clipboard::GetHistoryItemsAsync().get();
        if (result.Status() != dt::ClipboardHistoryItemsResultStatus::Success) return nullptr;
        for (auto const& item : result.Items())
            if (std::wstring(item.Id()) == id) return item;
        return nullptr;
    }
    void ReadClips() {
        namespace dt = winrt::Windows::ApplicationModel::DataTransfer;
        std::vector<Clip> list;
        int count = -1;
        if (dt::Clipboard::IsHistoryEnabled()) {
            auto result = dt::Clipboard::GetHistoryItemsAsync().get();
            if (result.Status() == dt::ClipboardHistoryItemsResultStatus::Success) {
                count = static_cast<int>(result.Items().Size());
                for (auto const& item : result.Items()) {
                    if (list.size() >= 12) break;
                    Clip clip;
                    clip.id = item.Id();
                    auto content = item.Content();
                    if (content.Contains(dt::StandardDataFormats::Text())) {
                        std::wstring text = content.GetTextAsync().get().c_str();
                        for (auto& ch : text)
                            if (ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
                        clip.text = text;
                    } else if (content.Contains(dt::StandardDataFormats::Bitmap())) {
                        clip.image = true;
                    } else {
                        continue;
                    }
                    list.push_back(std::move(clip));
                }
            }
        }
        {
            std::lock_guard lock(m_mutex);
            m_state.clips = count;
            m_state.clipList = std::move(list);
        }
        Post(StatusPart::Clipboard);
    }
    void UseClip(std::wstring const& id) {
        namespace dt = winrt::Windows::ApplicationModel::DataTransfer;
        auto item = FindClip(id);
        if (!item || dt::Clipboard::SetHistoryItemAsContent(item) != dt::SetHistoryItemAsContentStatus::Success) return;
        Sleep(180);  // the panel has closed and the window in front has the keyboard again
        INPUT keys[4]{};
        for (auto& k : keys) k.type = INPUT_KEYBOARD;
        keys[0].ki.wVk = keys[3].ki.wVk = VK_CONTROL;
        keys[1].ki.wVk = keys[2].ki.wVk = 'V';
        keys[2].ki.dwFlags = keys[3].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(4, keys, sizeof(INPUT));
    }

    // ---- notifications ----------------------------------------------------------------------
    void ReadNotices(bool askAccess) {
        namespace mgmt = winrt::Windows::UI::Notifications::Management;
        namespace notes = winrt::Windows::UI::Notifications;
        auto listener = mgmt::UserNotificationListener::Current();
        auto access = listener.GetAccessStatus();
        if (access != mgmt::UserNotificationListenerAccessStatus::Allowed && askAccess) access = listener.RequestAccessAsync().get();
        std::vector<Notice> list;
        int count = -1;
        if (access == mgmt::UserNotificationListenerAccessStatus::Allowed) {
            auto all = listener.GetNotificationsAsync(notes::NotificationKinds::Toast).get();
            count = static_cast<int>(all.Size());
            for (auto const& n : all) {
                Notice notice;
                notice.id = n.Id();
                try {
                    notice.app = n.AppInfo().DisplayInfo().DisplayName();
                } catch (...) {
                }
                if (auto binding = n.Notification().Visual().GetBinding(notes::KnownNotificationBindings::ToastGeneric())) {
                    auto texts = binding.GetTextElements();
                    if (texts.Size() > 0) notice.title = texts.GetAt(0).Text();
                    std::wstring body;
                    for (uint32_t i = 1; i < texts.Size(); i++) body += (body.empty() ? L"" : L" ") + std::wstring(texts.GetAt(i).Text());
                    notice.body = body;
                }
                notice.when = n.CreationTime().time_since_epoch().count();
                list.push_back(std::move(notice));
            }
            std::sort(list.begin(), list.end(), [](Notice const& a, Notice const& b) { return a.when > b.when; });
            if (list.size() > 20) list.resize(20);
        }
        {
            std::lock_guard lock(m_mutex);
            m_state.notices = count;
            m_state.notes = std::move(list);
        }
        Post(StatusPart::Notifications);
    }

    HWND m_owner;
    UINT m_message;
    mutable std::mutex m_mutex;
    ControlsSnapshot m_state;
    int m_brightnessWanted = 50;
    std::thread m_worker;
    std::condition_variable m_wake;
    std::deque<Job> m_jobs;
    bool m_stop = false;
    HANDLE m_wlan = nullptr;
    GUID m_interface{};
    bool m_haveInterface = false;
    winrt::com_ptr<IWbemServices> m_wmi;
    bool m_wmiFailed = false;
};

}  // namespace ydesk
