// ==WindhawkMod==
// @id              y-winx-at-dock
// @name            Y Win+X at the Dock
// @description     Anchor the native Windows power-user menu above YDesk's Start tile; leave status and tray flyouts alone
// @version         0.2.0
// @author          Y Windows Desktop Customization
// @include         explorer.exe
// @architecture    x86-64
// @compilerOptions -luser32 -ladvapi32 -lole32 -loleaut32 -lruntimeobject
// ==/WindhawkMod==

// Original implementation using public user32 signatures. LauncherTipWnd is
// a researched Windows class name, not a copied menu implementation. No
// command lists, system object layouts or private symbol offsets are used.
// Candidate for Windows 11 26200 only; build success is not runtime approval.
#include <atomic>
#include <windhawk_utils.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Media.h>

namespace {
std::atomic<bool> unloading{false};
using Popup = BOOL(WINAPI*)(HMENU, UINT, int, int, int, HWND, const RECT*);
using PopupEx = BOOL(WINAPI*)(HMENU, UINT, int, int, HWND, LPTPMPARAMS);
Popup originalPopup = nullptr;
PopupEx originalPopupEx = nullptr;

bool Anchor(HWND owner, UINT& flags, int& x, int& y) {
    if (unloading.load()) return false;
    wchar_t cls[64]{};
    if (!GetClassNameW(owner, cls, ARRAYSIZE(cls)) || wcscmp(cls, L"LauncherTipWnd")) return false;
    HWND dock = FindWindowW(L"YDeskDock", L"YDesk Dock");
    if (!dock) return false;
    // A Dock on another monitor must not steal this monitor's menu.
    if (MonitorFromWindow(dock, MONITOR_DEFAULTTONEAREST) != MonitorFromPoint({x, y}, MONITOR_DEFAULTTONEAREST)) return false;
    HANDLE top = GetPropW(dock, MAKEINTATOM(0x5944));
    HANDLE start = GetPropW(dock, L"YDesk.StartAnchorX");
    if (!top || !start) return false;
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromWindow(dock, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
    int gap = MulDiv(8, GetDpiForWindow(dock), 96);
    int ax = static_cast<int>(reinterpret_cast<INT_PTR>(start));
    int ay = static_cast<int>(reinterpret_cast<INT_PTR>(top)) - gap;
    if (ax < monitor.rcWork.left || ax >= monitor.rcWork.right || ay <= monitor.rcWork.top || ay > monitor.rcMonitor.bottom) return false;
    flags &= ~(TPM_CENTERALIGN | TPM_RIGHTALIGN | TPM_VCENTERALIGN | TPM_BOTTOMALIGN);
    flags |= TPM_LEFTALIGN | TPM_BOTTOMALIGN;
    x = ax;
    y = ay;
    return true;
}

BOOL WINAPI PopupHook(HMENU menu, UINT flags, int x, int y, int reserved, HWND owner, const RECT* exclude) {
    bool anchored = Anchor(owner, flags, x, y);
    // The old top-bar exclusion rectangle no longer describes this anchor.
    return originalPopup(menu, flags, x, y, reserved, owner, anchored ? nullptr : exclude);
}
BOOL WINAPI PopupExHook(HMENU menu, UINT flags, int x, int y, HWND owner, LPTPMPARAMS params) {
    bool anchored = Anchor(owner, flags, x, y);
    return originalPopupEx(menu, flags, x, y, owner, anchored ? nullptr : params);
}

// 26200.9711 uses a XAML MenuFlyout, not LauncherTipWnd/TrackPopupMenu.
// The coroutine boundary is identified by Microsoft's public PDB. Its frame
// stays opaque: we only scope the existing ShowAt call, never inspect its data.
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using namespace winrt::Windows::UI::Xaml::Controls::Primitives;
thread_local bool insideWinX = false;
using Resume = void(__cdecl*)(void*);
Resume resumeOriginal = nullptr;
void __cdecl ResumeHook(void* frame) {
    struct Scope {
        bool previous = insideWinX;
        Scope() { insideWinX = true; }
        ~Scope() { insideWinX = previous; }
    } scope;
    resumeOriginal(frame);
}
using ShowAt = void(__cdecl*)(void*, DependencyObject const&, FlyoutShowOptions const&);
ShowAt showAtOriginal = nullptr;
void __cdecl ShowAtHook(void* self, DependencyObject const& target, FlyoutShowOptions const& options) {
    if (!insideWinX || unloading) { showAtOriginal(self, target, options); return; }
    // These are normal projected WinRT object references, matching the
    // compiler-emitted consume_IFlyoutBase5<MenuFlyout>::ShowAt signature.
    FlyoutShowOptions adjusted{nullptr};
    HWND dock = FindWindowW(L"YDeskDock", L"YDesk Dock");
    try {
        auto element = target.try_as<FrameworkElement>();
        if (dock && element && element.XamlRoot()) {
            HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
            HMONITOR monitor = MonitorFromWindow(dock, MONITOR_DEFAULTTONEAREST);
            if (tray && MonitorFromWindow(tray, MONITOR_DEFAULTTONEAREST) == monitor) {
                auto oldDpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
                RECT bounds{}; GetWindowRect(tray, &bounds);
                if (oldDpi) SetThreadDpiAwarenessContext(oldDpi);
                auto root = element.XamlRoot();
                auto offset = element.TransformToVisual(root.Content()).TransformPoint({0, 0});
                double scale = root.RasterizationScale();
                auto ax = reinterpret_cast<INT_PTR>(GetPropW(dock, L"YDesk.StartAnchorX"));
                auto ay = reinterpret_cast<INT_PTR>(GetPropW(dock, MAKEINTATOM(0x5944)));
                if (ax && ay && scale > 0) {
                    adjusted = FlyoutShowOptions{};
                    winrt::Windows::Foundation::Point point{
                        static_cast<float>((ax - bounds.left) / scale - offset.X),
                        static_cast<float>((ay - bounds.top) / scale - offset.Y - 8)};
                    adjusted.Position(winrt::box_value(point).as<winrt::Windows::Foundation::IReference<winrt::Windows::Foundation::Point>>());
                    adjusted.Placement(FlyoutPlacementMode::TopEdgeAlignedLeft);
                    if (options) adjusted.ShowMode(options.ShowMode());
                    auto const& flyout = *reinterpret_cast<MenuFlyout const*>(self);
                    flyout.ShouldConstrainToRootBounds(false);
                    // Numeric diagnostics only, readable without automating UI.
                    SetPropW(dock, L"YDesk.WinX.AnchorX", reinterpret_cast<HANDLE>(ax));
                    SetPropW(dock, L"YDesk.WinX.AnchorY", reinterpret_cast<HANDLE>(ay - MulDiv(8, GetDpiForWindow(dock), 96)));
                    SetPropW(dock, L"YDesk.WinX.Applied", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(GetTickCount64())));
                }
            }
        }
    } catch (...) { adjusted = nullptr; }
    showAtOriginal(self, target, adjusted ? adjusted : options);
}
bool HookModernMenu(HMODULE module) {
    if (!module) return false;
    WindhawkUtils::SYMBOL_HOOK hooks[] = {
        {{L"winrt::Taskbar::implementation::ContextMenus::ShowStartButtonContextMenuAsync$_ResumeCoro$1"}, &resumeOriginal, ResumeHook},
        {{L"?ShowAt@?$consume_Windows_UI_Xaml_Controls_Primitives_IFlyoutBase5@UMenuFlyout@Controls@Xaml@UI@Windows@winrt@@@impl@winrt@@QEBA@AEBUDependencyObject@Xaml@UI@Windows@3@AEBUFlyoutShowOptions@Primitives@Controls@5673@@Z"}, &showAtOriginal, ShowAtHook},
    };
    WH_HOOK_SYMBOLS_OPTIONS options{sizeof(options), nullptr, TRUE, L""};
    return WindhawkUtils::HookSymbols(module, hooks, ARRAYSIZE(hooks), &options);
}
std::atomic<bool> modernHooked{false};
decltype(&LoadLibraryExW) loadOriginal;
HMODULE WINAPI LoadHook(LPCWSTR path, HANDLE file, DWORD flags) {
    auto module = loadOriginal(path, file, flags);
    if (!unloading && module && module == GetModuleHandleW(L"Taskbar.View.dll") && !modernHooked.exchange(true)) {
        bool success = HookModernMenu(module);
        if (success) Wh_ApplyHookOperations();
        SetPropW(FindWindowW(L"YDeskDock", L"YDesk Dock"), L"YDesk.WinX.HookReady", reinterpret_cast<HANDLE>(success ? 2 : -1));
    }
    return module;
}
}  // namespace

BOOL Wh_ModInit() {
    wchar_t build[24]{};
    DWORD bytes = sizeof(build);
    DWORD revision = 0, revisionBytes = sizeof(revision);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber",
                     RRF_RT_REG_SZ, nullptr, build, &bytes) != ERROR_SUCCESS || wcscmp(build, L"26200") ||
        RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR",
                     RRF_RT_REG_DWORD, nullptr, &revision, &revisionBytes) != ERROR_SUCCESS || revision != 9711) {
        Wh_Log(L"Unsupported Windows build; native Win+X unchanged.");
        return FALSE;
    }
    HMODULE user = GetModuleHandleW(L"user32.dll");
    if (!user) return FALSE;
    auto popup = reinterpret_cast<void*>(GetProcAddress(user, "TrackPopupMenu"));
    auto popupEx = reinterpret_cast<void*>(GetProcAddress(user, "TrackPopupMenuEx"));
    if (!popup || !popupEx) return FALSE;
    if (!Wh_SetFunctionHook(popup, reinterpret_cast<void*>(PopupHook), reinterpret_cast<void**>(&originalPopup)) ||
        !Wh_SetFunctionHook(popupEx, reinterpret_cast<void*>(PopupExHook), reinterpret_cast<void**>(&originalPopupEx))) return FALSE;
    if (auto module = GetModuleHandleW(L"Taskbar.View.dll")) {
        modernHooked = true;
        if (!HookModernMenu(module)) return FALSE;
    }
    auto loader = GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "LoadLibraryExW");
    return loader && Wh_SetFunctionHook(reinterpret_cast<void*>(loader), reinterpret_cast<void*>(LoadHook), reinterpret_cast<void**>(&loadOriginal));
}
void Wh_ModAfterInit() {
    if (resumeOriginal && showAtOriginal) SetPropW(FindWindowW(L"YDeskDock", L"YDesk Dock"), L"YDesk.WinX.HookReady", reinterpret_cast<HANDLE>(2));
}
void Wh_ModBeforeUninit() { unloading.store(true); }
void Wh_ModUninit() {}
