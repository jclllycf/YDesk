// Exercise long idle intervals and resume without changing the system clock.
#define YDESK_PREVIEW 1
#include "../src/log.h"
#include <psapi.h>
#include <cassert>
#include <fstream>
#include <cstdio>

static ULONGLONG clockMs = 100000;
#define GetTickCount64() clockMs
#include "../src/background_cleanup.h"
#undef GetTickCount64

int wmain() {
    namespace fs = std::filesystem;
    auto path = fs::temp_directory_path() / (L"YDeskMaintenance-" + std::to_wstring(GetCurrentProcessId()));
    assert(fs::create_directory(path));
    ydesk::LabLogPath() = (path / L"sample.log").wstring();
    ydesk::BackgroundMaintenance maintenance;
    maintenance.Tick();
    assert(!fs::exists(ydesk::LogPath()));
    // No calls after suspend should try to make up missed intervals.
    clockMs += 7ULL * 3600000;
    maintenance.Tick();
    auto first = fs::file_size(ydesk::LogPath());
    assert(first > 0);
    for (unsigned i = 0; i < 599; ++i) {
        clockMs += 1000;
        maintenance.Tick();
    }
    assert(fs::file_size(ydesk::LogPath()) == first);
    fs::resize_file(ydesk::LogPath(), (8ULL << 20) + 1);
    DWORD handlesBefore = 0, handlesAfter = 0;
    GetProcessHandleCount(GetCurrentProcess(), &handlesBefore);
    for (unsigned i = 0; i < 48 * 3600; ++i) {
        clockMs += 1000;
        maintenance.Tick();
    }
    GetProcessHandleCount(GetCurrentProcess(), &handlesAfter);
    assert(handlesAfter <= handlesBefore + 1);
    assert(fs::file_size(path / L"sample.log.old") == (8ULL << 20) + 1);
    std::ifstream log{fs::path(ydesk::LogPath())};
    unsigned records = 0;
    for (std::string line; std::getline(log, line);) {
        assert(line.find("Resources: pid=") != std::string::npos);
        ++records;
    }
    assert(records == 288);
    log.close();
    fs::remove(path / L"sample.log.old");
    fs::remove(path / L"sample.log");
    fs::remove(path);
    printf("PASS simulated 7h sleep + 48h maintenance, %u samples, log rotation, handles %lu->%lu\n",
           records, handlesBefore, handlesAfter);
}
