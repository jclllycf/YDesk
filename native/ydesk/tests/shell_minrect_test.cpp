#include "../src/shell_minrect.h"
#include <cassert>
#include <cstdio>

using namespace ydesk;
static bool Same(RECT a, RECT b) { return EqualRect(&a, &b) != FALSE; }
int wmain() {
    RECT desktop{0, 0, 2560, 1600};
    // Reproduce actual R14 logs: the SDK RECT interpretation of four SHORTs.
    LONG observed[4]{-4586174, 132484, 0, 0};
    auto decoded = ReadShellMinRect(observed, desktop);
    assert(decoded && decoded->encoding == ShellMinRectEncoding::Points16);
    assert(Same(decoded->rect, {1346, -70, 1412, 2}));
    RECT dock{1312, 1530, 1364, 1582};
    assert(WriteShellMinRect(observed, decoded->encoding, dock));
    std::array<SHORT, 4> shellResult{};
    std::memcpy(shellResult.data(), observed, sizeof(shellResult));
    assert((shellResult == std::array<SHORT, 4>{1312, 1530, 1364, 1582}));
    assert(observed[2] == 0 && observed[3] == 0);
    puts("PASS actual top-taskbar packet decodes and writes a bottom-Dock rectangle in the same wire format");

    SYSTEM_INFO system{}; GetSystemInfo(&system);
    auto* pages = static_cast<unsigned char*>(VirtualAlloc(nullptr, 2 * system.dwPageSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    assert(pages); DWORD old{};
    assert(VirtualProtect(pages + system.dwPageSize, system.dwPageSize, PAGE_NOACCESS, &old));
    auto* exact = pages + system.dwPageSize - 8;
    SHORT realPacket[4]{1346, -70, 1412, 2}; std::memcpy(exact, realPacket, sizeof(realPacket));
    decoded = ReadShellMinRect(exact, desktop);
    assert(decoded && WriteShellMinRect(exact, decoded->encoding, dock));
    std::memcpy(shellResult.data(), exact, 8);
    assert((shellResult == std::array<SHORT, 4>{1312, 1530, 1364, 1582}));
    std::memset(exact, 0, 8); assert(!ReadShellMinRect(exact, desktop));
    LONG incomplete[2]{40, 50}; std::memcpy(exact, incomplete, 8);
    assert(!ReadShellMinRect(exact, desktop));
    assert(VirtualFree(pages, 0, MEM_RELEASE));
    puts("PASS compact packet at guard-page boundary: no out-of-bounds read or write");

    RECT native{-1800, -800, -1725, -740};
    RECT multiple{-1920, -1200, 2560, 1600};
    decoded = ReadShellMinRect(&native, multiple);
    assert(decoded && decoded->encoding == ShellMinRectEncoding::Rect32 && Same(decoded->rect, native));
    assert(WriteShellMinRect(&native, decoded->encoding, {-1800, -80, -1725, -5}));
    assert(Same(native, {-1800, -80, -1725, -5}));
    SHORT negative[4]{-1800, -1190, -1725, -1120};
    decoded = ReadShellMinRect(negative, multiple);
    assert(decoded && decoded->encoding == ShellMinRectEncoding::Points16);
    assert(WriteShellMinRect(negative, decoded->encoding, {-1800, -80, -1725, -5}));
    assert(negative[0] == -1800 && negative[1] == -80 && negative[2] == -1725 && negative[3] == -5);
    puts("PASS native RECT compatibility and signed coordinates on left/upper monitors");

    std::array<SHORT, 4> sentinel{101, 102, 103, 104}; auto before = sentinel;
    assert(!WriteShellMinRect(sentinel.data(), ShellMinRectEncoding::Points16, {32760, 50, 32800, 80}));
    assert(sentinel == before);
    assert(!WriteShellMinRect(sentinel.data(), ShellMinRectEncoding::Points16, {-32800, 50, -32760, 80}));
    assert(sentinel == before);
    assert(!WriteShellMinRect(sentinel.data(), ShellMinRectEncoding::Points16, {50, 50, 50, 80}));
    assert(sentinel == before);
    RECT empty{}; assert(!ReadShellMinRect(&empty, desktop));
    RECT ambiguous{-10, 10, 20, 30}; assert(!ReadShellMinRect(&ambiguous, desktop));
    RECT corrupt{123456789, 987654321, 0, 0}; assert(!ReadShellMinRect(&corrupt, desktop));
    assert(!ReadShellMinRect(nullptr, desktop));
    puts("PASS overflow, empty, corrupt and ambiguous packets decline without mutating coordinates");
}
