#define YDESK_PREVIEW 1
#include "../src/input_glass_loader.h"
#include <cassert>
#include <cstdio>

int wmain() {
    ydesk::InputGlassRetry sameHost;
    assert(sameHost.DelayAfterExit(0) == 15000);
    assert(sameHost.DelayAfterExit(10001) == 45000);
    assert(sameHost.DelayAfterExit(5000) == 135000);
    for (int i = 0; i < 100; ++i) assert(sameHost.DelayAfterExit(20) == 300000);
    assert(sameHost.DelayAfterExit(60000) == 5000);
    assert(sameHost.DelayAfterExit(0) == 15000);
    ydesk::InputGlassRetry fresh;
    unsigned launches = 0;
    for (ULONGLONG elapsed = 0; elapsed < 12ULL * 3600000; elapsed += fresh.DelayAfterExit(0)) ++launches;
    assert(launches == 147);
    printf("PASS simulated 12h constant helper failure: %u launches, reset after stable run\n", launches);
}
