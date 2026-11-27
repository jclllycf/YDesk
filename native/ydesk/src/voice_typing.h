// Win+H in YDesk's own glass: voice typing that does not take the keyboard. What is said is recognised on the device's
// speech service (Windows.Media.SpeechRecognition, dictation) and typed into the window that had the keyboard, as
// Unicode key events. The panel never takes focus, so the caret stays where it was.
// Needs Windows' "Online speech recognition" privacy setting (Settings > Privacy > Speech) and microphone access; when
// either is off the panel says so and opens the right Settings page. Nothing is recorded or kept by YDesk.
#pragma once

#include "status_panels.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Media.SpeechRecognition.h>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace ydesk {

class VoiceTyping final : public StatusPanel {
public:
    VoiceTyping(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance)
        : StatusPanel(gpu, wallpaper, instance, L"YDeskVoiceTyping", 360) {
        MakeClear();
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
        wchar_t language[32]{};
        GetPrivateProfileStringW(L"ui", L"language", L"en-US", language, 32, SettingsPath().c_str());
        m_chinese = _wcsicmp(language, L"zh-CN") == 0;
    }
    ~VoiceTyping() override { Stop(); }

    // Win+H: opens listening at once, at the top middle of the screen as Windows' own pill does; Win+H again closes.
    void Toggle() {
        if (Visible()) { Close(); return; }
        HWND front = GetForegroundWindow();
        POINT cursor{}; GetCursorPos(&cursor);
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(front ? MonitorFromWindow(front, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &info);
        // Where Windows' own voice typing bar sits: its centre as a share of the screen (in 1/100000), the place it
        // remembers (HKCU\Software\Microsoft\TabletTip\1.7); bottom middle when it has none.
        auto share = [](wchar_t const* name, DWORD fallback) {
            DWORD value = 0, size = sizeof(value);
            if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\TabletTip\\1.7", name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS || value > 100000) return fallback;
            return value;
        };
        RECT screen = info.rcMonitor;
        LONG cx = screen.left + MulDiv(screen.right - screen.left, static_cast<int>(share(L"OptimizedDictationPanelRelativeXPositionOnScreen", 50000)), 100000);
        LONG cy = screen.top + MulDiv(screen.bottom - screen.top, static_cast<int>(share(L"OptimizedDictationPanelRelativeYPositionOnScreen", 91000)), 100000);
        LONG top = std::min(cy - static_cast<LONG>(Px(32)), info.rcWork.bottom - static_cast<LONG>(Px(72)));
        StatusPanel::Toggle({cx + static_cast<LONG>(W() / 2), std::max(info.rcWork.top, top)});
    }

protected:
    enum class State { Idle, Listening, Privacy, Microphone, Failed };

    bool TakesFocus() const override { return false; }
    bool CloseOnOutsideClick() const override { return false; }  // it stays while the person clicks into the window to type in
    float MaxHeightDips() const override { return 64; }
    void Opened() override { Start(); }
    void Closing() override { Stop(); }
    void Message(UINT msg, WPARAM, LPARAM) override {
        if (msg == kVoiceUpdate) Refresh();
    }

    // A pill, as Windows' voice typing is: the microphone on the left, what it hears, the language, close.
    float Build(int, wuc::ContainerVisual const& root) override {
        bool zh = m_chinese;
        float pad = 8, h = 56, w = m_widthDips - 2 * pad;
        State state; std::wstring heard;
        { std::lock_guard lock(m_mutex); state = m_state; heard = m_heard; }
        bool on = state == State::Listening;
        float d = 40, my = pad + (h - 2 * pad - d) / 2 + 4;
        if (on) Plate(root, pad + 1, my - 3, d + 6, d + 6, (d + 6) / 2, 0x330A84FF);
        Plate(root, pad + 4, my, d, d, d / 2, on ? 0xFF0A84FF : 0x2EFFFFFF);
        Centre(Glyph(root, L"\xE720", 18, 0, 0, 0.98f), pad + 4, my, d, d);
        OnClick(pad + 4, my, d, d, [this] { ToggleListening(); });
        float right = pad + w;
        Centre(Glyph(root, L"\xE711", 11, 0, 0, 0.75f), right - 32, my, 32, d);
        OnClick(right - 34, my, 34, d, [this] { Close(); });
        float chipW = 46;
        Plate(root, right - 36 - chipW - 4, my + 7, chipW, 26, 13, 0x26FFFFFF);
        Centre(Text(root, m_chinese ? L"中文" : L"EN", 12.5f, 0, 0, 0.95f, DWRITE_FONT_WEIGHT_SEMI_BOLD, m_chinese ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text"),
               right - 36 - chipW - 4, my + 7, chipW, 26);
        OnClick(right - 36 - chipW - 4, my + 7, chipW, 26, [this] { m_chinese = !m_chinese; Stop(); Start(); });
        std::wstring line;
        wchar_t const* uri = nullptr;
        switch (state) {
            case State::Listening: line = heard.empty() ? (zh ? L"正在听……" : L"Listening\x2026") : heard; break;
            case State::Idle: line = zh ? L"点击麦克风开始" : L"Click the microphone to start"; break;
            case State::Privacy: line = zh ? L"请先开启“在线语音识别”" : L"Turn on Online speech recognition"; uri = L"ms-settings:privacy-speech"; break;
            case State::Microphone: line = zh ? L"没有麦克风权限" : L"Microphone access is off"; uri = L"ms-settings:privacy-microphone"; break;
            case State::Failed: line = zh ? L"语音识别无法启动" : L"Speech recognition could not start"; break;
        }
        float tx = pad + 4 + d + 12, tw = right - 36 - chipW - 8 - tx;
        auto text = Text(root, Fit(line, zh ? 13 : 24), 14, 0, 0, on && !heard.empty() ? 0.97f : 0.82f, DWRITE_FONT_WEIGHT_NORMAL,
                         zh ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
        auto size = text.Size();
        text.Offset({std::round(Px(tx)), std::round(Px(my) + (Px(d) - size.y) / 2), 0});
        (void)tw;
        if (uri) OnClick(tx, my, tw, d, [uri] { OpenUri(uri); });
        Commit();
        return Px(h + 8);
    }

private:
    static constexpr UINT kVoiceUpdate = WM_APP + 61;
    using Recognizer = winrt::Windows::Media::SpeechRecognition::SpeechRecognizer;

    void ToggleListening() {
        State state; { std::lock_guard lock(m_mutex); state = m_state; }
        if (state == State::Listening) { Stop(); Set(State::Idle); } else Start();
    }
    void Set(State state, std::wstring heard = L"") {
        { std::lock_guard lock(m_mutex); m_state = state; m_heard = std::move(heard); }
        PostMessageW(m_hwnd, kVoiceUpdate, 0, 0);
    }

    void Start() {
        Stop();
        Set(State::Idle);
        int gen = m_gen.load();
        std::thread([this, gen] { StartOnWorker(gen); }).detach();
    }
    void StartOnWorker(int gen) {
        try { winrt::init_apartment(winrt::apartment_type::multi_threaded); } catch (...) {}
        try {
            using namespace winrt::Windows::Media::SpeechRecognition;
            bool chinese = m_chinese;
            auto recognizer = Recognizer(winrt::Windows::Globalization::Language(chinese ? L"zh-Hans-CN" : L"en-US"));
            recognizer.Constraints().Append(SpeechRecognitionTopicConstraint(SpeechRecognitionScenario::Dictation, L"dictation"));
            auto compiled = recognizer.CompileConstraintsAsync().get();
            if (compiled.Status() != SpeechRecognitionResultStatus::Success) { if (gen == m_gen.load()) Set(State::Failed); return; }
            recognizer.HypothesisGenerated([this](auto&&, auto const& args) {
                std::lock_guard lock(m_mutex);
                if (m_state == State::Listening) m_heard = args.Hypothesis().Text().c_str();
                PostMessageW(m_hwnd, kVoiceUpdate, 0, 0);
            });
            recognizer.ContinuousRecognitionSession().ResultGenerated([this, chinese](auto&&, auto const& args) {
                std::wstring text = args.Result().Text().c_str();
                if (args.Result().Status() != SpeechRecognitionResultStatus::Success || text.empty()) return;
                if (!chinese) text += L' ';
                TypeInto(text);
                { std::lock_guard lock(m_mutex); m_heard.clear(); }
                PostMessageW(m_hwnd, kVoiceUpdate, 0, 0);
            });
            recognizer.ContinuousRecognitionSession().StartAsync().get();
            {
                std::lock_guard lock(m_mutex);
                if (gen != m_gen.load()) {  // stopped or restarted while it was starting
                    try { recognizer.ContinuousRecognitionSession().StopAsync().get(); recognizer.Close(); } catch (...) {}
                    return;
                }
                m_recognizer = recognizer;
                m_state = State::Listening; m_heard.clear();
            }
            PostMessageW(m_hwnd, kVoiceUpdate, 0, 0);
        } catch (winrt::hresult_error const& e) {
            int32_t code = static_cast<int32_t>(e.code());
            Log(L"Voice typing could not start: %08X", static_cast<unsigned>(code));
            if (gen != m_gen.load()) return;
            if (code == static_cast<int32_t>(0x80045509)) Set(State::Privacy);          // the speech privacy policy was not accepted
            else if (code == static_cast<int32_t>(0x80070005)) Set(State::Microphone);  // access denied
            else Set(State::Failed);
        } catch (...) {
            if (gen == m_gen.load()) Set(State::Failed);
        }
    }

    void Stop() {
        Recognizer recognizer{nullptr};
        {
            std::lock_guard lock(m_mutex);
            ++m_gen;
            recognizer = std::move(m_recognizer);
            m_recognizer = nullptr;
        }
        if (recognizer) std::thread([recognizer] { try { recognizer.ContinuousRecognitionSession().StopAsync().get(); recognizer.Close(); } catch (...) {} }).detach();
    }

    // The words, as key events into whatever window has the keyboard.
    static void TypeInto(std::wstring const& text) {
        std::vector<INPUT> keys;
        for (wchar_t c : text) {
            INPUT down{}; down.type = INPUT_KEYBOARD; down.ki.wScan = c; down.ki.dwFlags = KEYEVENTF_UNICODE;
            INPUT up = down; up.ki.dwFlags |= KEYEVENTF_KEYUP;
            keys.push_back(down); keys.push_back(up);
        }
        if (!keys.empty()) SendInput(static_cast<UINT>(keys.size()), keys.data(), sizeof(INPUT));
    }

    Recognizer m_recognizer{nullptr};
    std::mutex m_mutex;
    std::atomic<int> m_gen{0};
    State m_state = State::Idle;
    std::wstring m_heard;
    bool m_chinese = false;
};

}  // namespace ydesk
