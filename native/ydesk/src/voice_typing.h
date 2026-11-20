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
        : StatusPanel(gpu, wallpaper, instance, L"YDeskVoiceTyping", 330) {
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
        wchar_t language[32]{};
        GetPrivateProfileStringW(L"ui", L"language", L"en-US", language, 32, SettingsPath().c_str());
        m_chinese = _wcsicmp(language, L"zh-CN") == 0;
    }
    ~VoiceTyping() override { Stop(); }

    // Win+H: opens listening at once; Win+H again closes.
    void Toggle(POINT anchor) {
        if (Visible()) { Close(); return; }
        StatusPanel::Toggle(anchor);
    }

protected:
    enum class State { Idle, Listening, Privacy, Microphone, Failed };

    bool TakesFocus() const override { return false; }
    bool CloseOnOutsideClick() const override { return false; }  // it stays while the person clicks into the window to type in
    float MaxHeightDips() const override { return 230; }
    void Opened() override { Start(); }
    void Closing() override { Stop(); }
    void Message(UINT msg, WPARAM, LPARAM) override {
        if (msg == kVoiceUpdate) Refresh();
    }

    float Build(int, wuc::ContainerVisual const& root) override {
        bool zh = m_chinese;
        float pad = 18, w = m_widthDips - 2 * pad, y = pad - 2;
        State state; std::wstring heard;
        { std::lock_guard lock(m_mutex); state = m_state; heard = m_heard; }
        Text(root, zh ? L"语音输入" : L"Voice typing", 15, pad + 2, y, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD, zh ? L"Microsoft YaHei UI" : L"Segoe UI Variable Display");
        // The language chip and the close mark.
        float chipW = 54;
        Plate(root, pad + w - 36 - chipW - 8, y - 2, chipW, 26, 13, 0x26FFFFFF);
        auto lang = Text(root, m_chinese ? L"中文" : L"EN", 12.5f, 0, 0, 0.95f, DWRITE_FONT_WEIGHT_SEMI_BOLD, m_chinese ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
        Centre(lang, pad + w - 36 - chipW - 8, y - 2, chipW, 26);
        OnClick(pad + w - 36 - chipW - 8, y - 2, chipW, 26, [this] { m_chinese = !m_chinese; Stop(); Start(); });
        auto close = Glyph(root, L"\xE711", 11, 0, 0, 0.75f);
        Centre(close, pad + w - 30, y - 2, 30, 26);
        OnClick(pad + w - 34, y - 4, 34, 30, [this] { Close(); });
        y += 44;
        // The microphone: blue while it listens.
        bool on = state == State::Listening;
        float d = 64, cx = pad + (w - d) / 2;
        if (on) Plate(root, cx - 7, y - 7, d + 14, d + 14, (d + 14) / 2, 0x330A84FF);
        Plate(root, cx, y, d, d, d / 2, on ? 0xFF0A84FF : 0x2EFFFFFF);
        auto mic = Glyph(root, L"\xE720", 24, 0, 0, 0.98f);
        Centre(mic, cx, y, d, d);
        OnClick(cx, y, d, d, [this] { ToggleListening(); });
        y += d + 16;
        std::wstring line;
        wchar_t const* uri = nullptr;
        switch (state) {
            case State::Listening: line = heard.empty() ? (zh ? L"正在听…… 请说话" : L"Listening\x2026 speak now") : heard; break;
            case State::Idle: line = zh ? L"点击麦克风开始" : L"Click the microphone to start"; break;
            case State::Privacy: line = zh ? L"需要先开启“在线语音识别”（隐私设置）" : L"Turn on \"Online speech recognition\" first (privacy settings)"; uri = L"ms-settings:privacy-speech"; break;
            case State::Microphone: line = zh ? L"没有麦克风权限（隐私设置）" : L"Microphone access is off (privacy settings)"; uri = L"ms-settings:privacy-microphone"; break;
            case State::Failed: line = zh ? L"语音识别无法启动，请稍后再试" : L"Speech recognition could not start; try again"; break;
        }
        auto text = Text(root, Fit(line, 30), 13, 0, 0, state == State::Listening && !heard.empty() ? 0.97f : 0.8f, DWRITE_FONT_WEIGHT_NORMAL,
                         zh ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
        Centre(text, pad, y, w, 20);
        if (uri) OnClick(pad, y - 4, w, 28, [uri] { OpenUri(uri); });
        y += 28 + pad - 8;
        Commit();
        return Px(y);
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
