// "Emoji and more" (Win+. / Win+; / Win+V) in YDesk's glass: the panel Windows opens beside the text caret, with its tabs
// (emoji, kaomoji, symbols, clipboard history) laid out as Windows' own; only the material is YDesk's. A click on an item
// types it into the window that had the keyboard (or pastes the clipboard item); Esc, a click elsewhere, or the same
// shortcut again closes it. The wheel moves along the list. (Windows' GIF tab and the search box are not here.)
#pragma once

#include "status_panels.h"

#include <algorithm>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace ydesk {

class InputPanel final : public StatusPanel {
public:
    enum Tab { kEmoji = 0, kKaomoji, kSymbols, kClipboard };

    InputPanel(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance, SystemControls& controls)
        : StatusPanel(gpu, wallpaper, instance, L"YDeskInputPanel", 372), m_controls(controls) {}

    void OnStatus(StatusPart part) {
        if (Visible() && m_tab == kClipboard && part == StatusPart::Clipboard) Refresh();
    }

    // The shortcut: opens on `tab` beside the caret; the same shortcut again closes; another tab's shortcut changes tab.
    void Open(Tab tab) {
        if (Visible()) {
            if (tab == m_tab) { Close(); return; }
            m_tab = tab; m_top = 0; m_sel = 0;
            if (tab == kClipboard) m_controls.RefreshClips();
            Refresh();
            return;
        }
        m_tab = tab; m_top = 0; m_sel = 0;
        Toggle(Anchor());
    }

protected:
    float MaxHeightDips() const override { return kHeight; }
    void Opened() override { if (m_tab == kClipboard) m_controls.RefreshClips(); }

    void Wheel(D2D1_POINT_2F, int delta) override {
        int lines = delta > 0 ? -2 : 2;
        int before = m_top;
        m_top = std::max(0, std::min(m_top + lines, std::max(0, LineCount() - 1)));
        if (m_top != before) Refresh();
    }

    void Key(WPARAM vk) override {
        if (m_tab != kClipboard) return;
        auto c = m_controls.Snapshot();
        int n = static_cast<int>(c.clipList.size());
        if (n == 0) return;
        m_sel = std::clamp(m_sel, 0, n - 1);
        if (vk == VK_DOWN) m_sel = (m_sel + 1) % n;
        else if (vk == VK_UP) m_sel = (m_sel + n - 1) % n;
        else if (vk == VK_RETURN) { std::wstring id = c.clipList[m_sel].id; Close(); m_controls.PasteClip(id); return; }
        else if (vk == VK_DELETE) { m_controls.DeleteClip(c.clipList[m_sel].id); m_sel = std::max(0, std::min(m_sel, n - 2)); return; }
        else return;
        Refresh();
    }

    float Build(int, wuc::ContainerVisual const& root) override {
        float pad = 16, w = m_widthDips - 2 * pad;
        bool zh = IsZh();
        // header: the title, the close mark
        Text(root, zh ? L"表情符号和更多" : L"Emoji and more", 14, pad, 13, 0.96f, DWRITE_FONT_WEIGHT_NORMAL, zh ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
        Centre(Glyph(root, L"\xE711", 12, 0, 0, 0.8f), pad + w - 30, 8, 34, 32);
        OnClick(pad + w - 34, 8, 38, 32, [this] { Close(); });
        // tabs
        struct TabIcon { wchar_t const* glyph; wchar_t const* text; };
        TabIcon icons[4] = {{L"\xE76E", nullptr}, {nullptr, L";-)"}, {nullptr, L"\x03A9"}, {L"\xE77F", nullptr}};
        float ty = 46, tw = 48;
        for (int i = 0; i < 4; i++) {
            float tx = pad + 2 + i * (tw + 8);
            if (i == m_tab) Plate(root, tx, ty, tw, 38, 11, 0x26FFFFFF);
            if (icons[i].glyph) Centre(Glyph(root, icons[i].glyph, 17, 0, 0, i == m_tab ? 1.0f : 0.78f), tx, ty, tw, 38);
            else Centre(Text(root, icons[i].text, 15, 0, 0, i == m_tab ? 1.0f : 0.78f, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI Symbol"), tx, ty, tw, 38);
            if (i == m_tab) Plate(root, tx + tw / 2 - 12, ty + 34, 24, 3, 1.5f, 0xE0FFFFFF);
            int tab = i;
            OnClick(tx, ty, tw, 40, [this, tab] { SetTab(static_cast<Tab>(tab)); });
        }
        Plate(root, pad, 92, w, 1, 0, 0x1AFFFFFF);
        float y = 102, bottom = kHeight - 12;
        if (m_tab == kClipboard) BuildClipboard(root, pad, y, w, bottom);
        else BuildGrid(root, pad, y, w, bottom);
        Commit();
        return Px(kHeight);
    }

private:
    static constexpr float kHeight = 440;

    static bool IsZh() {
        wchar_t language[32]{};
        GetPrivateProfileStringW(L"ui", L"language", L"en-US", language, 32, SettingsPath().c_str());
        return _wcsicmp(language, L"zh-CN") == 0;
    }

    void SetTab(Tab tab) {
        if (tab == m_tab) return;
        m_tab = tab; m_top = 0; m_sel = 0;
        if (tab == kClipboard) m_controls.RefreshClips();
        Refresh();
    }

    // ---- what the grids hold ----
    struct Line { std::wstring header; std::vector<std::wstring> cells; };

    static void Range(std::vector<std::wstring>& out, char32_t from, char32_t to) {
        for (char32_t c = from; c <= to; c++) {
            std::wstring s;
            if (c >= 0x10000) { char32_t v = c - 0x10000; s += static_cast<wchar_t>(0xD800 + (v >> 10)); s += static_cast<wchar_t>(0xDC00 + (v & 0x3FF)); }
            else s += static_cast<wchar_t>(c);
            out.push_back(std::move(s));
        }
    }
    static void Section(std::vector<Line>& lines, std::wstring const& title, std::vector<std::wstring> const& items, size_t columns) {
        Line head; head.header = title; lines.push_back(std::move(head));
        for (size_t i = 0; i < items.size(); i += columns) {
            Line row; row.cells.assign(items.begin() + static_cast<std::ptrdiff_t>(i), items.begin() + static_cast<std::ptrdiff_t>(std::min(items.size(), i + columns)));
            lines.push_back(std::move(row));
        }
    }

    std::vector<Line> const& Lines() {
        if (!m_lines.empty() && m_linesTab == m_tab) return m_lines;
        m_lines.clear(); m_linesTab = m_tab;
        bool zh = IsZh();
        if (m_tab == kEmoji) {
            std::vector<std::wstring> smileys, hands, animals, food, activities, travel, objects, symbols;
            Range(smileys, 0x1F600, 0x1F64F); Range(smileys, 0x1F910, 0x1F92F); Range(smileys, 0x1F970, 0x1F976);
            Range(hands, 0x1F44B, 0x1F450); Range(hands, 0x1F4AA, 0x1F4AA); Range(hands, 0x1F91A, 0x1F91F); Range(hands, 0x1F440, 0x1F440);
            Range(animals, 0x1F400, 0x1F43E); Range(animals, 0x1F980, 0x1F9A2); Range(animals, 0x1F331, 0x1F335);
            Range(food, 0x1F345, 0x1F37C); Range(food, 0x1F32D, 0x1F32F);
            Range(activities, 0x1F383, 0x1F393); Range(activities, 0x1F3A0, 0x1F3CA); Range(activities, 0x1F3CF, 0x1F3D3);
            Range(travel, 0x1F680, 0x1F6C5); Range(travel, 0x1F3E0, 0x1F3F0);
            Range(objects, 0x1F4A1, 0x1F4FC); Range(objects, 0x1F4FF, 0x1F4FF);
            Range(symbols, 0x1F500, 0x1F53D); Range(symbols, 0x2728, 0x2728); Range(symbols, 0x2764, 0x2764); Range(symbols, 0x2B50, 0x2B50); Range(symbols, 0x26A1, 0x26A1); Range(symbols, 0x2705, 0x2705); Range(symbols, 0x274C, 0x274C);
            Section(m_lines, zh ? L"表情" : L"Smileys", smileys, 8);
            Section(m_lines, zh ? L"手势" : L"Hands", hands, 8);
            Section(m_lines, zh ? L"动物与自然" : L"Animals and nature", animals, 8);
            Section(m_lines, zh ? L"食物" : L"Food", food, 8);
            Section(m_lines, zh ? L"活动" : L"Activities", activities, 8);
            Section(m_lines, zh ? L"旅行" : L"Travel", travel, 8);
            Section(m_lines, zh ? L"物品" : L"Objects", objects, 8);
            Section(m_lines, zh ? L"符号" : L"Symbols", symbols, 8);
        } else if (m_tab == kKaomoji) {
            std::vector<std::wstring> items = {
                L"(≧▽≦)", L"(＾▽＾)", L"(•‿•)", L"(づ｡◕‿‿◕｡)づ", L"ʕ•ᴥ•ʔ", L"(ง •̀_•́)ง", L"(¬‿¬)", L"ಠ_ಠ", L"¯\\_(ツ)_/¯",
                L"(╯°□°)╯︵ ┻━┻", L"┬─┬ ノ( ゜-゜ノ)", L"(T_T)", L"(╥﹏╥)", L"(；一_一)", L"(´･ω･`)", L"(°ロ°)", L"(*^▽^*)", L"(^_^)v",
                L"( ˘▽˘)っ♨", L"(ノ°ο°)ノ", L"(＠_＠)", L"(￣▽￣)", L"(｡•́︿•̀｡)", L"(≖‿≖)"};
            Section(m_lines, zh ? L"颜文字" : L"Kaomoji", items, 2);
        } else {
            std::vector<std::wstring> items;
            for (wchar_t const* s : {L"©", L"®", L"™", L"°", L"±", L"×", L"÷", L"≈", L"≠", L"≤", L"≥", L"∞", L"√", L"∑", L"∏", L"∆", L"π", L"µ",
                                     L"←", L"↑", L"→", L"↓", L"↔", L"↕", L"★", L"☆", L"♠", L"♣", L"♥", L"♦", L"♪", L"♫", L"€", L"£", L"¥", L"¢",
                                     L"§", L"¶", L"†", L"‡", L"•", L"…", L"“", L"”", L"‘", L"’", L"«", L"»", L"‹", L"›", L"¿", L"¡", L"№", L"℃",
                                     L"℉", L"α", L"β", L"γ", L"δ", L"ε", L"λ", L"σ", L"φ", L"ω", L"Ω", L"Σ", L"Δ", L"∂", L"∫", L"∈", L"∅", L"∩",
                                     L"∪", L"⊂", L"⊃", L"⊕", L"⊗", L"✓", L"✗", L"✔", L"✘", L"☀", L"☁", L"☂", L"☎", L"☑", L"☒", L"♀", L"♂", L"⚠"})
                items.push_back(s);
            Section(m_lines, zh ? L"符号" : L"Symbols", items, 8);
        }
        return m_lines;
    }
    int LineCount() { return m_tab == kClipboard ? static_cast<int>(m_controls.Snapshot().clipList.size()) : static_cast<int>(Lines().size()); }

    // ---- a colour emoji (Segoe UI Emoji) from a cached picture of it ----
    void Emoji(wuc::ContainerVisual const& root, std::wstring const& text, float size, float cx, float cy, float w, float h) {
        auto it = m_pictures.find(text);
        if (it == m_pictures.end()) it = m_pictures.emplace(text, m_gpu.MakeEmoji(text, Px(size))).first;
        auto const& t = it->second;
        if (!t.surface) return;
        auto v = m_gpu.Compositor().CreateSpriteVisual();
        v.Brush(m_gpu.Compositor().CreateSurfaceBrush(t.surface));
        v.Size({t.width, t.height});
        v.Offset({std::round(Px(cx) + (Px(w) - t.width) / 2), std::round(Px(cy) + (Px(h) - t.height) / 2), 0});
        root.Children().InsertAtTop(v);
    }

    void BuildGrid(wuc::ContainerVisual const& root, float pad, float y, float w, float bottom) {
        auto const& lines = Lines();
        int top = std::min(m_top, std::max(0, static_cast<int>(lines.size()) - 1));
        // a line is a heading (28) or a row of items (emoji 44, a symbol 44, a kaomoji 42)
        float cell = m_tab == kKaomoji ? 0 : w / 8;
        for (int i = top; i < static_cast<int>(lines.size()); i++) {
            auto const& line = lines[i];
            float h = !line.header.empty() ? 30.0f : (m_tab == kKaomoji ? 42.0f : 44.0f);
            if (y + h > bottom) break;
            if (!line.header.empty()) {
                Text(root, line.header, 12.5f, pad + 2, y + 4, 0.7f, DWRITE_FONT_WEIGHT_NORMAL, IsZh() ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
            } else if (m_tab == kKaomoji) {
                float cw = (w - 8) / 2;
                for (size_t c = 0; c < line.cells.size(); c++) {
                    float cx = pad + c * (cw + 8);
                    Plate(root, cx, y, cw, 38, 12, 0x1EFFFFFF);
                    Centre(Text(root, Fit(line.cells[c], 14), 14, 0, 0, 0.95f, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI Symbol"), cx, y, cw, 38);
                    std::wstring s = line.cells[c];
                    OnClick(cx, y, cw, 38, [this, s] { Insert(s); });
                }
            } else {
                for (size_t c = 0; c < line.cells.size(); c++) {
                    float cx = pad + c * cell;
                    std::wstring s = line.cells[c];
                    if (m_tab == kEmoji) Emoji(root, s, 24, cx, y, cell, 44);
                    else Centre(Text(root, s, 19, 0, 0, 0.95f, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI Symbol"), cx, y, cell, 44);
                    OnClick(cx, y, cell, 44, [this, s] { Insert(s); });
                }
            }
            y += h;
        }
        // where the list goes on: a thin bar on the right
        int total = static_cast<int>(lines.size());
        if (total > 1) {
            float track = bottom - 102, thumb = std::max(24.0f, track * 0.25f);
            float at = 102 + (track - thumb) * static_cast<float>(top) / static_cast<float>(std::max(1, total - 1));
            Plate(root, pad + w + 4, at, 3, thumb, 1.5f, 0x55FFFFFF);
        }
    }

    void BuildClipboard(wuc::ContainerVisual const& root, float pad, float y, float w, float bottom) {
        auto c = m_controls.Snapshot();
        bool zh = IsZh();
        if (c.clips < 0) {
            Text(root, Ps().clipboardOff, 12.5f, pad + 2, y + 6, 0.7f);
            OnClick(pad, y, w, 28, [] { OpenUri(L"ms-settings:clipboard"); });
            return;
        }
        if (c.clipList.empty()) { Text(root, Ps().clipboardEmpty, 12.5f, pad + 2, y + 6, 0.6f); return; }
        if (c.clips > 0) {
            auto clear = Text(root, Ps().clearAll, 12, 0, y + 2, 0.78f, DWRITE_FONT_WEIGHT_NORMAL, zh ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
            clear.Offset({std::round(Px(pad + w) - clear.Size().x), std::round(Px(y + 2)), 0});
            OnClick(pad + w - 80, y - 4, 80, 26, [this] { m_controls.ClearClips(); });
        }
        y += 28;
        int index = 0;
        for (auto const& clip : c.clipList) {
            if (index++ < m_top) continue;
            float rh = 46;
            if (y + rh > bottom) break;
            Plate(root, pad, y, w, rh, 14, (index - 1) == m_sel ? 0x3CFFFFFF : 0x1CFFFFFF);
            if (clip.image) {
                Glyph(root, L"\xEB9F", 15, pad + 14, y + 15, 0.85f);
                Text(root, Ps().image, 13, pad + 40, y + 13, 0.9f);
            } else {
                Text(root, Fit(clip.text, 42), 13, pad + 14, y + 13, 0.94f, DWRITE_FONT_WEIGHT_NORMAL, HasCjk(clip.text) ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text");
            }
            Glyph(root, L"\xE711", 10, pad + w - 22, y + 18, 0.6f);
            std::wstring id = clip.id;
            OnClick(pad, y, w - 36, rh, [this, id] { Close(); m_controls.PasteClip(id); });
            OnClick(pad + w - 36, y, 36, rh, [this, id] { m_controls.DeleteClip(id); });
            y += rh + 6;
        }
    }

    static bool HasCjk(std::wstring const& text) {
        for (wchar_t c : text) if (c >= 0x2E80) return true;
        return false;
    }

    // The item as key events into the window that had the keyboard (the panel gives it back first).
    void Insert(std::wstring text) {
        Close();
        std::thread([text = std::move(text)] {
            Sleep(140);
            std::vector<INPUT> keys;
            for (wchar_t c : text) {
                INPUT down{}; down.type = INPUT_KEYBOARD; down.ki.wScan = c; down.ki.dwFlags = KEYEVENTF_UNICODE;
                INPUT up = down; up.ki.dwFlags |= KEYEVENTF_KEYUP;
                keys.push_back(down); keys.push_back(up);
            }
            if (!keys.empty()) SendInput(static_cast<UINT>(keys.size()), keys.data(), sizeof(INPUT));
        }).detach();
    }

    // Beside the text caret, as Windows puts it (below it, or above when there is no room); with no caret to read, in the
    // lower middle of the window that has the keyboard. The panel is placed by its top-right corner.
    POINT Anchor() {
        HWND front = GetForegroundWindow();
        POINT at{}; bool found = false;
        GUITHREADINFO info{sizeof(info)};
        if (front && GetGUIThreadInfo(GetWindowThreadProcessId(front, nullptr), &info) && info.hwndCaret && !IsRectEmpty(&info.rcCaret)) {
            at = {info.rcCaret.left, info.rcCaret.bottom};
            found = ClientToScreen(info.hwndCaret, &at) != FALSE;
        }
        MONITORINFO mi{sizeof(mi)};
        POINT probe = found ? at : POINT{0, 0};
        HMONITOR monitor = found ? MonitorFromPoint(probe, MONITOR_DEFAULTTONEAREST) : (front ? MonitorFromWindow(front, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint(probe, MONITOR_DEFAULTTOPRIMARY));
        GetMonitorInfoW(monitor, &mi);
        LONG w = static_cast<LONG>(W()), h = static_cast<LONG>(Px(kHeight));
        LONG left, top;
        if (found) {
            left = at.x - static_cast<LONG>(Px(12));
            top = at.y + static_cast<LONG>(Px(8));
            if (top + h > mi.rcWork.bottom - static_cast<LONG>(Px(8))) top = at.y - static_cast<LONG>(Px(34)) - h;
        } else {
            RECT r{}; if (front) GetWindowRect(front, &r); else r = mi.rcWork;
            left = (r.left + r.right) / 2 - w / 2;
            top = mi.rcWork.bottom - h - static_cast<LONG>(Px(72));
        }
        left = std::max(mi.rcWork.left + static_cast<LONG>(Px(8)), std::min(left, mi.rcWork.right - w - static_cast<LONG>(Px(8))));
        top = std::max(mi.rcWork.top + static_cast<LONG>(Px(8)), top);
        return {left + w, top};
    }

    SystemControls& m_controls;
    Tab m_tab = kEmoji;
    int m_top = 0, m_sel = 0;
    std::vector<Line> m_lines;
    Tab m_linesTab = kEmoji;
    std::map<std::wstring, Gpu::TextSurface> m_pictures;
};

}  // namespace ydesk
