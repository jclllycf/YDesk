// A message-only router with no assigned shortcuts. No hook or synthetic input.
#include "../src/module_manager.h"
#include <cassert>
#include <cstdio>

namespace {
struct State {
    std::atomic<int> started{}, release{}, finished{}, shutdown{};
    std::atomic<DWORD> worker{};
};

struct SlowModule final : ydesk::Module {
    explicit SlowModule(struct State& state) : state(state) {}
    std::wstring Id() const override { return L"idle"; }
    std::wstring Title() const override { return Id(); }
    std::vector<std::wstring> Slots() const override { return {}; }
    bool Enable(std::wstring&) override { return true; }
    void Disable() override {
        assert(state.finished == state.started);
        ++state.shutdown;
    }
    ydesk::ModuleState State() const override { return ydesk::ModuleState::Running; }
    void Tick(ULONGLONG) override {
        int pass = ++state.started;
        assert(state.finished == pass - 1);
        if (pass == 1) state.worker = GetCurrentThreadId();
        assert(state.worker == GetCurrentThreadId());
        auto timeout = GetTickCount64() + 12000;
        while (state.release < pass && GetTickCount64() < timeout) Sleep(5);
        assert(state.release >= pass);
        resumeChord();  // synchronous router round trip, including during shutdown
        ++state.finished;
    }
    struct State& state;
};

void WaitFor(std::atomic<int> const& count, int expected) {
    auto timeout = GetTickCount64() + 8000;
    while (count < expected && GetTickCount64() < timeout) Sleep(5);
    assert(count == expected);
}
}

int wmain() {
    auto read = [](auto const&, auto const& key, std::wstring const& fallback) {
        return key == L"enabled" ? std::wstring(L"1") : fallback;
    };
    State state;
    auto manager = std::make_unique<ydesk::ModuleManager>(read);
    manager->Add(std::make_unique<SlowModule>(state));
    manager->Apply();
    assert(!manager->Router().HookInstalled());
    WaitFor(state.started, 1);
    assert(state.worker != GetCurrentThreadId());
    auto began = GetTickCount64();
    for (int i = 0; i < 100; ++i) assert(!manager->Router().HookInstalled());
    auto elapsed = GetTickCount64() - began;
    assert(elapsed < 1000 && state.finished == 0);
    std::printf("PASS 100 router round trips during a blocked tick in %llu ms\n", elapsed);

    Sleep(5200);  // cross the next nominal timer deadline
    assert(state.started == 1 && state.finished == 0);
    state.release = 1;
    WaitFor(state.finished, 1);
    Sleep(200);
    assert(state.started == 1);
    WaitFor(state.started, 2);
    assert(state.shutdown == 0);
    std::puts("PASS one worker, no overlapping or queued maintenance passes");

    std::thread release([&state] { Sleep(150); state.release = 2; });
    manager.reset();
    assert(state.shutdown == 1 && state.finished == 2);
    release.join();
    auto sleeping = std::make_unique<ydesk::ModuleManager>(read);
    Sleep(100);
    began = GetTickCount64();
    sleeping.reset();
    assert(GetTickCount64() - began < 1000);
    std::puts("PASS shutdown drains a running pass and interrupts an idle wait");
    return 0;
}
