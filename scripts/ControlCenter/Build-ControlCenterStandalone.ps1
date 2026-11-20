# Builds the YDesk Control Center mod (Windows' own Quick Settings / Notification Center with YDesk's glass and
# motion, running inside the shell hosts) as a plain DLL that needs no Windhawk: the mod source is generated as for
# Windhawk (Build-ControlCenterMod.ps1 -GenerateOnly), the small Windhawk API it uses is replaced by
# modules/control-center/standalone/windhawk_api.h (MinHook), and entry.inc.cpp starts it. Compiled with the
# project's own LLVM-mingw. Output: <OutDir>\ydesk-control-center.dll. Nothing is installed or injected.
#   -SourceRoot: a folder holding modules/control-center, scripts/ControlCenter and scripts/NativeDock (default: this
#                repository; a `git archive HEAD` copy builds exactly the committed sources).
#   -EngineSource: the folder with the glass engine headers (default: SourceRoot's engine-frozen-2026-11-15).
param([string]$SourceRoot, [string]$EngineSource, [string]$OutDir)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if (-not $SourceRoot) { $SourceRoot = $root }
$SourceRoot = [IO.Path]::GetFullPath($SourceRoot)
if (-not $EngineSource) { $EngineSource = Join-Path $SourceRoot 'modules/control-center/engine-frozen-2026-11-15' }
if (-not $OutDir) { $OutDir = Join-Path $root '.local/control-center-standalone' }
$out = (New-Item -ItemType Directory -Force -Path $OutDir).FullName
$compiler = if ($env:YDESK_LLVM_MINGW) { $env:YDESK_LLVM_MINGW } else { Join-Path $root '.tools/llvm-mingw' }
$cxx = Join-Path $compiler 'bin/clang++.exe'; $cc = Join-Path $compiler 'bin/clang-20.exe'
if (!(Test-Path -LiteralPath $cxx)) { throw 'Set YDESK_LLVM_MINGW to the project LLVM-mingw toolchain.' }

& (Join-Path $SourceRoot 'scripts/ControlCenter/Build-ControlCenterMod.ps1') -GenerateOnly -EngineSource $EngineSource -OutDir (Join-Path $out 'gen') | Out-Host
$generated = Join-Path $out 'gen/ydesk-control-center.wh.cpp'
$standalone = Join-Path $root 'modules/control-center/standalone'
$unit = Join-Path $out 'ydesk-control-center.standalone.cpp'
$text = [IO.File]::ReadAllText($generated)
# Win+N's native cards are clear from the first frame (never Windows' own grey while YDesk's glass comes up).
$find = 'bool ready = g_target == Target::ShellExperienceHost ? s.ydeskGlass : !s.noCapture;'
if (-not $text.Contains($find)) { throw 'Win+N card colour line not found in the generated mod' }
$text = $text.Replace($find, 'bool ready = g_target == Target::ShellExperienceHost ? true : !s.noCapture;')
# The theme rule that gave Win+N's two cards a readable grey "until the external background is ready" would put that grey
# back every time Windows rebuilds the cards (the grey ghost while the panel slides out): clear instead.
$rule = 'L"Background:=<SolidColorBrush Color=\"#E82E2E34\"/>", L"CornerRadius=26"'
if (-not $text.Contains($rule)) { throw 'Win+N card theme rule not found in the generated mod' }
$text = $text.Replace($rule, 'L"Background:=<SolidColorBrush Color=\"#01101010\"/>", L"CornerRadius=26"')
# Win+N: the glass is drawn by YDesk in its own window from the cards' positions this mod writes. While Windows slides the
# panel in and out those positions must be where the cards are now, not where they will rest: the horizontal part of
# what TransformToVisual says over the layout position is added, and they are written every frame while the panel is up.
$find = '                float scale = panel.XamlRoot() ? static_cast<float>(panel.XamlRoot().RasterizationScale()) : 1.0f;'
if (-not $text.Contains($find)) { throw 'WriteCards marker not found' }
$text = $text.Replace($find, $find + @'

                float slideDx = 0;
                try {
                    auto at = Locate(panel);
                    auto moved = panel.TransformToVisual(nullptr).TransformPoint({0, 0});
                    slideDx = (moved.X - at.pos.x) * scale;
                    if (!(std::fabs(slideDx) < 1200.0f)) slideDx = 0;
                    static int traced = 0;
                    if (std::fabs(slideDx) > 0.5f && traced++ < 40) ydesk::Log(L"YDesk: Win+N slide dx %.1f px", slideDx);
                } catch (...) {}
'@)
$find = 'p->x, p->y, p->w, p->h, h->radius * scale);'
if (-not $text.Contains($find)) { throw 'WriteCards line not found' }
$text = $text.Replace($find, 'p->x + slideDx, p->y, p->w, p->h, h->radius * scale);')
$find = '    if (following) WriteCards(s->shown);'
if (-not $text.Contains($find)) { throw 'Tick write marker not found' }
$text = $text.Replace($find, '    if (following || (g_target == Target::ShellExperienceHost && s->shown)) WriteCards(s->shown);')
# Win+N: when the panel loses the keyboard (Windows then closes it) its content fades out in 140 ms, together with YDesk's
# glass (notification_glass.h), instead of sliding away without it. It is back at the next opening.
$sig = 'void YDeskOnElementAdded(winrt::Windows::UI::Xaml::FrameworkElement const& element, PCWSTR type) {'
if (-not $text.Contains($sig)) { throw 'YDeskOnElementAdded not found in the generated mod' }
$fadeCode = @'
#include <winrt/Windows.UI.Core.h>
static thread_local bool t_activationHooked = false;
static thread_local winrt::Windows::UI::Xaml::DispatcherTimer t_fadeTimer{nullptr};
static thread_local ULONGLONG t_fadeStart = 0;
static void YDeskContentFade(bool out) {
    try {
        auto window = winrt::Windows::UI::Xaml::Window::Current();
        auto content = window ? window.Content() : nullptr;
        if (!content) return;
        if (!out) { if (t_fadeTimer) t_fadeTimer.Stop(); content.Opacity(1.0); return; }
        t_fadeStart = GetTickCount64();
        if (!t_fadeTimer) {
            t_fadeTimer = winrt::Windows::UI::Xaml::DispatcherTimer();
            t_fadeTimer.Interval(std::chrono::milliseconds(16));
            t_fadeTimer.Tick([](auto const&, auto const&) {
                try {
                    auto w = winrt::Windows::UI::Xaml::Window::Current();
                    auto c = w ? w.Content() : nullptr;
                    double t = (GetTickCount64() - t_fadeStart) / 140.0;
                    if (!c || t >= 1.0) { if (c) c.Opacity(0.0); t_fadeTimer.Stop(); return; }
                    c.Opacity(1.0 - t * t);
                } catch (...) {}
            });
        }
        t_fadeTimer.Start();
    } catch (...) {}
}
static void YDeskHookActivation() {
    if (g_target != Target::ShellExperienceHost) return;
    YDeskContentFade(false);
    if (t_activationHooked) return;
    try {
        auto window = winrt::Windows::UI::Xaml::Window::Current();
        if (!window) return;
        t_activationHooked = true;
        window.Activated([](auto const&, winrt::Windows::UI::Core::WindowActivatedEventArgs const& args) {
            YDeskContentFade(args.WindowActivationState() == winrt::Windows::UI::Core::CoreWindowActivationState::Deactivated);
        });
        ydesk::Log(L"YDesk: Win+N content fades out when the panel loses the keyboard");
    } catch (...) {}
}
'@
$text = $text.Replace($sig, $fadeCode + "`n" + $sig + "`n    YDeskHookActivation();")
[IO.File]::WriteAllText($unit, ($text + "`n`n" + [IO.File]::ReadAllText((Join-Path $standalone 'entry.inc.cpp'))))

$mh = Join-Path $root 'native/inject/third_party/minhook'
$objs = @()
foreach ($c in 'src\buffer.c', 'src\hook.c', 'src\trampoline.c', 'src\hde\hde64.c') {
    $o = Join-Path $out ('mh-' + [IO.Path]::GetFileNameWithoutExtension($c) + '.o')
    & $cc --target=x86_64-w64-mingw32 -O2 -c (Join-Path $mh $c) -I (Join-Path $mh 'include') -I (Join-Path $mh 'src') -o $o
    if ($LASTEXITCODE) { throw "minhook: $c" }
    $objs += $o
}
$dll = Join-Path $out 'ydesk-control-center.dll'
$libs = '-lcomctl32', '-lole32', '-loleaut32', '-lruntimeobject', '-lshlwapi', '-ld3d11', '-ld2d1', '-ldxgi', '-ldwrite', '-ldwmapi', '-lwindowscodecs', '-luuid', '-lshell32', '-lgdi32', '-luser32', '-ladvapi32', '-lversion'
& $cxx --target=x86_64-w64-mingw32 -std=c++23 -O2 -shared -static -DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -D_WIN32_IE=0x0A00 `
    -DNTDDI_VERSION=0x0A000008 -D__USE_MINGW_ANSI_STDIO=0 -DWH_MOD '-DWH_MOD_ID=L"ydesk-control-center"' '-DWH_MOD_VERSION=L"0.3.0"' `
    -Wno-everything -I (Join-Path $mh 'include') -include (Join-Path $standalone 'windhawk_api.h') `
    -x c++ $unit -x none $objs -o $dll @libs 2>&1 | Tee-Object -Variable log | Select-Object -Last 40 | Out-Host
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $dll)) { throw 'Control Center standalone compilation failed.' }
Get-FileHash -LiteralPath $dll | Out-Host
