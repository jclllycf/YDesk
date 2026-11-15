Frozen copy of the YDesk glass-engine headers that the control-center Windhawk mod inlines (taken from the
R21/R23 source snapshot, 2026-11-15). The mod runs inside Windows' shell, so it is built from this reviewed copy,
not from native/ydesk/src, whose headers change with the exe (threads, counters). Build with:
  scripts\ControlCenter\Build-ControlCenterMod.ps1 -EngineSource modules\control-center\engine-frozen-2026-11-15
Note: this set does NOT regenerate the installed mod 012618 byte for byte (no snapshot does); it differs in
Apps/Launchpad-related code that the mod never runs.
