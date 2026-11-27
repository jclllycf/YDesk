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
# The in-host glass uses a readable card until its own backdrop has arrived.
$find = 'bool ready = g_target == Target::ShellExperienceHost ? true : !s.noCapture;'
if (-not $text.Contains($find)) { throw 'Win+N card colour line not found in the generated mod' }
$text = $text.Replace($find, 'bool ready = g_target == Target::ShellExperienceHost ? s.wallpaper && s.wallpaper->Bitmap() : !s.noCapture;')
# The theme rule that gave Win+N's two cards a readable grey "until the external background is ready" would put that grey
# back every time Windows rebuilds the cards (the grey ghost while the panel slides out): clear instead.
$rule = 'L"Background:=<SolidColorBrush Color=\"#E82E2E34\"/>", L"CornerRadius=26"'
if (-not $text.Contains($rule)) { throw 'Win+N card theme rule not found in the generated mod' }
$text = $text.Replace($rule, 'L"Background:=<SolidColorBrush Color=\"#01101010\"/>", L"CornerRadius=26"')
# Win+N: the sandbox cannot capture the screen, so the glass the mod draws inside the panel refracts a picture YDesk keeps for it
# (native/ydesk/src/backdrop_snapshot.h), loaded at each opening as the wallpaper's still. The glass is then part of the panel:
# it slides, fades and closes with Windows' own animation, as Quick Settings' does.
$find = 'void ApplyBeacon() {'
if (-not $text.Contains($find)) { throw 'ApplyBeacon not found in the generated mod' }
$text = $text.Replace($find, [IO.File]::ReadAllText((Join-Path $standalone 'snapshot_loader.inc.cpp')) + "`n" + $find)
$find = '    s.noCapture = true;  // (no glass can be drawn here: YDesk draws it, or the cards carry the material)'
if (-not $text.Contains($find)) { throw 'ApplyBeacon body marker not found' }
$text = $text.Replace($find, $find + "`n    YDeskLoadBackdropSnapshot();`n    YDeskLiveProbeStart();")
# ReadBackdrop (the screen read the sandbox is refused: the glass always came out "dark") reads the picture instead, so the
# glass dims over a bright backdrop and clears over a dark one as it does everywhere else in YDesk.
$find = 'inline Backdrop ReadBackdrop(RECT r) {'
if (-not $text.Contains($find)) { throw 'ReadBackdrop not found in the generated mod' }
$text = $text.Replace($find, [IO.File]::ReadAllText((Join-Path $standalone 'snapshot_early.inc.cpp')) + "`n" + [IO.File]::ReadAllText((Join-Path $standalone 'materials.inc.cpp')) + "`n" + $find + "`n    { Backdrop fromPicture; if (YDeskSnapshotBackdrop(r, fromPicture)) return fromPicture; }")
# Win+N's glass material: each material is its own function (modules/control-center/standalone/materials.inc.cpp), chosen by YDesk
# ([skin] notificationmaterial); the frosted look of this mod's first version is kept there as a material, apart from the jelly one.
$find = '        style.radius = host.radius;'
if (-not $text.Contains($find)) { throw 'piece style line not found in the generated mod' }
$text = $text.Replace($find, $find + "`n        if (g_target == Target::ShellExperienceHost) style = ydesk::NotificationMaterialStyle(ydesk::YDeskNotificationMaterial(), host.radius);")
# Quick Settings, too, refracts the picture YDesk keeps (the windows behind it as well as the wallpaper), not only the wallpaper.
$find = '    } else {' + "`n" + '        QuickSettingsAtAnchor();' + "`n" + '        if (window) GetWindowRect(window, &column);'
if (-not $text.Contains($find)) { throw 'Shown anchor line not found in the generated mod' }
# (Not as its wallpaper: that stopped Quick Settings' live wallpaper capture, a frozen backdrop. Only for windows with no live frame.)
$text = $text.Replace($find, $find.Replace('        QuickSettingsAtAnchor();', "        QuickSettingsAtAnchor();`n        YDeskLoadBackdropSnapshot(); YDeskLiveProbeStart();"))
# The glass brushes sample WallpaperSource::Surface() (a composition surface), which UseStill leaves alone (it only sets the
# Direct2D bitmap): the picture is drawn into that same surface, resized to it, so the brushes already made see it.
$find = "        Stop();`n        m_bitmap = bitmap;`n        m_origin = origin;"
if (-not $text.Contains($find)) { throw 'UseStill not found in the generated mod' }
$text = $text.Replace($find, $find + @'

        if (bitmap && m_surface) {
            auto pixels = bitmap->GetPixelSize();
            auto have = m_surface.SizeInt32();
            if (have.Width != static_cast<int>(pixels.width) || have.Height != static_cast<int>(pixels.height))
                m_surface.Resize({static_cast<int>(pixels.width), static_cast<int>(pixels.height)});
            m_gpu.Paint(m_surface, [&](ID2D1DeviceContext* dc) { dc->DrawBitmap(bitmap.get()); });
        }
'@)
# The mod kept the glass pieces of Win+N hidden ("YDesk draws the glass", the window of notification_glass.h): now they are the glass.
$find = 'p.frame.IsVisible(visible && g_target != Target::ShellExperienceHost);'
if (-not $text.Contains($find)) { throw 'piece visibility line not found in the generated mod' }
$text = $text.Replace($find, 'p.frame.IsVisible(visible);')
$find = '        if (g_target == Target::ShellExperienceHost) piece->glass->SetOffscreen(true);'
if (-not $text.Contains($find)) { throw 'Off-screen notification layout marker not found' }
$text = $text.Replace($find, '')
# Win+N's look (how much its glass dims, light or dark) is read where the panel is, from the picture. The mod read it from a strip
# just left of the controls because, on the live screen, the area under the controls shows the panel itself; for Win+N that strip
# lies over whatever is left of the panel (a white window there dimmed the glass to grey over a coloured wallpaper).
$find = '    RECT strip{all.left - 60, all.top, all.left - 24, all.bottom};  // (past the glass''s soft shadow)'
if (-not $text.Contains($find)) { throw 'Relook strip line not found in the generated mod' }
$text = $text.Replace($find, $find + "`n    strip = all;  // (read under the panel, from YDesk's picture of what is behind it: it has no panel in it)")
# Win+N's glass refracts YDesk's picture only. The mod also drew each window behind the panel as a layer of its own (as in Quick
# Settings, where they are live captures); the sandbox can capture none of them, so with windows behind (05:25: Claude, Steam,
# "behind 3 (0 with a picture)") those empty layers covered the picture and the cards went flat grey. The picture already has them.
$find = '        piece->glass = std::make_unique<ydesk::LiquidGlass>(*State().gpu, *State().wallpaper, State().behind.get(), style, s);'
if (-not $text.Contains($find)) { throw 'glass piece creation line not found' }
$text = $text.Replace($find, $find + "`n        piece->glass->SetWallpaperOnly(true);")
# Light or dark and the colour behind are read, like the dimming, from YDesk's picture of what is under the panel (kept current from the
# live feed while open): Win+N's sandbox read the screen as black (always "dark"), Quick Settings read a strip beside itself.
$find = '    StretchBlt(dc, 0, 0, n, n, screen, rect.left, rect.top, w, h, SRCCOPY);'
if (-not $text.Contains($find)) { throw 'SampleColour screen read not found in the generated mod' }
$text = $text.Replace($find, $find + @'

    if (!ydesk::g_snapPixels.empty() && bits) {
        auto const& head = ydesk::g_snapHead;
        auto* to = static_cast<uint32_t*>(bits);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++) {
                long x = std::clamp<long>(rect.left + w * (2 * i + 1) / (2 * n), head.x, head.x + head.w - 1) - head.x;
                long y = std::clamp<long>(rect.top + h * (2 * j + 1) / (2 * n), head.y, head.y + head.h - 1) - head.y;
                to[j * n + i] = *reinterpret_cast<uint32_t const*>(ydesk::g_snapPixels.data() + (static_cast<size_t>(y) * head.w + x) * 4);
            }
    }
'@)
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
$prevEap = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
& $cxx --target=x86_64-w64-mingw32 -std=c++23 -O2 -shared -static -DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -D_WIN32_IE=0x0A00 `
    -DNTDDI_VERSION=0x0A000008 -D__USE_MINGW_ANSI_STDIO=0 -DYDESK_CONTROL_CENTER_STANDALONE -DWH_MOD '-DWH_MOD_ID=L\"ydesk-control-center\"' '-DWH_MOD_VERSION=L\"0.3.0\"' `
    -Wno-everything -I (Join-Path $mh 'include') -include (Join-Path $standalone 'windhawk_api.h') `
    -x c++ $unit -x none $objs -o $dll @libs 2>&1 | Tee-Object -Variable log | Select-Object -Last 40 | Out-Host
$ccCode = $LASTEXITCODE
$ErrorActionPreference = $prevEap
if ($ccCode -ne 0 -or -not (Test-Path $dll)) { throw 'Control Center standalone compilation failed.' }
Get-FileHash -LiteralPath $dll | Out-Host
