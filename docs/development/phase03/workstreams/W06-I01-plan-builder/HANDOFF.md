# PH03-W06-I01 — PLAN-03 Plan Builder product slice: HANDOFF

Status: **IN PROGRESS** (checkpoint 0: plan only, unverified, `[skip ci]`).

| | |
|---|---|
| Task | PH03-W06-I01 — PLAN-03 Plan Builder (horizons, typed blocked dates, preview diff, one Apply plan, atomic batch option A) |
| Branch | `phase03/plan-builder-w06` |
| Base | `origin/integration/w04-planning-int01` @ `f980c75cf2df6e0ffe59499c2412b5af7e625174` (fetched at dispatch) |
| Draft PR | (recorded after creation) |
| Normative inputs | `../W04-I01-board-detail/PLAN03_HANDOFF.md` §1–4, `INT01_RECORD.md`, `ADMISSION_PROPOSAL.md` (N-1..N-13, O-1..O-6), `R01_CLOSURE.md`; Issue #79 OD-CD-02 B, OD-PL-01..04; design `docs/design/layouts/PLAN-03-Plan-Builder-Review.png`, `docs/design/prototype/src/screens/03-planning.mjs`; PR #78 `PLANNING_IMPLEMENTATION_PLAN.md` §2 PRE-04/PRE-08, §4 |

## Checkpoints

| # | Remote SHA | Content |
|---|---|---|
| 0 | (this commit) | plan + handoff skeleton |

## Exact next action
Implement the storage batch candidate (`bb_content_create_staged_batch`) with k-of-n failure injection and real-storage tests.
