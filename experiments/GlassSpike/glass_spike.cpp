// Glass + Win+D spike: one Win32 window whose surface is Windows.UI.Composition
// with the live host backdrop (real blur of whatever is behind the window),
// a large anti-aliased rounded clip, tint, sheen and a light rim.
// Window kinds: --kind dock (topmost tool window) | widget (desktop level).
#include <windows.h>
#include <dwmapi.h>
#include <DispatcherQueue.h>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.h>

#include <cstdio>
#include <memory>
#include <string>

#include "../../native/ydesk/src/effects.h"
#include "../../native/ydesk/src/wallpaper_source.h"

namespace wuc = winrt::Windows::UI::Composition;
using winrt::Windows::Foundation::Numerics::float2;
using winrt::Windows::Foundation::Numerics::float3;

// Public interface from windows.ui.composition.interop.h (not in mingw).
struct ICompositorDesktopInterop : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateDesktopWindowTarget(HWND hwnd, BOOL topmost, void** result) = 0;
    virtual HRESULT STDMETHODCALLTYPE EnsureOnThread(DWORD threadId) = 0;
};
static const IID IID_ICompositorDesktopInterop = {0x29E691FA, 0x4567, 0x4DCA, {0xB3, 0x19, 0xD0, 0xF2, 0x07, 0xEB, 0x68, 0x07}};

constexpr DWORD kUseHostBackdropBrush = 17;  // DWMWA_USE_HOSTBACKDROPBRUSH

struct Options {
    std::wstring kind = L"dock";
    std::wstring parent;
    int x = -1, y = -1, w = 760, h = 96, radius = 30;
    unsigned tint = 0x4A0E1626;  // AARRGGBB
    std::wstring material = L"host";  // host | accent-blur | accent-acrylic | sbt-acrylic
    std::wstring label;
    bool shadow = false;
    bool extend = false;
    bool layered = false;
    bool region = true;
    bool clickThrough = false;
    bool activate = false;
    float blur = 24.0f;
    float saturation = 1.7f;
    unsigned accentColor = 0x01000000;  // AABBGGRR for the accent APIs
    std::wstring log;
};

// Undocumented but long-stable DWM accent API (used by TranslucentTB et al.).
struct AccentPolicy { int state; int flags; unsigned gradient; int animation; };
struct WindowCompositionData { int attribute; void* data; SIZE_T size; };
using SetWindowCompositionAttribute_t = BOOL(WINAPI*)(HWND, WindowCompositionData*);

static BOOL ApplyAccent(HWND hwnd, int state, unsigned abgr) {
    auto fn = reinterpret_cast<SetWindowCompositionAttribute_t>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute"));
    if (!fn) return FALSE;
    AccentPolicy policy{state, 2, abgr, 0};
    WindowCompositionData data{19 /*WCA_ACCENT_POLICY*/, &policy, sizeof(policy)};
    return fn(hwnd, &data);
}

static winrt::Windows::UI::Color Argb(unsigned v) {
    return {static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
}

static void Log(Options const& o, wchar_t const* text) {
    if (o.log.empty()) return;
    FILE* f = _wfopen(o.log.c_str(), L"a, ccs=UTF-8");
    if (f) { fwprintf(f, L"%ls\n", text); fclose(f); }
}

static HWND FindDesktopIconHost() {
    // The window that owns SHELLDLL_DefView (Progman, or a WorkerW when a live
    // wallpaper such as Wallpaper Engine has split the desktop).
    HWND found = nullptr;
    EnumWindows([](HWND top, LPARAM out) -> BOOL {
        if (FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr)) {
            *reinterpret_cast<HWND*>(out) = top;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&found));
    return found;
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_MOUSEACTIVATE: return GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE ? MA_NOACTIVATE : MA_ACTIVATE;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Options o;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i + 1 < argc; i += 2) {
        std::wstring k = argv[i], v = argv[i + 1];
        if (k == L"--kind") o.kind = v;
        else if (k == L"--parent") o.parent = v;
        else if (k == L"--x") o.x = _wtoi(v.c_str());
        else if (k == L"--y") o.y = _wtoi(v.c_str());
        else if (k == L"--w") o.w = _wtoi(v.c_str());
        else if (k == L"--h") o.h = _wtoi(v.c_str());
        else if (k == L"--radius") o.radius = _wtoi(v.c_str());
        else if (k == L"--tint") o.tint = wcstoul(v.c_str(), nullptr, 16);
        else if (k == L"--log") o.log = v;
        else if (k == L"--material") o.material = v;
        else if (k == L"--label") o.label = v;
        else if (k == L"--shadow") o.shadow = v == L"1";
        else if (k == L"--extend") o.extend = v == L"1";
        else if (k == L"--layered") o.layered = v == L"1";
        else if (k == L"--region") o.region = v == L"1";
        else if (k == L"--click-through") o.clickThrough = v == L"1";
        else if (k == L"--activate") o.activate = v == L"1";
        else if (k == L"--blur") o.blur = static_cast<float>(_wtof(v.c_str()));
        else if (k == L"--saturation") o.saturation = static_cast<float>(_wtof(v.c_str()));
        else if (k == L"--accent-color") o.accentColor = wcstoul(v.c_str(), nullptr, 16);
    }

    winrt::init_apartment(winrt::apartment_type::single_threaded);
    DispatcherQueueOptions dqo{sizeof(dqo), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
    winrt::Windows::System::DispatcherQueueController dqc{nullptr};
    winrt::check_hresult(CreateDispatcherQueueController(dqo, reinterpret_cast<PDISPATCHERQUEUECONTROLLER*>(winrt::put_abi(dqc))));

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"YGlassSpike";
    RegisterClassExW(&wc);

    UINT dpi = GetDpiForSystem();
    float scale = dpi / 96.0f;
    const int margin = static_cast<int>(28 * scale);  // room for the shadow
    int pw = static_cast<int>(o.w * scale) + 2 * margin;
    int ph = static_cast<int>(o.h * scale) + 2 * margin;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int px = o.x >= 0 ? static_cast<int>(o.x * scale) - margin : (GetSystemMetrics(SM_CXSCREEN) - pw) / 2;
    int py = o.y >= 0 ? static_cast<int>(o.y * scale) - margin : GetSystemMetrics(SM_CYSCREEN) - ph - static_cast<int>(70 * scale);

    DWORD ex = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (o.kind == L"dock") ex |= WS_EX_TOPMOST;
    if (o.layered) ex |= WS_EX_LAYERED;
    if (o.clickThrough) ex |= WS_EX_TRANSPARENT;
    if (o.activate) ex &= ~WS_EX_NOACTIVATE;
    DWORD style = WS_POPUP;
    HWND parent = nullptr;
    if (o.kind == L"widget" && o.parent == L"desktop-child") {
        parent = FindDesktopIconHost();
        style = WS_CHILD;
        ex &= ~(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
    }
    HWND hwnd = CreateWindowExW(ex, wc.lpszClassName, (L"YGlassSpike-" + o.kind).c_str(), style,
                                px, py, pw, ph, parent, nullptr, inst, nullptr);
    if (o.kind == L"widget" && o.parent == L"desktop-owner") {
        // Owned by the desktop icon host: what desktop widget tools use so that
        // Show Desktop treats the window as part of the desktop.
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(FindDesktopIconHost()));
    }
    if (o.layered) SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
    BOOL on = TRUE;
    HRESULT hrBackdrop = S_OK;
    if (o.material == L"host") {
        hrBackdrop = DwmSetWindowAttribute(hwnd, kUseHostBackdropBrush, &on, sizeof(on));
    } else if (o.material == L"accent-blur") {
        hrBackdrop = ApplyAccent(hwnd, 3 /*ACCENT_ENABLE_BLURBEHIND*/, o.accentColor) ? S_OK : E_FAIL;
    } else if (o.material == L"accent-acrylic") {
        hrBackdrop = ApplyAccent(hwnd, 4 /*ACCENT_ENABLE_ACRYLICBLURBEHIND*/, o.accentColor) ? S_OK : E_FAIL;
    } else if (o.material == L"sbt-acrylic") {
        MARGINS all{-1, -1, -1, -1};
        DwmExtendFrameIntoClientArea(hwnd, &all);
        DWORD type = 3;  // DWMSBT_TRANSIENTWINDOW
        hrBackdrop = DwmSetWindowAttribute(hwnd, 38 /*DWMWA_SYSTEMBACKDROP_TYPE*/, &type, sizeof(type));
    }
    if (o.extend) {
        MARGINS all{-1, -1, -1, -1};
        DwmExtendFrameIntoClientArea(hwnd, &all);
    }
    DWORD corner = 1;  // DWMWCP_DONOTROUND: our own clip draws the corners
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));

    wuc::Compositor compositor;
    winrt::com_ptr<ICompositorDesktopInterop> interop;
    winrt::check_hresult(winrt::get_unknown(compositor)->QueryInterface(IID_ICompositorDesktopInterop, interop.put_void()));
    wuc::Desktop::DesktopWindowTarget target{nullptr};
    winrt::check_hresult(interop->CreateDesktopWindowTarget(hwnd, o.kind == L"dock", winrt::put_abi(target)));

    const float m = static_cast<float>(margin);
    const float2 size{static_cast<float>(pw) - 2 * m, static_cast<float>(ph) - 2 * m};
    const float r = o.radius * scale;
    auto rounded = [&](float inset) {
        auto g = compositor.CreateRoundedRectangleGeometry();
        g.Offset({inset, inset});
        g.Size({size.x - 2 * inset, size.y - 2 * inset});
        g.CornerRadius({r - inset, r - inset});
        return g;
    };

    auto root = compositor.CreateContainerVisual();
    root.Size({static_cast<float>(pw), static_cast<float>(ph)});
    target.Root(root);

    auto panel = compositor.CreateContainerVisual();
    panel.Offset({m, m, 0});
    panel.Size(size);
    panel.Clip(compositor.CreateGeometricClip(rounded(0)));
    if (o.shadow) {
        // Soft shadow from a layer that holds the shape, so it follows the corners.
        auto layer = compositor.CreateLayerVisual();
        layer.Size(root.Size());
        auto shadow = compositor.CreateDropShadow();
        shadow.BlurRadius(26 * scale);
        shadow.Offset({0, 8 * scale, 0});
        shadow.Color(Argb(0xFF000814));
        shadow.Opacity(0.38f);
        layer.Shadow(shadow);
        root.Children().InsertAtTop(layer);
        layer.Children().InsertAtTop(panel);
    } else {
        root.Children().InsertAtTop(panel);
    }

    if (o.material == L"host") {
        auto glass = compositor.CreateSpriteVisual();
        glass.Size(size);
        glass.Brush(compositor.CreateHostBackdropBrush());
        panel.Children().InsertAtTop(glass);
    }
    static std::unique_ptr<ydesk::WallpaperSource> wallpaper;
    if (o.material == L"wallpaper") {
        wallpaper = std::make_unique<ydesk::WallpaperSource>(compositor);
        bool started = wallpaper->Start();
        auto surfaceBrush = compositor.CreateSurfaceBrush(wallpaper->Surface());
        surfaceBrush.Stretch(wuc::CompositionStretch::None);
        surfaceBrush.HorizontalAlignmentRatio(0);
        surfaceBrush.VerticalAlignmentRatio(0);
        // Line the wallpaper up with the screen pixels behind the panel.
        surfaceBrush.Offset({static_cast<float>(wallpaper->Origin().x - (px + margin)),
                             static_cast<float>(wallpaper->Origin().y - (py + margin))});
        auto effect = compositor.CreateEffectFactory(ydesk::MakeGlassEffect(o.blur * scale, o.saturation)).CreateBrush();
        effect.SetSourceParameter(L"source", surfaceBrush);
        auto glass = compositor.CreateSpriteVisual();
        glass.Size(size);
        glass.Brush(effect);
        panel.Children().InsertAtTop(glass);
        hrBackdrop = started ? S_OK : E_FAIL;
    }

    auto tint = compositor.CreateSpriteVisual();
    tint.Size(size);
    tint.Brush(compositor.CreateColorBrush(Argb(o.tint)));
    panel.Children().InsertAtTop(tint);

    // Gentle top sheen, like light falling on curved glass.
    auto sheenBrush = compositor.CreateLinearGradientBrush();
    sheenBrush.StartPoint({0.5f, 0});
    sheenBrush.EndPoint({0.5f, 1});
    sheenBrush.ColorStops().Append(compositor.CreateColorGradientStop(0.0f, Argb(0x26FFFFFF)));
    sheenBrush.ColorStops().Append(compositor.CreateColorGradientStop(0.45f, Argb(0x06FFFFFF)));
    sheenBrush.ColorStops().Append(compositor.CreateColorGradientStop(1.0f, Argb(0x00FFFFFF)));
    auto sheen = compositor.CreateSpriteVisual();
    sheen.Size(size);
    sheen.Brush(sheenBrush);
    panel.Children().InsertAtTop(sheen);

    // Light rim: brighter on top, faint on the sides, a cool glint below.
    auto rimBrush = compositor.CreateLinearGradientBrush();
    rimBrush.StartPoint({0.5f, 0});
    rimBrush.EndPoint({0.5f, 1});
    rimBrush.ColorStops().Append(compositor.CreateColorGradientStop(0.0f, Argb(0x80FFFFFF)));
    rimBrush.ColorStops().Append(compositor.CreateColorGradientStop(0.35f, Argb(0x24FFFFFF)));
    rimBrush.ColorStops().Append(compositor.CreateColorGradientStop(0.8f, Argb(0x14FFFFFF)));
    rimBrush.ColorStops().Append(compositor.CreateColorGradientStop(1.0f, Argb(0x50B9D4FF)));
    auto rimShape = compositor.CreateSpriteShape(rounded(0.75f * scale));
    rimShape.StrokeBrush(rimBrush);
    rimShape.StrokeThickness(1.2f * scale);
    auto rim = compositor.CreateShapeVisual();
    rim.Size(size);
    rim.Offset({m, m, 0});
    rim.Shapes().Append(rimShape);
    root.Children().InsertAtTop(rim);

    // Clicks outside the rounded panel go to whatever is underneath.
    HRGN region = CreateRoundRectRgn(margin - 1, margin - 1, pw - margin + 2, ph - margin + 2,
                                     static_cast<int>(2 * r) + 2, static_cast<int>(2 * r) + 2);
    if (o.region) SetWindowRgn(hwnd, region, FALSE);
    else DeleteObject(region);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);

    OSVERSIONINFOW version{sizeof(version)};
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    GetVersionExW(&version);
#pragma clang diagnostic pop
    wchar_t line[320];
    swprintf(line, 320, L"os=%lu.%lu label=%ls kind=%ls parent=%ls material=%ls hwnd=%p backdrop=0x%08X rect=%d,%d %dx%d scale=%.2f",
             version.dwMajorVersion, version.dwMinorVersion, o.label.c_str(), o.kind.c_str(), o.parent.c_str(), o.material.c_str(), hwnd, static_cast<unsigned>(hrBackdrop), px, py, pw, ph, scale);
    Log(o, line);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
