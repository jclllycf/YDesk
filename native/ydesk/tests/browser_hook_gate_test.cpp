// No desktop hooks, browser UI, or simulated input. Exercise the actual
// demand / wake protocol with synthetic handles on both sides.
#include "../src/browser_tab_wheel.h"
#include <cassert>
#include <cstdio>
#include <cstdint>

namespace ydesk {
struct BrowserTabWheelTest {
    static void Run() {
        BrowserTabWheel::HookGate gate;
        assert(gate.wake);
        auto wake = gate.wake.get();
        unsigned started = 0, stopped = 0;
        auto install = [&] { return reinterpret_cast<HHOOK>(static_cast<uintptr_t>(++started)); };
        auto remove = [&](HHOOK hook) { assert(hook); ++stopped; };
        auto failed = []() -> HHOOK { return nullptr; };
        auto sync = [&](bool held = false, bool renew = false) {
            return gate.Sync(held, renew, install, remove);
        };
        assert(sync() == INFINITE);
        for (int i = 0; i < 10000; ++i) assert(!gate.Request(false));
        assert(WaitForSingleObject(wake, 0) == WAIT_TIMEOUT && !started);

        // A request arriving before the pump must survive until it starts.
        // It cannot authorize publication before the hook is in place.
        assert(!gate.Request(true));
        assert(WaitForSingleObject(wake, 0) == WAIT_OBJECT_0);
        assert(gate.Sync(false, false, failed, remove) == 1000);
        assert(WaitForSingleObject(wake, 0) == WAIT_TIMEOUT);
        assert(sync(false, true) == 15000);
        assert(gate.Request(true) && started == 1 && stopped == 0);
        assert(sync(false, true) == 15000 && started == 2 && stopped == 1);
        assert(gate.Sync(false, true, failed, remove) == 15000);
        assert(gate.Request(true) && stopped == 1);

        // A consumed middle press retains the same hook across a foreground
        // switch, even across the renewal interval. Release wakes the pump.
        assert(!gate.Request(false));
        assert(WaitForSingleObject(wake, 0) == WAIT_OBJECT_0);
        assert(sync(true) == 15000 && sync(true, true) == 15000);
        assert(started == 2 && stopped == 1);
        SetEvent(wake);
        assert(WaitForSingleObject(wake, 0) == WAIT_OBJECT_0);
        assert(sync() == INFINITE && stopped == 2);

        // Coalesced changes always reconcile to the most recent state.
        assert(!gate.Request(true));
        assert(!gate.Request(false));
        assert(WaitForSingleObject(wake, 0) == WAIT_OBJECT_0);
        assert(sync() == INFINITE && started == 2);
        assert(WaitForSingleObject(wake, 0) == WAIT_TIMEOUT);

        winrt::handle parked{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
        assert(parked);
        std::jthread pump([&](std::stop_token stop) {
            std::stop_callback cancel(stop, [wake] { SetEvent(wake); });
            for (;;) {
                assert(WaitForSingleObject(wake, 3000) == WAIT_OBJECT_0);
                if (stop.stop_requested()) break;
                if (sync() == INFINITE) SetEvent(parked.get());
            }
            gate.Close(remove);
        });
        for (int i = 0; i < 100; ++i) {
            assert(gate.Request(true));
            assert(!gate.Request(false));
            assert(WaitForSingleObject(parked.get(), 3000) == WAIT_OBJECT_0);
        }
        assert(gate.Request(true));
        pump.request_stop();
        pump.join();
        assert(started == 103 && stopped == started && !gate.hook && !gate.wanted);
        puts("PASS browser-only hook, no idle wake, delayed start, retry, renewal, middle release, 100 switches and shutdown");
    }
};
}

int wmain() {
    ydesk::BrowserTabWheelTest::Run();
    return 0;
}
