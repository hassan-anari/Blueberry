# Media design conformance — MEDIA-01, MEDIA-02, OV-03, OV-06, OV-10 (PH06-MA-I02)

Sources: canonical PNGs in `docs/design/layouts/` (owner approval 2026-12-08), editable prototype
`docs/design/prototype/src/screens/*.mjs`, `SCREEN_SPECIFICATIONS.md`. Pixel-perfect matching is not the goal; every
intended region, action and workflow must be represented. Design fixture data (photos, counts, names) is never
reproduced as product data.

Disposition key: **IMPL** implemented with a real capability · **TRUTH** region present, says what is unavailable and
why (no invented value) · **COORD** needs another owner · **OWNER** material change needing owner approval.

Baseline = I01 candidate `613e14da` (captures in artifact 16451952793). "I02" column is filled per checkpoint.

## MEDIA-01 Media Library (`media`)

| Region / action (design) | I01 (613e14da) | Gap | I02 disposition |
|---|---|---|---|
| Page header: title + subtitle stacked, primary Import at the right of the top bar | back arrow + title in shared header; subtitle on its own row with an engineering badge and Import | subtitle detached from title, extra back arrow on a top-level route | IMPL: title/subtitle block, Import in the header row; engineering badge moved to a quiet footer/status line |
| Type tabs All / Video / Audio / Images / Final masters with counts | absent | missing | IMPL All/Video/Audio with real counts; Images TRUTH (images are not imported by this workflow); Final masters TRUTH (needs Content Domain registered revisions — COORD I02) |
| Filters: Content, Location, Needs attention · n | absent | missing | IMPL Needs attention (unsupported, missing, interrupted import, verify); Content filter IMPL from the asset's content id; Location TRUTH (no location data) |
| Selection + bulk bar (Attach to content, Tag, Generate proxies, Remove from library, usage notice) | single selection only | missing | IMPL multi-select (checkbox on tile, Ctrl/Shift), Remove from library with usage impact first (OV-09 pattern), Attach to content COORD (Content Domain permissions decide; disabled with reason when not permitted); Tag TRUTH (no tag store admitted); Generate proxies TRUTH (no proxy engine) |
| Tile: poster with duration chip, name, facts line (resolution · fps · duration · context), status chips | kind icon, name, duration · codec, one badge | no poster, no duration chip, no resolution/fps | IMPL poster frame from media@1 (seek + read_video, off the UI thread, cached by fingerprint) for video, waveform sketch for audio; duration chip; facts from the probe; chips for state and usage |
| Missing file tile with Relink… | not represented | missing | IMPL via `bbf_asset_check` (missing/changed) + Relink (OV-06 relink mode, identity verified) |
| Unsupported format tile (red chip) | "No audio track" warning badge | tone/wording | IMPL distinct Unsupported chip with reason |
| Right column: Storage (disk free, referenced originals, generated data, Clear generated cache) | Asset detail + Jobs + Dependencies panels | detail and jobs occupy the storage column; storage absent | IMPL Storage panel with real numbers (free space of the data volume, sum of referenced original sizes, generated cache bytes = 0 until proxies exist); asset detail moves to MEDIA-02; jobs move to OV-03 + MEDIA-02; dependencies stay as a compact "Speech tools" status row (opens Packages) |
| "1 missing file — Relink checks…" notice card | absent | missing | IMPL when ≥1 missing |
| Duplicate entries for the same file (I01 shows sp_long.mkv twice) | duplicates allowed | design says duplicates are skipped (same fingerprint) | IMPL duplicate detection by fingerprint in OV-06 |

## MEDIA-02 Asset Detail / Preview (`media/:asset`)

| Region / action | I01 | Gap | I02 |
|---|---|---|---|
| Separate route with breadcrumb `Media library / name ▾` | no route; detail is a side panel | missing page | IMPL a real MEDIA-02 page on route `media/:asset` (I01 marks MEDIA-02 available but draws the MEDIA-01 page) |
| Header actions Relink, Open in Subtitle Studio (primary) | handoff button inside job rows | misplaced | IMPL in header; Open in Subtitle Studio enabled when a verified transcript exists, else offers Transcribe (OV-10) |
| Preview area with Proxy/Original chips, aspect 16:9 / 9:16 / 1:1, Fit/Crop | absent | missing | IMPL frame preview at the playhead (media@1 seek + read_video), aspect/fit controls as view transforms; Proxy chip TRUTH (original only) |
| Transport: prev/play/next frame, timecode, frame n · rate, volume | absent | missing | IMPL frame step and scrub with exact timecode; Play TRUTH (no audio output service in the product) — OWNER if a playback service is wanted |
| Timeline ruler + waveform, caption "Waveform from local audio extraction · peak" | absent | missing | IMPL waveform from media@1 PCM (peaks computed on a pool job, cancelable, cached); ruler always left→right |
| Probe section (container, video, frame rate, timebase, rotation, audio, duration, size) | partial facts | incomplete | IMPL from probe JSON |
| Identity (fingerprint + copy, path, imported) | SHA truncated | incomplete | IMPL with copy action |
| Used in (contents) | absent | missing | IMPL from the asset's content and transcript documents (read-only, Content Domain authority) |
| Proxy section | absent | — | TRUTH ("no proxy; exports read the original") |
| Transcripts & jobs for this asset | side panel on MEDIA-01 | — | IMPL section on MEDIA-02 (provenance, retry, handoff) |

## OV-06 Media Import / Relink / Consent

| Region / action | I01 | Gap | I02 |
|---|---|---|---|
| Path field + Browse… | text input only | no picker | IMPL native file/folder picker (shared path helper, coordinate if CUI change needed) |
| File list with thumbnail, facts, status (OK / Unsupported / Duplicate · skip), per-file checkbox | single path | missing | IMPL list for a folder or multi-select; pre-probe per file off the UI thread; duplicate by fingerprint |
| Consent checkboxes (rights/consent; location analysis) and local-only note | consent as dialog description text | not an explicit act | IMPL rights/consent checkbox required to import; location analysis TRUTH (no location analysis capability) |
| Attach to: content ▾ | absent | missing | COORD Content Domain (attach permitted only through Content Domain authority); default "new content per file" as today |
| Import N files (count) | Import | — | IMPL |
| Relink mode (identity check size/duration/fingerprint) | absent | missing | IMPL `bbf_asset_relink` |
| Close button | removed in I01 (unnamed glyph for UIA) | regression vs design | IMPL named close button |

## OV-10 Transcription Setup / Model Selection

| Region / action | I01 | Gap | I02 |
|---|---|---|---|
| Title with icon and close | title only | — | IMPL |
| Speech language dropdown + note | segmented Persian/English | control type, note | IMPL dropdown with supported-language note |
| Align to script (hints only) | absent | — | TRUTH (no approved script attached in this workflow; asr@1 has no alignment input) — COORD Subtitle Studio |
| Model cards: installed/recommended/update/Install, cloud provider row "Unavailable" | cards, Verified/Not installed, size unknown | no Recommended, no Install action, no provider row | IMPL Recommended (rule: installed + supports language + newest installed version; stated), Install → Packages (OV-05 path, exact version) ; cloud row TRUTH: "Not available — this build is local-only" (local-first policy; no provider calls) |
| Glossary (brand terms) | absent | — | TRUTH (asr@1 has no vocabulary input; glossary shown read-only with reason) — OWNER/COORD |
| Footer: runs locally · ETA · nothing leaves this PC | "Runs locally…" text | no ETA | IMPL ETA from the measured real-time factor of this model on this PC when known, else "time unknown" |

## OV-03 Job Center / Notifications (shared overlay)

| Region / action | I01 | Gap | I02 |
|---|---|---|---|
| Row title names the item ("Transcribe Bazaar Story (local)") | generic "Transcription" | missing item name | IMPL localised title with asset name (media rows only, guarded) |
| Sub-line facts ("CPU · no upload", time left) | % · stage | — | IMPL "On this PC · no upload" + stage + time left when the rate is known |
| Import (fingerprint) jobs visible with progress/cancel | not a job | — | IMPL (F3) |
| Notifications tab with outcomes | Notifications 0 | media outcomes not posted | COORD shared Job Center (only through the existing notification API if present; else recorded) |

## Coordination log
| Date | With | Subject | Link | State |
|---|---|---|---|---|
| 2026-12-11 | BB-UX01 reviewer | this matrix; material improvements list | Issue #100 comment | requested |
| 2026-12-11 | Subtitle Studio (#93) | MA-06 combined test plan | PR #93 comment | requested |
| 2026-12-11 | Content Domain I02 (#103/#79) | transcript range-parts representation; attach-to-content authority | PR #103 comment | requested |

## I02 result per surface (product captures of the run named in HANDOFF.md; sheets `ux-compare/compare_*.png`)

| Surface | Implemented with a real capability | Present, truthfully unavailable (reason shown) | Needs another owner / owner approval |
|---|---|---|---|
| MEDIA-01 | title+subtitle block in the shared header, Import (primary) in the header, type tabs with real counts (All/Video/Audio), Needs-attention filter with count, multi-select + bulk bar, Remove from library (impact first, originals untouched), tiles with real poster frames (media@1 seek+read_video), duration chip, facts line (resolution · fps · duration or kHz · ch), state/transcript chips, Missing file + Relink, interrupted/cancelled/duplicate import tiles with Dismiss, Storage panel (free space, referenced originals, transcript documents, previews in memory, Clear disabled because nothing is on disk), attention card, Speech tools row | Images tab, Final masters tab (empty state with reason), Content filter, Location filter, Attach to content, Tag, Generate proxies | Attach to content → Content Domain authority (COORD); global search box and back control are shared-shell decisions (UI-POLISH-05/06), unchanged |
| MEDIA-02 | route `media/:asset` page, breadcrumb title, Relink / Transcribe / Open in Subtitle Studio in the header, frame preview at the playhead (real decoded frame, rotation applied), aspect 16:9/9:16/1:1 and Fit/Crop, frame step, timecode, frame number and rate, time ruler, waveform from the same 16 kHz mono PCM with click-to-seek and peak dBFS, Probe, Identity (fingerprint + Copy, path, imported), Used in, Proxy, Transcription jobs with provenance/retry/handoff | Play with sound (no audio output service), proxy chip (original only) | audio playback service = OWNER decision |
| OV-06 | path field + Add + native Browse (cui_app_file_dialog, Win32), drag-and-drop, per-file list with media@1 pre-check before import (OK / Unsupported / Cannot be read, facts), per-file checkbox, required rights/consent checkbox, Import N files, Relink mode (fingerprint must match) | location analysis checkbox, Attach to existing content | Attach → Content Domain (COORD) |
| OV-10 | title with the file name, dialog close named, Speech language dropdown + note, model cards with Recommended rule, Install → Packages (exact version), size unknown until a verified catalogue, local-only footer with ETA measured from this PC's own jobs (else "time not known yet") | Align to script, cloud provider row, glossary | glossary/script input = OWNER/COORD (asr@1 has no such input) |
| OV-03 | transcription rows name the file, sub-line "on this PC · no upload", import (fingerprint/verify) jobs with progress and cancel, preview jobs listed while running | — | Notifications for media outcomes: shared Job Center (COORD); a long list overflowing the drawer is a shared OV-03 item reported to its owner |
