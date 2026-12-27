// Synthetic pixels only. No desktop reads, settings changes or live panel files.
#include "../src/backdrop_snapshot.h"
#include <cassert>

namespace ydesk {
struct BackdropSnapshotTest {
    using Head = BackdropSnapshot::StillHead;
    static_assert(sizeof(Head) == 28);

    static void Check(HANDLE file, Head const& head, std::vector<uint32_t> const& pixels) {
        assert(file != INVALID_HANDLE_VALUE);
        assert(SetFilePointerEx(file, {}, nullptr, FILE_BEGIN));
        auto bytes = static_cast<DWORD>(pixels.size() * 4);
        assert(GetFileSize(file, nullptr) == sizeof(head) + bytes);
        Head actual{};
        DWORD n = 0;
        assert(ReadFile(file, &actual, sizeof(actual), &n, nullptr) && n == sizeof(actual));
        assert(!std::memcmp(&head, &actual, sizeof(head)));
        std::vector<uint32_t> read(pixels.size());
        assert(ReadFile(file, read.data(), bytes, &n, nullptr) && n == bytes);
        assert(pixels == read);
    }

    static void Files() {
        wchar_t dir[MAX_PATH]{}, path[MAX_PATH]{};
        assert(GetTempPathW(MAX_PATH, dir));
        assert(GetTempFileNameW(dir, L"yds", 0, path));
        auto open = [&](DWORD share) {
            return CreateFileW(path, GENERIC_READ, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        };
        Head head{0x4B424459u, -1080, 60, 880, 1600, 100, 0};
        std::vector<uint32_t> pixels(head.w * head.h, 0xff432100u);
        auto publish = [&] { return BackdropSnapshot::Publish(path, head, pixels.data()); };
        assert(publish());
        HANDLE held = open(FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
        Check(held, head, pixels);
        head.tick += 1500;
        assert(publish());
        Check(held, head, pixels);  // same file, fresh tick
        auto previous = head;
        head.tick += 1500;
        pixels.back()++;
        bool replaced = publish();
        pixels.back()--;
        Check(held, previous, pixels);  // old reader still sees a complete old frame
        pixels.back()++;
        CloseHandle(held);
        // Some file systems defer replacement until even a delete-sharing reader closes.
        if (!replaced) assert(publish());
        HANDLE locked = open(FILE_SHARE_READ);
        Check(locked, head, pixels);
        previous = head;
        head.material = 1;
        assert(!publish());
        Check(locked, previous, pixels);
        assert(GetFileAttributesW((std::wstring(path) + L".tmp").c_str()) == INVALID_FILE_ATTRIBUTES);
        CloseHandle(locked);
        assert(publish());
        held = open(FILE_SHARE_READ);
        Check(held, head, pixels);
        CloseHandle(held);
        head.x += 200;
        head.h /= 2;
        pixels.resize(head.w * head.h);
        assert(publish());
        held = open(FILE_SHARE_READ);
        Check(held, head, pixels);
        CloseHandle(held);
        assert(DeleteFileW(path));
        puts("PASS still format, heartbeat, changed last pixel, simultaneous and locked readers, material and size");
    }

    static void Surfaces() {
        HDC source = CreateCompatibleDC(nullptr);
        assert(source);
        auto count = [] { return GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS); };
        DWORD before = count();
        {
            BackdropSnapshot::Surface frame;
            assert(frame.Prepare(source, nullptr, 880, 1600));
            HBITMAP initial = frame.bmp;
            HDC dc = frame.dc;
            for (int i = 0; i < 5000; ++i) {
                assert(frame.Prepare(source, nullptr, 880, 1600));
                assert(frame.bmp == initial && frame.dc == dc && frame.bits);
            }
            for (int i = 0; i < 200; ++i) {
                int w = 64 + i;
                assert(frame.Prepare(source, nullptr, w, 120));
                BITMAP bitmap{};
                assert(GetObjectW(frame.bmp, sizeof(bitmap), &bitmap));
                assert(bitmap.bmWidth == w && bitmap.bmHeight == 120 && bitmap.bmBitsPixel == 32);
            }
            frame.Reset();
            assert(!frame.dc && !frame.bmp && !frame.bits);
            assert(frame.Prepare(source, nullptr, 128, 128));
        }
        DWORD after = count();
        DeleteDC(source);
        printf("5000 same-size frames and 200 resizes, GDI %lu -> %lu\n", before, after);
        assert(before == after);
    }
};
}

int wmain() {
    ydesk::BackdropSnapshotTest::Surfaces();
    ydesk::BackdropSnapshotTest::Files();
    return 0;
}
