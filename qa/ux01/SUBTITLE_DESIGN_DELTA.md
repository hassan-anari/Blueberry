# SUBTITLE-DESIGN-DELTA-VERDICT — Subtitle Studio (SUB-01…SUB-04), focused delta against BB-UX01

| | |
|---|---|
| Candidate | PR #93 `phase06/subtitle-studio` @ `08eb3b8779d23063ad02490daf77a6ee2016b2ff` (R01 design fidelity correction) |
| Previous review | BB-UX01 (this record), PR #93 @ `0f41f462` / `71aae6db` |
| Evidence used | Windows run 48647396636; visual artifact 16457320028 `phase06-subtitle-studio-visual-evidence-windows-1` (26 Win32 captures, 18 approved-vs-actual comparisons, UIA tsv). No new captures. Crops: `evidence/subtitle-delta/delta_01…06.jpg` |
| Scope | Design delta only: main-page usability, visual quality, maintainability. No functional QA, no engine review, no repeat of the master review. |
| Owner context | Owner considers the redesign substantially improved. Pixel-perfect reproduction not required. |

## Verdict

**SUBTITLE-DESIGN-DELTA-VERDICT: ACCEPTED WITH CONDITIONS (design).**
The redesign closes the structural deficiencies that made SUB-02 and SUB-03 design blockers: the Studio now has the approved
transcript │ 9:16 preview │ inspector arrangement with a full-width ruler + Video/Cues/Audio timeline (LTR in FA), the
transcript is a timed cue list, the inspector follows the approved section order with label-left rows and live apply,
SUB-03 is a card grid with a detail pane, SUB-04 has spot-check frames rendered by the engine plus Outputs/Video/
Destination/Manifest, and responsive tabs replace the fixed split. FA mirroring is correct throughout.
Five material items remain (M1–M5); none is a blocker. They are conditions for design acceptance of the product
configuration, not for continued engineering.

| Screen | UX01 | Now | Remaining conditions |
|---|---|---|---|
| SUB-01 Projects | NOT ACCEPTED (SUB-01-1) | **CONDITIONAL** | M2 (ids/schema/hash text on cards and Import) |
| SUB-02 Studio | NOT ACCEPTED, **DESIGN-BLOCKER** SUB-02-1 | **CONDITIONAL** — blocker cleared | M1, M2, M4, M5 |
| SUB-03 Templates | NOT ACCEPTED, **DESIGN-BLOCKER** SUB-03-1 | **CONDITIONAL** — blocker cleared | M2, O3 follow-up |
| SUB-04 Export | NOT ACCEPTED (SUB-04-1) | **CONDITIONAL** | M3, M2 (manifest ids → Details acceptable as is) |

## Material remaining design deficiencies (M)

| # | Severity | Screen | Finding | Evidence | Expected |
|---|---|---|---|---|---|
| M1 | HIGH | SUB-02 | Inspector template picker truncates names to one line in a 3-column grid. EN: "Outline T…", "Animate…", "High-Ene…". **FA: three of six tiles read "تایپوگر…"** — the choice cannot be made by reading. | delta_01, studio_en/fa 1600×1000 | Two-line names, 2 columns in the inspector (or a rendered sample per O3). Never one-word ellipsis on a selection control. |
| M2 | HIGH (S-01/S-02) | SUB-01…04 | Engineering and identifier text in product chrome: "Engineering build · TEST signatures", "bb.subtitle 1.1.0 · local" chips on every page; inspector "ID w000008"; "sha256 817cd…" lines under Style and atop SUB-03; template package ids under every tile ("bb.animated-pill"); project cards "Style: bb.outline", "Transcript r5"; Import copy names "blueberry.transcript.v1 JSON" and SHA-256. | delta_02, projects/templates captures | Display names (Outline Typography), revision as "Version 5"; ids/hashes in the SUB-03 detail pane, Render manifest or a Details disclosure (BB-UX02 `bb_display_name`, `bb_details_*`). Build chips only in engineering configuration. |
| M3 | HIGH (S-04) | SUB-04 | Destination path still reorders: `D:\a\_temp\ss-root\پوشه/exports خروجی`, mixed separators. | delta_03 | LTR isolation of the whole path (`bb_fmt_path`) in display; the editable field needs the shared text-field direction rule (BB-UX02, coordinated with PR #67). Already listed as remaining in the PR. |
| M4 | MEDIUM (S-07) | SUB-02 | 1280×720 with the rail expanded: tabs mode leaves the 9:16 preview ≈180 px wide while the transcript takes ≈740 px; header actions truncate ("Unsaved chang…", "Templat…"). The collapsed-rail 1280×800 layout is good. | delta_04 | Focused editors collapse the sidebar to the rail below 1600 px (`bb_layout_editor_rail`); keep the preview ≥ 300 px wide. |
| M5 | MEDIUM (verify) | SUB-02/04 | Active word in the rendered preview and spot-check frames reads as a solid green shape (counters filled) at preview scale; the reference shows a legible highlighted word. | delta_05, z-crop of studio preview | Check the Studio's style mapping (active colour applied to fill **and** outline?) against the Outline Typography template. Presentation/style mapping only — the accepted engine is not reopened. |

## Low / polish (not conditions)
L1 ruler ticks at 2.01 s steps ("00:02.01, 00:04.03") — use round steps (`bb_timeline_ruler` picks 0.1/0.25/0.5/1/2/5/10 s…). ·
L2 "SRT keeps plain text only" notice occupies the foot of the transcript; it belongs to Export/Import only. ·
L3 duplicate "No emphasis" (button and state chip side by side). ·
L4 project-card placeholders are empty grey chips; use a typed placeholder (`bb_thumb_tile`, kind Subtitle) until thumbnails exist. ·
L5 Word section should be collapsible so Style/Text stay above the fold at 1000 px height. ·
L6 FA number fields show Latin "s" unit beside Latin times (times stay Latin by owner rule; the unit should be localised).

## O1–O8 disposition (owner approvals requested by the Studio owner)

| # | Request | Disposition | Classification |
|---|---|---|---|
| O1 | Selected-word editor first in the inspector | **Approve**, with L5 (collapsible, compact when no word is selected). The reference genuinely lacks a word-editing affordance; Apply/Revert remains the S-10 pattern that UX-P03 would change. | Acceptable implementation adaptation |
| O2 | Explicit Save beside the revision chip | **Approve until D-SS-01**; revisit autosave with the storage decision. | Genuinely gated (contract) |
| O3 | Template name on a neutral well, no preview image | **Approve for SUB-03 interim only** (names are readable there). Not approved as the end state of the inspector picker (M1). Follow-up: one cached `render_preview` frame per template — the engine already renders spot-check frames, so this is reuse, not new engine scope. | Adaptation (interim) + follow-up |
| O4 | No font family / line height / shadow / box controls | **Approve** for I01; show the absent controls as unavailable only if the owner wants the region kept. | Genuinely gated (font.base, subtitle@1) |
| O5 | No status tabs / thumbnails on SUB-01; no filters/search/install on SUB-03 | **Approve** for I01 (single pack, no media, no transcription jobs). Apply L4. | Genuinely gated |
| O6 | Unlabeled cue blocks (canvas text cannot shape Persian) | **Approve interim.** Resolution available without canvas text: BB-UX02 `bb_timeline_track` lays blocks out as CUI widgets whose labels use the shaped text path. Adopt when rebasing on the foundation. | Adaptation (interim) |
| O7 | Back control kept at the start of the top bar | **Approve** — shell rule UI-POLISH-06 (one Back on every page, disabled without history). Shell owner. | Shell rule |
| O8 | No header Export on SUB-04 | **Approve** — burned-in MP4 is gated (render@1); per-format exports in Outputs are clear. | Genuinely gated |

## What is genuinely gated (shown truthfully, not deficiencies)
Video and Audio timeline rows ("needs the Media engine"), disabled Play, disabled Import video, burned-in MP4 and Video
options (render@1), optional semantic model "Not available", Persian speech model "Not available". These follow S-08.

## Maintainability note
The Studio draws its own module row, transcript, timeline and template tiles. BB-UX02 publishes shared equivalents
(`bb_timeline_ruler/track`, `bb_template_tile`, `bb_inspector_section`, `bb_capability_notice`, `bb_details_*`, `bb_fmt_*`)
on `ux/ux02-shared-foundation` (Draft PR #109). Adopting them on the next rebase resolves M2/M3/O6/L1/L4 with less
Studio-specific code; this is coordination, not a condition.

## Limitations
CI Win32 captures and UIA dumps only; no interactive session, no screen reader, no physical DPI (renderer scaling only).
