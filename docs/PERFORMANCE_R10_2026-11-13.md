# Apps R10: size and icon-loading performance

Installed on 2026-11-13. Final executable SHA256 `501EFBE5D34864A36863E079969E3158B4BD90A251BEC890A43E1930A144AC7C`, main PID 27392 at verification.

## Changes

- Default collection tile is 104 DIP (previously 112), aligned with the app selection area. Existing editable spans and inner pagination remain.
- Shared Shell icon disk cache for Apps, Start and other catalog callers. Original 256-pixel extraction and legacy frame fallback remain. Dock continues its existing direct extraction path; a complete shared asset identity/catalog is future work.
- Two below-normal-priority Apps workers block on a condition variable when idle. Current-page pending jobs and newly queued current-page icons are prioritized.
- Only visible collection previews request/bind icons; an arriving icon refreshes matching previews. Hidden collection lenses do not redraw, and background tile lenses stop updating while a collection is open.
- Cache uses source/size/file timestamp/day keys, validates headers and full keys, and treats corrupt files as misses. It prunes its own directory to 256 entries / 64 MiB every 16 writes; these are soft bounds between prunes. No resident decoded-image cache was added. Daily expiry means the first use on a new day can require extraction again.

## Verification

- Full executable and launcher fixture builds passed; two existing unused-field warnings in the full build.
- Launcher behavior fixture passed after queue prioritization: activation/reopen, collection-first layout, four saved spans, non-overlap, inner paging, parent-page/position return, Edit ordering and persistence. The final revision only restores the original extraction size; its launcher fixture was rebuilt and visually inspected.
- Final cache fixture: 32 icons were pixel-identical after disk round-trip; mismatched keys and truncated files were rejected. Extraction/write/validation loop 1825.958 ms; subsequent cache reads 8.009 ms. This is not a whole-launcher timing or a controlled cold filesystem benchmark.
- Actual preview caught a regression in the attempted 128-pixel extraction: several legacy icons acquired frames again. That candidate was rolled back. Final 256-pixel preview showed Balatro and Bongo Cat without those frames. This does not establish that their original art is high resolution.
- Final installed hash verified. Settings, Dock pins and launcher layout hashes preserved. System work area still top=42, bottom=1509 on 2560x1600 / 150% DPI.
- Fresh 30-second main-process sample: 0.0521% total CPU on 32 logical processors, 137.63 MiB working set, 158.79 MiB private memory. Previous R9 sample was 0.2831% / 146.7 MiB / 163.8 MiB over 15 seconds. User activity and process age were not matched: **do not claim a sustained percentage reduction**. GPU and long-run memory have not been measured.

Evidence: `.local/perf-r10-2026-11-13/repair/` contains final deployment, resource, geometry, protection and runtime JSON; cache test output. Parent folder contains the queue fixture result and the rolled-back first deployment journal.

## Rollback

Run `scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory .local/perf-r10-2026-11-13/repair` to restore R9. The parent batch is already rolled back; do not replay it. The icon cache can remain inert under the older executable.

## Follow-up from user

User reports remaining blur and jagged edges and asks for a distributable icon system that handles installed and future apps. Confirmed source limitation: `LoadSmallShellIcon` returns 48-pixel art after frame detection, and `LoadAppIcon` accepts the first successful source rather than comparing available resolutions. GPU upload already uses high-quality cubic scaling; increasing requested dimensions alone cannot recover missing source detail. No claim that R10 fixes source-image quality. Future design must distinguish authentic high-resolution extraction, visual normalization, and curated/user-selected replacement artwork, with shared identity across Dock/Apps/Start and incremental invalidation.
