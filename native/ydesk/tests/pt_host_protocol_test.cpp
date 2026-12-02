// Build against either release header set. The executable doubles as the fixture module host
// and never loads a module DLL. Run with --test (or --baseline for the archived timeout).
#include <windows.h>
#include <tlhelp32.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>

static std::atomic<int> snapshots{}, pipeReads{};
static auto CountedSnapshot(DWORD flags, DWORD pid) {
    ++snapshots;
    return CreateToolhelp32Snapshot(flags, pid);
}
static auto CountedRead(HANDLE handle, void* buffer, DWORD size, DWORD* read, OVERLAPPED* overlapped) {
    ++pipeReads;
    return ReadFile(handle, buffer, size, read, overlapped);
}
#define CreateToolhelp32Snapshot CountedSnapshot
#define ReadFile CountedRead
#include <pt_host_module.h>
#undef CreateToolhelp32Snapshot
#undef ReadFile

static void Check(bool result, char const* reason) {
    if (!result) throw std::runtime_error(reason);
}
static std::wstring Executable() {
    wchar_t path[32768]{};
    Check(GetModuleFileNameW(nullptr, path, 32768) != 0, "fixture executable path");
    return path;
}
static void Emit(std::string const& line) {
    DWORD written = 0;
    Check(WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line.data(), static_cast<DWORD>(line.size()), &written, nullptr)
        && written == line.size(), "fixture short write");
}
static int RunHost(std::wstring const& mode) {
    if (mode == L"before-ready.fixture") return 0;
    if (mode == L"desc.fixture") {
        // The descendant exits when its parent exits, including on a failed test.
        std::wstring command = L"\"" + Executable() + L"\" --leaf " + std::to_wstring(GetCurrentProcessId());
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        Check(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
            &startup, &process), "descendant launch");
        CloseHandle(process.hProcess);
        CloseHandle(process.hThread);
    }
    Emit("ready key=Fixture name=Fixture\r\nhotkeys 1\r\nhk 0 1 1 0 0 65\r\nex ");
    Sleep(10);
    Emit("5 66\r\n");
    char line[256];
    while (fgets(line, sizeof(line), stdin)) {
        std::string command(line);
        command.resize(command.find_last_not_of("\r\n") + 1);
        if (command == "quit") return 0;
        if (command == "enable") Emit("enabled 1\r\n");
        if (command == "disable") Emit("enabled 0\r\n");
        if (command == "config {\"fixture\":true}") {
            if (mode == L"drop.fixture") return 0;
            Emit("config-");
            Sleep(180); // A repeated StartHost must wait for this run's complete acknowledgement.
            Emit("done\r\n");
        }
    }
    return 0;
}
struct Fixture {
    std::wstring host = Executable();
    std::wstring dir = host.substr(0, host.find_last_of(L"\\/"));
    std::unique_ptr<ydesk::PtHostModule> Module(std::wstring id, std::wstring marker) {
        return std::make_unique<ydesk::PtHostModule>(ydesk::PtHostSpec{id,id,marker},host,dir);
    }
};
static void CheckAck(Fixture& fixture, bool baseline) {
    auto module = fixture.Module(L"ack", L"ack.fixture");
    module->SetPersistent("{\"fixture\":true}");
    for (int run = 1; run <= (baseline ? 1 : 2); ++run) {
        pipeReads = 0;
        std::wstring error;
        auto start = std::chrono::steady_clock::now();
        Check(module->Enable(error), "fixture host did not enable");
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        std::printf("ack run=%d time_ms=%lld pipe_reads_through_ack=%d\n",run,static_cast<long long>(ms),pipeReads.load());
        Check(baseline ? ms >= 14500 : (ms >= 160 && ms < 5000), "unexpected acknowledgement wait");
        Check(module->Slots() == std::vector<std::wstring>{L"0",L"ex"}, "coalesced hotkey records");
        Check(module->SlotDefaultChord(L"0") == L"Win+Ctrl+A" && module->SlotDefaultChord(L"ex") == L"Alt+Shift+B", "hotkey values");
        module->Shutdown();
        Check(!module->Alive(), "fixture did not close");
    }
    if (!baseline) {
        for (auto marker : {L"before-ready.fixture", L"drop.fixture"}) {
            auto drop = fixture.Module(L"drop", marker);
            drop->SetPersistent("{\"fixture\":true}");
            std::wstring error;
            auto start = GetTickCount64();
            Check(!drop->Enable(error) && !drop->Alive() && !error.empty(), "early EOF must report a failed module");
            Check(error.find(L"not installed") == error.npos, "fixture marker missing");
            auto elapsed = GetTickCount64() - start;
            Check(elapsed < 5000, "EOF waited for the legacy timeout");
            std::printf("EOF at %s: %llu ms\n", marker[0] == L'b' ? "startup" : "configuration", elapsed);
        }
    }
}
// Include the console host processes that Windows can create for a headless fixture. Count each
// process by walking its parent chain, independently of the production tree traversal.
static std::vector<unsigned> ExpectedCounts(std::wstring const& exe) {
    auto name = exe.substr(exe.find_last_of(L"\\/") + 1);
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    Check(snapshot != INVALID_HANDLE_VALUE, "fixture process snapshot");
    std::map<DWORD, DWORD> parents;
    std::map<DWORD, unsigned> roots;
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) {
        parents.emplace(entry.th32ProcessID, entry.th32ParentProcessID);
        if (entry.th32ParentProcessID == GetCurrentProcessId() && !_wcsicmp(entry.szExeFile, name.c_str()))
            roots.emplace(entry.th32ProcessID, 0);
    }
    CloseHandle(snapshot);
    for (auto const& [pid, parent] : parents) {
        DWORD ancestor = pid;
        std::set<DWORD> visited;
        while (ancestor && visited.insert(ancestor).second) {
            if (auto root = roots.find(ancestor); root != roots.end()) { ++root->second; break; }
            auto next = parents.find(ancestor);
            if (next == parents.end()) break;
            ancestor = next->second;
        }
    }
    std::vector<unsigned> counts{0}; // the disabled module
    for (auto const& [pid, n] : roots) { Check(n >= 2, "descendant absent"); counts.push_back(n); }
    std::sort(counts.begin(), counts.end());
    return counts;
}
static void CheckReport(Fixture& fixture, bool baseline) {
    ydesk::ModuleManager mgr([](auto const&, auto const&, auto const& fallback) { return fallback; });
    snapshots = 0;
    mgr.Add(fixture.Module(L"off", L"desc.fixture"));
    auto empty = mgr.ReportJson();
    Check(snapshots.load() == 0 && empty.find("\"processes\":0") != empty.npos, "off module allocated a snapshot");
    for (int i=0; i<10; ++i) {
        auto module = fixture.Module(L"host" + std::to_wstring(i), L"desc.fixture");
        std::wstring error;
        Check(module->StartHost(error), "report fixture start");
        mgr.Add(std::move(module)); // direct host startup keeps the desktop hotkey router unbound
    }
    auto expected = ExpectedCounts(fixture.host);
    Check(expected.size() == 11, "ten fixture host roots");
    for (int run=0; run<2; ++run) {
        snapshots=0;
        auto start = std::chrono::steady_clock::now();
        auto report = mgr.ReportJson();
        auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
        std::vector<unsigned> counts;
        std::string const key = "\"processes\":";
        for (size_t at=0; (at=report.find(key,at)) != report.npos;) {
            at += key.size();
            counts.push_back(static_cast<unsigned>(std::strtoul(report.c_str()+at, nullptr, 10)));
        }
        std::sort(counts.begin(), counts.end());
        std::printf("report hosts=10 processes_per_host=%u..%u snapshots=%d time_us=%lld\n",expected[1],expected.back(),snapshots.load(),static_cast<long long>(us));
        Check(counts == expected && snapshots.load() == (baseline ? 10 : 1), "report snapshot count or descendant attribution");
    }
}
int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 3 && std::wstring(argv[1]) == L"--leaf") {
            HANDLE parent=OpenProcess(SYNCHRONIZE,FALSE,std::wcstoul(argv[2],nullptr,10));
            if (parent) { WaitForSingleObject(parent,60000); CloseHandle(parent); }
            return 0;
        }
        if (argc >= 3) return RunHost(argv[2]);
        Check(argc == 2 && (std::wstring(argv[1]) == L"--baseline" || std::wstring(argv[1]) == L"--test"),
            "supply --test or --baseline; create ack.fixture, before-ready.fixture, drop.fixture and desc.fixture beside the executable");
        bool baseline = std::wstring(argv[1]) == L"--baseline";
        Fixture fixture;
        CheckAck(fixture,baseline);
        CheckReport(fixture,baseline);
        std::puts("PASS");
        return 0;
    } catch (std::exception const& e) { std::fprintf(stderr,"FAIL: %s\n",e.what()); return 1; }
}
