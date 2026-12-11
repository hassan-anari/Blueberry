# PH06-MA-I04 — Final Media Presentation Closure (HANDOFF)

Status: **IN PROGRESS** (checkpoint 0: plan only, no executable change yet). Draft PR against `ph06-ma-i01-media-workflow`;
not for merge. Engineering TEST trust only.

## Frozen inputs
| | |
|---|---|
| Base PR | #101 (`ph06-ma-i01-media-workflow` → `phase03/integration`) |
| Executable revision | `44994093745041e3ad40a0c14edb713869a5ea19` (accepted functionally, run 48684191228) |
| Records revision | `7772735432c46154c7cc86cd4af7558ab508cc21` (docs only on top of 4499409); this branch starts here |
| Branch | `ph06-ma-i04-media-presentation` |
| Shared presentation interfaces | PR #109 `src/ui/bb_present.h`, `src/ui/bb_ui_kit.h`; promoted into `phase03/integration` (`48edf0f5`, record `d41a7017`). See "Shared UI" below. |
| Design | `docs/design/VISUAL_DIRECTION.md`, `THEME_AND_BRANDING.md`, `layouts/MEDIA-01-Media-Library.png`, `layouts/MEDIA-02-Asset-Detail-Preview.png`, `layouts/shared/OV-03-Job-Center-Notifications.png` |

### Verdict document
`FINAL-MEDIA-WORKFLOW-FUNCTIONAL-AND-DESIGN-VERDICT` was **not found**: not in the repository (all `docs/`, `qa/` paths on this
branch and `qa/ux01-product-review`), not in PR comments/review comments of #101, #106, #109, and not by GitHub code/issue
search. The owner's task text is therefore authoritative for B1–B4:

| Id | Owner definition |
|---|---|
| B1 | Contain every Job Center row and the footer inside the drawer; usable overflow scrolling; verify populated five-job states at 1280 and 1600 width in EN/FA |
| B2 | Correct Job Center text contrast; remove the blanket OV-03 exemption from `ma_contrast`; measure the drawer's own visible, non-occluded nodes; WCAG AA (4.5:1 text, 3:1 large text / non-text UI) |
| B3 | Visible timeline position marker / playhead, not colour alone; 3:1 non-text contrast measured for timeline and progress indicators; audio playback stays truthfully disabled |
| B4 | Import, Transcribe and Relink readable at 1280×720; responsive layout rather than truncation |

Observed on the frozen evidence (artifact 16474807546, run 48684191228): `MA-RUN_en-light_1280x720_OV-03.png` — the fifth row
and the restart footer are drawn outside the popover over the page (B1); `ma_contrast` reported 20 OV-03 "shared
informational" findings (e.g. 1.20:1, 1.28:1 — measured on page nodes under the drawer) and did not gate them (B2);
`MA-DET_en-light_1280x720.png` header shows "Reli…" / "Transc…" (B4); the waveform has no position marker (B3).

## Plan
1. Job Center (`src/ui/bb_shell_jobs.c`): row list in a scroll area bounded by the window height, footer pinned inside the
   panel; unique Cancel names; progress named.
2. Self-test (`src/ui/bb_shell_media.c`): populated five-job Job Center shots at 1280×720 and 1600×1000, EN/FA × light/dark;
   the a11y dump records the drawer rectangle so the harness can tell drawer nodes from occluded page nodes.
3. `tests/media_workflow/ma_contrast.py`: remove the OV-03 exemption; on OV-03 captures measure the drawer's own nodes,
   skip page nodes the drawer covers; non-text (3:1) checks for the playhead, timeline and progress indicators; B1/B4
   geometry assertions (rows/footer inside the drawer, header actions not truncated).
4. MEDIA-02 timeline: playhead line + handle with a visible time label; contrast ≥ 3:1 against the track.
5. Header actions at 1280: compact title/badge and icon+short labels rather than ellipsis.
6. Keyboard: Job Center traversal shot (K1–K6) including scroll reveal of the focused row.
7. Windows CI on the exact final executable SHA (`phase06-ma-i01` workflow, `workflow_dispatch` on this branch).

## Checkpoints
| # | Remote SHA | Content |
|---|---|---|
| 0 | (this commit; see PR) | plan + verdict search record [skip ci] |
