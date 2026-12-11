# PH06-MA-I04 — Final Media Presentation Closure (HANDOFF)

> **I04-R01 / I05 update (Q2-B1):** **MEDIA-PRESENTATION-ACCEPTED.** QA02 withheld acceptance on Q2-B1 only (MEDIA-02 timeline
> usable after scrolling at 1280×720). Closed with evidence on final executable `1158758efe65cfa5f7576d03620973a9f0ec230a`
> (run 48781930110 SUCCESS): scrolled 1280×720 MEDIA-02 captures EN/FA × light/dark with B3 measured, 1280×720 keyboard
> traversal with K9 in-view check (failed without a reveal — negative control run 48781934693 — so a MEDIA-02 keyboard focus
> scroll-into-view was added), coverage-based occlusion. Full record: [../I05/EVIDENCE_I05.md](../I05/EVIDENCE_I05.md).
> Not merged; no baseline promotion.

Status: **READY-FOR-MEDIA-FINAL-PRESENTATION-ACCEPTANCE** — B1–B4, keyboard K1–K8 and ctest pass on Windows CI on the
final executable SHA `b8978b95e8117ac652549df2486470b474e4cfb6` (run
[48765182433](https://github.com/hassan-anari/Blueberry/actions/runs/48765182433), SUCCESS). Full record:
[EVIDENCE_I04.md](EVIDENCE_I04.md). Draft PR #117 against `ph06-ma-i01-media-workflow`; not for merge. Engineering TEST
trust only; acceptance, admission and merge are owner decisions.

## Frozen inputs
| | |
|---|---|
| Base PR | #101 (`ph06-ma-i01-media-workflow` → `phase03/integration`) |
| Executable revision | `44994093745041e3ad40a0c14edb713869a5ea19` (accepted functionally, run 48684191228) |
| Records revision | `7772735432c46154c7cc86cd4af7558ab508cc21` (docs only on top of 4499409); this branch starts here |
| Branch | `ph06-ma-i04-media-presentation` |
| Shared presentation interfaces | PR #109 `src/ui/bb_present.h`, `src/ui/bb_ui_kit.h`; promoted into `phase03/integration` (`48edf0f5`, record `d41a7017`). See "Records and decisions" below. |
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
| # | Remote SHA | Content | CI |
|---|---|---|---|
| 0 | `cac7679e` | plan + verdict search record [skip ci] | — |
| 1 | `53e9d39b` | product B1–B4 + inspector/tile naming (Part B) + self-test shots [skip ci], Linux-compiled only | — |
| 2 | `facf6811` | harness: OV-03 exemption removed, drawer-own measurement, 3:1 non-text, B1/B4 geometry; keyboard OV-03/K7/K8; `ma_present_test`; before/after; workflow ≥ 71 shots | [48760447252](https://github.com/hassan-anari/Blueberry/actions/runs/48760447252) FAILURE (see EVIDENCE_I04 "Failures on the way") |
| 3 | `2447ca3f` | `ma_present_test` creates its evidence directory | (not run alone) |
| 4 | **`b8978b95`** | footer geometry record, inactive-tab contrast, unique names for same-title rows, progress pixel rows, list-stop identity, MA-06 merge rule | [48765182433](https://github.com/hassan-anari/Blueberry/actions/runs/48765182433) **SUCCESS** — final executable SHA |
| 5 | (docs commit; SHA in PR #117) | EVIDENCE_I04, this HANDOFF, correction notes in MA-I02 records [skip ci] | — |

## Result on the final executable SHA (run 48765182433)
| Gate | Result |
|---|---|
| B1 drawer containment + scroll (1280/1600 × EN/FA, populated 5-job; 12-job keyboard; scrolled-end) | PASS, 14 OV-03 captures |
| B2 contrast, zero exemptions | PASS: 71 captures, 4865 text + 305 non-text measurements, 0 below minimum, lowest enabled text 4.55:1, 228 drawer nodes measured |
| B3 playhead + 3:1 non-text | PASS: 15 captures, handle/line ≥ 15.14:1, waveform ≥ 3.54:1, progress fill ≥ 7.12:1 |
| B4 header at 1280×720 | PASS: 6 checks |
| Keyboard K1–K8 | PASS: 6 traversals (MEDIA-01, MEDIA-02, OV-03 drawer) |
| ctest | Windows 145/145; Linux ON 142/142, OFF 145/145 |
| Functional (preserved) | ma_core_test 243/0, ma_func 41/0, check_issued 6/0, MA-06 ma_ss_handoff 25/0 |

Deliverable `ph06-ma-i01-blueberry-engineering-win64` (16513659880, `8a2727f2…893c`) and evidence
`ph06-ma-i01-evidence-win64` (16513809766, `c23a1e24…1286`) are separate artifacts; all ids and digests in EVIDENCE_I04.

## Records and decisions
- Verdict document `FINAL-MEDIA-WORKFLOW-FUNCTIONAL-AND-DESIGN-VERDICT` not found (search recorded above); the owner's
  B1–B4 text was used as the acceptance definition.
- Shared `bb_present.h` / `bb_ui_kit.h` (PR #109) are promoted in `phase03/integration` (record `d41a7017`) but are not on
  this base (`ph06-ma-i01-media-workflow`); they were **not adopted**, to keep this delta independently mergeable.
  `SHARED_UI_HANDOFF` §2 Media row remains open until the integration candidate carries both.
- `src/ui/bb_shell_jobs.c` (shared Job Center) changes need **B-UI owner review** (I04-F2). The MA-06 throw-away merge
  keeps the I04 drawer and re-applies PR #93's three status-text changes (`tools/ci/ma06_merge.py`).
- Earlier MA-I02 records that presented "0 below minimum" with the OV-03 overlay reported as informational as full
  contrast coverage carry appended correction notes (`../EVIDENCE_I02_FINAL.md`, `../HANDOFF.md`); history is not rewritten.

## Open findings
I04-F1 progress track vs drawer < 3:1 (shared `cui_progress`; fill passes, 0 % carried by text) · I04-F2 B-UI review of
`bb_shell_jobs.c` · I04-F3 shared presentation headers not adopted on this base · I04-F4 B3 measured at 1600 only ·
I04-F5 phase03-build / phase03-win-e2e / phase03-e2e / qa-phase03-backend-validation not dispatched (contracts-v1 48765163822 and server-ci 48765163828 SUCCESS on `b8978b95`). Details: EVIDENCE_I04.md.

## Excluded (not touched)
Transcript persistence, ASR engine, package rebuild, broad functional QA, admission/promotion, merge, force-push, main.

## Exact next action
Owner: focused presentation acceptance of B1–B4 on run 48765182433 (evidence 16513809766; deliverable 16513659880);
B-UI owner review of `src/ui/bb_shell_jobs.c`; disposition of I04-F1…F5. No further agent action is pending on this branch.
