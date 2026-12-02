// YDesk Toolkit in YDesk's own glass: the same control card as the plain Toolkit window (toolkit.h), but drawn as a panel of
// the running YDesk, with the glass field, the elastic opening and the jelly of the other panels. `ydesk.exe --toolkit`
// (Ctrl+Win+Y, the menu, Settings) asks the running YDesk to open it; only when YDesk does not answer does the plain window
// open instead, which needs nothing from YDesk.
#pragma once

#include "status_panels.h"
#include "toolkit.h"
#include "soft_art.h"

namespace ydesk {

class ToolkitGlass final : public StatusPanel {
public:
    ToolkitGlass(Gpu const& gpu, WallpaperSource& wallpaper, HINSTANCE instance)
        : StatusPanel(gpu, wallpaper, instance, L"YDeskToolkitGlass", 340, true), m_material(YDeskMaterial()) {
        MakeClear();
    }

    // In the middle of the screen that holds the mouse (its top-right corner is what the panel is placed by).
    void OpenCentred() {
        if (Visible()) { TakeFocus(); return; }
        auto material = YDeskMaterial();
        if (material != m_material || PanelEngine() != ConfiguredGlassEngine()) {
            RebuildConfiguredGlass();
            m_material = std::move(material);
        }
        POINT cursor{}; GetCursorPos(&cursor);
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &info);
        LONG cx = (info.rcWork.left + info.rcWork.right) / 2, cy = (info.rcWork.top + info.rcWork.bottom) / 2;
        POINT anchor{cx + static_cast<LONG>(W() / 2), cy - static_cast<LONG>(Px(215))};
        Show(anchor, 0);
        Log(L"Toolkit: panel material=%ls engine=%ls", m_material.c_str(), EngineName(PanelEngine()));
    }

protected:
    float MaxHeightDips() const override { return 490; }

    void Key(WPARAM vk) override {
        if (Page() == 2) { if (vk == 'Y' || vk == VK_RETURN) Act(kSafe); if (vk == 'N') GoTo(0); return; }
        if (Page() == 1) { if (vk == VK_BACK || vk == 'B') GoTo(0); return; }
        for (auto const& row : Rows())
            if (static_cast<WPARAM>(row.key) == vk) { Act(row.id); return; }
    }

    float Build(int page, wuc::ContainerVisual const& root) override {
        float pad = 16, w = m_widthDips - 2 * pad;
        float y = pad;
        if (page == 1) return Modules(root, pad, w);
        if (page == 2) return Confirm(root, pad, w);
        // header
        Art(root, L"toolkit", pad - 2, y - 2, 38);
        Text(root, L"YDesk Toolkit", 17, pad + 46, y - 3, 0.98f, DWRITE_FONT_WEIGHT_SEMI_BOLD, L"Segoe UI Variable Display");
        Text(root, ToolText(L"Control and recovery", L"控制与恢复"), 11.5f, pad + 46, y + 21, 0.62f, DWRITE_FONT_WEIGHT_NORMAL, Family(ToolText(L"x", L"中")));
        Centre(Glyph(root, L"\xE711", 14, 0, 0, 0.75f), pad + w - 34, y, 34, 34);
        OnClick(pad + w - 34, y, 34, 34, [this] { Close(); });
        y += 34 + 14;
        Plate(root, pad, y - 6, w, 1, 0, 0x1AFFFFFF);
        // status
        bool safe = SafeModeActive();
        Plate(root, pad, y + 4, w, 30, 15, safe ? 0x38FF9F0A : 0x3330D158);
        Plate(root, pad + 12, y + 14, 10, 10, 5, safe ? 0xFFFF9F0A : 0xFF30D158);
        std::wstring status = safe ? ToolText(L"Safe mode: modules and add-ons are off", L"安全模式：模块和附加功能已关闭") : ToolText(L"YDesk is running normally", L"YDesk 正常运行");
        Text(root, status, 13, pad + 32, y + 9, 0.95f, DWRITE_FONT_WEIGHT_NORMAL, Family(status));
        y += 30 + 16;
        // actions
        for (auto const& row : Rows()) {
            Plate(root, pad, y, w, 56, 20, row.danger ? 0x1EFF9A90 : 0x18FFFFFF);
            Art(root, row.art, pad + 10, y + 10, 36);
            std::wstring label = ToolText(row.en, row.zh);
            Text(root, label, 14.5f, pad + 60, y + 17, row.danger ? 0.95f : 0.97f, DWRITE_FONT_WEIGHT_NORMAL, Family(label),
                 row.danger ? D2D1::ColorF(1.0f, 0.88f, 0.86f, 1) : D2D1::ColorF(1, 1, 1, 1));
            Plate(root, pad + w - 44, y + 17, 28, 22, 11, 0x24000000);
            wchar_t k[2] = {row.key, 0};
            Centre(Text(root, k, 11.5f, 0, 0, 0.8f, DWRITE_FONT_WEIGHT_SEMI_BOLD), pad + w - 44, y + 17, 28, 22);
            int id = row.id;
            OnClick(pad, y, w, 56, [this, id] { Act(id); });
            y += 56 + 8;
        }
        y += pad - 8;
        Commit();
        return Px(y);
    }

private:
    std::wstring m_material;
    enum { kOpen = 1, kModules, kExit, kSafe, kClose };
    struct Row { int id; wchar_t const* art; wchar_t const* en; wchar_t const* zh; wchar_t key; bool danger; };

    void Art(wuc::ContainerVisual const& root, wchar_t const* name, float x, float y, float size) {
        auto surface = SoftArtSurface(m_gpu, name, static_cast<int>(std::ceil(Px(size))));
        if (!surface) return;
        auto const& c = m_gpu.Compositor();
        auto v = c.CreateSpriteVisual();
        v.Brush(c.CreateSurfaceBrush(surface));
        v.Size({std::ceil(Px(size)), std::ceil(Px(size))});
        v.Offset({std::round(Px(x)), std::round(Px(y)), 0});
        root.Children().InsertAtTop(v);
    }

    static std::vector<Row> const& Rows() {
        static std::vector<Row> rows;
        if (rows.empty()) {
            bool safe = SafeModeActive();
            rows = {{kOpen, L"settings", L"Open YDesk settings", L"打开 YDesk 设置", L'O', false},
                    {kModules, L"modules", L"Loaded modules", L"已加载的模块", L'M', false},
                    {kSafe, L"safe", safe ? L"Leave safe mode" : L"Safe mode", safe ? L"退出安全模式" : L"安全模式", L'S', false},
                    {kExit, L"power", L"Exit YDesk", L"退出 YDesk", L'E', true},
                    {kClose, L"close", L"Close Toolkit", L"关闭 Toolkit", L'C', false}};
        }
        return rows;
    }

    static wchar_t const* Family(std::wstring const& text) {
        for (wchar_t c : text) if (c >= 0x2E80) return L"Microsoft YaHei UI";
        return L"Segoe UI Variable Text";
    }
    static wchar_t const* Family(wchar_t const* text) { return Family(std::wstring(text)); }

    void Act(int id) {
        using namespace toolkit_detail;
        switch (id) {
        case kOpen:
            if (HWND dock = FindWindowW(Dock::kClassName, nullptr)) PostMessageW(dock, Dock::kSettingsMessage, 0, 0);
            Close();
            break;
        case kModules: GoTo(1); break;
        case kSafe: if (Page() == 2) { Close(); RestartSafe(); } else GoTo(2); break;
        case kExit:
            Close();
            if (HWND dock = FindWindowW(Dock::kClassName, nullptr)) PostMessageW(dock, WM_CLOSE, 0, 0);
            break;
        default: Close();
        }
    }

    static void RestartSafe() {
        using namespace toolkit_detail;
        bool safe = SafeModeActive();
        DWORD pid = RunningDockPid();
        StartYDeskArgs(safe ? L"" : L"--safe-mode", pid);
        if (HWND dock = FindWindowW(Dock::kClassName, nullptr)) PostMessageW(dock, WM_CLOSE, 0, 0);
    }

    float Back(wuc::ContainerVisual const& root, float pad, float y) {
        Glyph(root, L"\xE76B", 13, pad + 2, y + 6, 0.9f);
        OnClick(pad - 4, y - 2, 120, 32, [this] { GoTo(0); });
        return y;
    }

    float Modules(wuc::ContainerVisual const& root, float pad, float w) {
        float y = pad;
        Back(root, pad, y);
        Text(root, ToolText(L"Loaded modules", L"已加载的模块"), 15, pad + 24, y + 2, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD, Family(ToolText(L"x", L"中")));
        y += 40;
        std::wstring text = toolkit_detail::ModulesText();
        int shown = 0;
        for (size_t at = 0; at < text.size() && shown < 12;) {
            size_t end = text.find(L'\n', at);
            if (end == std::wstring::npos) end = text.size();
            std::wstring line = text.substr(at, end - at);
            at = end + 1;
            if (line.empty()) continue;
            Plate(root, pad, y, w, 30, 11, 0x1AFFFFFF);
            Text(root, Fit(line, 40), 12.5f, pad + 12, y + 6, 0.92f, DWRITE_FONT_WEIGHT_NORMAL, Family(line));
            y += 30 + 5;
            shown++;
        }
        y += pad - 5;
        Commit();
        return Px(y);
    }

    float Confirm(wuc::ContainerVisual const& root, float pad, float w) {
        bool safe = SafeModeActive();
        float y = pad;
        Back(root, pad, y);
        Text(root, safe ? ToolText(L"Restart YDesk in normal mode?", L"以正常模式重新启动 YDesk？") : ToolText(L"Restart YDesk in safe mode?", L"以安全模式重新启动 YDesk？"),
             15, pad + 24, y + 2, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD, Family(ToolText(L"x", L"中")));
        y += 44;
        if (!safe) {
            Text(root, ToolText(L"PowerToys modules and add-ons stay off", L"PowerToys 模块和附加功能会保持关闭，"), 12.5f, pad + 2, y, 0.78f, DWRITE_FONT_WEIGHT_NORMAL, Family(ToolText(L"x", L"中")));
            Text(root, ToolText(L"until you restart normally. Settings are not changed.", L"直到你以正常模式重启。设置不会被改变。"), 12.5f, pad + 2, y + 20, 0.78f, DWRITE_FONT_WEIGHT_NORMAL, Family(ToolText(L"x", L"中")));
            y += 54;
        }
        float bw = (w - 10) / 2;
        Plate(root, pad, y, bw, 44, 22, 0xB07C9DF5);
        Centre(Text(root, ToolText(L"Restart", L"重新启动"), 14, 0, 0, 0.97f, DWRITE_FONT_WEIGHT_SEMI_BOLD, Family(ToolText(L"x", L"中"))), pad, y, bw, 44);
        OnClick(pad, y, bw, 44, [this] { Act(kSafe); });
        Plate(root, pad + bw + 10, y, bw, 44, 22, 0x1EFFFFFF);
        Centre(Text(root, ToolText(L"Cancel", L"取消"), 14, 0, 0, 0.9f, DWRITE_FONT_WEIGHT_NORMAL, Family(ToolText(L"x", L"中"))), pad + bw + 10, y, bw, 44);
        OnClick(pad + bw + 10, y, bw, 44, [this] { GoTo(0); });
        y += 44 + pad;
        Commit();
        return Px(y);
    }
};

}  // namespace ydesk
