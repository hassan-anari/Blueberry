# [PH03][B] UI-POLISH-08 — semantic icon audit (Hugeicons Stroke Rounded 4.4.0 only)

Package, version, licence unchanged: `@hugeicons/core-free-icons` 4.4.0, MIT, tarball SHA-256
`c69dae55981a6316bcfe90037dc54dab008367d032344930d1f021a3c691c3d1` (HUGEICONS.lock). No second icon library.
Regeneration reproduced the committed baseline font byte-for-byte first (`f2593f18…ac20`) with the locked tools
(Python 3.12.16, fonttools 4.61.1, picosvg 0.23.0, skia-pathops 0.9.2), then the map below was applied.
Configure-time gate `bb_iconfont_check.py` passes (font SHA, every CUI_ICON_* code point, every name the shell uses).
The staged manifest is `licenses/Hugeicons-4.4.0-icon-map.tsv` (= assets/ui/icons/hugeicons-glyphs.tsv).

## Changes (semantic id → Hugeicons component)

| Where | Before | After | Reason |
|---|---|---|---|
| Sidebar · Discovery | `compass` → Compass01 | `discovery` → DiscoverCircle | Compass01 reads as a map/needle; Discovery is "discover content", Hugeicons' own Discover glyph |
| Sidebar · Content Board | `columns-2` → LayoutTwoColumn | `board` → Kanban | the module is a Kanban board; two columns read as a layout toggle |
| Sidebar · Inbox | `mail` → Mail01 | `inbox` → Inbox | the module is a unified social inbox, not e-mail |
| Sidebar · Templates | `layers` → Layers01 | `templates` → LayoutTemplate | Layers reads as stacking order (editor); the module lists templates |
| Settings rail · Updates & diagnostics | `refresh-cw` → Refresh | `updates` → DownloadCircle01 | the reload arrow means "reload this view"; kept only on the "Check for updates" action itself. SystemUpdate01 was rejected: it is a gear and duplicated Settings |
| Settings rail · Account, privacy & support | `user` → User | `account-settings` → UserAccount | account card vs a bare person (the person glyph stays for user lists) |
| Account / sync UI (new) | — | `user-switch` → UserSwitch, `cloud-sync` → CloudSync | AUTH-01/02 account switching and the per-workspace sync state |

## Reviewed and kept

Overview `house`, AI Agent `sparkles`, Brand `tag`, Calendar `calendar`, Director Studio `clapperboard`, Media Library
`image`, Subtitle Studio `captions`, Video Editor V2 `film`, Publishing `send` (mirrors in RTL), Automation `workflow`,
Analytics `chart-column`, Packages `package`, Settings `settings`; header Search `search`, Job center `list-checks`,
Notifications `bell`, Help `circle-help`, Account `circle-user`; navigation: Back `arrow-left/right` (semantic resolver,
mirrors), sidebar collapse `chevrons-left/right` (mirrors), "go" arrows (mirror); playback and time-axis icons never mirror.
Status lines: `info`, `circle-alert`, `circle-check`, `circle-x`, `triangle-alert`, `cloud-off`, `clock`, `hard-drive`
(local storage on this device) — each matches its meaning.

The previous ids stay in the map (CUI widgets and other call sites still use `compass`, `columns-2`, `mail`, `layers`,
`refresh-cw`, `user`); only the call sites listed above moved.
