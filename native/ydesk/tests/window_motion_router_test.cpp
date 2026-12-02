#include "../src/window_motion_router.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <future>

using namespace ydesk;
constexpr UINT kForwarded = WM_APP + 101;
static UINT forwardCount{};
static WPARAM forwardKind{};
static LPARAM forwardPayload = -1;
static LRESULT CALLBACK FixtureProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    if (message == kForwarded) { ++forwardCount; forwardKind = w; forwardPayload = l; return 0; }
    return DefWindowProcW(hwnd, message, w, l);
}
static bool Same(RECT a, RECT b) { return EqualRect(&a, &b) != FALSE; }
struct Compact {
    HWND window;
    std::array<SHORT, 4> rect{1346, -70, 1412, 2};
    std::array<unsigned char, 16> guard;
    explicit Compact(HWND h) : window(h) { guard.fill(0xA7); }
};
struct Native {
    HWND window;
    RECT rect{100, -70, 140, 2};
    std::array<unsigned char, 16> guard;
    explicit Native(HWND h) : window(h) { guard.fill(0xD3); }
};
static LRESULT Send(WindowMotionRouter const& router, UINT message, void* packet, WPARAM kind = HSHELL_GETMINRECT) {
    DWORD_PTR result{};
    assert(SendMessageTimeoutW(router.Window(), message, kind, reinterpret_cast<LPARAM>(packet), SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &result));
    return static_cast<LRESULT>(result);
}
static RECT ReadCompact(Compact const& packet) {
    return {packet.rect[0], packet.rect[1], packet.rect[2], packet.rect[3]};
}
static void Pump() {
    MSG msg{}; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
}

int wmain() {
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.hInstance = instance; wc.lpszClassName = L"YDeskMotionRouterTest"; wc.lpfnWndProc = FixtureProc;
    assert(RegisterClassW(&wc));
    const HWND source = CreateWindowW(wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 640, 420, nullptr, nullptr, instance, nullptr);
    const HWND owned = CreateWindowW(wc.lpszClassName, L"", WS_POPUP, 0, 0, 100, 100, source, nullptr, instance, nullptr);
    const HWND unmatched = CreateWindowW(wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, nullptr, nullptr, instance, nullptr);
    assert(source && owned && unmatched && !IsWindowVisible(source) && !IsWindowVisible(owned));
    const DWORD pid = GetCurrentProcessId();
    const UINT shellMessage = RegisterWindowMessageW(L"SHELLHOOK");
    WindowMotionRouter router;
    assert(router.Start(source, kForwarded));
    assert(router.Start(source, kForwarded));
    assert(router.Window() && !IsWindowVisible(router.Window()));
    assert(GetWindowThreadProcessId(router.Window(), nullptr) != GetCurrentThreadId());

    const RECT anchor{1300, 1530, 1352, 1582}, other{1400, 1530, 1452, 1582};
    Compact beforePublish(source); const auto before = beforePublish.rect;
    assert(Send(router, shellMessage, &beforePublish) == 0 && beforePublish.rect == before);
    assert(router.Publish({{source, pid, anchor}}));
    Compact compact(source); const auto compactGuard = compact.guard;
    assert(Send(router, shellMessage, &compact) == TRUE && Same(ReadCompact(compact), anchor));
    assert(compact.guard == compactGuard);
    Native native(source); const auto nativeGuard = native.guard;
    assert(Send(router, shellMessage, &native) == TRUE && Same(native.rect, anchor));
    assert(native.guard == nativeGuard);
    puts("PASS dedicated hidden thread answers compact/native packets without overwriting their tails");

    // Settings owns its geometry but still uses the Dock's animation target.
    wc.lpszClassName = kSettingsWindowClass;
    assert(RegisterClassW(&wc));
    HWND settings = CreateWindowW(wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 600, 400, nullptr, nullptr, instance, nullptr);
    assert(settings && SetWindowRgn(settings, CreateRoundRectRgn(0, 0, 600, 400, 24, 24), FALSE));
    assert(SetWindowRgn(unmatched, CreateRoundRectRgn(0, 0, 100, 100, 12, 12), FALSE));
    assert(router.Publish({{settings, pid, anchor}, {unmatched, pid, anchor}}));
    Native settingsPacket(settings), shapedPacket(unmatched);
    auto untouched = shapedPacket.rect;
    assert(Send(router, shellMessage, &settingsPacket) == TRUE && Same(settingsPacket.rect, anchor));
    assert(Send(router, shellMessage, &shapedPacket) == 0 && Same(shapedPacket.rect, untouched));
    DestroyWindow(settings);
    assert(router.Publish({{source, pid, anchor}}));
    puts("PASS Settings uses its Dock animation target; unrelated custom regions keep their own routing");

    Compact ownedPacket(owned);
    assert(Send(router, shellMessage, &ownedPacket) == TRUE && Same(ReadCompact(ownedPacket), anchor));
    Compact noMatch(unmatched); const auto noMatchBefore = noMatch.rect;
    assert(Send(router, shellMessage, &noMatch) == 0 && noMatch.rect == noMatchBefore);
    assert(router.Publish({{source, pid + 1, anchor}}));
    Compact stale(source);
    assert(Send(router, shellMessage, &stale) == 0 && stale.rect == before);
    assert(router.Publish({{source, pid, anchor}}));
    assert(Send(router, shellMessage, nullptr) == 0);
    assert(Send(router, shellMessage, reinterpret_cast<void*>(1)) == 0);
    puts("PASS owned windows resolve through owner; unmatched/stale PID/invalid packets stay unchanged");

    // The main thread owns the test windows, just as the Dock owns its UI. It
    // deliberately stops pumping while another sender waits on the router.
    auto whileUiBlocked = std::async(std::launch::async, [&] {
        const auto start = std::chrono::steady_clock::now();
        Compact packet(source);
        const auto answer = Send(router, shellMessage, &packet, HSHELL_GETMINRECT | 0x8000);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        return answer == TRUE && Same(ReadCompact(packet), anchor) && ms < 250;
    });
    Sleep(700);
    assert(whileUiBlocked.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready);
    assert(whileUiBlocked.get());
    puts("PASS shell reply remains below 250 ms while UI-owner thread does not pump for 700 ms");

    auto concurrentReader = std::async(std::launch::async, [&] {
        for (int i = 0; i < 200; ++i) {
            Compact packet(source);
            if (Send(router, shellMessage, &packet) != TRUE) return false;
            const RECT value = ReadCompact(packet);
            if (!Same(value, anchor) && !Same(value, other)) return false;
        }
        return true;
    });
    for (int i = 0; i < 200; ++i) assert(router.Publish({{source, pid, i % 2 ? anchor : other}}));
    assert(concurrentReader.get());
    puts("PASS concurrent publications expose complete immutable snapshots");

    Pump(); const UINT priorForwards = forwardCount;
    assert(Send(router, shellMessage, reinterpret_cast<void*>(0x1234), HSHELL_WINDOWACTIVATED) == 0);
    Pump();
    assert(forwardCount == priorForwards + 1 && forwardKind == HSHELL_WINDOWACTIVATED && forwardPayload == 0);
    puts("PASS non-minrect events asynchronously forward only their event code");

    const HWND firstRouter = router.Window();
    router.Stop(); assert(!router.Window() && !IsWindow(firstRouter));
    router.Stop();
    assert(router.Start(source, kForwarded));
    assert(router.Publish({{source, pid, anchor}}));
    Compact afterRestart(source);
    assert(Send(router, shellMessage, &afterRestart) == TRUE && Same(ReadCompact(afterRestart), anchor));
    assert(router.Publish({}));
    Compact cleared(source);
    assert(Send(router, shellMessage, &cleared) == 0 && cleared.rect == before);
    router.Stop();
    {
        WindowMotionRouter second;
        assert(second.Start());
        assert(second.Publish({{unmatched, pid, anchor}}));
        DestroyWindow(unmatched);
        Compact destroyed(unmatched);
        assert(Send(second, shellMessage, &destroyed) == 0 && destroyed.rect == before);
    }
    DestroyWindow(owned); DestroyWindow(source);
    puts("PASS stop/restart/destructor cleanup and disappeared target rejection; no windows were shown");
}
