#pragma once

#include <windows.h>

namespace ydesk {

inline constexpr wchar_t kNativeVoiceGlassId[] = L"voice.nativeglass";
inline constexpr wchar_t kVoiceSettingsSection[] = L"voice";
inline constexpr wchar_t kVoiceGlassKey[] = L"nativeglass";
inline constexpr wchar_t kVoiceGlassDisabledProperty[] = L"YDesk.NativeVoiceGlass.Disabled";

inline bool NativeVoiceGlassEnabled(HWND receiver) {
    return GetPropW(receiver, kVoiceGlassDisabledProperty) == nullptr;
}

inline bool PublishNativeVoiceGlassSetting(HWND receiver, wchar_t const* settingsPath) {
    bool enabled = GetPrivateProfileIntW(kVoiceSettingsSection, kVoiceGlassKey, 1, settingsPath) != 0;
    if (enabled != NativeVoiceGlassEnabled(receiver)) {
        if (enabled) RemovePropW(receiver, kVoiceGlassDisabledProperty);
        else SetPropW(receiver, kVoiceGlassDisabledProperty, reinterpret_cast<HANDLE>(1));
    }
    return enabled;
}

}  // namespace ydesk
