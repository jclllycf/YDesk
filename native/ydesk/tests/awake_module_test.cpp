// Verifies the native Awake port against the real system-wide execution state.
#include "../src/awake_module.h"
#include <cassert>
#include <cstdio>

int wmain() {
    using namespace ydesk;
    // Policy (pure).
    assert(AwakeExecutionState(AwakeMode::Passive, true, false) == ES_CONTINUOUS);
    assert(AwakeExecutionState(AwakeMode::Indefinite, false, false) == (ES_CONTINUOUS | ES_SYSTEM_REQUIRED));
    assert(AwakeExecutionState(AwakeMode::Indefinite, true, false) == (ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED));
    assert(AwakeExecutionState(AwakeMode::Timed, true, true) == ES_CONTINUOUS);
    assert(ParseAwakeMode(L"timed") == AwakeMode::Timed && ParseAwakeMode(L"junk") == AwakeMode::Passive);
    assert(ValidAwakeMinutes(L"30") && !ValidAwakeMinutes(L"0") && !ValidAwakeMinutes(L"1441") && !ValidAwakeMinutes(L"05") && !ValidAwakeMinutes(L"x"));
    // Lock-aware rule of the original, expirable parsing.
    assert(AwakeExecutionState(AwakeMode::Indefinite, true, false, true) == (ES_CONTINUOUS | ES_SYSTEM_REQUIRED));
    assert(AwakeExecutionState(AwakeMode::Expirable, true, false, false) == (ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED));
    assert(ParseAwakeMode(L"expirable") == AwakeMode::Expirable);
    assert(ValidAwakeUntil(L"2031-01-02T03:04") && ValidAwakeUntil(L"") && !ValidAwakeUntil(L"2031-13-02T03:04") && !ValidAwakeUntil(L"tomorrow") && !ValidAwakeUntil(L"2031-01-02 03:04"));
    assert(MillisUntilLocal(L"2001-01-01T00:00") < 0 && MillisUntilLocal(L"2099-01-01T00:00") > 0 && MillisUntilLocal(L"bad") == INT64_MIN);

    // System state (real). Other applications may already hold system/display, so
    // the display bit is only asserted when it was not held at baseline.
    ULONG baseline = AggregatedExecutionState();
    {
        AwakeModule awake;
        assert(awake.Apply(AwakeMode::Indefinite, true, 0) && awake.Running());
        ULONG held = AggregatedExecutionState();
        assert((held & ES_SYSTEM_REQUIRED) && (held & ES_DISPLAY_REQUIRED));
        // Replace with system-only: display bit must drop unless another app holds it.
        assert(awake.Apply(AwakeMode::Indefinite, false, 0));
        ULONG sysOnly = AggregatedExecutionState();
        assert(sysOnly & ES_SYSTEM_REQUIRED);
        if (!(baseline & ES_DISPLAY_REQUIRED)) assert(!(sysOnly & ES_DISPLAY_REQUIRED));
        // Timed: expires and releases by itself.
        assert(awake.Apply(AwakeMode::Timed, true, 400) && awake.Running());
        Sleep(900);
        assert(awake.Expired() && !awake.Running());
        if (!(baseline & ES_SYSTEM_REQUIRED)) assert(!(AggregatedExecutionState() & ES_SYSTEM_REQUIRED));
        // Expirable with a deadline already in the past never holds the system; with a short deadline it expires by itself.
        assert(awake.Apply(AwakeMode::Expirable, true, 0) && !awake.Running() && awake.Expired());
        assert(awake.Apply(AwakeMode::Expirable, false, 300) && awake.Running());
        Sleep(800);
        assert(awake.Expired());
        if (!(baseline & ES_SYSTEM_REQUIRED)) assert(!(AggregatedExecutionState() & ES_SYSTEM_REQUIRED));
        // Passive holds no thread.
        assert(awake.Apply(AwakeMode::Indefinite, true, 0));
        assert(awake.Apply(AwakeMode::Passive, false, 0) && !awake.Running());
        if (!(baseline & ES_SYSTEM_REQUIRED)) assert(!(AggregatedExecutionState() & ES_SYSTEM_REQUIRED));
        assert(awake.Apply(AwakeMode::Indefinite, true, 0));
    } // destructor must restore state
    ULONG after = AggregatedExecutionState();
    if (!(baseline & ES_SYSTEM_REQUIRED)) assert(!(after & ES_SYSTEM_REQUIRED));
    if (!(baseline & ES_DISPLAY_REQUIRED)) assert(!(after & ES_DISPLAY_REQUIRED));
    std::printf("awake_module_test ok baseline=0x%08lX after=0x%08lX\n", baseline, after);
    return 0;
}
