# BB-UX01 — Product UX/UI master review

**Verdict token:** `FINAL-PRODUCT-UX-UI-REVIEW`
**Verdict:** **NOT ACCEPTED for product UX** — 4 surfaces acceptable with polish, 7 conditional, 14 not accepted, 3 not reviewed for lack of evidence,
28 desktop archetypes not implemented (classified separately, not failures).
Date: 2026-12-11 (IRST). Reviewer: BB-UX01 (independent product UX/UI and design quality). Scope: product UX/UI only.

## 1. Baselines reviewed

| Line | Branch / PR | Head reviewed | Capture source (GitHub Actions artifact) |
|---|---|---|---|
| Promoted baseline | `phase03/integration` (umbrella PR #31) | `ac7f57bf` | `blueberry-ph03-evidence-release-1` #16452963990, run 48640448769 on `phase03/content-domain-int01` @`f4f0face` (= baseline + Content Domain R-01/R-02; shell/home/settings unchanged) |
| Calendar | PR #87 `phase03/calendar-w03a` | `45243139` | `blueberry-w03a-evidence-release-1` #16452536506, run 48636545515 @`4c7b225e` |
| Agent | PR #67 `phase04/agent-bridge-m1` | `1e85a102` | `qa03-evidence-windows-connected` #16454261800 (QA PR #92) run 48639445144 @`a09c8de2` |
| Director Studio | PR #86 `phase05/director-studio` | `92ff12f9` | `director-studio-evidence-win64` #16452996674, run 48638497034 @`b951066c` |
| Director GPU | PR #85 `phase05/director-gpu` | `64afe085` | no UI delta vs its base (engine/runtime only) |
| Subtitle Studio | PR #93 `phase06/subtitle-studio` | `71aae6db` | `phase06-subtitle-studio-evidence-windows-1` #16451496001, run 48636033732 @`0f41f462` |
| Media workflow | PR #101 `ph06-ma-i01-media-workflow` | `8cdd760f` | `ph06-ma-i01-evidence-win64` #16451952793, run 48637690362 @`613e14da` |
| Content Domain | PR #81 / #103 | `1da60031` / `68cc9bf8` | UI delta 37 lines (no new surface) |

Design sources: `docs/design/layouts/` (46 archetypes, 11 overlays, LIB-01 Dark/Light, FA/Light variants, min-size),
`specifications/SCREEN_SPECIFICATIONS.md`, `OWNER_DECISIONS.md`, `APPROVAL_REGISTER.json`, `VISUAL_DIRECTION.md`,
`THEME_AND_BRANDING.md`, `NAVIGATION_AND_LAYOUT.md`, `navigation/NAVIGATION_ROUTING.md`. Historical pilots
(`layouts/history`, `layouts/drafts`) and deferred external surfaces (`layouts/deferred/external`) were not used as references.

## 2. Method

1. Inventory from the router (`src/ui/bb_router.c` `k_available` + each branch's `BB_ENG_*` route enables), the screen
   inventory JSON and each branch's new UI sources.
2. Reused existing captures first: 1,200+ PNGs from the latest Windows evidence artifacts. Real-window (`win32`)
   captures were preferred; headless software renders were used only where no window capture exists and are labelled.
3. Built 32 same-viewport comparisons (approved left, actual right) and 11 annotated deviation sheets.
4. Evaluated workflows from state sequences (e.g. Director DS-WIN orbit → pick → camera → reopen; Subtitle import →
   edit → template → export; Media import → transcribe → interrupted/retry; Agent send → stream → retry → local action),
   plus source checks for interaction capabilities (shortcuts, drag, undo, formatting).
5. Grouped by root cause; screen findings only where no shared cause applies.

No new captures were generated in this checkpoint: existing evidence covered every implemented surface except OV-02,
OV-06 and OV-09 (listed as evidence gaps rather than failures).

## 3. Overall assessment

The product already has a credible visual language: the warm-graphite palette, restrained beige primary action,
Inter/Vazirmatn typography, control sizes and quiet dividers follow the approved direction in all four
theme × direction combinations, and RTL mirroring with LTR semantic axes is handled well. The Director viewport,
the Calendar, Settings > Appearance, the Transcription setup dialog and the Job Center are the strongest surfaces.

It is not yet a polished product for three reasons, each shared across surfaces:

1. **It reads as a test harness.** Engineering badges, hashes, status codes, raw IDs and route templates are on product
   pages (S-01, S-02).
2. **Visual-first surfaces are text-first.** Board, Media, template catalog and chooser lists lack thumbnails and previews,
   and several approved regions were removed instead of shown as unavailable (S-05, S-08) — 9 DESIGN-BLOCKERs follow
   from this.
3. **Editing is click-heavy.** Apply/Revert per field, no undo in Director, no drag or keyboard move on Board and Calendar,
   chip-based transcript editing (S-10).

Formatting and bidi defects (UTC times, digit-shaped file names, scrambled mixed-script paths) are smaller in area but
erode trust and must be fixed centrally (S-03, S-04).

## 4. Findings summary

| Severity | Shared (root causes) | Screen-specific |
|---|---|---|
| UX-BLOCKER | 0 | 0 |
| DESIGN-BLOCKER | contributes via S-05/S-08 | 9 (HOME-01-1, AUTH-01-1, PLAN-04-1, AGENT-01-1, DIR-03-1, SUB-02-1, SUB-03-1, MEDIA-01-1, MEDIA-02-1) |
| HIGH | 8 (S-01, S-02, S-03, S-04, S-05, S-06, S-07, S-10) | 14 |
| MEDIUM | 5 (S-08, S-09, S-11, S-13, S-14) | 21 |
| LOW | 1 (S-12) | 9 |
| PROPOSAL | — | 9 (UX-P01…P09, owner approval required) |

## 5. Per-screen verdicts

| Verdict | Surfaces |
|---|---|
| ACCEPT WITH POLISH | SET-01, SET-02, OV-03, OV-10 |
| CONDITIONAL | Shell (P1, P3), AUTH-03, PLAN-02 (PLAN-02-1 + P1/P2), OV-01, OV-04, OV-05, OV-07 (evidence or shared notice) |
| NOT ACCEPTED | HOME-01, AUTH-01, AUTH-02, PLAN-01, PLAN-04, AGENT-01, DIR-03, SUB-01, SUB-02, SUB-03, SUB-04, MEDIA-01, MEDIA-02, SET-05 |
| NOT REVIEWED (no evidence) | OV-02, OV-06, OV-09 |
| NOT IMPLEMENTED | 28 desktop archetypes + OV-08, OV-11 (see matrix) |

Details per axis: [SCREEN_CONFORMANCE_MATRIX.md](SCREEN_CONFORMANCE_MATRIX.md).

## 5a. Delta reviews after BB-UX01
- **2026-12-11 — SUBTITLE-DESIGN-DELTA-VERDICT: ACCEPTED WITH CONDITIONS (design)** for SUB-01…SUB-04 at PR #93 `08eb3b87`.
  DESIGN-BLOCKERs SUB-02-1 and SUB-03-1 are cleared; all four screens move from NOT ACCEPTED to CONDITIONAL.
  Remaining: M1 template picker legibility (FA), M2 engineering/id text in product chrome, M3 export path bidi,
  M4 preview starvation at 1280×720 with the rail expanded, M5 active-word legibility (verify style mapping).
  O1, O2, O4, O5, O7, O8 approved; O3 and O6 approved as interim with follow-ups. Record: `SUBTITLE_DESIGN_DELTA.md`.
  Effect on the overall BB-UX01 verdict: design blockers 9 → 7; Not accepted 14 → 10; Conditional 7 → 11.
  The overall verdict remains NOT ACCEPTED for product UX (other blockers stand).
- **2026-12-11 — DIRECTOR-DESIGN-DELTA-VERDICT: NOT ACCEPTED (design)** for DIR-03 at PR #86 `1a29f4cc`.
  DIR-03-1 (no 9:16 framing) stands although the engine already renders 9:16; DIR-03-4 (FOV editing) resolved.
  Remaining: DM1 vertical framing, DM2 shot strip/asset entry, DM3 engineering chrome, DM4 ids/FA labels,
  DM5 editing model/orbit icons, DM6 1280–1366 layout. Record: `DIRECTOR_DESIGN_DELTA.md`. Counts unchanged.

## 6. Coordination

- **Calendar PR #87 / QA #102:** CAL-06 (functional) is independent; PLAN-02-1 and UX-P06 should be scheduled with the
  CAL-06 persistence fix to avoid touching the toolbar twice.
- **Agent PR #67 / QA #92:** AGENT-01-1 (permissions region) and S-04 (EN-locale mixed replies) complement the QA bidi
  sets; no overlap with engineering conditions.
- **Director PR #86 / GPU PR #85 / QA #94:** DIR-03 findings are presentation only; GPU acceptance unaffected.
- **Subtitle PR #93:** SUB-02-1 (timeline) and UX-P02 are the largest UI items; engine contracts unchanged.
- **Media PR #101:** MEDIA-01/02 restore regions; poster frames depend on the media engine exposing a frame grab (open question, not a contract request).
- **Foundation / Content Workspace:** owns P1/P2/P3/P4/P5/P7 shared packages.

No branch of another agent was modified; no accepted engine, storage, backend or security implementation is reopened.

## 7. Limitations

- Real-window evidence comes from CI self-test and window suites on GitHub-hosted Windows runners, not interactive use;
  hover, drag feel, animation and IME behaviour were judged from code and state sequences.
- SUB-01, SUB-03, OV-01, OV-05, HOME-01 populated and SET-05 populated were reviewed from headless renders.
- No screen reader session was performed (UIA trees exist; Narrator/NVDA not exercised).
- Proposals are specified as layouts and wireframes, not rendered mock-ups.

## 8. Not authorized / not done

No redesign adopted, no implementation change, no contract admission, no merge, no production activation, no deployment.
