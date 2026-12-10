# BB-UX02 shared UI foundation — interfaces and adoption handoff

Branch: `ux/ux02-shared-foundation` (base `phase03/integration` @ `ac7f57bf`). Owner: BB-UX02 (UX/UI Quality Lead).
Review basis: BB-UX01 PR #106 (`qa/ux01/`), shared findings S-01…S-14, packages P1…P7.

Feature owners adopt these **in their own branches** after rebasing on (or cherry-picking) the foundation commits.
BB-UX02 does not push to feature branches. Nothing here changes an engine, a contract, a package identity or an
authority boundary.

## 1. Interfaces

### `src/ui/bb_present.h` — portable (in `bb_ui_core`, no CUI)
| Need | Call | Rule |
|---|---|---|
| Status for users | `bb_status_text(locale, code)`, `bb_status_action(locale, code)`, `bb_status_sentence(...)` | Never print `bbf_status_name()` on a product page. |
| Status for Details / SET-05 | `bb_status_detail(code, out, cap)` | LTR-isolated `BBF_E_X (-13)`; only inside a Details disclosure. |
| Component health | `bb_health_text(locale, code)` | "Running / Not available / Problem". |
| Names | `bb_display_name(locale, BB_NAME_*, name, out, cap)` | Stored name byte-exact, else localized "Untitled …". Never an id. |
| Catalogue key fallback | `bb_humanize_key()` | Last resort only; prefer the catalogue's localized `display_name`. |
| Id guard (tests) | `bb_looks_like_id(s)` | Use in UIA text walks to assert no ids on product pages. |
| Local time | `bb_fmt_when(locale, digits, iso, out, cap)` / `bb_fmt_datetime(...)` | Local zone, relative when recent, user's calendar; zone only with `BB_DT_WITH_ZONE`. |
| Numbers / sizes | `bb_fmt_number`, `bb_fmt_bytes` | Grouped; UI digits follow the digits setting. |
| Durations | `bb_fmt_duration(..., BB_DUR_CLOCK | BB_DUR_PRECISE)` | Media length `m:ss`/`h:mm:ss`; subtitle timing `mm:ss.mmm`. |
| Paths | `bb_fmt_path(path, out, cap)` | LRI…PDI, bytes preserved, digits never localised. |
| User names in UI text | `bb_fmt_user_name(name, out, cap)` | FSI…PDI, bytes preserved. |
| Plain user text direction | `bb_text_auto_dir(s)` | First strong. **Markdown/chat bidi stays with PR #67 (Agent C-03, BB-CUI-008).** |

### `src/ui/bb_ui_kit.h` — native CUI components
| Component | Call | Used for |
|---|---|---|
| Status sentence (frame buffer) | `bb_status_sentence_s(sh, code)` | Any inline failure line. |
| Details disclosure | `bb_details_begin/row/status/end` | Ids, versions, hashes, engine ids, codes — collapsed by default, Copy per row. |
| Capability notice (OV-07 family) | `bb_capability_notice(sh, id, &bb_notice)` | Unavailable / limitation / offline / problem; title + ≤1 sentence + optional action. |
| Region kept in place | `bb_region_unavailable(sh, id, title, icon, &notice, min_h)` | An approved region whose module is absent. Never remove the region. |
| Thumbnail tile | `bb_thumb_tile(sh, id, &bb_thumb)` + `bb_thumb_grid_begin/end` | Media, content cards, subtitle projects, scenes. Typed placeholder when no poster. |
| Template tile | `bb_template_tile(sh, id, &opts)` | Subtitle template catalogue/picker: 9:16 rendered sample, human traits, "In use". |
| Inspector section | `bb_inspector_section_begin/end`, `bb_inspector_fact` | Director, Subtitle, Media, Agent context. |
| Breadcrumb | `bb_breadcrumb(sh, id, labels, n)` | Focused editors: Content item › Director › Scene. |
| Timeline | `bb_timeline_ruler`, `bb_timeline_track`, `bb_timeline_frac` | Subtitle cues, Director shot strip, media waveform overlays. Always LTR. |
| Responsive | `bb_layout_breakpoint`, `bb_layout_editor_rail`, `bb_layout_calendar_month_fits`, `bb_layout_board_column`, `BB_FORM_MAX_WIDTH` | P5 rules. |

## 2. Per-owner adoption list (presentation only)

| Owner / PR | Adopt | Findings closed |
|---|---|---|
| Calendar — PR #87 | `bb_layout_calendar_month_fits` → auto week view; `bb_fmt_when` for timed entries; `bb_capability_notice` for cadence/time-zone limitations (one sentence each); workspace label via shell (already fixed in foundation). | PLAN-02-1, S-07, S-08 |
| Agent — PR #67 | `bb_display_name(BB_NAME_SCOPE/BRAND, …)` for the scope chip and context line (ids into Details); `bb_fmt_number` for usage; permissions region via `bb_inspector_section` (+ `bb_region_unavailable` if the data is not yet exposed). Markdown bidi stays yours (C-03, BB-CUI-008). | AGENT-01-1, S-02, S-03 |
| Director — PR #86 | Remove build/admission badges and the diagnostics status bar from the page (move into `bb_details_*`); object labels from the asset catalogue `display_name` (fallback `bb_humanize_key`); `bb_breadcrumb`; `bb_layout_editor_rail`; distinct orbit icons; 9:16 shot preview frame (letterbox the viewport to the shot aspect with safe guides; the engine already renders 9:16); shot strip of 9:16 `bb_thumb_tile` (aspect `BB_ASPECT_9_16`); add-object shown via `bb_capability_notice` until the asset library exists; "Use GPU" to Settings; FA shot names localised; one Apply per inspector until UX-P03. Delta record: `qa/ux01/DIRECTOR_DESIGN_DELTA.md` (DM1–DM6, 2026-12-11). | DIR-03-1/2/3, DM1–DM6, S-01, S-02, S-06, S-07 |
| Subtitle — PR #93 | Remove engine/hash badges (Details); `bb_template_tile` for catalogue and style picker (frame from the existing `render_preview`); `bb_timeline_ruler/track` for the bottom timeline; `bb_fmt_path` for the export path; `bb_fmt_duration(BB_DUR_PRECISE)` for timing; word id into Details; `bb_layout_editor_rail` (rail below 1600 px, preview ≥ 300 px); two-line template names (M1); cue blocks via `bb_timeline_track` (O6); round ruler steps (L1); `bb_thumb_tile` placeholders (L4). Delta record: `qa/ux01/SUBTITLE_DESIGN_DELTA.md` (M1–M5, L1–L6, 2026-12-11). M3 editable-path direction waits on the shared text-input rule with PR #67. | SUB-01…04, M1–M5, S-01, S-04, S-05, S-07 |
| Media — PR #101 | `bb_thumb_tile` grid (typed placeholder now, poster when the engine provides a frame); `bb_fmt_user_name` for file names (fixes digit shaping); `bb_status_text/action` for job states, codes into Details; `bb_fmt_duration(BB_DUR_CLOCK)`, `bb_fmt_bytes`; inspector via `bb_inspector_section`; provenance ids into Details. | MEDIA-01/02, S-01, S-03, S-04, S-05 |
| Content Domain — PR #103 | Board cards via `bb_thumb_tile` (content kind) or the card conventions; `bb_layout_board_column`; history times already local via foundation `when_text`. | PLAN-01-2, S-05, S-07 |

Rebase note: the foundation touches `assets/i18n/{en,fa}.json` (append-only keys plus `cnt.sync_pending_n` copy),
`bb_shell_*.c` hygiene lines and `src/ui/CMakeLists.txt` (two new sources). Conflicts, if any, are additive.

## 3. Owner proposals (not adopted)
UX-P01…UX-P09 remain proposals. The AUTH-01/02 restoration keeps the existing action order (UX-P01 not applied).
