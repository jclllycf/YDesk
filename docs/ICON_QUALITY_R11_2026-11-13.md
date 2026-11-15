# R11: original icon artwork and shared provider

Installed 2026-11-13. SHA256 `7CE53ABACE4D6D37245DFF4BDB5E2E95AFB0BC8BCA5BB7577ABBDF0184DC0D01`, main PID 3408 at verification.

## Problem and behavior

The previous Shell-frame fallback returned 48-pixel artwork even when the application contained a larger original icon. `icon_sources.h` now decodes the largest native ICO frame, or the selected EXE/DLL icon group's original frame, with WIC. Programs are mapped only as resources/data; their code is not executed. Group indices and explicit shortcut icon locations are honored. Shell extraction remains the fallback and no longer requests artificial upscaling.

Native imagery uses premultiplied alpha, transparent square padding for nonsquare artwork, and a 512-pixel output limit. Legitimate white artwork is preserved. App-source candidates are compared by available dimensions, rather than accepting the first successful low-resolution result. Explicit shortcut artwork wins to preserve browser profile badges and user choices. AppsFolder metadata resolves the registered target for the same provider used by desktop shortcuts, Start and Dock. This is source selection, not AI reconstruction or a new visual theme.

The Dock now uses the bounded shared disk-cache provider too. `icon-cache-v2` isolates the changed extraction policy from R10 caches. Shortcut icon-source timestamps and indices participate in invalidation. New paths use the same extraction rules automatically when loaded; the app catalog still follows its existing discovery lifecycle. This change does **not** add an install-event watcher or live refresh of already-uploaded icon surfaces.

## Actual source audit

| Desktop item | Previous decoded bitmap | New original bitmap |
| --- | --- | --- |
| Cheat Engine | 48×48 | 128×128 |
| Clash for Windows | 48×48 | 128×128 |
| Claude Magpie | 48×48 | 256×256 |
| DS Bot | 48×48 | 256×256 |
| Game Cheats Manager | 48×48 | 256×256 |
| Balatro | 48×48 Shell result | 32×32 original; no new detail |
| Bongo Cat desktop shortcut | 48×48 Shell result | 32×32 original; no new detail |
| ComfyUI / ImDisk | 48×48 | 48×48; still limited |
| ChatGPT / Blender / Chrome / Clash Verge | 256×256 | 256×256 |

Five sampled applications gained larger original artwork. All Apps separately contains a `BongoCat` entry with 256-pixel artwork; do not merge it with the Steam desktop shortcut merely by similar display name. Matching requires actual application identity.

Evidence is in `.local/icons-r11-2026-11-13/baseline/`, `native-audit/` and `final-audit/`. PNG exports are local diagnostic copies of this user's installed artwork, not assets approved for redistribution. Pixel dimensions are evidence of improved source availability, not a universal guarantee of sharpness.

## Validation

- Final executable and launcher fixture builds pass; two existing unused-field warnings remain in the main build.
- Native icon tests pass: largest frame from a multi-resolution ICO, premultiplied translucent pixels, explicit shortcut artwork across provider callers, source-file change invalidation, malformed-file fallback, and preservation of a legitimate white icon.
- Launcher integration tests pass: activation/reopen, collection layout/spans/persistence/paging, Edit ordering and page return.
- Cache round trip: 32 pixel-identical icons, key isolation and corrupt-file rejection; extraction/write/validation 1269.879 ms, warm reads 6.513 ms. This is a component benchmark, not overall launcher startup or long-run resource usage.
- Actual isolated Apps preview inspected at 150%: DS Bot, Claude Magpie and Clash for Windows use the new sources; no hollow Shell frames in the reviewed first page. Low-source-detail Bongo Cat remains limited. User visual acceptance remains pending.
- Installed binary hash verified; settings.ini, dock.tsv and launcher-layout.tsv hashes preserved. Work area still top=42/bottom=1509 on 2560×1600. Initial v2 cache: 67 entries / 15.49 MiB. No CPU/GPU saving percentage is claimed.

## Deferred product capabilities

Curated/licensed replacement artwork, right-click choose/reset controls, theme packs, cross-version stable override identities, installation-event discovery and a persistent icon-quality inventory are not implemented in R11. This release provides the extraction/cache foundation. It cannot reconstruct missing original detail or assume that visually similar app names identify the same app. No third-party artwork is added to the redistributable source tree.

## Rollback

`scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory .local/icons-r11-2026-11-13` restores R10. Deployment journal and hash-backed executable/config backup are in that batch. The new cache is separate and can remain inert after rollback. No Windhawk, PowerToys, Explorer or Windows settings changes were made.

## API references reviewed

- https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-loadlibraryexw
- https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-enumresourcenamesw
- https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ishellitemimagefactory-getimage

Documentation obtained with Context7 CLI, official Win32 API collection. Existing WIC/D2D rendering remains in use.
