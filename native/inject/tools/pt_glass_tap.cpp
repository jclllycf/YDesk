// WinUI 3 XAML Diagnostics adapter (ydesk-pt-tap.dll) for YDesk-hosted PowerToys utilities and Command Palette.
// Loaded on demand via Microsoft.Internal.FrameworkUdk.dll!InitializeXamlDiagnosticsEx (no binary patching,
// preserves Microsoft signatures on Command Palette MSIX and all PowerToys executables).
//
// Responsibilities:
//  1. Switches each WinUI 3 XamlRoot & open Popups to Dark ElementTheme so text and glyphs render crisp white
//     over YDesk's Start-menu liquid glass, matching StartPanel.
//  2. Replaces opaque Mica / Acrylic window & card backdrops with WinUIEx.TransparentTintBackdrop (or DWM
//     transparent frame fallback for C++/WinUI3 PowerRename), suppresses square DWM borders/shadows, and clips
//     the root WindowChrome border to YDesk's rounded panel radius.
//  3. Restyles inner cards, buttons, combo boxes, focus visuals, and popups to translucent YDesk glass platters
//     and pill corners (eliminating thick black focus boxes and opaque light-theme fills).
//  4. Publishes exact per-window / per-floating-card geometry (ColorEditorWindow, ColorPickerOverlay, ZoomCard,
//     Win+Shift+T PowerOCR Toolbar pill, Command Palette CardBorder & SettingsWindow, ShortcutGuide panes,
//     Screen Ruler pill, Peek, Advanced Paste, PowerAccent, EnvVars, RegistryPreview, FileLocksmith,
//     ImageResizer, PowerRename) to PtGlassHost in ydesk.exe, which renders StartPanel's LiquidGlass beneath.
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <inspectable.h>
#include <ocidl.h>
#include <xamlom.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../ydesk/src/pt_glass_protocol.h"

namespace {

constexpr CLSID CLSID_YDeskPtTap = {0x6c2f41b8, 0x92a4, 0x4d7e, {0xa3, 0x19, 0x59, 0x44, 0x65, 0x73, 0x6b, 0x77}};
constexpr GUID kIidVts  = {0xa593b11a, 0xd17f, 0x48bb, {0x8f, 0x66, 0x83, 0x91, 0x07, 0x31, 0xc8, 0xa5}};
constexpr GUID kIidVts3 = {0x0e79c6e0, 0x85a0, 0x4be8, {0xb4, 0x1a, 0x65, 0x5c, 0xf1, 0xfd, 0x19, 0xbd}};
constexpr GUID kIidDiag = {0x18c9e2b6, 0x3f43, 0x4116, {0x9f, 0x2b, 0xff, 0x93, 0x5d, 0x77, 0x70, 0xd2}};
constexpr GUID kIidCb   = {0xaa7a8931, 0x80e4, 0x4fec, {0x8f, 0x3b, 0x55, 0x3f, 0x87, 0xb4, 0x96, 0x6e}};
constexpr GUID kIidCb2  = {0xbad9eb88, 0xae77, 0x4397, {0xb9, 0x48, 0x5f, 0xa2, 0xdb, 0x0a, 0x19, 0xea}};
constexpr GUID kIidCb3  = {0x765df10a, 0x08c8, 0x46b0, {0x82, 0xc9, 0x29, 0x7c, 0xfc, 0x4c, 0xea, 0xd7}};

// Compiler-verified WinUI 3 COM interfaces (extracted from Microsoft.WinUI.dll & InteractiveExperiences).
constexpr GUID kIidDesktopWindowXamlSource = {0x553af92c, 0x1381, 0x51d6, {0xbe, 0xe0, 0xf3, 0x4b, 0xeb, 0x04, 0x2e, 0xa8}};
constexpr GUID kIidXamlRoot2               = {0xbdee0f42, 0x71cb, 0x50c5, {0x82, 0x9b, 0x46, 0x14, 0xd9, 0x8c, 0x57, 0x94}};
constexpr GUID kIidContentIslandEnv        = {0xc334236d, 0xda88, 0x566d, {0x81, 0x1d, 0x74, 0xae, 0xf2, 0xeb, 0xa9, 0x78}};

MIDL_INTERFACE("765DF10A-08C8-46B0-82C9-297CFC4CEAD7")
IVisualTreeServiceCallback3WinUI : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE OnXamlRootChange(InstanceHandle root, VisualMutationType mutationType) = 0;
};

MIDL_INTERFACE("553af92c-1381-51d6-bee0-f34beb042ea8")
IDesktopWindowXamlSourceWinUI : public IInspectable {
public:
    virtual HRESULT STDMETHODCALLTYPE NavigateFocus(IInspectable*, IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Initialize(uint64_t) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Content(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Content(IInspectable*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_HasFocus(bool*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_SiteBridge(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_SystemBackdrop(IInspectable**) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_SystemBackdrop(IInspectable*) = 0;
};

MIDL_INTERFACE("bdee0f42-71cb-50c5-829b-4614d98c5794")
IXamlRoot2WinUI : public IInspectable {
public:
    virtual HRESULT STDMETHODCALLTYPE get_ContentIslandEnvironment(IInspectable** ppEnv) = 0;
};

MIDL_INTERFACE("c334236d-da88-566d-811d-74aef2eba978")
IContentIslandEnvironmentWinUI : public IInspectable {
public:
    virtual HRESULT STDMETHODCALLTYPE get_AppWindowId(uint64_t* pWindowId) = 0;
};

enum class HostApp {
    GenericFramed,
    ColorPicker,
    PowerOcr,
    CmdPal,
    ShortcutGuide,
    PowerAccent,
    MeasureTool,
    PowerRename,
};

HostApp DetectHostApp() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    wchar_t const* base = wcsrchr(path, L'\\');
    base = base ? base + 1 : path;
    if (!_wcsicmp(base, L"PowerToys.ColorPickerUI.exe")) return HostApp::ColorPicker;
    if (!_wcsicmp(base, L"PowerToys.PowerOCR.exe")) return HostApp::PowerOcr;
    if (!_wcsicmp(base, L"Microsoft.CmdPal.UI.exe")) return HostApp::CmdPal;
    if (!_wcsicmp(base, L"PowerToys.ShortcutGuide.exe")) return HostApp::ShortcutGuide;
    if (!_wcsicmp(base, L"PowerToys.PowerAccent.exe")) return HostApp::PowerAccent;
    if (!_wcsicmp(base, L"PowerToys.MeasureToolUI.exe")) return HostApp::MeasureTool;
    if (!_wcsicmp(base, L"PowerToys.PowerRename.exe")) return HostApp::PowerRename;
    return HostApp::GenericFramed;
}

float ComputeFramedRadius(float wDip, float hDip, bool hasTitleButtons) {
    float half = std::min(wDip, hDip) * 0.5f;
    float cap = hasTitleButtons ? 24.0f : 30.0f;
    return std::clamp(half, 0.0f, cap);
}

struct NodeInfo {
    InstanceHandle handle = 0;
    InstanceHandle parent = 0;
    std::wstring type;
    std::wstring name;
};

struct PropReadout {
    double actualW = 0, actualH = 0;
    double offX = 0, offY = 0;
    double scale = 1.0;
    int visibility = 0;  // 0 = Visible, 1 = Collapsed
    InstanceHandle xamlRoot = 0;
    bool valid = false;
};

// Per-connection state (one diagnostic connection per UI thread in the target process).
class TapSession {
public:
    TapSession(IVisualTreeService* vts, IVisualTreeService3* vts3, IXamlDiagnostics* diag)
        : m_vts(vts), m_vts3(vts3), m_diag(diag), m_host(DetectHostApp()) {}

    void OnXamlRoot(InstanceHandle root, VisualMutationType mut) {
        if (mut == Add) {
            m_xamlRoots.insert(root);
            EnsureSyncWindow();
            ScheduleRefresh();
        } else {
            m_xamlRoots.erase(root);
        }
    }

    void OnTreeChange(ParentChildRelation rel, VisualElement el, VisualMutationType mut) {
        EnsureSyncWindow();
        if (mut == Remove) {
            EraseSubtree(el.Handle);
            ScheduleRefresh();
            return;
        }
        std::wstring type = el.Type ? el.Type : L"";
        std::wstring name = el.Name ? el.Name : L"";
        m_nodes[el.Handle] = {el.Handle, rel.Parent, type, name};
        if (rel.Parent != 0) m_children[rel.Parent].insert(el.Handle);
        else m_sources.insert(el.Handle);

        StyleElementOnAdd(el.Handle, rel.Parent, type, name);
        ScheduleRefresh();
    }

private:
    static constexpr UINT kMsgRefresh = WM_APP + 1;
    static constexpr UINT_PTR kTimerPeriodic = 1;
    static constexpr UINT_PTR kSubclassId = 0x59445054;  // 'YDPT'

    IVisualTreeService* m_vts = nullptr;
    IVisualTreeService3* m_vts3 = nullptr;
    IXamlDiagnostics* m_diag = nullptr;
    HostApp m_host;

    HWND m_msgHwnd = nullptr;
    bool m_refreshQueued = false;
    UINT_PTR m_seq = 1;

    std::unordered_map<InstanceHandle, NodeInfo> m_nodes;
    std::unordered_map<InstanceHandle, std::set<InstanceHandle>> m_children;
    std::set<InstanceHandle> m_sources;
    std::set<InstanceHandle> m_xamlRoots;
    std::set<HWND> m_subclassed;
    std::unordered_map<HWND, ydesk::pt_glass::WindowLayout> m_lastPublished;

    // Cached reusable XAML value handles on this UI thread.
    InstanceHandle m_darkTheme = 0;
    InstanceHandle m_transparentBrush = 0;
    InstanceHandle m_cardPlatterBrush = 0;
    InstanceHandle m_subtleControlBrush = 0;
    InstanceHandle m_popupPlatterBrush = 0;
    InstanceHandle m_rimStrokeBrush = 0;
    InstanceHandle m_focusPrimaryBrush = 0;
    InstanceHandle m_collapsedVis = 0;
    InstanceHandle m_thinBorder = 0;
    InstanceHandle m_zeroBorder = 0;
    InstanceHandle m_ocrToolbarBrush = 0;
    std::map<int, InstanceHandle> m_radii;  // integer DIP -> CornerRadius handle

    InstanceHandle MakeValue(wchar_t const* typeName, wchar_t const* val) {
        if (!m_vts) return 0;
        InstanceHandle h = 0;
        BSTR bt = SysAllocString(typeName);
        BSTR bv = val ? SysAllocString(val) : nullptr;
        m_vts->CreateInstance(bt, bv, &h);
        if (bt) SysFreeString(bt);
        if (bv) SysFreeString(bv);
        return h;
    }

    void EnsurePalette() {
        if (!m_darkTheme) m_darkTheme = MakeValue(L"Microsoft.UI.Xaml.ElementTheme", L"Dark");
        if (!m_transparentBrush) m_transparentBrush = MakeValue(L"Microsoft.UI.Xaml.Media.SolidColorBrush", L"#00000000");
        if (!m_cardPlatterBrush) m_cardPlatterBrush = MakeValue(L"Microsoft.UI.Xaml.Media.SolidColorBrush", L"#13FFFFFF");
        if (!m_subtleControlBrush) m_subtleControlBrush = MakeValue(L"Microsoft.UI.Xaml.Media.SolidColorBrush", L"#17FFFFFF");
        if (!m_popupPlatterBrush) m_popupPlatterBrush = MakeValue(L"Microsoft.UI.Xaml.Media.SolidColorBrush", L"#E217202B");
        if (!m_rimStrokeBrush) m_rimStrokeBrush = MakeValue(L"Microsoft.UI.Xaml.Media.SolidColorBrush", L"#25FFFFFF");
        if (!m_focusPrimaryBrush) m_focusPrimaryBrush = MakeValue(L"Microsoft.UI.Xaml.Media.SolidColorBrush", L"#66FFFFFF");
        if (!m_collapsedVis) m_collapsedVis = MakeValue(L"Microsoft.UI.Xaml.Visibility", L"Collapsed");
        if (!m_thinBorder) m_thinBorder = MakeValue(L"Microsoft.UI.Xaml.Thickness", L"1,1,1,1");
        if (!m_zeroBorder) m_zeroBorder = MakeValue(L"Microsoft.UI.Xaml.Thickness", L"0,0,0,0");
        if (!m_ocrToolbarBrush && m_host == HostApp::PowerOcr) {
            // In-app WinUI 3 AcrylicBrush blurs PowerOCR's BackgroundImage directly beneath the Win+Shift+T pill
            // with YDesk's dark smoked tint!
            InstanceHandle ab = MakeValue(L"Microsoft.UI.Xaml.Media.AcrylicBrush", nullptr);
            if (ab) {
                InstanceHandle tintCol = MakeValue(L"Windows.UI.Color", L"#FF181C26");
                InstanceHandle fbCol   = MakeValue(L"Windows.UI.Color", L"#DC1A1E28");
                InstanceHandle tintOp  = MakeValue(L"Double", L"0.60");
                InstanceHandle lumOp   = MakeValue(L"Double", L"0.68");
                ApplyProps(ab, {
                    {L"TintColor", tintCol},
                    {L"FallbackColor", fbCol},
                    {L"TintOpacity", tintOp},
                    {L"TintLuminosityOpacity", lumOp},
                });
                m_ocrToolbarBrush = ab;
            } else {
                m_ocrToolbarBrush = m_popupPlatterBrush;
            }
        }
    }

    InstanceHandle RadiusHandle(int dips) {
        auto it = m_radii.find(dips);
        if (it != m_radii.end()) return it->second;
        wchar_t buf[48];
        wsprintfW(buf, L"%d,%d,%d,%d", dips, dips, dips, dips);
        InstanceHandle h = MakeValue(L"Microsoft.UI.Xaml.CornerRadius", buf);
        if (h) m_radii[dips] = h;
        return h;
    }

    struct PropChange {
        wchar_t const* name;
        InstanceHandle value;  // 0 = ClearProperty
    };

    void ApplyProps(InstanceHandle elem, std::initializer_list<PropChange> changes) {
        if (!m_vts3 || !elem || changes.size() == 0) return;
        unsigned int sc = 0, pc = 0;
        PropertyChainSource* sources = nullptr;
        PropertyChainValue* vals = nullptr;
        if (FAILED(m_vts3->GetPropertyValuesChain(elem, &sc, &sources, &pc, &vals))) return;

        std::unordered_map<std::wstring, unsigned int> indices;
        for (unsigned int i = 0; i < pc; ++i) {
            if (vals[i].PropertyName && !(vals[i].MetadataBits & IsPropertyReadOnly)) {
                indices.emplace(vals[i].PropertyName, vals[i].Index);
            }
            SysFreeString(vals[i].Type);
            SysFreeString(vals[i].DeclaringType);
            SysFreeString(vals[i].ValueType);
            SysFreeString(vals[i].ItemType);
            SysFreeString(vals[i].Value);
            SysFreeString(vals[i].PropertyName);
        }
        for (unsigned int i = 0; i < sc; ++i) {
            SysFreeString(sources[i].Name);
            SysFreeString(sources[i].TargetType);
        }
        CoTaskMemFree(vals);
        CoTaskMemFree(sources);

        for (auto const& ch : changes) {
            auto it = indices.find(ch.name);
            if (it == indices.end()) continue;
            if (ch.value) m_vts3->SetProperty(elem, ch.value, it->second);
            else m_vts3->ClearProperty(elem, it->second);
        }
    }

    bool AncestorHasType(InstanceHandle h, std::wstring_view suffix) const {
        for (int depth = 0; depth < 24 && h; ++depth) {
            auto it = m_nodes.find(h);
            if (it == m_nodes.end()) break;
            if (std::wstring_view(it->second.type).ends_with(suffix)) return true;
            h = it->second.parent;
        }
        return false;
    }

    InstanceHandle FindSourceRoot(InstanceHandle h) const {
        for (int depth = 0; depth < 64 && h; ++depth) {
            auto it = m_nodes.find(h);
            if (it == m_nodes.end()) break;
            if (it->second.parent == 0) return it->second.handle;
            h = it->second.parent;
        }
        return 0;
    }

    void ApplyTransparentWindowBackdrop(InstanceHandle dwxsHandle) {
        if (!m_diag || !dwxsHandle) return;
        IInspectable* insp = nullptr;
        if (FAILED(m_diag->GetIInspectableFromHandle(dwxsHandle, &insp)) || !insp) return;
        IDesktopWindowXamlSourceWinUI* dwxs = nullptr;
        if (SUCCEEDED(insp->QueryInterface(kIidDesktopWindowXamlSource, reinterpret_cast<void**>(&dwxs))) && dwxs) {
            InstanceHandle ttb = MakeValue(L"WinUIEx.TransparentTintBackdrop", nullptr);
            if (ttb) {
                IInspectable* tbInsp = nullptr;
                if (SUCCEEDED(m_diag->GetIInspectableFromHandle(ttb, &tbInsp)) && tbInsp) {
                    dwxs->put_SystemBackdrop(tbInsp);
                    tbInsp->Release();
                }
            } else {
                // C++/WinUI3 PowerRename has no WinUIEx: clear MicaBackdrop and extend DWM glass frame.
                dwxs->put_SystemBackdrop(nullptr);
            }
            dwxs->Release();
        }
        insp->Release();
    }

    void StyleElementOnAdd(InstanceHandle h, InstanceHandle parent, std::wstring const& type, std::wstring const& name) {
        EnsurePalette();

        // 1. DesktopWindowXamlSource root: swap Mica/Acrylic window backdrop to TransparentTintBackdrop.
        if (parent == 0 && type == L"Microsoft.UI.Xaml.Hosting.DesktopWindowXamlSource") {
            ApplyTransparentWindowBackdrop(h);
            return;
        }

        // 2. Root Border right above WindowChrome: clear background & clip to YDesk rounded corners!
        auto parentIt = m_nodes.find(parent);
        if (type == L"Microsoft.UI.Xaml.WindowChrome" && parentIt != m_nodes.end() &&
            parentIt->second.type == L"Microsoft.UI.Xaml.Controls.Border") {
            int r = (m_host == HostApp::MeasureTool) ? 20 : 24;
            ApplyProps(parent, {
                {L"Background", m_transparentBrush},
                {L"BorderThickness", m_zeroBorder},
                {L"CornerRadius", RadiusHandle(r)},
            });
            ApplyProps(h, {{L"RequestedTheme", m_darkTheme}});
            return;
        }

        // 3. ClientAreaPresenter & WinUIEx WindowEx wrapper chain (ClientAreaPresenter -> Grid -> ContentControl -> ContentPresenter -> root Grid):
        //    force Dark theme + transparent root fill so Start-menu LiquidGlass underneath is never blocked by #202020 or light Mica!
        int capDepth = DepthBelowClientPresenter(h);
        if (capDepth >= 0 && capDepth <= 4) {
            if (m_host == HostApp::MeasureTool && type == L"Microsoft.UI.Xaml.Controls.Grid") {
                ApplyProps(h, {
                    {L"RequestedTheme", m_darkTheme},
                    {L"Background", m_transparentBrush},
                    {L"BorderThickness", m_zeroBorder},
                    {L"CornerRadius", RadiusHandle(20)},
                });
            } else if (type == L"Microsoft.UI.Xaml.Controls.ContentPresenter" ||
                       type == L"Microsoft.UI.Xaml.Controls.ContentControl" ||
                       type == L"Microsoft.UI.Xaml.Controls.Grid" ||
                       type.ends_with(L".Page")) {
                ApplyProps(h, {
                    {L"RequestedTheme", m_darkTheme},
                    {L"Background", m_transparentBrush},
                });
            }
        }

        // 4. SystemBackdropElement (PowerOCR Toolbar, CmdPal CardBorder, ColorPickerView, ShortcutGuide TransientSurface):
        if (type == L"Microsoft.UI.Xaml.Controls.SystemBackdropElement") {
            if (m_host == HostApp::PowerOcr) {
                // PowerOCR has an opaque full-screen screenshot Image behind Toolbar; collapse SystemBackdropElement
                // so Toolbar's in-app smoked AcrylicBrush blurs BackgroundImage directly!
                ApplyProps(h, {{L"Visibility", m_collapsedVis}});
                return;
            }
            int rad = 24;
            if (m_host == HostApp::CmdPal) rad = 28;
            else if (m_host == HostApp::ColorPicker || m_host == HostApp::PowerAccent) rad = 20;
            InstanceHandle ttb = MakeValue(L"WinUIEx.TransparentTintBackdrop", nullptr);
            if (ttb) {
                ApplyProps(h, {
                    {L"SystemBackdrop", ttb},
                    {L"CornerRadius", RadiusHandle(rad)},
                });
            } else {
                ApplyProps(h, {{L"Visibility", m_collapsedVis}});
            }
            if (parent) {
                ApplyProps(parent, {
                    {L"CornerRadius", RadiusHandle(rad)},
                    {L"BorderThickness", m_zeroBorder},
                    {L"Shadow", 0},
                });
            }
            return;
        }

        // 5. Module-specific floating cards & containers:
        if (m_host == HostApp::PowerOcr) {
            if (name == L"Toolbar" || name == L"ErrorInfoBar") {
                ApplyProps(h, {
                    {L"RequestedTheme", m_darkTheme},
                    {L"Background", m_ocrToolbarBrush ? m_ocrToolbarBrush : m_popupPlatterBrush},
                    {L"BorderBrush", m_rimStrokeBrush},
                    {L"BorderThickness", m_thinBorder},
                    {L"CornerRadius", RadiusHandle(name == L"Toolbar" ? 22 : 16)},
                    {L"Shadow", 0},
                });
                return;
            }
        }
        if (m_host == HostApp::CmdPal) {
            if (name == L"CardBorder") {
                ApplyProps(h, {
                    {L"RequestedTheme", m_darkTheme},
                    {L"Background", m_transparentBrush},
                    {L"BorderThickness", m_zeroBorder},
                    {L"CornerRadius", RadiusHandle(28)},
                    {L"Shadow", 0},
                });
                return;
            }
            if (name == L"BackgroundLayerPresenter") {
                ApplyProps(h, {{L"Visibility", m_collapsedVis}});
                return;
            }
            if ((name == L"ContentPaneBorder" || name == L"PaneContentGrid" ||
                 name == L"NavigationViewContent") && AncestorHasType(parent, L"NavigationView")) {
                ApplyProps(h, {{L"Background", m_transparentBrush}});
            }
        }
        if (m_host == HostApp::ColorPicker && name == L"ZoomCard") {
            ApplyProps(h, {
                {L"RequestedTheme", m_darkTheme},
                {L"Background", m_cardPlatterBrush},
                {L"BorderBrush", m_rimStrokeBrush},
                {L"BorderThickness", m_thinBorder},
                {L"CornerRadius", RadiusHandle(18)},
            });
            return;
        }

        // 6. Popups (MenuFlyoutPresenter, FlyoutPresenter, ComboBox dropdown PopupBorder, ToolTip, ContentDialog):
        if (AncestorHasType(parent, L".PopupRoot")) {
            if (type.ends_with(L"MenuFlyoutPresenter") || type.ends_with(L"FlyoutPresenter") ||
                type.ends_with(L"ToolTip") || name == L"PopupBorder" || name == L"BackgroundElement") {
                ApplyProps(h, {
                    {L"RequestedTheme", m_darkTheme},
                    {L"Background", m_popupPlatterBrush},
                    {L"BorderBrush", m_rimStrokeBrush},
                    {L"BorderThickness", m_thinBorder},
                    {L"CornerRadius", RadiusHandle(16)},
                });
                return;
            }
        }

        // 7. Page / NavigationView / UserControl containers: clear opaque backgrounds so Start-menu glass shines through!
        if (type.ends_with(L".Page") || type.ends_with(L"NavigationView") || type.ends_with(L"Frame") ||
            name == L"RootGrid" || name == L"MainGrid" || name == L"RootElement") {
            ApplyProps(h, {
                {L"RequestedTheme", m_darkTheme},
                {L"Background", m_transparentBrush},
            });
        }

        // 8. Inner cards (ColorEditorView format rows, SettingsCard, PowerRename inner Grid, AdvancedPaste preview):
        if (type == L"Microsoft.UI.Xaml.Controls.Grid" || type == L"Microsoft.UI.Xaml.Controls.Border" ||
            type.ends_with(L"SettingsCard") || type.ends_with(L"SettingsExpander")) {
            if (type.ends_with(L"SettingsCard") || type.ends_with(L"SettingsExpander")) {
                ApplyProps(h, {
                    {L"Background", m_cardPlatterBrush},
                    {L"BorderBrush", m_rimStrokeBrush},
                    {L"CornerRadius", RadiusHandle(14)},
                });
            } else if (m_host == HostApp::ColorPicker && AncestorHasType(parent, L"ColorEditorView") &&
                       !AncestorHasType(parent, L"ColorPickerControl")) {
                // In ColorEditorView: row-1 divider container -> transparent; 48px format rows -> soft glass platter!
                StyleColorEditorContainer(h);
            } else if (m_host == HostApp::PowerRename && parentIt != m_nodes.end() &&
                       parentIt->second.type == L"Microsoft.UI.Xaml.Controls.Grid") {
                StyleIfHasOpaqueCardBrush(h, 14);
            }
        }

        // 9. Interactive controls (Button, ToggleButton, ComboBox, AutoSuggestBox, TextBox):
        //    rounded YDesk corners + soft white focus ring (no harsh black box!).
        if (type.ends_with(L".Button") || type.ends_with(L".ToggleButton") || type.ends_with(L".ComboBox") ||
            type.ends_with(L".AutoSuggestBox") || type.ends_with(L".DropDownButton") || type.ends_with(L".SplitButton")) {
            // Leave caption buttons and stacked color-shade segments alone.
            if (name == L"MinimizeButton" || name == L"MaximizeRestoreButton" ||
                (name == L"CloseButton" && AncestorHasType(parent, L"TitleBar")) ||
                AncestorHasType(parent, L"ColorPickerControl"))
                return;
            int cr = (m_host == HostApp::PowerOcr || m_host == HostApp::MeasureTool) ? 14 : 12;
            ApplyProps(h, {
                {L"CornerRadius", RadiusHandle(cr)},
                {L"FocusVisualPrimaryBrush", m_focusPrimaryBrush},
                {L"FocusVisualPrimaryThickness", m_thinBorder},
                {L"FocusVisualSecondaryThickness", m_zeroBorder},
            });
        }
    }

    int DepthBelowClientPresenter(InstanceHandle h) const {
        InstanceHandle cur = h;
        for (int d = 0; d <= 5 && cur; ++d) {
            auto it = m_nodes.find(cur);
            if (it == m_nodes.end()) return -1;
            if (it->second.name == L"ClientAreaPresenter") return d;
            if (it->second.name == L"Toolbar" || it->second.name == L"CardBorder" ||
                it->second.type.ends_with(L"PopupRoot") ||
                it->second.type.ends_with(L"ColorPickerControl") ||
                it->second.type.ends_with(L"ColorPickerView") ||
                it->second.type.ends_with(L"SettingsCard")) return -1;
            cur = it->second.parent;
        }
        return -1;
    }

    void StyleColorEditorContainer(InstanceHandle h) {
        if (!m_vts3) return;
        unsigned int sc = 0, pc = 0;
        PropertyChainSource* sources = nullptr;
        PropertyChainValue* vals = nullptr;
        if (FAILED(m_vts3->GetPropertyValuesChain(h, &sc, &sources, &pc, &vals))) return;
        bool hasBg = false;
        double heightProp = 0;
        unsigned int bgIdx = UINT_MAX, crIdx = UINT_MAX, bbIdx = UINT_MAX, btIdx = UINT_MAX;
        for (unsigned int i = 0; i < pc; ++i) {
            std::wstring pn = vals[i].PropertyName ? vals[i].PropertyName : L"";
            if (pn == L"Background" && !(vals[i].MetadataBits & IsPropertyReadOnly)) {
                bgIdx = vals[i].Index;
                if (!(vals[i].MetadataBits & IsValueNull)) hasBg = true;
            } else if (pn == L"CornerRadius" && !(vals[i].MetadataBits & IsPropertyReadOnly)) crIdx = vals[i].Index;
            else if (pn == L"BorderBrush" && !(vals[i].MetadataBits & IsPropertyReadOnly)) bbIdx = vals[i].Index;
            else if (pn == L"BorderThickness" && !(vals[i].MetadataBits & IsPropertyReadOnly)) btIdx = vals[i].Index;
            else if (pn == L"Height" && vals[i].Value) heightProp = _wtof(vals[i].Value);

            SysFreeString(vals[i].Type); SysFreeString(vals[i].DeclaringType);
            SysFreeString(vals[i].ValueType); SysFreeString(vals[i].ItemType);
            SysFreeString(vals[i].Value); SysFreeString(vals[i].PropertyName);
        }
        for (unsigned int i = 0; i < sc; ++i) { SysFreeString(sources[i].Name); SysFreeString(sources[i].TargetType); }
        CoTaskMemFree(vals); CoTaskMemFree(sources);

        if (!hasBg || bgIdx == UINT_MAX) return;
        if (heightProp >= 40.0 && heightProp <= 56.0) {
            // Individual HEX / RGB / HSL format row card!
            m_vts3->SetProperty(h, m_cardPlatterBrush, bgIdx);
            if (crIdx != UINT_MAX) m_vts3->SetProperty(h, RadiusHandle(14), crIdx);
            if (bbIdx != UINT_MAX) m_vts3->SetProperty(h, m_rimStrokeBrush, bbIdx);
            if (btIdx != UINT_MAX) m_vts3->SetProperty(h, m_thinBorder, btIdx);
        } else {
            // Outer lower-half container Grid: make transparent so whole editor is one seamless glass sheet!
            m_vts3->SetProperty(h, m_transparentBrush, bgIdx);
            if (btIdx != UINT_MAX) m_vts3->SetProperty(h, m_zeroBorder, btIdx);
        }
    }

    void StyleIfHasOpaqueCardBrush(InstanceHandle h, int radiusDip) {
        if (!m_vts3) return;
        unsigned int sc = 0, pc = 0;
        PropertyChainSource* sources = nullptr;
        PropertyChainValue* vals = nullptr;
        if (FAILED(m_vts3->GetPropertyValuesChain(h, &sc, &sources, &pc, &vals))) return;
        bool hasBg = false, hasCr = false;
        unsigned int bgIdx = UINT_MAX, crIdx = UINT_MAX, bbIdx = UINT_MAX;
        for (unsigned int i = 0; i < pc; ++i) {
            std::wstring pn = vals[i].PropertyName ? vals[i].PropertyName : L"";
            if (pn == L"Background" && !(vals[i].MetadataBits & IsPropertyReadOnly)) {
                bgIdx = vals[i].Index;
                if (!(vals[i].MetadataBits & IsValueNull)) hasBg = true;
            } else if (pn == L"CornerRadius" && !(vals[i].MetadataBits & IsPropertyReadOnly)) {
                crIdx = vals[i].Index;
                if (vals[i].Value && *vals[i].Value && wcscmp(vals[i].Value, L"0,0,0,0") != 0) hasCr = true;
            } else if (pn == L"BorderBrush" && !(vals[i].MetadataBits & IsPropertyReadOnly)) bbIdx = vals[i].Index;
            SysFreeString(vals[i].Type); SysFreeString(vals[i].DeclaringType);
            SysFreeString(vals[i].ValueType); SysFreeString(vals[i].ItemType);
            SysFreeString(vals[i].Value); SysFreeString(vals[i].PropertyName);
        }
        for (unsigned int i = 0; i < sc; ++i) { SysFreeString(sources[i].Name); SysFreeString(sources[i].TargetType); }
        CoTaskMemFree(vals); CoTaskMemFree(sources);
        if (hasBg && hasCr && bgIdx != UINT_MAX) {
            m_vts3->SetProperty(h, m_cardPlatterBrush, bgIdx);
            if (crIdx != UINT_MAX) m_vts3->SetProperty(h, RadiusHandle(radiusDip), crIdx);
            if (bbIdx != UINT_MAX) m_vts3->SetProperty(h, m_rimStrokeBrush, bbIdx);
        }
    }

    struct ElementBox {
        double actualW = 0, actualH = 0;
        double mL = 0, mT = 0, mR = 0, mB = 0;
        int hAlign = 3;  // 0=Left, 1=Center, 2=Right, 3=Stretch
        int vAlign = 3;  // 0=Top,  1=Center, 2=Bottom, 3=Stretch
        bool visible = true;
        bool valid = false;
    };

    static int ParseHAlign(wchar_t const* v) {
        if (!v || !*v) return 3;
        if (!_wcsicmp(v, L"Left") || !wcscmp(v, L"0")) return 0;
        if (!_wcsicmp(v, L"Center") || !wcscmp(v, L"1")) return 1;
        if (!_wcsicmp(v, L"Right") || !wcscmp(v, L"2")) return 2;
        return 3;
    }
    static int ParseVAlign(wchar_t const* v) {
        if (!v || !*v) return 3;
        if (!_wcsicmp(v, L"Top") || !wcscmp(v, L"0")) return 0;
        if (!_wcsicmp(v, L"Center") || !wcscmp(v, L"1")) return 1;
        if (!_wcsicmp(v, L"Bottom") || !wcscmp(v, L"2")) return 2;
        return 3;
    }
    static void ParseThickness(wchar_t const* v, double& l, double& t, double& r, double& b) {
        if (!v || !*v) return;
        double a = 0, b0 = 0, c = 0, d = 0;
        int n = swscanf(v, L"%lf,%lf,%lf,%lf", &a, &b0, &c, &d);
        if (n == 4) { l = a; t = b0; r = c; b = d; }
        else if (n == 2) { l = r = a; t = b = b0; }
        else if (n == 1) { l = t = r = b = a; }
    }

    ElementBox ReadElementBox(InstanceHandle h) {
        ElementBox out{};
        if (!m_vts3 || !h) return out;
        unsigned int sc = 0, pc = 0;
        PropertyChainSource* sources = nullptr;
        PropertyChainValue* vals = nullptr;
        if (FAILED(m_vts3->GetPropertyValuesChain(h, &sc, &sources, &pc, &vals))) return out;
        for (unsigned int i = 0; i < pc; ++i) {
            std::wstring pn = vals[i].PropertyName ? vals[i].PropertyName : L"";
            wchar_t const* v = vals[i].Value ? vals[i].Value : L"";
            if (pn == L"ActualWidth" && *v) { out.actualW = _wtof(v); out.valid = true; }
            else if (pn == L"ActualHeight" && *v) { out.actualH = _wtof(v); out.valid = true; }
            else if (pn == L"Margin" && *v) ParseThickness(v, out.mL, out.mT, out.mR, out.mB);
            else if (pn == L"HorizontalAlignment" && *v) out.hAlign = ParseHAlign(v);
            else if (pn == L"VerticalAlignment" && *v) out.vAlign = ParseVAlign(v);
            else if (pn == L"Visibility" && *v) {
                if (!_wcsicmp(v, L"Collapsed") || !wcscmp(v, L"1")) out.visible = false;
            }
            SysFreeString(vals[i].Type); SysFreeString(vals[i].DeclaringType);
            SysFreeString(vals[i].ValueType); SysFreeString(vals[i].ItemType);
            SysFreeString(vals[i].Value); SysFreeString(vals[i].PropertyName);
        }
        for (unsigned int i = 0; i < sc; ++i) { SysFreeString(sources[i].Name); SysFreeString(sources[i].TargetType); }
        CoTaskMemFree(vals); CoTaskMemFree(sources);
        return out;
    }

    HWND ResolveHwndFromXamlRoot(InstanceHandle xrHandle) {
        if (!m_diag || !xrHandle) return nullptr;
        IInspectable* insp = nullptr;
        if (FAILED(m_diag->GetIInspectableFromHandle(xrHandle, &insp)) || !insp) return nullptr;
        HWND hwnd = nullptr;
        IXamlRoot2WinUI* xr2 = nullptr;
        if (SUCCEEDED(insp->QueryInterface(kIidXamlRoot2, reinterpret_cast<void**>(&xr2))) && xr2) {
            IInspectable* envInsp = nullptr;
            if (SUCCEEDED(xr2->get_ContentIslandEnvironment(&envInsp)) && envInsp) {
                IContentIslandEnvironmentWinUI* cie = nullptr;
                if (SUCCEEDED(envInsp->QueryInterface(kIidContentIslandEnv, reinterpret_cast<void**>(&cie))) && cie) {
                    uint64_t winId = 0;
                    if (SUCCEEDED(cie->get_AppWindowId(&winId)) && winId) {
                        hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(winId));
                    }
                    cie->Release();
                }
                envInsp->Release();
            }
            xr2->Release();
        }
        insp->Release();
        return (hwnd && IsWindow(hwnd)) ? hwnd : nullptr;
    }

    // Matches a DesktopWindowXamlSource tree (via its ClientAreaPresenter / WindowChrome DIP dimensions)
    // to its top-level WinUIDesktopWin32WindowClass HWND in the current process.
    HWND ResolveHwndForTree(InstanceHandle windowChrome, InstanceHandle clientPresenter) {
        std::vector<HWND> candidates;
        auto addCandidate = [&](HWND h) {
            if (!h || !IsWindow(h)) return;
            for (HWND existing : candidates) if (existing == h) return;
            candidates.push_back(h);
        };
        for (InstanceHandle xr : m_xamlRoots) addCandidate(ResolveHwndFromXamlRoot(xr));

        struct EnumCtx { DWORD pid; std::vector<HWND>* list; } ctx{GetCurrentProcessId(), &candidates};
        EnumWindows([](HWND h, LPARAM lp) -> BOOL {
            auto* c = reinterpret_cast<EnumCtx*>(lp);
            DWORD wpid = 0;
            GetWindowThreadProcessId(h, &wpid);
            if (wpid != c->pid) return TRUE;
            wchar_t cls[64]{};
            if (GetClassNameW(h, cls, ARRAYSIZE(cls)) && !wcscmp(cls, L"WinUIDesktopWin32WindowClass")) {
                for (HWND ex : *c->list) if (ex == h) return TRUE;
                c->list->push_back(h);
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));

        if (candidates.empty()) return nullptr;

        auto isVisUncloaked = [](HWND h) {
            if (!IsWindowVisible(h) || IsIconic(h)) return false;
            DWORD cloaked = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return false;
            RECT rc{};
            return GetWindowRect(h, &rc) && (rc.right - rc.left) >= 16 && (rc.bottom - rc.top) >= 16;
        };

        if (m_sources.size() == 1 && candidates.size() == 1) return candidates[0];

        auto box = ReadElementBox(clientPresenter ? clientPresenter : windowChrome);
        if (!box.valid || box.actualW < 4.0) box = ReadElementBox(windowChrome);

        HWND best = nullptr;
        double bestErr = 1e9;
        HWND soleVisible = nullptr;
        int visCount = 0;
        for (HWND h : candidates) {
            bool vis = isVisUncloaked(h);
            if (vis) { soleVisible = h; ++visCount; }
            if (box.valid && box.actualW >= 8.0 && box.actualH >= 8.0) {
                RECT cl{};
                if (!GetClientRect(h, &cl)) continue;
                double sc = GetDpiForWindow(h) / 96.0;
                if (sc < 0.5) sc = 1.0;
                double cwDip = cl.right / sc;
                double chDip = cl.bottom / sc;
                double err = std::fabs(cwDip - box.actualW) + std::fabs(chDip - box.actualH);
                if (!vis) err += 50.0;  // prefer visible window on tie
                if (err < bestErr) {
                    bestErr = err;
                    best = h;
                }
            }
        }
        if (best && bestErr <= 32.0) return best;
        if (m_sources.size() == 1 && visCount == 1) return soleVisible;
        return nullptr;
    }

    // Computes window-relative physical pixel bounds of a floating card (CmdPal CardBorder, ColorPickerView card,
    // ShortcutGuide MainPane/TaskbarPane, PowerAccent TransientSurface) from its DIP dimensions & alignment.
    bool ComputeElementWindowRect(InstanceHandle elem, HWND hwnd, RECT const& winRect, double scale, RECT& outRect) {
        auto m = ReadElementBox(elem);
        if (!m.valid || !m.visible || m.actualW < 8.0 || m.actualH < 8.0) return false;

        RECT client{};
        if (!GetClientRect(hwnd, &client)) return false;
        double clientWDip = client.right / scale;
        double clientHDip = client.bottom / scale;

        double xDip = 0, yDip = 0;
        if (m.hAlign == 0) xDip = m.mL;
        else if (m.hAlign == 2) xDip = clientWDip - m.mR - m.actualW;
        else xDip = (clientWDip - m.actualW + m.mL - m.mR) * 0.5;

        if (m.vAlign == 0) yDip = m.mT;
        else if (m.vAlign == 2) yDip = clientHDip - m.mB - m.actualH;
        else yDip = (clientHDip - m.actualH + m.mT - m.mB) * 0.5;

        xDip = std::max(0.0, xDip);
        yDip = std::max(0.0, yDip);

        POINT clientOrigin{0, 0};
        ClientToScreen(hwnd, &clientOrigin);
        int dx = clientOrigin.x - winRect.left;
        int dy = clientOrigin.y - winRect.top;
        outRect = {
            dx + static_cast<LONG>(std::lround(xDip * scale)),
            dy + static_cast<LONG>(std::lround(yDip * scale)),
            dx + static_cast<LONG>(std::lround((xDip + m.actualW) * scale)),
            dy + static_cast<LONG>(std::lround((yDip + m.actualH) * scale)),
        };
        return (outRect.right - outRect.left) >= 12 && (outRect.bottom - outRect.top) >= 12;
    }

    void StyleHwndChrome(HWND hwnd) {
        if (!hwnd || !IsWindow(hwnd)) return;
        DWORD dark = 1;
        DWORD borderNone = 0xFFFFFFFE;  // DWMWA_COLOR_NONE
        DWORD doNotRound = 1;           // DWMWCP_DONOTROUND (our LiquidGlass draws smooth 20-30 DIP corners)
        DWORD ncrpDisabled = 1;         // DWMNCRP_DISABLED (suppress rectangular shadow box)
        DWORD backdropNone = 1;         // DWMSBT_NONE
        DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
        DwmSetWindowAttribute(hwnd, 34 /*DWMWA_BORDER_COLOR*/, &borderNone, sizeof(borderNone));
        DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &doNotRound, sizeof(doNotRound));
        DwmSetWindowAttribute(hwnd, 2  /*DWMWA_NCRENDERING_POLICY*/, &ncrpDisabled, sizeof(ncrpDisabled));
        if (m_host == HostApp::PowerRename || m_host == HostApp::MeasureTool || m_host == HostApp::CmdPal) {
            DwmSetWindowAttribute(hwnd, 38 /*DWMWA_SYSTEMBACKDROP_TYPE*/, &backdropNone, sizeof(backdropNone));
            MARGINS m{-1, -1, -1, -1};
            DwmExtendFrameIntoClientArea(hwnd, &m);
        }

        if (!m_subclassed.count(hwnd)) {
            if (SetWindowSubclass(hwnd, &TapSession::WindowSubclassProc, kSubclassId, reinterpret_cast<DWORD_PTR>(this))) {
                m_subclassed.insert(hwnd);
            }
        }
    }

    static LRESULT CALLBACK WindowSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        auto* self = reinterpret_cast<TapSession*>(data);
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(hwnd, &TapSession::WindowSubclassProc, id);
            if (self) {
                self->m_subclassed.erase(hwnd);
                self->m_lastPublished.erase(hwnd);
            }
            ydesk::pt_glass::Clear(hwnd);
            return DefSubclassProc(hwnd, msg, wp, lp);
        }
        LRESULT res = DefSubclassProc(hwnd, msg, wp, lp);
        if (self) {
            if (msg == WM_WINDOWPOSCHANGED || msg == WM_SIZE || msg == WM_SHOWWINDOW || msg == WM_DPICHANGED) {
                if (HWND receiver = ydesk::pt_glass::FindReceiver()) {
                    PostMessageW(receiver, ydesk::pt_glass::kUpdateMessage, IsWindowVisible(hwnd) ? 1 : 0, reinterpret_cast<LPARAM>(hwnd));
                }
                if (msg == WM_SIZE || msg == WM_SHOWWINDOW || msg == WM_DPICHANGED) {
                    self->ScheduleRefresh();
                }
            }
        }
        return res;
    }

    bool SameLayout(ydesk::pt_glass::WindowLayout const& a, ydesk::pt_glass::WindowLayout const& b) {
        if (a.count != b.count || a.winSize.cx != b.winSize.cx || a.winSize.cy != b.winSize.cy) return false;
        for (size_t i = 0; i < a.count; ++i) {
            if (!EqualRect(&a.cards[i].rect, &b.cards[i].rect) ||
                std::fabs(a.cards[i].radiusDip - b.cards[i].radiusDip) > 0.2f) return false;
        }
        return true;
    }

    void RefreshAllWindows() {
        m_refreshQueued = false;

        // Group elements by source root (DesktopWindowXamlSource).
        for (InstanceHandle src : m_sources) {
            // Find WindowChrome and floating card candidates under this DesktopWindowXamlSource.
            InstanceHandle windowChrome = 0;
            InstanceHandle clientPresenter = 0;
            std::vector<std::pair<InstanceHandle, float>> floatingCards;
            bool isEditorOrFramed = true;

            std::vector<InstanceHandle> stack{src};
            for (unsigned budget = 1500; budget && !stack.empty(); --budget) {
                InstanceHandle cur = stack.back();
                stack.pop_back();
                auto it = m_nodes.find(cur);
                if (it == m_nodes.end()) continue;
                auto const& node = it->second;

                if (node.type == L"Microsoft.UI.Xaml.WindowChrome") {
                    windowChrome = cur;
                } else if (node.name == L"ClientAreaPresenter") {
                    clientPresenter = cur;
                } else if (m_host == HostApp::PowerOcr) {
                    // PowerOCR's Toolbar uses in-app AcrylicBrush over opaque BackgroundImage; no behind-window slot needed.
                    isEditorOrFramed = false;
                } else if (m_host == HostApp::CmdPal) {
                    if (node.type == L"Microsoft.CmdPal.UI.Controls.CmdPalMainControl") isEditorOrFramed = false;
                    if (node.name == L"CardBorder") floatingCards.emplace_back(cur, 28.0f);
                } else if (m_host == HostApp::ShortcutGuide) {
                    isEditorOrFramed = false;
                    if (node.name == L"MainPane") floatingCards.emplace_back(cur, 28.0f);
                    else if (node.name == L"TaskbarPane") floatingCards.emplace_back(cur, 20.0f);
                } else if (m_host == HostApp::PowerAccent) {
                    isEditorOrFramed = false;
                    if (node.type.ends_with(L"TransientSurface")) floatingCards.emplace_back(cur, 20.0f);
                } else if (m_host == HostApp::ColorPicker) {
                    if (node.type == L"ColorPicker.Views.ColorPickerView") {
                        isEditorOrFramed = false;
                        // ColorPickerView -> outer Grid (Padding=16) -> inner card Grid
                        auto chIt = m_children.find(cur);
                        if (chIt != m_children.end() && !chIt->second.empty()) {
                            InstanceHandle outerGrid = *chIt->second.begin();
                            auto chIt2 = m_children.find(outerGrid);
                            if (chIt2 != m_children.end() && !chIt2->second.empty())
                                floatingCards.emplace_back(*chIt2->second.begin(), 20.0f);
                        }
                    } else if (node.name == L"ZoomCard") {
                        isEditorOrFramed = false;
                        floatingCards.emplace_back(cur, 18.0f);
                    }
                }

                auto chIt = m_children.find(cur);
                if (chIt != m_children.end()) {
                    for (auto child : chIt->second) stack.push_back(child);
                }
            }

            if (!windowChrome) continue;
            HWND hwnd = ResolveHwndForTree(windowChrome, clientPresenter);
            if (!hwnd || !IsWindow(hwnd)) continue;

            double scale = GetDpiForWindow(hwnd) / 96.0;
            if (scale < 0.5) scale = 1.0;

            StyleHwndChrome(hwnd);

            DWORD cloaked = 0;
            bool visible = IsWindowVisible(hwnd) && !IsIconic(hwnd) &&
                           (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || !cloaked);
            if (!visible) {
                if (m_lastPublished.erase(hwnd)) ydesk::pt_glass::Clear(hwnd);
                continue;
            }

            RECT winRect{};
            if (!GetWindowRect(hwnd, &winRect)) continue;
            int winW = winRect.right - winRect.left;
            int winH = winRect.bottom - winRect.top;
            if (winW < 16 || winH < 16) continue;

            ydesk::pt_glass::WindowLayout layout{};
            layout.winSize = {winW, winH};

            if (isEditorOrFramed) {
                RECT client{};
                GetClientRect(hwnd, &client);
                POINT tl{client.left, client.top}, br{client.right, client.bottom};
                ClientToScreen(hwnd, &tl);
                ClientToScreen(hwnd, &br);
                RECT rel{tl.x - winRect.left, tl.y - winRect.top, br.x - winRect.left, br.y - winRect.top};
                float wDip = static_cast<float>((rel.right - rel.left) / scale);
                float hDip = static_cast<float>((rel.bottom - rel.top) / scale);
                bool hasTitleButtons = (m_host != HostApp::MeasureTool);
                layout.cards[0] = {rel, ComputeFramedRadius(wDip, hDip, hasTitleButtons)};
                layout.count = 1;
            } else {
                for (auto const& [cardHandle, radiusDip] : floatingCards) {
                    if (layout.count >= ydesk::pt_glass::kMaxCards) break;
                    RECT cardRect{};
                    if (ComputeElementWindowRect(cardHandle, hwnd, winRect, scale, cardRect)) {
                        float wDip = static_cast<float>((cardRect.right - cardRect.left) / scale);
                        float hDip = static_cast<float>((cardRect.bottom - cardRect.top) / scale);
                        float effRadius = std::min(radiusDip, std::min(wDip, hDip) * 0.5f);
                        layout.cards[layout.count++] = {cardRect, effRadius};
                    }
                }
            }

            if (layout.count == 0) {
                if (m_lastPublished.erase(hwnd)) ydesk::pt_glass::Clear(hwnd);
                continue;
            }

            auto prevIt = m_lastPublished.find(hwnd);
            if (prevIt == m_lastPublished.end() || !SameLayout(layout, prevIt->second)) {
                layout.seq = ++m_seq;
                m_lastPublished[hwnd] = layout;
                ydesk::pt_glass::Publish(hwnd, layout);
            }
        }
    }

    void EraseSubtree(InstanceHandle h) {
        auto chIt = m_children.find(h);
        if (chIt != m_children.end()) {
            auto copy = chIt->second;
            m_children.erase(chIt);
            for (auto child : copy) EraseSubtree(child);
        }
        auto nIt = m_nodes.find(h);
        if (nIt != m_nodes.end()) {
            if (nIt->second.parent) {
                auto pIt = m_children.find(nIt->second.parent);
                if (pIt != m_children.end()) pIt->second.erase(h);
            }
            m_nodes.erase(nIt);
        }
        m_sources.erase(h);
    }

    void ScheduleRefresh() {
        if (!m_msgHwnd || m_refreshQueued) return;
        m_refreshQueued = true;
        PostMessageW(m_msgHwnd, kMsgRefresh, 0, 0);
    }

    void EnsureSyncWindow() {
        if (m_msgHwnd) return;
        static wchar_t const* kCls = L"YDesk.PtTap.Sync";
        WNDCLASSW wc{};
        wc.lpfnWndProc = &TapSession::SyncWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kCls;
        RegisterClassW(&wc);
        m_msgHwnd = CreateWindowExW(0, kCls, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, this);
        if (m_msgHwnd) SetTimer(m_msgHwnd, kTimerPeriodic, 180, nullptr);
    }

    static LRESULT CALLBACK SyncWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        auto* self = reinterpret_cast<TapSession*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && (msg == kMsgRefresh || (msg == WM_TIMER && wp == kTimerPeriodic))) {
            try { self->RefreshAllWindows(); } catch (...) {}
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

struct CallbackImpl;
struct Callback3Tearoff : IVisualTreeServiceCallback3WinUI {
    CallbackImpl* owner;
    explicit Callback3Tearoff(CallbackImpl* o) : owner(o) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** o) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE OnXamlRootChange(InstanceHandle root, VisualMutationType mut) override;
};

struct CallbackImpl final : IVisualTreeServiceCallback2 {
    ULONG refs = 1;
    Callback3Tearoff cb3{this};
    TapSession session;

    CallbackImpl(IVisualTreeService* vts, IVisualTreeService3* vts3, IXamlDiagnostics* diag)
        : session(vts, vts3, diag) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** o) override {
        if (r == IID_IUnknown || r == kIidCb || r == kIidCb2) {
            *o = static_cast<IVisualTreeServiceCallback2*>(this);
            AddRef();
            return S_OK;
        }
        if (r == kIidCb3) {
            *o = static_cast<IVisualTreeServiceCallback3WinUI*>(&cb3);
            AddRef();
            return S_OK;
        }
        *o = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG c = InterlockedDecrement(&refs);
        if (c == 0) delete this;
        return c;
    }
    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation rel, VisualElement el, VisualMutationType mut) override {
        try { session.OnTreeChange(rel, el, mut); } catch (...) {}
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnElementStateChanged(InstanceHandle, VisualElementState, LPCWSTR) noexcept override {
        return S_OK;
    }
};

HRESULT STDMETHODCALLTYPE Callback3Tearoff::QueryInterface(REFIID r, void** o) { return owner->QueryInterface(r, o); }
ULONG STDMETHODCALLTYPE Callback3Tearoff::AddRef() { return owner->AddRef(); }
ULONG STDMETHODCALLTYPE Callback3Tearoff::Release() { return owner->Release(); }
HRESULT STDMETHODCALLTYPE Callback3Tearoff::OnXamlRootChange(InstanceHandle root, VisualMutationType mut) {
    try { owner->session.OnXamlRoot(root, mut); } catch (...) {}
    return S_OK;
}

DWORD WINAPI AdviseWorker(LPVOID param) {
    Sleep(25);  // allow SetSite to return and release VisualDiagnostics' internal mutex
    auto* site = static_cast<IUnknown*>(param);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IVisualTreeService* vts = nullptr;
    IVisualTreeService3* vts3 = nullptr;
    IXamlDiagnostics* diag = nullptr;
    site->QueryInterface(kIidVts, reinterpret_cast<void**>(&vts));
    site->QueryInterface(kIidVts3, reinterpret_cast<void**>(&vts3));
    site->QueryInterface(kIidDiag, reinterpret_cast<void**>(&diag));
    if (vts && vts3 && diag) {
        auto* cb = new CallbackImpl(vts, vts3, diag);
        vts->AdviseVisualTreeChange(cb);
    }
    site->Release();
    CoUninitialize();
    return 0;
}

struct TapSite final : IObjectWithSite {
    ULONG refs = 1;
    IUnknown* site = nullptr;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** o) override {
        if (r == IID_IUnknown || r == IID_IObjectWithSite) {
            *o = static_cast<IObjectWithSite*>(this);
            AddRef();
            return S_OK;
        }
        *o = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG c = InterlockedDecrement(&refs);
        if (c == 0) delete this;
        return c;
    }
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* s) override {
        if (site) site->Release();
        site = s;
        if (!s) return S_OK;
        s->AddRef();
        s->AddRef();  // extra ref owned by AdviseWorker
        HANDLE t = CreateThread(nullptr, 0, &AdviseWorker, s, 0, nullptr);
        if (t) CloseHandle(t);
        else s->Release();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSite(REFIID r, void** o) override {
        return site ? site->QueryInterface(r, o) : E_FAIL;
    }
};

struct ClassFactory : IClassFactory {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** o) override {
        if (r == IID_IUnknown || r == IID_IClassFactory) { *o = this; return S_OK; }
        *o = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID r, void** o) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* t = new TapSite();
        HRESULT hr = t->QueryInterface(r, o);
        t->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }
} g_factory;

}  // namespace

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, LPVOID* out) {
    if (clsid == CLSID_YDeskPtTap) return g_factory.QueryInterface(iid, out);
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow() { return S_FALSE; }

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        // Pin in target process so XAML callback vtables remain resident for the lifetime of the app.
        HMODULE pinned = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&DllMain), &pinned);
    }
    return TRUE;
}
