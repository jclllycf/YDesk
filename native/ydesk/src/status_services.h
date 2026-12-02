// What YDesk's status bar shows, read from Windows itself (no taskbar, no
// tray scraping, no polling of UI): the clock, the default speaker's volume
// (Core Audio, with change callbacks; the wheel sets it), the battery, the
// network (WinRT connectivity, on its change event), what is playing (the
// system media sessions), the input language / IME mode of the window in
// front, and the name of the app in front. Each change posts `message` to
// the owner window with a StatusPart; the owner reads Snapshot().
// Slow queries (network, media) run on one worker thread (MTA), never on
// the UI thread.
#pragma once

#include "log.h"
#include "strings.h"
#include "status_performance.h"

// (MinGW: devicetopology.h, pulled in by endpointvolume.h, and ntsecapi.h both declare an
// unscoped enumerator `Network`; the audio one is renamed while it is read.)
#define Network YDeskDeviceTopologyNetwork
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#undef Network
#include <imm.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <winrt/Windows.Storage.Streams.h>

#include <shcore.h>
#include <wincodec.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace ydesk {

// Clock..App: that part changed (redraw it). VolumeDevice / VolumeRead: Core Audio said
// something changed (the owner hands them to Handle, which re-reads).
enum class StatusPart : WPARAM { Clock = 1, Volume, Battery, Network, Media, Input, App, VolumeDevice, VolumeRead,
                                 Radios, WifiList, Brightness, Notifications, Clipboard, Performance };

enum class NetKind { Unknown, None, Wifi, Ethernet, Cellular };

struct StatusSnapshot {
    std::wstring date, weekday, time;
    int volume = -1;  // 0..100, -1: no output device
    bool muted = false;
    int battery = -1;  // percent, -1: no battery
    bool charging = false, saver = false;
    NetKind net = NetKind::Unknown;
    int bars = 0;  // Wi-Fi signal 0..5
    bool internet = false;
    std::wstring input;  // "中", "英", "ENG", "あ"...
    bool media = false, playing = false;
    std::wstring title, artist;
    std::shared_ptr<std::vector<uint32_t> const> art;  // immutable premultiplied BGRA, shared by status snapshots
    int artSize = 0, artVersion = 0;
    std::wstring ssid;  // the Wi-Fi in use
    std::wstring app;  // the app in front
};

struct VolumeReadout {
    int percent;
    bool muted;
};

// Core Audio callbacks: volume changes and default-device changes, posted to the owner.
class AudioWatch final : public IAudioEndpointVolumeCallback, public IMMNotificationClient {
public:
    AudioWatch(HWND owner, UINT message) : m_owner(owner), m_message(message) {}
    IFACEMETHODIMP QueryInterface(REFIID riid, void** out) noexcept override {
        if (!out) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IAudioEndpointVolumeCallback)) *out = static_cast<IAudioEndpointVolumeCallback*>(this);
        else if (riid == __uuidof(IMMNotificationClient)) *out = static_cast<IMMNotificationClient*>(this);
        else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() noexcept override { return ++m_ref; }
    IFACEMETHODIMP_(ULONG) Release() noexcept override {
        ULONG left = --m_ref;
        if (!left) delete this;
        return left;
    }
    IFACEMETHODIMP OnNotify(AUDIO_VOLUME_NOTIFICATION_DATA*) noexcept override {
        PostMessageW(m_owner, m_message, static_cast<WPARAM>(StatusPart::VolumeRead), 0);
        return S_OK;
    }
    IFACEMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) noexcept override {
        if (flow == eRender && role == eConsole) PostMessageW(m_owner, m_message, static_cast<WPARAM>(StatusPart::VolumeDevice), 0);
        return S_OK;
    }
    IFACEMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) noexcept override { return S_OK; }
    IFACEMETHODIMP OnDeviceAdded(LPCWSTR) noexcept override { return S_OK; }
    IFACEMETHODIMP OnDeviceRemoved(LPCWSTR) noexcept override { return S_OK; }
    IFACEMETHODIMP OnPropertyValueChanged(LPCWSTR, PROPERTYKEY const) noexcept override { return S_OK; }

private:
    std::atomic<ULONG> m_ref{1};
    HWND m_owner;
    UINT m_message;
};

class StatusServices {
public:
    StatusServices(HWND owner, UINT message) : m_owner(owner), m_message(message) {
        m_audioWatch = new AudioWatch(owner, message);
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(m_devices.put())))) {
            m_devices->RegisterEndpointNotificationCallback(m_audioWatch);
        }
        BindVolume();
        ReadClock();
        ReadBattery();
        ReadInput();
        m_worker = std::thread([this] { Work(); });
        Ask(Job::Network);
        Ask(Job::MediaStart);
    }

    ~StatusServices() {
        {
            std::lock_guard lock(m_mutex);
            m_stop = true;
        }
        m_wake.notify_all();
        if (m_worker.joinable()) m_worker.join();
        if (m_volume) m_volume->UnregisterControlChangeNotify(m_audioWatch);
        if (m_devices) m_devices->UnregisterEndpointNotificationCallback(m_audioWatch);
        m_audioWatch->Release();
    }

    StatusSnapshot Snapshot() const {
        std::lock_guard lock(m_mutex);
        return m_state;
    }

    StatusPerformance Performance() const {
        std::lock_guard lock(m_mutex);
        return m_performance;
    }

    void RefreshPerformance(unsigned wanted) {
        {
            std::lock_guard lock(m_mutex);
            if (!wanted && !m_wantedPerformance) return;
            m_wantedPerformance = wanted;
            if (std::find(m_jobs.begin(), m_jobs.end(), Job::Performance) == m_jobs.end()) m_jobs.push_back(Job::Performance);
        }
        m_wake.notify_one();
    }

    // Called by the owner for its message (UI thread).
    void Handle(StatusPart part) {
        switch (part) {
            case StatusPart::VolumeDevice: BindVolume(); break;
            case StatusPart::VolumeRead: ReadVolume(); break;
            default: break;
        }
    }
    void Tick(bool clockFormatChanged = false) {  // the owner's timers
        ReadClock(clockFormatChanged);
        ReadApp(GetForegroundWindow());  // (a short-lived window - a capture overlay, Text Extractor - may have come and gone since the last focus event)
        AskInput(Job::Input);  // on the worker, and not while someone is typing
    }
    void PowerChanged() { ReadBattery(); }
    void ForegroundChanged(HWND front) {
        AskInput(Job::InputNow);
        ReadApp(front);
    }

    // The wheel: +/- steps of 2 %.
    void StepVolume(int steps) {
        if (!m_volume) { Log(L"StepVolume: no endpoint"); return; }
        StepEndpoint(*m_volume.get(), steps);
        ReadVolume();
    }

    // Dock feedback can run before the hardware indicator exists and with the status bar off.
    static std::optional<VolumeReadout> StepDefaultVolume(int steps) {
        winrt::com_ptr<IMMDeviceEnumerator> devices;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(devices.put()))))
            return std::nullopt;
        auto volume = DefaultVolume(devices.get());
        if (!volume || !StepEndpoint(*volume.get(), steps)) return std::nullopt;
        float level = 0;
        BOOL muted = FALSE;
        if (FAILED(volume->GetMasterVolumeLevelScalar(&level)) || FAILED(volume->GetMute(&muted))) return std::nullopt;
        return VolumeReadout{static_cast<int>(std::lround(level * 100)), muted != FALSE};
    }
    void SetVolume(float level) {
        if (!m_volume) return;
        m_volume->SetMasterVolumeLevelScalar(std::clamp(level, 0.0f, 1.0f), nullptr);
        if (level > 0) m_volume->SetMute(FALSE, nullptr);
        ReadVolume();
    }
    void ToggleMute() {
        if (!m_volume) return;
        BOOL muted = FALSE;
        m_volume->GetMute(&muted);
        m_volume->SetMute(!muted, nullptr);
        ReadVolume();
    }
    void TogglePlay() { Ask(Job::Toggle); }
    void SkipNext() { Ask(Job::Next); }
    void SkipPrevious() { Ask(Job::Previous); }
    void NextLayout() {
        // Ask the window in front to switch to its next input language (as Win+Space does), without synthetic keys.
        HWND front = GetForegroundWindow();
        if (front) PostMessageW(front, WM_INPUTLANGCHANGEREQUEST, 0, static_cast<LPARAM>(HKL_NEXT));
    }

private:
    enum class Job { Network, MediaStart, Media, Toggle, Next, Previous, Input, InputNow, Performance };

    // The IME indicator asks the foreground app's IME window synchronously
    // (WM_IME_CONTROL). That used to run on YDesk's UI thread every second:
    // up to 120 ms of stall for the shell (and its mouse hook) and two sent
    // messages into the app being typed in. Now it runs on the worker, is
    // queued at most once, and the periodic check skips while keys or the
    // mouse were used in the last 800 ms (the mode only changes by the user's
    // own toggle, read as soon as typing pauses).
    void AskInput(Job job) {
        {
            std::lock_guard lock(m_mutex);
            if (std::find(m_jobs.begin(), m_jobs.end(), job) != m_jobs.end()) return;
            m_jobs.push_back(job);
        }
        m_wake.notify_one();
    }
    static bool UserActiveRecently() {
        LASTINPUTINFO input{sizeof(input)};
        return GetLastInputInfo(&input) && GetTickCount() - input.dwTime < 800;
    }

    void Post(StatusPart part) { PostMessageW(m_owner, m_message, static_cast<WPARAM>(part), 0); }

    // ---- UI-thread readers -------------------------------------------------------------
    SYSTEMTIME m_clockMinute{};
    void ReadClock(bool formatChanged = false) {
        SYSTEMTIME local{};
        GetLocalTime(&local);
        if (!formatChanged && local.wYear == m_clockMinute.wYear && local.wMonth == m_clockMinute.wMonth &&
            local.wDay == m_clockMinute.wDay && local.wHour == m_clockMinute.wHour && local.wMinute == m_clockMinute.wMinute) return;
        wchar_t date[64]{}, weekday[64]{}, time[64]{}, lang[16]{};
        GetPrivateProfileStringW(L"ui", L"language", L"", lang, 16, SettingsPath().c_str());
        if (!wcscmp(lang, L"zh-CN")) {
            static wchar_t const* const kDays[] = {L"日", L"一", L"二", L"三", L"四", L"五", L"六"};
            int h = (local.wHour + 11) % 12 + 1;
            swprintf_s(date, L"%u月%u日", local.wMonth, local.wDay);
            swprintf_s(weekday, L"周%ls", kDays[local.wDayOfWeek]);
            swprintf_s(time, L"%ls%d:%02u", local.wHour < 12 ? L"上午" : L"下午", h, local.wMinute);
        } else if (!GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &local, L"MMM d", date, 64, nullptr)
                   || !GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &local, L"ddd", weekday, 64, nullptr)
                   || !GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, time, 64)) {
            return;
        }
        m_clockMinute = local;
        std::lock_guard lock(m_mutex);
        if (m_state.date == date && m_state.weekday == weekday && m_state.time == time) return;
        m_state.date = date;
        m_state.weekday = weekday;
        m_state.time = time;
        PostMessageW(m_owner, m_message, static_cast<WPARAM>(StatusPart::Clock), 0);
    }

    static bool StepEndpoint(IAudioEndpointVolume& volume, int steps) {
        float level = 0;
        if (FAILED(volume.GetMasterVolumeLevelScalar(&level))) return false;
        if (FAILED(volume.SetMasterVolumeLevelScalar(std::clamp(level + steps * 0.02f, 0.0f, 1.0f), nullptr))) return false;
        if (steps > 0) volume.SetMute(FALSE, nullptr);
        return true;
    }

    static winrt::com_ptr<IAudioEndpointVolume> DefaultVolume(IMMDeviceEnumerator* devices) {
        winrt::com_ptr<IAudioEndpointVolume> volume;
        winrt::com_ptr<IMMDevice> device;
        if (devices && SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eConsole, device.put()))) {
            if (FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr, volume.put_void())))
                volume = nullptr;
        }
        return volume;
    }

    void BindVolume() {
        if (m_volume) m_volume->UnregisterControlChangeNotify(m_audioWatch);
        m_volume = DefaultVolume(m_devices.get());
        if (m_volume) m_volume->RegisterControlChangeNotify(m_audioWatch);
        ReadVolume();
    }
    void ReadVolume() {
        int volume = -1;
        BOOL muted = FALSE;
        if (m_volume) {
            float level = 0;
            if (SUCCEEDED(m_volume->GetMasterVolumeLevelScalar(&level))) volume = static_cast<int>(std::lround(level * 100));
            m_volume->GetMute(&muted);
        }
        std::lock_guard lock(m_mutex);
        if (m_state.volume == volume && m_state.muted == (muted != FALSE) && m_readVolume) return;
        m_readVolume = true;
        m_state.volume = volume;
        m_state.muted = muted != FALSE;
        PostMessageW(m_owner, m_message, static_cast<WPARAM>(StatusPart::Volume), 0);
    }

    void ReadBattery() {
        SYSTEM_POWER_STATUS power{};
        int battery = -1;
        bool charging = false, saver = false;
        if (GetSystemPowerStatus(&power) && !(power.BatteryFlag & 128) && power.BatteryLifePercent <= 100) {
            battery = power.BatteryLifePercent;
            charging = power.ACLineStatus == 1;
            saver = power.SystemStatusFlag == 1;
        }
        std::lock_guard lock(m_mutex);
        if (m_state.battery == battery && m_state.charging == charging && m_state.saver == saver) return;
        m_state.battery = battery;
        m_state.charging = charging;
        m_state.saver = saver;
        PostMessageW(m_owner, m_message, static_cast<WPARAM>(StatusPart::Battery), 0);
    }

    // The input language of the window in front; for Chinese, Japanese and
    // Korean IMEs whether it types native characters or letters (asked of
    // the IME's own window, with a short timeout).
    void ReadInput() {
        HWND front = GetForegroundWindow();
        if (!front || IsOwn(front)) return;
        DWORD thread = GetWindowThreadProcessId(front, nullptr);
        HKL layout = GetKeyboardLayout(thread);
        LANGID lang = LOWORD(reinterpret_cast<UINT_PTR>(layout));
        WORD primary = PRIMARYLANGID(lang);
        std::wstring text;
        bool native = true;
        if (primary == LANG_CHINESE || primary == LANG_JAPANESE || primary == LANG_KOREAN) {
            if (HWND ime = ImmGetDefaultIMEWnd(front)) {
                DWORD_PTR open = 1, mode = IME_CMODE_NATIVE;
                SendMessageTimeoutW(ime, WM_IME_CONTROL, 0x0005 /* IMC_GETOPENSTATUS */, 0, SMTO_ABORTIFHUNG, 60, &open);
                SendMessageTimeoutW(ime, WM_IME_CONTROL, 0x0001 /* IMC_GETCONVERSIONMODE */, 0, SMTO_ABORTIFHUNG, 60, &mode);
                native = open && (mode & IME_CMODE_NATIVE);
            }
        }
        if (primary == LANG_CHINESE) text = native ? L"\x4E2D" : L"\x82F1";               // 中 / 英
        else if (primary == LANG_JAPANESE) text = native ? L"\x3042" : L"A";            // あ / A
        else if (primary == LANG_KOREAN) text = native ? L"\xD55C" : L"A";              // 한 / A
        else {
            wchar_t name[LOCALE_NAME_MAX_LENGTH]{}, abbrev[16]{};
            if (LCIDToLocaleName(MAKELCID(lang, SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0) &&
                GetLocaleInfoEx(name, LOCALE_SABBREVLANGNAME, abbrev, 16)) {
                text = abbrev;  // "ENU", "DEU"...
                if (text.size() > 2) text = text.substr(0, 2);
            } else {
                text = L"?";
            }
        }
        std::lock_guard lock(m_mutex);
        if (m_state.input == text) return;
        m_state.input = text;
        PostMessageW(m_owner, m_message, static_cast<WPARAM>(StatusPart::Input), 0);
    }

    // The app in front, by its file description (as Task Manager names it).
    ULONGLONG m_lastFrontUntil = 0;
    HWND m_lastFront = nullptr;
    static bool Cloaked(HWND w) {
        DWORD cloaked = 0;
        return SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked;
    }
    void ReadApp(HWND front) {
        if (!front || IsOwn(front)) return;
        // A hidden helper can hold the focus (PowerToys Quick Accent's cloaked window): the first window really seen below it.
        if (Cloaked(front)) {
            HWND w = front;
            while ((w = GetWindow(w, GW_HWNDNEXT))) {
                RECT r{};
                if (!IsWindowVisible(w) || IsIconic(w) || Cloaked(w) || IsOwn(w)) continue;
                if (GetWindowLongW(w, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) { wchar_t c[16]{}; GetClassNameW(w, c, 16); if (wcscmp(c, L"Progman")) continue; }
                if (GetWindowTextLengthW(w) == 0 || !GetWindowRect(w, &r) || r.right - r.left < 40 || r.bottom - r.top < 40) continue;
                break;
            }
            if (!w) return;
            front = w;
        }
        if (front == m_lastFront && GetTickCount64() < m_lastFrontUntil) return;  // unchanged, read a moment ago
        m_lastFront = front; m_lastFrontUntil = GetTickCount64() + 700;
        wchar_t cls[64]{};
        GetClassNameW(front, cls, 64);
        std::wstring name;
        if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd")) {
            name = L"Desktop";
        } else {
            DWORD pid = 0;
            GetWindowThreadProcessId(front, &pid);
            if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
                wchar_t path[MAX_PATH]{};
                DWORD size = MAX_PATH;
                if (QueryFullProcessImageNameW(process, 0, path, &size)) name = Describe(path);
                CloseHandle(process);
            }
        }
        if (name.empty()) return;
        if (name == L"ydesk-settings") name = kSettingsDisplayName;
        // (Windows' own panels - search, Quick Settings, the emoji panel - are not the app: the one before stays named.)
        for (auto shell : {L"SearchHost", L"ShellHost", L"ShellExperienceHost", L"StartMenuExperienceHost", L"TextInputHost"})
            if (name.starts_with(shell)) return;
        std::lock_guard lock(m_mutex);
        if (m_state.app == name) return;
        m_state.app = name;
        PostMessageW(m_owner, m_message, static_cast<WPARAM>(StatusPart::App), 0);
    }
    std::wstring m_descriptionPath, m_description;
    WIN32_FILE_ATTRIBUTE_DATA m_descriptionFile{};
    std::wstring Describe(std::wstring const& path) {
        WIN32_FILE_ATTRIBUTE_DATA file{};
        bool stamped = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &file) != FALSE;
        if (stamped && path == m_descriptionPath &&
            CompareFileTime(&file.ftLastWriteTime, &m_descriptionFile.ftLastWriteTime) == 0 &&
            file.nFileSizeHigh == m_descriptionFile.nFileSizeHigh && file.nFileSizeLow == m_descriptionFile.nFileSizeLow)
            return m_description;
        DWORD ignored = 0, size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
        std::wstring name;
        if (size) {
            std::vector<BYTE> data(size);
            if (GetFileVersionInfoW(path.c_str(), 0, size, data.data())) {
                struct Translation {
                    WORD lang, page;
                }* t = nullptr;
                UINT length = 0;
                if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&t), &length) && length >= sizeof(Translation)) {
                    wchar_t key[64];
                    swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\FileDescription", t->lang, t->page);
                    wchar_t* value = nullptr;
                    if (VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&value), &length) && value && length > 1) name = value;
                }
            }
        }
        bool haveDescription = !name.empty();
        if (name.empty()) {
            auto slash = path.find_last_of(L"\\/");
            name = path.substr(slash == std::wstring::npos ? 0 : slash + 1);
            if (auto dot = name.find_last_of(L'.'); dot != std::wstring::npos) name.resize(dot);
        }
        if (name.size() > 40) name = name.substr(0, 39) + L"\x2026";
        if (stamped && haveDescription) {
            m_descriptionPath = path;
            m_descriptionFile = file;
            m_description = name;
        }
        return name;
    }
    static bool IsOwn(HWND hwnd) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        return pid == GetCurrentProcessId();
    }

    // ---- the worker (MTA): network and media -------------------------------------------------
    void Ask(Job job) {
        {
            std::lock_guard lock(m_mutex);
            m_jobs.push_back(job);
        }
        m_wake.notify_one();
    }

    void Work() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        namespace conn = winrt::Windows::Networking::Connectivity;
        namespace media = winrt::Windows::Media::Control;
        winrt::event_token netToken{};
        PerformanceSampler performance;
        try {
            netToken = conn::NetworkInformation::NetworkStatusChanged([this](auto&&) { Ask(Job::Network); });
        } catch (...) {
        }
        media::GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
        media::GlobalSystemMediaTransportControlsSession session{nullptr};
        winrt::event_token sessionToken{}, propsToken{}, playToken{};
        while (true) {
            Job job;
            unsigned wanted = 0;
            {
                std::unique_lock lock(m_mutex);
                m_wake.wait(lock, [&] { return m_stop || !m_jobs.empty(); });
                if (m_stop) break;
                job = m_jobs.front();
                m_jobs.pop_front();
                wanted = m_wantedPerformance;
            }
            try {
                if (job == Job::InputNow || (job == Job::Input && !UserActiveRecently())) {
                    ReadInput();
                } else if (job == Job::Network) {
                    ReadNetwork();
                } else if (job == Job::Performance) {
                    auto reading = performance.Read(wanted);
                    std::lock_guard lock(m_mutex);
                    if (wanted == m_wantedPerformance && reading != m_performance) {
                        m_performance = reading;
                        Post(StatusPart::Performance);
                    }
                } else if (job == Job::MediaStart) {
                    manager = media::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
                    sessionToken = manager.CurrentSessionChanged([this](auto&&, auto&&) { Ask(Job::Media); });
                    Ask(Job::Media);
                } else if (job == Job::Media && manager) {
                    auto now = manager.GetCurrentSession();
                    if (now != session) {
                        if (session) {
                            session.MediaPropertiesChanged(propsToken);
                            session.PlaybackInfoChanged(playToken);
                        }
                        session = now;
                        if (session) {
                            propsToken = session.MediaPropertiesChanged([this](auto&&, auto&&) { Ask(Job::Media); });
                            playToken = session.PlaybackInfoChanged([this](auto&&, auto&&) { Ask(Job::Media); });
                        }
                    }
                    StatusSnapshot got;
                    if (session) {
                        auto props = session.TryGetMediaPropertiesAsync().get();
                        got.media = true;
                        got.title = props ? std::wstring(props.Title()) : L"";
                        got.artist = props ? std::wstring(props.Artist()) : L"";
                        auto info = session.GetPlaybackInfo();
                        got.playing = info && info.PlaybackStatus() == media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                        if (got.title.empty()) got.media = false;
                        // The cover, once per track.
                        std::wstring track = got.title + L"\n" + got.artist;
                        if (props && track != m_artTrack) {
                            m_artTrack = track;
                            m_art.reset();
                            m_artSize = 0;
                            if (auto thumb = props.Thumbnail()) DecodeArt(thumb.OpenReadAsync().get());
                            m_artVersion++;
                        }
                    }
                    {
                        std::lock_guard lock(m_mutex);
                        if (!got.media) {
                            m_artTrack.clear();
                            m_art.reset();
                            m_artSize = 0;
                        }
                        m_state.art = m_art;
                        m_state.artSize = m_artSize;
                        m_state.artVersion = m_artVersion;
                        m_state.media = got.media;
                        m_state.playing = got.playing;
                        m_state.title = got.title;
                        m_state.artist = got.artist;
                    }
                    Post(StatusPart::Media);
                } else if (job == Job::Toggle && session) {
                    session.TryTogglePlayPauseAsync().get();
                } else if (job == Job::Next && session) {
                    session.TrySkipNextAsync().get();
                } else if (job == Job::Previous && session) {
                    session.TrySkipPreviousAsync().get();
                }
            } catch (winrt::hresult_error const& e) {
                Log(L"Status: %ls failed %08X", job == Job::Network ? L"network" : L"media", static_cast<unsigned>(e.code()));
            } catch (...) {
            }
        }
        try {
            if (netToken) conn::NetworkInformation::NetworkStatusChanged(netToken);
            if (session) {
                session.MediaPropertiesChanged(propsToken);
                session.PlaybackInfoChanged(playToken);
            }
            if (manager) manager.CurrentSessionChanged(sessionToken);
        } catch (...) {
        }
    }

    void ReadNetwork() {
        namespace conn = winrt::Windows::Networking::Connectivity;
        NetKind kind = NetKind::None;
        int bars = 0;
        bool internet = false;
        std::wstring ssid;
        auto profile = conn::NetworkInformation::GetInternetConnectionProfile();
        if (profile) {
            auto level = profile.GetNetworkConnectivityLevel();
            internet = level == conn::NetworkConnectivityLevel::InternetAccess;
            if (profile.IsWlanConnectionProfile()) {
                kind = NetKind::Wifi;
                ssid = profile.ProfileName();
                if (auto signal = profile.GetSignalBars()) bars = signal.Value();
            } else if (profile.IsWwanConnectionProfile()) {
                kind = NetKind::Cellular;
                if (auto signal = profile.GetSignalBars()) bars = signal.Value();
            } else {
                kind = NetKind::Ethernet;
            }
            if (level == conn::NetworkConnectivityLevel::None) kind = NetKind::None;
        }
        // The route to the internet may be a VPN or virtual adapter while the PC is on
        // Wi-Fi: show the Wi-Fi (and its bars) when one is connected.
        if (kind != NetKind::Wifi) {
            for (auto const& p : conn::NetworkInformation::GetConnectionProfiles()) {
                if (!p.IsWlanConnectionProfile() || p.GetNetworkConnectivityLevel() == conn::NetworkConnectivityLevel::None) continue;
                kind = NetKind::Wifi;
                ssid = p.ProfileName();
                if (auto signal = p.GetSignalBars()) bars = signal.Value();
                break;
            }
        }
        {
            std::lock_guard lock(m_mutex);
            m_state.net = kind;
            m_state.ssid = ssid;
            m_state.bars = bars;
            m_state.internet = internet;
        }
        Post(StatusPart::Network);
    }

    // A cover stream (any image format WIC reads) to 160 x 160 premultiplied BGRA, cropped to a square (worker thread).
    void DecodeArt(winrt::Windows::Storage::Streams::IRandomAccessStreamWithContentType const& stream) {
        constexpr UINT kSize = 160;
        winrt::com_ptr<IStream> source;
        winrt::com_ptr<IWICImagingFactory> wic;
        winrt::com_ptr<IWICBitmapDecoder> decoder;
        winrt::com_ptr<IWICBitmapFrameDecode> frame;
        if (FAILED(CreateStreamOverRandomAccessStream(winrt::get_unknown(stream), IID_PPV_ARGS(source.put()))) ||
            FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put()))) ||
            FAILED(wic->CreateDecoderFromStream(source.get(), nullptr, WICDecodeMetadataCacheOnDemand, decoder.put())) || FAILED(decoder->GetFrame(0, frame.put())))
            return;
        UINT w = 0, h = 0;
        frame->GetSize(&w, &h);
        if (!w || !h) return;
        UINT side = std::min(w, h);
        winrt::com_ptr<IWICBitmapClipper> clip;
        winrt::com_ptr<IWICBitmapScaler> scale;
        winrt::com_ptr<IWICFormatConverter> convert;
        WICRect square{static_cast<INT>((w - side) / 2), static_cast<INT>((h - side) / 2), static_cast<INT>(side), static_cast<INT>(side)};
        if (FAILED(wic->CreateBitmapClipper(clip.put())) || FAILED(clip->Initialize(frame.get(), &square)) || FAILED(wic->CreateBitmapScaler(scale.put())) ||
            FAILED(scale->Initialize(clip.get(), kSize, kSize, WICBitmapInterpolationModeFant)) || FAILED(wic->CreateFormatConverter(convert.put())) ||
            FAILED(convert->Initialize(scale.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
            return;
        auto pixels = std::make_shared<std::vector<uint32_t>>(kSize * kSize);
        if (FAILED(convert->CopyPixels(nullptr, kSize * 4, static_cast<UINT>(pixels->size() * 4), reinterpret_cast<BYTE*>(pixels->data())))) return;
        m_art = std::move(pixels);
        m_artSize = kSize;
    }

    HWND m_owner;
    UINT m_message;
    mutable std::mutex m_mutex;
    StatusSnapshot m_state;
    StatusPerformance m_performance;
    unsigned m_wantedPerformance = 0;
    std::shared_ptr<std::vector<uint32_t> const> m_art;  // (worker thread)
    int m_artSize = 0, m_artVersion = 0;
    std::wstring m_artTrack;
    bool m_readVolume = false;
    AudioWatch* m_audioWatch = nullptr;
    winrt::com_ptr<IMMDeviceEnumerator> m_devices;
    winrt::com_ptr<IAudioEndpointVolume> m_volume;
    std::thread m_worker;
    std::condition_variable m_wake;
    std::deque<Job> m_jobs;
    bool m_stop = false;
};

}  // namespace ydesk
