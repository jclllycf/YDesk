#include <windows.h>
#include "../src/win_key_routing.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <utility>
using ydesk::WinKeyRouting;

int wmain() {
    for (unsigned win : {WinKeyRouting::Left, WinKeyRouting::Right}) {
        unsigned bit = win == WinKeyRouting::Left ? 1u : 2u;
        for (bool ownStart : {false, true}) {
            WinKeyRouting route;
            auto press = route.Route(win, true, false, 0, false, ownStart);
            assert(!press.consume && press.winDown);
            // UIPI rejects the mask; focus crosses integrity levels before up.
            // No synthetic event is delivered. Real up must STILL pass.
            auto release = route.Route(win, false, false, bit, false, ownStart);
            assert(!release.consume && release.start == ownStart);
            for (unsigned letter = 'A'; letter <= 'Z'; ++letter) {
                auto r = route.Route(letter, true, false, 0, false, ownStart);
                assert(!r.consume && !r.winX && !r.start && !r.mask);
                assert(!route.Route(letter, false, false, 0, false, ownStart).consume);
            }
            for (unsigned letter : {'A','D','E','L','N','R','S'}) {
                route.Route(win, true, false, 0, false, ownStart);
                assert(!route.Route(letter, true, false, bit, false, ownStart).consume);
                auto r = route.Route(win, false, false, bit, false, ownStart);
                assert(!r.consume && !r.start);
            }
            for (bool winFirst : {false, true}) {
                route.Route(win, true, false, 0, false, ownStart);
                auto x = route.Route('X', true, false, bit, false, ownStart);
                assert(x.consume && x.winX);
                x = route.Route('X', true, false, bit, false, ownStart);
                assert(x.consume && !x.winX);
                if (winFirst) assert(!route.Route(win, false, false, bit, false, ownStart).consume);
                assert(route.Route('X', false, false, winFirst ? 0 : bit, false, ownStart).consume);
                if (!winFirst) assert(!route.Route(win, false, false, bit, false, ownStart).consume);
                assert(!route.Route('X', true, false, 0, false, ownStart).consume);
            }
            // The next key can arrive before the UI thread dispatches the Win+X menu.
            route.Route(win, true, false, 0, false, ownStart);
            assert(route.Route('X', true, false, bit, false, ownStart).winX);
            assert(route.Route('X', false, false, bit, false, ownStart).consume);
            for (unsigned char key : ydesk::kWinXRootAccessKeys) {
                if (!key) continue;
                auto choice = route.Route(key, true, false, bit, false, ownStart);
                assert(choice.consume && choice.menuKey == key && !choice.winX);
                auto repeat = route.Route(key, true, false, bit, false, ownStart);
                assert(repeat.consume && !repeat.menuKey);
                assert(route.Route(key, false, false, bit, false, ownStart).consume);
            }
            assert(route.Route('U', true, false, bit, false, ownStart).menuKey == 'U');
            assert(route.Route('U', false, false, bit, false, ownStart).consume);
            assert(route.Route(VK_ESCAPE, true, false, bit, false, ownStart).menuKey == VK_ESCAPE);
            assert(!route.Route('A', true, false, bit, true, ownStart).consume);
            assert(!route.Route('L', true, false, bit, false, ownStart).consume);
            auto releaseWin = route.Route(win, false, false, bit, false, ownStart);
            assert(!releaseWin.consume && !releaseWin.start);
            assert(route.Route(VK_ESCAPE, false, false, 0, false, ownStart).consume);
            assert(!route.Route('I', true, false, 0, false, ownStart).consume);
            // Win and X releases lost on another desktop: plain X recovers.
            route.Route(win, true, false, 0, false, ownStart);
            route.Route('X', true, false, bit, false, ownStart);
            assert(!route.Route('X', true, false, 0, false, ownStart).consume);
            assert(!route.Route('X', false, false, 0, false, ownStart).consume);
            // Full synthetic Win+X never calls YDesk's physical-key actions.
            for (auto event : {std::pair{win,true}, {unsigned('X'),true}, {unsigned('X'),false}, {win,false}}) {
                auto r = route.Route(event.first, event.second, true, bit, false, ownStart);
                assert(!r.consume && !r.start && !r.winX && !r.mask);
            }
        }
    }
    WinKeyRouting both;
    both.Route(WinKeyRouting::Left, true, false, 0, false, true);
    both.Route(WinKeyRouting::Right, true, false, 1, false, true);
    assert(!both.Route(WinKeyRouting::Left, false, false, 3, false, true).start);
    assert(both.Route(WinKeyRouting::Right, false, false, 2, false, true).start);
    WinKeyRouting mixed;
    unsigned rng = 0x59444B59;
    for (unsigned i = 0; i < 100000; ++i) {
        rng = rng * 1664525u + 1013904223u;
        unsigned key = (rng % 4) == 0 ? WinKeyRouting::Left : (rng % 4) == 1 ? WinKeyRouting::Right : 'X';
        auto r = mixed.Route(key, (rng & 8) != 0, (rng & 16) != 0, (rng >> 8) & 3, (rng & 32) != 0, (rng & 64) != 0);
        if (key == WinKeyRouting::Left || key == WinKeyRouting::Right) assert(!r.consume);
    }
    // Every Win+key, with and without Ctrl/Alt/Shift, either Windows key, either Start: YDesk takes
    // only plain Win+X and the status bar's keys (kStatusBarWinKeys, the list dock.h hands the hook);
    // everything else reaches Windows untouched, and no chord ever opens a Start.
    auto ydeskKey = [](unsigned key) {
        if (key == 'X') return true;
        for (unsigned k : ydesk::kStatusBarWinKeys)
            if (k == key) return true;
        return false;
    };
    unsigned combos = 0;
    for (unsigned win : {WinKeyRouting::Left, WinKeyRouting::Right}) {
        unsigned bit = win == WinKeyRouting::Left ? 1u : 2u;
        for (bool ownStart : {false, true}) {
            for (bool modifier : {false, true}) {
                for (unsigned key = 1; key < 256; ++key) {
                    if (key == WinKeyRouting::Left || key == WinKeyRouting::Right) continue;
                    WinKeyRouting route;
                    for (unsigned k : ydesk::kStatusBarWinKeys) route.Take(k);
                    if (ownStart) route.TakeLauncherKeys();
                    bool taken = !modifier && (ydeskKey(key) || (ownStart && (key == 'S' || key == 'C')));
                    auto press = route.Route(win, true, false, 0, modifier, ownStart);
                    auto down = route.Route(key, true, false, bit, modifier, ownStart);
                    auto repeat = route.Route(key, true, false, bit, modifier, ownStart);
                    auto up = route.Route(key, false, false, bit, modifier, ownStart);
                    auto release = route.Route(win, false, false, bit, modifier, ownStart);
                    assert(!press.consume && !release.consume && !release.start);
                    assert(down.consume == taken && down.winX == taken && (!taken || down.winKey == key));
                    assert(repeat.consume == taken && !repeat.winX && up.consume == taken && !up.winX);
                    assert(!down.start && !up.start);
                    ++combos;
                }
            }
        }
    }
    // The shortcuts by name (Windows 11 24H2/25H2): who answers each one now.
    struct Shortcut { char const* name; unsigned key; bool modifier; };
    Shortcut const shortcuts[] = {
        {"Win+A  Quick Settings", 'A', false}, {"Win+B  tray icons (in YDesk's bar; Enter = click, Menu key = its menu)", 'B', false},
        {"Win+C  Copilot", 'C', false}, {"Win+Ctrl+C  colour filters", 'C', true}, {"Win+D  desktop", 'D', false},
        {"Win+Alt+D  date and time", 'D', true}, {"Win+Ctrl+D  new virtual desktop", 'D', true}, {"Win+E  File Explorer", 'E', false},
        {"Win+G  Game Bar", 'G', false}, {"Win+Alt+R  record", 'R', true}, {"Win+H  voice typing", 'H', false},
        {"Win+I  Settings", 'I', false}, {"Win+K  Cast", 'K', false}, {"Win+Alt+K  microphone mute", 'K', true},
        {"Win+L  lock", 'L', false}, {"Win+M  minimise all", 'M', false}, {"Win+Shift+M  restore", 'M', true},
        {"Win+N  notifications and calendar", 'N', false}, {"Win+O  rotation lock", 'O', false}, {"Win+P  Project", 'P', false},
        {"Win+Ctrl+Q  Quick Assist", 'Q', true}, {"Win+R  Run", 'R', false}, {"Win+S  Search", 'S', false},
        {"Win+Shift+S  Snipping Tool", 'S', true}, {"Win+T  taskbar apps", 'T', false}, {"Win+U  Accessibility", 'U', false},
        {"Win+V  clipboard history (with pictures)", 'V', false}, {"Win+W  Widgets", 'W', false},
        {"Win+X  quick link menu (YDesk's look, Windows' items and letters)", 'X', false}, {"Win+Z  snap layouts", 'Z', false},
        {"Win+1..9  taskbar app N", '1', false}, {"Win+Shift/Ctrl/Alt+1..9", '1', true},
        {"Win+Space  next input language", VK_SPACE, false}, {"Win+Shift+Space  previous input language", VK_SPACE, true},
        {"Win+Ctrl+Space  last input language", VK_SPACE, true}, {"Win+.  emoji and symbols", VK_OEM_PERIOD, false},
        {"Win+;  emoji and symbols", VK_OEM_1, false}, {"Win+/  IME reconversion", VK_OEM_2, false}, {"Win+Tab  Task View", VK_TAB, false},
        {"Win+Ctrl+Left/Right  switch desktop", VK_LEFT, true}, {"Win+arrows  snap", VK_UP, false}, {"Win+Home  minimise others", VK_HOME, false},
        {"Win+,  peek at desktop", VK_OEM_COMMA, false}, {"Win+PrtScn  screenshot", VK_SNAPSHOT, false},
        {"Win+Ctrl+Shift+B  graphics reset", 'B', true}, {"Win+Ctrl+Enter  Narrator", VK_RETURN, true},
        {"Win+Ctrl+O  on-screen keyboard", 'O', true}, {"Win+Plus/Minus  Magnifier", VK_OEM_PLUS, false}, {"Win+Pause  System", VK_PAUSE, false},
    };
    unsigned windows = 0;
    for (auto const& s : shortcuts) {
        WinKeyRouting route;
        for (unsigned k : ydesk::kStatusBarWinKeys) route.Take(k);
        route.TakeLauncherKeys();
        route.Route(WinKeyRouting::Left, true, false, 0, s.modifier, true);
        bool ours = route.Route(s.key, true, false, 1, s.modifier, true).consume;
        windows += !ours;
        std::printf("  %-7s %s\n", ours ? "YDesk" : "Windows", s.name);
    }
    std::printf("%u key x modifier x Win-key x Start combinations checked; %u of %zu named shortcuts are Windows' own\n", combos, windows,
                sizeof(shortcuts) / sizeof(shortcuts[0]));
    std::puts("PASS: modifier edges, blocked mask, ordinary typing, shortcuts, Win+X, missing edges, injected events, dual Win; 100000 mixed events");
}

