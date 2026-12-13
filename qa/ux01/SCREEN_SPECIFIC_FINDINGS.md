# Screen-specific findings

Only issues not explained by a shared root cause (S-xx) are listed here; shared symptoms are referenced by id.
Evidence paths are relative to [evidence/](evidence/). `win32` = real window; `headless` = software render (limitation).

## Application shell (all routes) — baseline `phase03/integration`
Shared: S-01, S-02, S-06, S-07. No additional screen-specific items.

## HOME-01 Overview — baseline (win32 empty, headless populated)
Evidence: `compare/HOME-01_empty.jpg`, `compare/HOME-01_populated.jpg`, `compare/HOME-01_fa-light.jpg`, `annotated/HOME-01_en-dark_win32.jpg`.
- **HOME-01-1 DESIGN-BLOCKER** — "December plan" and "Recently published" regions are absent instead of shown in their
  unavailable state (S-08). Lower third of the canvas is empty at 1600×1000.
- **HOME-01-2 HIGH** — Empty state reports "Workspace storage is not available in this build" (twice) when the real
  condition is that no workspace is open; the empty state should offer *Open / create workspace* as its primary action.
- **HOME-01-3 MEDIUM** — "Needs your attention" holds a system limitation, not an actionable item; it should list
  approvals, failed jobs, missing packs (approved intent) and collapse when empty.
- **HOME-01-4 MEDIUM** — Production pipeline in the populated state shows bars without counts/links to the board column;
  each row should open PLAN-01 filtered to that stage.
- Positive: week strip follows owner decision 2 (Saturday start in FA, Jalali primary), Ask Agent entry present.

## AUTH-01 Sign in / register — baseline (win32)
Evidence: `compare/AUTH-01.jpg`, `annotated/AUTH-01_en-dark_win32.jpg`.
- **AUTH-01-1 DESIGN-BLOCKER** — Approved split layout (identity panel, local-work-without-account explanation,
  language/theme selector) replaced by three stacked utility cards in the left third of the window.
- **AUTH-01-2 MEDIUM** — "Blueberry server" configuration is given equal weight with sign-in; it belongs in an
  "Advanced / self-hosted server" disclosure.
- **AUTH-01-3 LOW** — Account mode toggle ("Existing account / New account") is visually weaker than the field labels.

## AUTH-02 Recovery / session — baseline (win32)
Evidence: `compare/AUTH-02.jpg`.
- **AUTH-02-1 HIGH** — Same structural reduction as AUTH-01 (single narrow column, header chrome); session/device list of
  the approved design is represented only as text.

## AUTH-03 Workspace chooser — baseline (win32)
Evidence: `compare/AUTH-03.jpg`.
- **AUTH-03-1 HIGH** — Approved workspace cards (logo, role, last opened, sync state) replaced by a name field and a
  list; acceptable for the empty state, but the populated chooser must use cards (S-05).
- **AUTH-03-2 MEDIUM** — Create-workspace and join/sign-in actions share one column without hierarchy.

## PLAN-01 Content Board — baseline (win32)
Evidence: `compare/PLAN-01.jpg`, `compare/PLAN-01_fa-light.jpg`, `annotated/PLAN-01_en-dark_win32.jpg`.
- **PLAN-01-1 HIGH** — No drag or keyboard move between columns (S-10); stage changes are effectively impossible from the board.
- **PLAN-01-2 HIGH** — Columns fixed width; the last column is clipped at 1600 px in EN and FA (S-07).
- **PLAN-01-3 MEDIUM** — "Changes refused by the server: 2" banner has no action (review / retry / discard).
- **PLAN-01-4 MEDIUM** — Disabled "Pillar · Assignee · Due" pseudo-filter; either remove until available or show as a
  real disabled filter with tooltip.
- Positive: column counts, quick add, format chips, FA mirroring of column order.

## PLAN-04 Content Detail — baseline (win32)
Evidence: `compare/PLAN-04.jpg`.
- **PLAN-04-1 DESIGN-BLOCKER** — The approved production stage stepper (Brief → Script → Filming → Editing → Approval →
  Publish → Insights) is missing; the page has no workflow orientation.
- **PLAN-04-2 HIGH** — All actions disabled (Change stage, Open in Director, Open in Subtitles, Publish) on the
  promoted baseline. When PR #86 / #93 land, *Open in Director/Subtitles* must be enabled with the same content UUID
  (IA rule) — coordinate, not a new task.
- **PLAN-04-3 MEDIUM** — Title repeated (page title + card title); sync statements contradict ("Synced up to revision
  r6" vs "Brief b3 · Sync pending").

## PLAN-02 Calendar — PR #87 `phase03/calendar-w03a` (win32)
Evidence: `compare/PLAN-02.jpg`, `compare/PLAN-02_fa-dark.jpg`, `compare/PLAN-02_month.jpg`, `annotated/PLAN-02_en-dark_win32.jpg`.
- **PLAN-02-1 HIGH** — Chip truncation and missing week/list fallback (S-07, spec "Minimum-size behaviour").
- **PLAN-02-2 MEDIUM** — No drag-to-move with dependency warning (spec contextual action; S-10).
- **PLAN-02-3 MEDIUM** — Day panel shows one line per entry; add stage colour, thumbnail and *Open* action.
- **PLAN-02-4 LOW** — Gregorian/Jalali toggle sits at the same level as Month/Week/List; consider a compact toggle (UX-P06).
- Positive: closest structural match of all reviewed screens; dual calendar labels, filter panel with counts,
  honest cadence notice. Functional QA PR #102 (NOT ACCEPTED, CAL-06) is a separate engineering matter.

## AGENT-01 AI Agent workspace — PR #67 `phase04/agent-bridge-m1` (win32 via QA PR #92 artifacts)
Evidence: `compare/AGENT-01.jpg`, `compare/AGENT-01_fa-light.jpg`, `annotated/AGENT-01_en-dark_win32.jpg`.
- **AGENT-01-1 DESIGN-BLOCKER** — Approved permissions / approval-scope region and referenced-context list are absent
  from the context panel; users cannot see what the agent may do before asking.
- **AGENT-01-2 MEDIUM** — Transcript lacks day separators, message timestamps and an empty-conversation starter
  (suggested prompts from the approved design).
- **AGENT-01-3 LOW** — Mode segmented control (Auto / Answer only / Plan) has no explanation of the modes.
- Positive: composer, streaming, retry, versions, local-action confirmation and refusal states are well covered by
  QA screen sets Q2–Q12; "Changes always need your approval" is visible.

## DIR-03 Director Scene Editor — PR #86 `phase05/director-studio` (win32)
Evidence: `compare/DIR-03.jpg`, `compare/DIR-03_fa-light.jpg`, `annotated/DIR-03_en-dark_win32.jpg`.
- **DIR-03-1 DESIGN-BLOCKER** — Portrait (9:16) shot preview replaced by a small landscape still; creators target vertical video.
- **DIR-03-2 HIGH** — No asset library / add-object path and no shot strip; shots exist only as a list (approved: bottom shot strip).
- **DIR-03-3 HIGH** — Orbit icons mimic undo/redo; no undo (S-10).
- **DIR-03-4 MEDIUM** — Camera inspector lacks lens/FOV editing next to position; FOV is visible only in the shot list.
- **DIR-03-5 MEDIUM** — Script / Locations / Shot list tabs are shown but their routes are not in this build; mark them
  as unavailable within the tab (S-06/S-08).
- Positive: real 3D viewport with credible materials, mirrored inspector in FA with LTR axes, Save/Reopen/Close clear.

## SUB-01 Subtitle project chooser — PR #93 (headless only — limitation)
Evidence: `compare/SUB-01.jpg`.
- **SUB-01-1 HIGH** — List without thumbnails, duration, language or last-edited time (S-05).
- **SUB-01-2 MEDIUM** — Editor toolbar (undo/redo/Save, revision) visible on the chooser page where nothing is open.
- **SUB-01-3 LOW** — No real-window capture exists; add one to the subtitle-studio window suite.

## SUB-02 Subtitle Studio — PR #93 (win32)
Evidence: `compare/SUB-02.jpg`, `compare/SUB-02_fa-dark.jpg`, `annotated/SUB-02_en-dark_win32.jpg`.
- **SUB-02-1 DESIGN-BLOCKER** — No bottom timeline (cue blocks over waveform, playhead, cue drag/trim). Approved layout:
  preview + editable transcript + bottom timeline + style inspector.
- **SUB-02-2 HIGH** — Transcript is a grid of word chips; editing a sentence requires per-word selection and Apply.
  Proposal UX-P02 keeps word-level control while restoring line editing.
- **SUB-02-3 HIGH** — Style picker as text chips; no rendered sample (S-05).
- **SUB-02-4 MEDIUM** — SRT plain-text limitation banner occupies the bottom of the Studio; move to Export (SUB-04).
- **SUB-02-5 MEDIUM** — Active-word highlight in the preview appears to swallow the word ("iOS") at the captured size;
  verify template contrast at 1:1 before acceptance.
- Positive: RTL transcript ordering, mixed-script preview line, honest "no video attached" notice.

## SUB-03 Template catalog — PR #93 (headless only — limitation)
Evidence: `compare/SUB-03.jpg`, `annotated/SUB-03_en-dark_headless.jpg`.
- **SUB-03-1 DESIGN-BLOCKER** — Text list with package ids and hashes instead of the preview-first catalog grid with
  categories, search and template detail (OV-08).
- Not routed as its own surface (`SUB-03` absent from the engineering route list); reached as a Studio sub-view.

## SUB-04 Export / review — PR #93 (win32)
Evidence: `compare/SUB-04.jpg`, `annotated/SUB-04_en-dark_win32.jpg`.
- **SUB-04-1 HIGH** — Path bidi (S-04).
- **SUB-04-2 MEDIUM** — No spot-check frames / readiness checklist; video render is unavailable, so show the designed
  unavailable state for "Burned-in video" instead of omitting the region.
- **SUB-04-3 LOW** — Format choice as three equal buttons; approved shows format cards with what each preserves
  (ASS keeps styling, SRT plain text, VTT web).

## MEDIA-01 Media Library — PR #101 (win32)
Evidence: `compare/MEDIA-01.jpg`, `annotated/MEDIA-01_en-dark_win32.jpg`.
- **MEDIA-01-1 DESIGN-BLOCKER** — No search, type filters, sort, storage summary or multi-select actions.
- **MEDIA-01-2 MEDIUM** — Transcription job history lives inside the asset inspector and grows unbounded; summarise
  (latest + "View all in Job Center").

## MEDIA-02 Asset detail / preview — PR #101 (win32)
Evidence: `compare/MEDIA-02.jpg`.
- **MEDIA-02-1 DESIGN-BLOCKER** — No asset page: no preview player, waveform, "Used in" list or proxy section;
  detail is merged into the library inspector. Provenance shows full digests and UUIDs (S-02).

## OV-03 Job Center / notifications — baseline + PR #101 (win32)
Evidence: `compare/OV-03.jpg`.
- **OV-03-1 MEDIUM** — Popover is narrow; long job names truncate (S-09). Raw codes (S-01). Otherwise conforms.

## OV-10 Transcription setup / model selection — PR #101 (win32)
Evidence: `compare/OV-10.jpg`.
- **OV-10-1 LOW** — "Download size unknown: catalogue not available" is honest; add model quality/speed hints when the
  catalogue exists. Closest match among overlays.

## OV-01 Contextual agent dock — baseline (headless) + PR #67
Evidence: `compare/OV-01.jpg`.
- **OV-01-1 MEDIUM** — Dock reachable by Ctrl J and "Ask Agent"; no real-window capture of the docked state with the
  PR #67 agent connected. Add one capture per editor context.

## OV-05 Resource install / missing pack — baseline (headless)
Evidence: `compare/OV-05.jpg`.
- **OV-05-1 LOW** — Conforms structurally (size, trust, dependencies). Needs a real-window capture.

## SET-01 General & appearance — baseline (win32)
Evidence: `compare/SET-01.jpg`, `compare/SET-01_fa-light.jpg`.
- **SET-01-1 LOW** — Palette editor, preview/apply/reset and validation state present (owner rule `#7A776F 3.9:1`).
  Live preview tile could show more component samples. Accept with polish.

## SET-02 Packages & resources — baseline (win32)
Evidence: `compare/SET-02.jpg`.
- **SET-02-1 MEDIUM** — Nav item "Packages" highlights while the page title reads "Settings" (S-06).
- **SET-02-2 LOW** — Installed list shows ids/versions; add display name and disk use per package.

## SET-05 Updates & diagnostics — baseline (win32)
Evidence: `compare/SET-05.jpg`, `annotated/SET-05_fa-dark_win32.jpg`.
- **SET-05-1 HIGH** — Diagnostics table shows `BBF_OK` codes as values; use "Running / Ready / Not available" with
  the code in Details (S-01 — SET-05 is the *right* home for diagnostics, but in human form).
- **SET-05-2 MEDIUM** — Release notes, update history and recovery entry of the approved layout absent.

## LIB-01 Component library — baseline internal showcase (win32)
Evidence: `compare/LIB-01.jpg`. Not a product screen. Coverage gap → S-11.
