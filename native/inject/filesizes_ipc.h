#pragma once

#include <windows.h>

namespace ydesk::filesizes {

inline constexpr DWORD kProtocol = 1;
inline constexpr size_t kPathSize = 2048;
inline constexpr LONG kSlots = 512;
inline constexpr ULONGLONG kFreshMs = 120000;
enum State : LONG { Empty, Requested, Measuring, Ready, Unavailable };

struct Slot {
    volatile LONG lock;
    State state;
    BOOL known;
    ULONGLONG bytes;
    ULONGLONG measuredAt;
    ULONGLONG touchedAt;
    wchar_t path[kPathSize];
};

struct Shared {
    DWORD protocol;
    wchar_t cachePath[kPathSize];
    Slot slots[kSlots];
};

inline bool TryLock(Slot& slot) noexcept { return InterlockedCompareExchange(&slot.lock, 1, 0) == 0; }
inline void Unlock(Slot& slot) noexcept { InterlockedExchange(&slot.lock, 0); }

}  // namespace ydesk::filesizes
