// Win+Space in YDesk's own glass, laid out as Windows' own input switcher: a list of the input methods, each with its
// short mark (ENG, 拼, あ), the language's name and the keyboard or IME under it, the one in hand lifted on a lighter plate.
// Only the material is YDesk's (the glass field, as the other panels). It does not take the keyboard: Space (held Windows
// key) moves along, Shift+Space back, letting go of Windows chooses, Esc leaves it. Choosing asks the window that had the
// keyboard to switch, as the native switcher does.
#pragma once

#include "status_panels.h"

#include <windows.h>
#include <msctf.h>
#include <algorithm>

#include <string>
#include <vector>

namespace ydesk {

class InputSwitcher final : public StatusPanel {
public:
    InputSwitcher(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance)
        : StatusPanel(gpu, wallpaper, instance, L"YDeskInputSwitcher", 316) {
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
        MakeClear();  // transparent glass, only the lettering frosted
    }

    // Win+Space: opens (its top-right corner at `anchor`) with the next input method in hand; again: moves along.
    void Step(POINT anchor, bool back) {
        int n = static_cast<int>(m_items.size());
        if (Visible() && n > 0) {
            m_sel = (m_sel + (back ? n - 1 : 1)) % n;
            Refresh();
            return;
        }
        m_front = GetForegroundWindow();
        m_items = Load();
        n = static_cast<int>(m_items.size());
        HKL current = GetKeyboardLayout(m_front ? GetWindowThreadProcessId(m_front, nullptr) : 0);
        int now = 0;
        for (int i = 0; i < n; i++)
            if (LOWORD(reinterpret_cast<UINT_PTR>(m_items[i].hkl)) == LOWORD(reinterpret_cast<UINT_PTR>(current))) now = i;
        m_sel = n > 0 ? (now + (back ? n - 1 : 1)) % n : 0;
        StatusPanel::Toggle(anchor);
    }
    // Windows was let go: the one in hand is chosen.
    void Choose() {
        if (!Visible()) return;
        if (m_front && m_sel >= 0 && m_sel < static_cast<int>(m_items.size()))
            PostMessageW(m_front, WM_INPUTLANGCHANGEREQUEST, 0, reinterpret_cast<LPARAM>(m_items[m_sel].hkl));
        Close();
    }
    void Cancel() { Close(); }

protected:
    bool TakesFocus() const override { return false; }
    bool CloseOnOutsideClick() const override { return true; }
    float MaxHeightDips() const override { return 16 + 64.0f * static_cast<float>(std::max<size_t>(m_items.size(), 1)) + 16; }

    float Build(int, wuc::ContainerVisual const& root) override {
        float pad = 8, w = m_widthDips - 2 * pad, rowH = 58, y = pad + 4;
        for (int i = 0; i < static_cast<int>(m_items.size()); i++) {
            auto const& item = m_items[i];
            if (i == m_sel) Plate(root, pad, y, w, rowH, 12, 0x40FFFFFF);
            bool cjkBadge = HasCjk(item.badge);
            auto badge = Text(root, item.badge, cjkBadge ? 17.0f : 12.5f, 0, 0, 0.95f, DWRITE_FONT_WEIGHT_NORMAL, cjkBadge ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
            Centre(badge, pad + 2, y, 46, rowH);
            Text(root, Fit(item.name, 40), 14.5f, pad + 56, y + 8, 0.98f, DWRITE_FONT_WEIGHT_NORMAL, HasCjk(item.name) ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
            Text(root, Fit(item.detail, 44), 12.5f, pad + 56, y + 31, 0.74f, DWRITE_FONT_WEIGHT_NORMAL, HasCjk(item.detail) ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
            OnClick(pad, y, w, rowH, [this, i] { m_sel = i; Choose(); });
            y += rowH + 6;
        }
        y += pad - 2;
        Commit();
        return Px(y);
    }

private:
    struct Item { HKL hkl = nullptr; std::wstring badge, name, detail; };

    static bool HasCjk(std::wstring const& text) {
        for (wchar_t c : text) if (c >= 0x2E80) return true;
        return false;
    }

    // The keyboard layout's own name ("US"), from the registry list of layouts.
    static std::wstring LayoutText(HKL hkl) {
        unsigned lang = LOWORD(reinterpret_cast<UINT_PTR>(hkl)), device = HIWORD(reinterpret_cast<UINT_PTR>(hkl));
        wchar_t klid[16]{};
        swprintf(klid, 16, L"%08X", (device == 0 || device == lang) ? lang : (device << 16) | lang);
        std::wstring key = std::wstring(L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\") + klid;
        wchar_t text[128]{}; DWORD size = sizeof(text);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"Layout Text", RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS) return text;
        return {};
    }

    // The language's default keyboard text service by name (Microsoft Pinyin, Microsoft IME), as Windows' list shows it.
    static std::wstring ServiceName(LANGID lang) {
        std::wstring name;
        ITfInputProcessorProfiles* profiles = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles, reinterpret_cast<void**>(&profiles))) && profiles) {
            CLSID clsid{}; GUID profile{};
            if (profiles->GetDefaultLanguageProfile(lang, GUID_TFCAT_TIP_KEYBOARD, &clsid, &profile) == S_OK && !IsEqualGUID(clsid, GUID_NULL)) {
                BSTR text = nullptr;
                if (SUCCEEDED(profiles->GetLanguageProfileDescription(clsid, lang, profile, &text)) && text) { name = text; SysFreeString(text); }
            }
            profiles->Release();
        }
        return name;
    }

    // The order of the language list (Settings > Time & language > Language), as Windows' switcher lists and cycles it.
    static int PreloadIndex(LANGID lang) {
        wchar_t names[1024]{}; DWORD size = sizeof(names);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\International\\User Profile", L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, names, &size) != ERROR_SUCCESS) return 1000;
        int index = 0;
        for (wchar_t const* p = names; *p; p += wcslen(p) + 1, ++index) {
            LCID lcid = LocaleNameToLCID(p, 0);
            if (lcid && PRIMARYLANGID(LANGIDFROMLCID(lcid)) == PRIMARYLANGID(lang)) return index;
        }
        return 1000;
    }

    static std::vector<Item> Load() {
        std::vector<Item> out;
        int n = GetKeyboardLayoutList(0, nullptr);
        std::vector<HKL> layouts(std::max(n, 0));
        if (n > 0) GetKeyboardLayoutList(n, layouts.data());
        for (HKL hkl : layouts) {
            Item item; item.hkl = hkl;
            LANGID lang = LOWORD(reinterpret_cast<UINT_PTR>(hkl));
            wchar_t locale[LOCALE_NAME_MAX_LENGTH]{}, name[128]{}, iso[16]{};
            if (LCIDToLocaleName(MAKELCID(lang, SORT_DEFAULT), locale, LOCALE_NAME_MAX_LENGTH, 0)) {
                if (GetLocaleInfoEx(locale, LOCALE_SLOCALIZEDDISPLAYNAME, name, 128)) item.name = name;
                GetLocaleInfoEx(locale, LOCALE_SISO639LANGNAME2, iso, 16);
            }
            item.detail = ServiceName(lang);
            if (item.detail.empty()) item.detail = LayoutText(hkl);
            switch (PRIMARYLANGID(lang)) {
                case LANG_ENGLISH: item.badge = L"ENG"; break;
                case LANG_CHINESE:
                    if (item.detail.find(L"Pinyin") != std::wstring::npos || item.detail.find(L"拼音") != std::wstring::npos) item.badge = L"拼";
                    else item.badge = SUBLANGID(lang) == SUBLANG_CHINESE_TRADITIONAL ? L"繁" : L"中";
                    break;
                case LANG_JAPANESE: item.badge = L"あ"; break;
                case LANG_KOREAN: item.badge = L"한"; break;
                default:
                    item.badge = iso;
                    for (auto& c : item.badge) c = static_cast<wchar_t>(towupper(c));
            }
            if (item.name.empty()) item.name = L"?";
            out.push_back(std::move(item));
        }
        std::stable_sort(out.begin(), out.end(), [](Item const& a, Item const& b) { return PreloadIndex(LOWORD(reinterpret_cast<UINT_PTR>(a.hkl))) < PreloadIndex(LOWORD(reinterpret_cast<UINT_PTR>(b.hkl))); });
        return out;
    }

    std::vector<Item> m_items;
    int m_sel = 0;
    HWND m_front = nullptr;
};

}  // namespace ydesk
