# DIRECTOR-DESIGN-DELTA-VERDICT — DIR-03 Scene editor, focused delta against BB-UX01

| | |
|---|---|
| Candidate | PR #86 `phase05/director-studio` @ `1a29f4ccc57588051dc6d9e014dcb0142adca3d4` (Checkpoint B, bb.director 0.8.1 + GPU r3d 0.7.0) |
| Previous review | BB-UX01 (this record): DIR-03-1 DESIGN-BLOCKER, DIR-03-2/3 HIGH, DIR-03-4/5 MEDIUM; shared S-01, S-02, S-07, S-10 |
| Evidence used | Artifact 16458134456 `director-combined-evidence-win64`: `studio/window/DS-WIN_*` (13 real Win32 captures), `studio/DS*` (headless states), `lifecycle_*/studio_vertical_9x16.png`. No new captures. Crops: `evidence/director-delta/dir_delta_01…06.jpg` |
| Scope | Design delta only. Engine, GPU runtime and functional results are not re-reviewed. |

## Verdict

**DIRECTOR-DESIGN-DELTA-VERDICT: NOT ACCEPTED (design). DESIGN-BLOCKER DIR-03-1 stands.**
The viewport works and looks credible (materials, room, picking, camera presets, FA mirroring with LTR axes), and two
items improved: field-of-view editing now sits in the Shot camera inspector (DIR-03-4 resolved) and lighting is added
with a truthful "session only" notice. A working viewport does not establish design acceptance: the screen still does
not show creators the vertical frame they are directing, still lacks the shot strip and asset path, and its chrome is
dominated by engineering detail. The engine already renders 9:16 frames (`studio_vertical_9x16.png`), so the blocker
is a presentation gap, not an engine gap.

## Original findings — status

| UX01 finding | Status at 1a29f4cc | Evidence |
|---|---|---|
| DIR-03-1 DESIGN-BLOCKER portrait preview | **Open.** "Camera close" fills the viewport at ≈1:1 (687×660) with no 9:16 frame or safe area; the Shot camera card is a 16:9 still. | dir_delta_01, _06 |
| DIR-03-2 HIGH no shot strip / asset path | **Open.** Shots remain a list under the objects; no bottom strip with frames; no add-object / asset library entry (not shown even as unavailable). | DS-WIN_studio, DS32 |
| DIR-03-3 HIGH orbit icons read as undo/redo; no undo | **Open.** Same circular-arrow glyphs at the start of the toolbar; no scene undo; three per-section Apply buttons (position, camera, light). | dir_delta_05 |
| DIR-03-4 MEDIUM no FOV editing | **Resolved.** Field of view field with stepper, Preview, Look through. | DS10b |
| DIR-03-5 MEDIUM Script/Locations/Shot list tabs | **Not evidenced.** Tabs still shown; no capture of their state. Keep S-08 rule (unavailable in-tab, never a dead tab). | — |
| S-01 diagnostic clutter | **Open, HIGH.** "Engineering build · test signatures", "director_view@1 admission candidate", and a status bar of "CPU renderer · idle", "bb.director 0.8.1 · director_view@1", "687 × 660 BGRA8 · 51/51", "metres · Z-up". | dir_delta_02 |
| S-02 raw identifiers | **Open, HIGH.** Objects listed as `sofa / sofa_two_seat`, `coffee_table / table_coffee_round`; FA shows «دوربین wide / close / side» and English ids. | dir_delta_04 |
| S-07 responsive | **Open, HIGH.** At 1280×720 the inspector drops below the fold (no object/camera controls in view), the sidebar stays expanded, object names truncate. 1600×1000 is fine. | dir_delta_03 |

## Material remaining design deficiencies and practical corrections

| # | Severity | Deficiency | Practical correction (presentation only) |
|---|---|---|---|
| DM1 | DESIGN-BLOCKER | No vertical framing for shot cameras | When a shot camera is active, letterbox the viewport to the shot's aspect (9:16 default) with a thin frame and title-safe guides; render the Shot camera card at 9:16 (the engine already returns 9:16 frames). Perspective view stays free. |
| DM2 | HIGH | Shot list instead of shot strip | Bottom strip of shot tiles (9:16 thumbnails from the shot renders, name, FOV), selected tile outlined; reuse BB-UX02 `bb_thumb_tile` (aspect 9:16). Add-object entry shown as a capability notice until the asset library exists. |
| DM3 | HIGH | Engineering chrome on the page | Remove build/admission chips and the status bar from the product page; keep "Selected: sofa" as the only status. Move renderer, engine/view versions, frame size/counter and units into `bb_details_*` or the diagnostics overlay (UX-P08). "Use GPU" belongs in Settings › Performance or an overflow menu. |
| DM4 | HIGH | Identifiers as names, FA mixed labels | Object rows show the catalogue display name only ("Two-seat sofa"); shots use localized names («دوربین باز / بسته / کناری»); ids in Details. Use the catalogue `display_name`, fallback `bb_humanize_key`. |
| DM5 | HIGH | Editing model | Distinct orbit glyphs (rotate-3D) separated from undo/redo; scene-level undo/redo; live-apply with per-editor undo is owner proposal UX-P03 — until approved, keep Apply but use one "Apply changes" per inspector, disabled until dirty. |
| DM6 | HIGH | 1280–1366 widths | Collapse the sidebar to the rail in focused editors below 1600 px (`bb_layout_editor_rail`); below 1366 px the inspector becomes a side sheet over the viewport edge, never below the fold. |

## Acceptable adaptations / genuinely gated
Lighting "session only" with its explanation (contract has no lights) — acceptable, truthful (S-08). CPU renderer
fallback shown honestly — acceptable, but in Details (DM3). Reopen saved / Close scene / Save with revision chip —
acceptable. Missing asset library — gated, must be shown as unavailable (DM2), not omitted.

## Effect on the BB-UX01 record
DIR-03 stays NOT ACCEPTED; DIR-03-1 remains one of the 7 open design blockers (after the Subtitle delta). Counts unchanged
by this delta. Shared components to adopt: `bb_thumb_tile`, `bb_inspector_section`, `bb_details_*`,
`bb_capability_notice`, `bb_breadcrumb`, `bb_layout_editor_rail` (Draft PR #109).

## Limitations
CI Win32 captures plus headless state captures; no interactive drag/orbit feel, no physical DPI, no screen reader.
