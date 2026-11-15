# R12: desktop synchronization and Dock hover readability

Scope: desktop shortcuts updating in Apps, readable Dock captions over Apps, and a lighter shelf shadow. ChatGPT's R11b registered white icon selection is retained.

## Behavior

- Watch the resolved user and public Desktop directories using change-notification handles. No periodic whole-catalog scan. A 350 ms coalescing wait precedes background enumeration; the initial reconciliation runs after watches are armed.
- Merge additions/removals into stable-address cells, retaining existing icon surfaces, layout assignments and current page. An open collection, Edit mode or context menu defers reconciliation until the operation ends. The watcher never writes desktop files.
- Apps-open Dock glass uses wallpaper rather than obscured application windows. Window-frame copying is suspended for that interval. Captions use the white-background contrast treatment and a minimum dark veil/halo; closing Apps restores ordinary background sampling.
- Shelf shadow opacity changes from 0.12 to 0.035, with offset reduced from 6 to 2 DIP. This reduces the dark band below the shelf without changing hover magnification geometry. The caption's shadow is unchanged.

## Checks

Installed 2026-11-13, SHA256 `3F4DAF3FDF0F220E7E3B6A20278EDDEF303EC33F84943AF5300E99E0694F9716`, main PID 39376. Full build passed (two existing unused-field warnings). Settings, Dock pins and launcher layout hashes match the deployment backup; work area remains top 42 / bottom 1509 on the 2560 x 1600 primary display. The installed ChatGPT Dock cache still matches the Apps artwork pixel for pixel. Verification is recorded in `.local/desktop-sync-r12-2026-11-13/verification.json`.

`native/ydesk/tests/desktop_sync_test.cpp` uses isolated project-local desktop folders and real change notifications: add, batch addition, public folder addition, rename, deletion, stable addresses during queued icon work, page retention and deferred Edit refresh. It also creates a real `.lnk` to test shortcut enumeration. No real desktop entries are modified.

`native/ydesk/tests/launcher_interaction_test.cpp` covers collections-first layout, collection sizing and pagination, reorder persistence, collection return position, first click, fast reopen and dismiss behavior.

Build and fixture results do not establish final visual acceptance of a live Dock. The shadow adjustment is a targeted reduction; a matched live hover screenshot remains needed to assess the reported artifact.

## Limits

This watches Desktop contents, not arbitrary installation directories. Newly installed applications appear here when they create a desktop entry. Start's installed-app catalog still follows the existing initialization path. Existing custom order/grouping is retained for unchanged launch paths; renaming a shortcut creates a different launch path. Replacing artwork at the same path is handled by the existing source-stamped icon cache on a subsequent reload, not by this list merge.

## References and rollback

- [FindNextChangeNotification lifecycle](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-findnextchangenotification)
- [WaitForMultipleObjects](https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-waitformultipleobjects)
- Deployment journal: `.local/desktop-sync-r12-2026-11-13/application-deployment.json`.
- Rollback: `scripts/Native/Apply-InteractionCandidate.ps1 -Mode Rollback -BatchDirectory .local/desktop-sync-r12-2026-11-13`.
