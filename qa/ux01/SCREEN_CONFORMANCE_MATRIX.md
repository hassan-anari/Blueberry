# Screen conformance matrix

Baseline: promoted `phase03/integration` @ `ac7f57bf`. Feature branches at the heads listed (2026-12-11 00:10 IRST).
Ratings: **Good** / **Fair** / **Partial** / **Poor**; `—` not applicable (unimplemented); `n/e` implemented but no
visual evidence exists, so not rated (not a failure). Unimplemented screens are classified, never scored as failures.

Design-acceptance vocabulary: **ACCEPT WITH POLISH** (LOW/MEDIUM items only) · **CONDITIONAL** (acceptable once the named
shared package / evidence lands) · **NOT ACCEPTED** (DESIGN-BLOCKER, UX-BLOCKER or several HIGH items open).
Functional test results were not used as a basis for acceptance.

| Screen | Title | Implementation availability | Structural completeness | Visual quality | UX quality | Localization & accessibility | Design acceptance | Outstanding dependencies |
|---|---|---|---|---|---|---|---|---|
| Shell | Application shell & navigation | Baseline `phase03/integration` @ac7f57bf | Partial | Good | Partial | Partial (S-04, S-09) | CONDITIONAL — P1, P3 | none |
| AUTH-01 | Sign in / register | Baseline | Poor | Fair | Fair | Good mirroring; FA OK | NOT ACCEPTED (DESIGN-BLOCKER AUTH-01-1) | no live auth provider (honest) |
| AUTH-02 | Recovery / session | Baseline | Partial | Fair | Fair | Good | NOT ACCEPTED (AUTH-02-1) | auth provider |
| AUTH-03 | Workspace chooser | Baseline | Partial | Fair | Good | Good | CONDITIONAL — populated cards (AUTH-03-1) | — |
| AUTH-04 | Brand onboarding | Not implemented | — | — | — | — | N/A (unimplemented) | Brand module |
| HOME-01 | Overview | Baseline | Partial | Good | Fair | Good (Jalali, Sat start) | NOT ACCEPTED (HOME-01-1/2) | Plan, Publishing modules for two regions |
| PLAN-01 | Content board | Baseline (W01) | Partial | Fair | Poor (no move) | Good mirroring; S-03 times | NOT ACCEPTED (S-05, PLAN-01-1/2) | none for fixes |
| PLAN-02 | Calendar | PR #87 `phase03/calendar-w03a` @45243139 | Good | Good | Fair | Good (dual calendar) | CONDITIONAL — PLAN-02-1 + P1/P2 | PR #102 CAL-06 functional |
| PLAN-03 | Plan builder / review | Not implemented | — | — | — | — | N/A | Plan module |
| PLAN-04 | Content detail | Baseline (W01); content-domain PR #81/#103 | Poor | Fair | Poor | Good | NOT ACCEPTED (PLAN-04-1/2) | PR #86/#93 open-in links |
| PLAN-05 | Batch filming | Not implemented | — | — | — | — | N/A | — |
| BRAND-01..04 | Brand profile, resources, memory, team | Not implemented | — | — | — | — | N/A | Brand module |
| DISC-01..03 | Discovery research, library, reference | Not implemented | — | — | — | — | N/A | Discovery module |
| AGENT-01 | Agent workspace | PR #67 `phase04/agent-bridge-m1` @1e85a102 | Partial | Good | Good | Partial (S-04 EN mixed reply, S-03) | NOT ACCEPTED (AGENT-01-1) | QA #92 conditional |
| DIR-01 | Director project / script | Not implemented (tab visible in DIR-03) | — | — | — | — | N/A | Director script |
| DIR-02 | Location library | Not implemented (tab visible) | — | — | — | — | N/A | — |
| DIR-03 | Director scene editor | PR #86 @1a29f4cc (delta 2026-12-11) | Partial | Good viewport; engineering chrome | Fair (no 9:16 frame, no shot strip, per-section Apply) | Mirrored; FA mixed shot labels | NOT ACCEPTED (delta: DM1 DESIGN-BLOCKER, DM2–DM6) | shot renders 9:16 already available |
| DIR-04 | Shot list / storyboard | Not implemented (tab visible) | — | — | — | — | N/A | — |
| DIR-05 | Teleprompter | Not implemented | — | — | — | — | N/A | — |
| MEDIA-01 | Media library | PR #101 `ph06-ma-i01-media-workflow` @8cdd760f | Poor | Fair | Fair | Partial (S-03 digits in filename, S-04) | NOT ACCEPTED (MEDIA-01-1) | poster frames from media engine |
| MEDIA-02 | Asset detail / preview | PR #101 (merged into MEDIA-01 inspector) | Poor | Fair | Fair | Partial | NOT ACCEPTED (MEDIA-02-1) | preview player |
| SUB-01 | Subtitle project chooser | PR #93 @08eb3b87 (delta 2026-12-11) | Good | Good | Good | Good | CONDITIONAL (delta: M2) — was NOT ACCEPTED | — |
| SUB-02 | Subtitle Studio | PR #93 @08eb3b87 (delta 2026-12-11) | Good | Good | Good (word editor first, O1) | Good RTL; picker truncation in FA (M1) | CONDITIONAL (delta: M1, M2, M4, M5) — DESIGN-BLOCKER SUB-02-1 cleared | waveform from media engine |
| SUB-03 | Template catalog | PR #93 @08eb3b87 (delta 2026-12-11) | Good | Fair (name-only wells, O3) | Good | Good | CONDITIONAL (delta: M2, O3 follow-up) — DESIGN-BLOCKER SUB-03-1 cleared | render_preview reuse |
| SUB-04 | Export review | PR #93 @08eb3b87 (delta 2026-12-11) | Good | Good | Good | Poor (path bidi, M3) | CONDITIONAL (delta: M3, M2) — was NOT ACCEPTED | video render (later) |
| SOC-01..03 | Connections, queue, composer | Not implemented | — | — | — | — | N/A | Instagram gates |
| AUTO-01..05 | Automation | Not implemented | — | — | — | — | N/A | — |
| INBOX-01 | Unified inbox | Not implemented | — | — | — | — | N/A | — |
| ANL-01..03 | Analytics | Not implemented | — | — | — | — | N/A | — |
| SET-01 | General & appearance | Baseline | Good | Good | Good | Good | ACCEPT WITH POLISH (SET-01-1) | — |
| SET-02 | Packages & resources | Baseline | Good | Good | Good | Good | ACCEPT WITH POLISH (SET-02-1/2) | — |
| SET-03 | Storage, sync & recovery | Not implemented | — | — | — | — | N/A | — |
| SET-04 | Account, privacy & support | Not implemented | — | — | — | — | N/A | — |
| SET-05 | Updates & diagnostics | Baseline | Partial | Fair | Fair | Partial (FA truncation) | NOT ACCEPTED (SET-05-1) | — |
| OV-01 | Contextual agent dock | Baseline (headless) + PR #67 | Partial | Good | Good | Good | CONDITIONAL — real-window evidence | PR #67 |
| OV-02 | Global search / workspace switch | Baseline (routed) | n/e | n/e | n/e | n/e | NOT REVIEWED — no capture | capture needed |
| OV-03 | Job center / notifications | Baseline + PR #101 | Good | Good | Good | Good | ACCEPT WITH POLISH (OV-03-1) | — |
| OV-04 | Approval / diff / conflict | Partial (Agent local-action confirm; Director/Subtitle conflict refusals) | Partial | Good | Good | Good | CONDITIONAL — no diff view | — |
| OV-05 | Resource install / missing pack | Baseline (headless) | Good | Good | Good | Good | CONDITIONAL — real-window evidence | — |
| OV-06 | Media import / relink / consent | PR #101 import (no capture of dialog) | n/e | n/e | n/e | n/e | NOT REVIEWED — no capture | capture needed |
| OV-07 | Capability unavailable / reconnect | Partial (Agent C1, DS01/SS00 states) | Partial | Fair | Fair | Good | CONDITIONAL — S-08 notice component | — |
| OV-08 | Template preset / version detail | Not implemented | — | — | — | — | N/A | SUB-03 |
| OV-09 | Recover / destructive confirmation | Not evidenced | n/e | n/e | n/e | n/e | NOT REVIEWED | — |
| OV-10 | Transcription setup / model selection | PR #101 | Good | Good | Good | Good | ACCEPT WITH POLISH (OV-10-1) | model catalogue |
| OV-11 | Publication readiness / delivery | Not implemented | — | — | — | — | N/A | Publishing |
| LIB-01 | Component library (internal showcase) | Baseline `dev/components` | Partial (S-11) | Good | — | Good | Not a product screen — coverage gap S-11 | — |
| WEB-01/02, OPS-01/02 | External surfaces | Deferred (external workstream) | — | — | — | — | Out of scope | — |
| FUT-EDITOR | Video Editor V2 | Disabled placeholder (V2 badge) | Good | Good | Good | Good | Conforms (explicitly disabled) | — |

## Inventory summary

| Class | Count | Surfaces |
|---|---|---|
| Implemented, reviewed with real-window evidence | 19 | Shell, AUTH-01/02/03, HOME-01, PLAN-01/02/04, AGENT-01, DIR-03, MEDIA-01/02, SUB-02/04, SET-01/02/05, OV-03, OV-10 |
| Implemented, reviewed with headless evidence only (limitation) | 4 | SUB-01, SUB-03, OV-01, OV-05 |
| Implemented in part / pattern only | 2 | OV-04, OV-07 |
| Implemented, no visual evidence (not rated) | 3 | OV-02, OV-06, OV-09 |
| Internal / placeholder | 2 | LIB-01, FUT-EDITOR |
| Not implemented (desktop archetypes) | 28 | AUTH-04, PLAN-03, PLAN-05, BRAND-01..04, DISC-01..03, DIR-01/02/04/05, SOC-01..03, AUTO-01..05, INBOX-01, ANL-01..03, SET-03, SET-04 |
| Not implemented (overlays) | 2 | OV-08, OV-11 |
| Deferred external | 4 | WEB-01/02, OPS-01/02 |

Totals: 46 desktop archetypes = 18 implemented (16 with real-window evidence; SUB-01 and SUB-03 headless only) + 28 not implemented.
11 overlays = 9 implemented or partial (OV-01/02/03/04/05/06/07/09/10; OV-02/06/09 without visual evidence) + 2 not implemented (OV-08, OV-11).
The first summary row counts the shell and two overlays alongside the 16 desktop screens.


> **Delta 2026-12-11 (SUBTITLE-DESIGN-DELTA-VERDICT):** SUB-01…04 re-assessed at PR #93 `08eb3b87` from Windows run 48647396636 / artifact 16457320028; see `SUBTITLE_DESIGN_DELTA.md`. Rows above reflect the delta; the original BB-UX01 counts below are kept as recorded at `3f7866c8`.

> **Delta 2026-12-11 (DIRECTOR-DESIGN-DELTA-VERDICT):** DIR-03 re-assessed at PR #86 `1a29f4cc` from artifact 16458134456; NOT ACCEPTED, DIR-03-1 stands, DIR-03-4 resolved. See `DIRECTOR_DESIGN_DELTA.md`.
