// Safe mode (`ydesk.exe --safe-mode`, from the YDesk Toolkit or the guardian's last restart attempt): the dock,
// status bar and Start run, but nothing optional starts: no PowerToys module or host, no extra keyboard hook,
// no native add-on (window arrangement, dock volume/close gestures, ...). Read BEFORE any of those starts.
// settings.ini is never changed by it, so a normal start restores everything.
#pragma once
#include <windows.h>

namespace ydesk {
inline bool& SafeModeFlag() { static bool safe = false; return safe; }
inline bool SafeModeActive() { return SafeModeFlag(); }
}  // namespace ydesk
