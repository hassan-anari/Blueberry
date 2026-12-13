# Shared design findings (one entry per root cause)

Severity scale: UX-BLOCKER · DESIGN-BLOCKER · HIGH · MEDIUM · LOW · PROPOSAL.
Each finding lists the screens it was observed on, the evidence, and a single shared correction. Screen-level
symptoms of these root causes are **not** repeated in [SCREEN_SPECIFIC_FINDINGS.md](SCREEN_SPECIFIC_FINDINGS.md).

Remediation package keys (see [VISUAL_REMEDIATION_PLAN.md](VISUAL_REMEDIATION_PLAN.md)):
**P1** Product-surface hygiene · **P2** Formatting, digits and bidi · **P3** Shell and navigation ·
**P4** Visual content and shared CUI components · **P5** Responsive layout · **P6** Editor interaction patterns ·
**P7** Capability and unavailable-state language.

---

## S-01 Engineering and diagnostic content in product chrome — HIGH (P1)

**Observed:** DIR-03, SUB-01/02/03/04, MEDIA-01/02, SET-05, PLAN-01, AGENT-01, every unavailable route.

- Build/trust badges on page bodies: "Engineering build · test signatures", "director_view@1 admission candidate",
  "bb.subtitle 1.1.0 · subtitle@1", "Semantic: Rules (private)", "Engineering build · test trust".
- Diagnostics in status bars and captions: "687 × 660 BGRA8 · 47/47", "render_preview 540x960 · ac355201691d",
  "CPU renderer · idle", "GPU: disabled".
- Raw status codes as user values: `BBF_OK` (SET-05 diagnostics), `BBF_E_INTERRUPTED`, `BBF_CANCELLED` (Media jobs).
- Sync internals: "Operations waiting to sync: 30" (PLAN-01 subtitle), "Synced up to revision r6" next to "Sync pending".
- Unavailable routes render the route template and context contract (`director/:id/scene/:scene`,
  `cnt + scn + scene rev (sN) + linked script rev`) to the user (evidence: `base-cdi/ui/DIR-03_*` headless).

**Why it matters:** creators cannot act on these strings; they make a finished product read as a test harness and bury
the one status line that matters. This is the single largest contributor to the "not professional" impression.

**Correction (one policy, one helper):**
1. Introduce one presentation rule: diagnostics appear only in SET-05 *Updates & diagnostics* and in a per-surface
   "Details" disclosure (collapsed by default, copyable). Engineering builds show **one** discreet build marker in the
   title bar / About, never on page bodies.
2. One `bbf_status → (localized title, one-sentence recovery, optional code)` table shared by all surfaces; the code is
   shown only inside Details ("Error code BBF_E_INTERRUPTED · Copy").
3. Unavailable-route page uses the OV-07 pattern (title, one sentence, optional action); route templates are removed.

Acceptance: no `BBF_`, hash, `@1`, pixel-format or route-template string visible on any product page in default state
(EN/FA × Light/Dark), verified by UIA text walk.

## S-02 Raw identifiers instead of display names — HIGH (P1)

**Observed:** sidebar workspace switcher on all pages ("Workspace 768bf…", "Brand 82a86b65", "e1ddbf18 فضای کار"),
AGENT-01 ("Scope: 76af5fd2", context UUID `76af5fd2-928b-4b10-aeab-…`), SUB-02 ("ID w000008"), SUB-03 (package ids +
content hashes as secondary text), MEDIA-02 provenance (full UUIDs and digests), DIR-03 (`sofa_two_seat`,
`table_coffee_round` technical asset ids as the object subtitle; object names `coffee_table`, `lounge_chair`).

**Correction:** shared display-name resolver: workspace / brand / scope / asset / template / object → localized display
name; fallback "Untitled workspace", "Untitled brand", catalogue display name for assets ("Coffee table, round").
Identifiers are available only through Details / tooltip / "Copy ID". Director object default names come from the asset
catalogue's localized `display_name` (EN + FA), not the snake_case key.

## S-03 Date, time and number formatting — HIGH (P2)

- Content Board / Detail print `YYYY-MM-DD HH:MM UTC` (`src/ui/bb_shell_content.c:738-740` formats ISO to "… UTC").
  The user's local zone is never applied and there are no relative times ("2 h ago").
- Large numbers ungrouped ("321 / 2000000", AGENT-01 usage); FA usage numbers keep Latin digits while the rest of the
  FA UI uses Persian digits.
- **User content is digit-transformed:** the file name `مصاحبه interview (1).wav` renders as `(۱)` in an EN UI
  (MEDIA-01). Locale digit shaping must apply to UI-generated numbers only.
- Durations are mixed ("20:00", "2:01", "00:00.400", "2.900 s") across Media / Subtitle.

**Correction:** one `bb_fmt` module: local date/time with zone (owner decision: same semantics as PLAN-02), relative
time for recent activity, grouped numbers, locale digits for UI-generated values only, one duration style per context
(media length `m:ss`, subtitle timing `mm:ss.mmm`). Never shape digits inside user strings, file names, paths or IDs.

## S-04 Bidirectional text isolation — HIGH (P2)

- SUB-04: mixed-script output path `…\ss-root\پوشه خروجی\exports` renders scrambled (segments and separators reordered).
- AGENT-01 (EN locale): an FA/EN reply ("بلوبری تولید محتوا … Blueberry …") is laid out as an LTR paragraph and
  fragments; FA locale renders the same reply correctly.
- MEDIA-01: file name with Persian + Latin + parentheses reorders; workspace name "Media رسانه" shows as "رسانه Media".

**Correction:** shared text-run policy in the CUI label/edit widgets: (a) user-authored paragraphs take direction from
the first strong character, independent of UI locale; (b) paths, file names, URLs, IDs, versions and code are wrapped in
LRI…PDI (or rendered as forced-LTR runs) inside any locale; (c) names in mixed lists use FSI…PDI. Add bidi fixtures for
paths, file names with brackets and digits, and mixed chat replies to the existing Agent bidi suites (Q1_bidi) so all
modules share them.

## S-05 Visual content is missing from visual-first surfaces — HIGH, contributes to DESIGN-BLOCKERs (P4)

VISUAL_DIRECTION requires "Discovery and Media use thumbnail galleries; Content Board uses visual cards; Subtitles show
real template preview". Actual:

- PLAN-01 cards: title + stage + format only (no thumbnail, due date, assignee, progress, channel).
- MEDIA-01: identical waveform placeholders for video files; no poster frame, duration overlay or aspect.
- SUB-01 project chooser: text list. SUB-03 template catalog: text list with hashes; SUB-02 style picker: text chips.
- PLAN-02 chips: text only, no stage colour bar contrast or thumbnail in day panel.

**Correction:** one shared `bb_thumb` tile (aspect frame, poster or designed placeholder, duration/format overlay,
status badge) and one `bb_template_tile` (rendered subtitle sample frame from the subtitle engine's existing
`render_preview`, which already produces 540×960 frames). Where a poster cannot be produced yet, the placeholder must
still carry format, duration and aspect so items are distinguishable (two "sp_long.mkv" cards are currently identical).

## S-06 Shell header, navigation and context — HIGH (P3)

- Back arrow is drawn on root pages with no history (Overview, Settings, Auth) and on pre-shell Auth pages.
- Global search is an icon only; approved header shows the labelled search field with `Ctrl K` (shortcut exists in
  `bb_shell.c:566`).
- Focused editors (DIR-03, SUB-02) show a generic title ("Scene editor", "Subtitle Studio") without the content-item
  breadcrumb the IA requires ("Content item / Director / Scene"), so content identity is not visible.
- Naming drift: nav "AI Agent" vs page "Agent workspace"; nav "Packages" opens a page titled "Settings"; "Subtitle
  project chooser" vs approved "Subtitles".
- Unimplemented routes look identical to implemented ones in the sidebar and lead to a developer placeholder (S-01).

**Correction:** header contract: back arrow only when history exists; search field ≥ 1280 px wide (icon below);
breadcrumb slot fed by the content UUID for editors; one string table for nav label = page title; sidebar items for
routes not in this build get a quiet "Not in this version" tooltip + OV-07 page (owner may prefer hiding — see PROPOSAL UX-P07).

## S-07 Responsive behaviour and space utilisation — HIGH (P5)

- 1280×720 / 1366×768: Director and Subtitle keep the full 240 px sidebar; viewport/preview are cramped
  (`DS-WIN_studio_en-light_1280x720`, `SS-WIN_studio_fa-light_1280x720`). The IA says focused editors collapse navigation.
- PLAN-02 at 1280×720 @150 %: chips reduce to "Pu…", "Tra…" — the spec's rule (cells < 120×96 → week/list) is not applied.
- PLAN-01: fixed column width clips the "Scheduled" column at 1600 px while ~45 % of the canvas height is empty.
- MEDIA-01 at 1280 FA: inspector reflows below the grid, pushing Transcribe and job status below the fold.
- 1600×1000: large unused areas on HOME-01 (lower third), AUTH-01/02/03 (~65 %), SET-05 (lower half), AGENT-01
  (transcript), PLAN-04 (right column below actions).

**Correction:** shared breakpoint table (≥1600 full; 1366–1599 editors auto-collapse sidebar to rail; ≤1365 inspector
becomes a toggleable side sheet, never stacked below); calendar month→week fallback; board columns flex between
240–320 px with horizontal scroll only when the sum exceeds the canvas; max content width + centred layout for
form pages (Auth, Settings).

## S-08 Capability, limitation and disabled-state language — MEDIUM (P7)

- Limitation copy is long and technical and often duplicated ("Workspace storage is not available in this build;
  counts are not shown." twice on HOME-01; four sentences about time zones in PLAN-02; SRT plain-text banner on the
  Studio page).
- HOME-01 empty-state message says storage is unavailable when the real state is "no workspace open".
- Primary actions disabled without a reason (HOME-01 "New content", AUTH-01 "Sign in", PLAN-04 all actions).
- Approved regions are **removed** instead of showing their designed unavailable state (HOME-01 December plan /
  Recently published, AGENT-01 permissions panel). This contradicts "do not degrade the surrounding interface".

**Correction:** one `bb_capability_notice` (OV-07 family): one-line title, ≤ 1 sentence, optional action, details
disclosure. Disabled primaries show the reason as tooltip + helper line. Regions whose module is absent keep their
frame with the notice.

## S-09 Truncation where space exists — MEDIUM (P5)

Job titles and states ("sp_off....", "Complet..."), FA workspace switcher ("هیچ فضای کاری ب…"), calendar chips,
Agent context lines. **Correction:** flexible label widths, two-line clamp for titles in cards/chips, full text in
tooltip and UIA name. Add a FA long-string fixture to the shared screenshot suites.

## S-10 Editing interaction model — HIGH (P6)

- Explicit per-field Apply/Revert for Director object position and Subtitle word timing; numeric steppers only.
- Director has no undo/redo (no `undo` symbol in `bb_shell_director.c` / `bb_director.c`), and its orbit buttons use
  `ROTATE_CCW` and `REFRESH_CW` glyphs that read as Undo/Redo.
- No drag-and-drop or keyboard move between Board columns or Calendar days (no drag handling in
  `bb_shell_content.c`, `bb_shell_calendar.c`); stage change requires opening Content Detail, where it is disabled.

**Correction:** shared editor pattern: edits apply live to the working copy with one undo stack per editor
(Ctrl Z / Ctrl Shift Z), Save commits a revision; numeric fields support scrub/arrow keys; orbit uses dedicated
orbit icons with labels. Board/Calendar get drag + keyboard move (Space to pick, arrows, Enter to drop) with the
dependency warning the spec defines. Material change → PROPOSAL UX-P03.

## S-11 Shared component coverage — MEDIUM (P4)

LIB-01 (internal showcase) covers buttons, inputs, segmented controls, chips, lists, dialogs; it lacks the board card,
calendar cell/chip, timeline track, media tile, template tile, inspector section, conversation bubble and capability
notice from the approved component library. Feature agents therefore built bespoke variants with diverging radii,
paddings and badge styles (compare PLAN-01 cards, MEDIA tiles and SUB-03 rows). **Correction:** add these to CUI/LIB-01
first and migrate surfaces (P4).

## S-12 Accent, hierarchy and density — LOW (positive with polish)

Positive: the warm-graphite palette, restrained beige primary, Inter/Vazirmatn pairing, 36–40 px controls and quiet
dividers match VISUAL_DIRECTION in all four theme/locale combinations; the Light theme is consistent, and the Director
viewport correctly keeps a neutral canvas in Light (owner canvas rule). Polish: too many pill badges of equal weight
compete in headers (S-01 removal resolves most); section titles inside cards sometimes match page-heading weight.

## S-13 Keyboard and accessibility — MEDIUM (P6)

Positive: Ctrl K, Ctrl J, Alt ←/→, Ctrl Shift L, Ctrl S (content, director), Ctrl Z (subtitle), Esc for Job Center; UIA
walks exist for most surfaces; focus ring evidence (SS24). Gaps: no keyboard move for board/calendar; Director lacks
undo; icon-only header actions rely on tooltips only; no evidence of a screen-reader pass (UIA tree ≠ Narrator/NVDA
experience). **Correction:** keyboard map per surface in-app (Help → Shortcuts), keyboard move (S-10), and one
Narrator smoke pass per surface before product acceptance.

## S-14 Localization quality — MEDIUM (P2)

Positive: shell, navigation, inspectors and dialogs mirror correctly; Persian digits and Jalali primary dates in FA;
Saturday week start in FA (owner decision 2); timeline/3D axes stay LTR (owner decision 3). Gaps: S-03 digits, S-04
bidi, S-09 truncation, untranslated technical object names in FA Director, English template names in FA Subtitle
style list (acceptable if they are brand names — owner to confirm).
