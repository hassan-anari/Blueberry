# PH04-AB-INT03 — Final gate closure and Agent promotion

Status: **AGENT-INTEGRATED**. `phase03/integration` fast-forwarded (no force) from `d41a7017` to the records commit that
carries this file, whose only change over the gated executable candidate `0d6fe26e0b2b90bc9fb3ca58c3cb03eab9f6c9b5` is
this record (docs only, `[skip ci]`). Not merged to `main`; nothing activated, admitted or deployed.

## 1. Identity

| Item | SHA |
|---|---|
| Promoted baseline before (verified unchanged at promotion) | `d41a7017fbd09ace46e2f3471980006852e2eaba` |
| INT03 forward merge (parents `813a8afa`, `d41a7017`) | `2cf695e0a2f5bf00b0f2ef4afd97b58ee2fdea4c` |
| E-QA pin adaptation (separate commit, `server/qa_validation` only) | `d462e44c24737fc92992f659420e3ca3566d17ea` |
| O-1 test-fixture fix (`tests/ui/test_ui_content_bounds.c` only) | `0d6fe26e0b2b90bc9fb3ca58c3cb03eab9f6c9b5` = **gated candidate** |
| PR #116 `pull_request` merge-tree | `0e15930ba408ef74de5bbd1c7b3cedf6da9ca15a` (parents `d41a7017`, `0d6fe26e`); tree `7842e436` = tree of `0d6fe26e` |
| Accepted Agent | PR #67 executable `5218271a`, records `3055ea64`; QA05 PR #92 `9b0238d1` ACCEPTED |

`d41a7017` is the merge base of the candidate (compare: ahead 108, behind 0), so the promotion is a fast-forward.

## 2. B-1 — scoped E-QA adaptation (owner choice: adaptation, not promotion with a red gate)

Red run preserved: qa-phase03-backend-validation `48746819001` on `2cf695e0` (2 failures, 48 passed).

Commit `d462e44c` changes `server/qa_validation/tests/test_qa_contract_compat.py` and one row of
`server/qa_validation/README.md`, nothing else:
- `AGENT_1_1_0`: the 10 files of the accepted Agent 1.1.0 inventory by name **and** exact SHA-256, equal line for line
  to `CONTRACT_DELTA_AGENT_1_1_0.sha256` at `5218271a` (byte-identical at the head). SPEC.md, examples/index.json, the
  OpenAPI file and compat.v1.json were already admitted by name; they are now digest-pinned too (tightening).
- `test_new_operation_is_additive`: new operations are exactly `createAccountExportDownloadIntent` + `getLocalAction`
  (GET `/agent/local-actions/{action_id}`), `ackLocalAction` (POST `…/ack`), `reportLocalActionOutcome` (POST
  `…/outcome`), `revertProposal` (POST `/agent/proposals/{proposal_id}/revert`), each at its exact path and method;
  64 operations; `info.version` 1.0.0; no 1.0 operation moved. (CONTRACT_CANDIDATE_AGENT_1_1_0.md C2 + CP-K6.)
- New `test_agent_schema_is_additive_1_1_0`: `agent.v1.json` `x-contract.version` 1.0.0 → 1.1.0; exactly 12 new
  `$defs` (C1 + C2); no baseline `$def` removed.
- Every earlier assertion kept; the two set/count expressions are extended, not relaxed. No skip/xfail added.
- 18 negative controls: unadmitted file, edited Agent schema/example/SPEC/OpenAPI, edited CR-002 and O-OD2 file,
  dropped Agent file; extra/moved/dropped Agent op, dropped/moved 1.0 op, info.version bump; removed baseline `$def`,
  extra `$def`, dropped new `$def`, schema version. Each must be refused by the same guard functions.

Independent validation of the exact scope of `d462e44c` (separate reviewer context, read-only):
**E-QA-PIN-SCOPE: ACCEPTED** — scope 2 files; digests recomputed = accepted inventory; delta = 28 paths = exact union,
no pattern; operations 59 → 64 (baseline count excludes P-1); 12 `$defs`; assertions preserved; DB-free guard run 21/21;
real-tree mutations M1 (uncommitted byte in an Agent example), M2 (extra contract file, committed), M3 (committed edit of
`agent.v1.json`), M4 (Agent example restored to baseline) each FAIL the guard; the parent test file reproduces exactly the
two original failures.

## 3. O-1 — test_ui_content_bounds same-millisecond ordering (fixture only)

Cause: `newest_item()` took the last row of `ORDER BY created_ms, id`; on Windows `bbf_unix_ms` is coarse, so back-to-back
quick adds can share `created_ms` and fall back to random-UUID order (phase03-build `48746800622` attempts 1–2,
lines 320/326). Fix `0d6fe26e`: the fixture snapshots item identities before each add and takes the single new identity by
set difference (exactly 1 required; 0 and an unchanged count for the refused adds). Product ordering and all product files
unchanged. Windows release and debug-asserts: `test_ui_content_bounds` passed on attempt 1.

## 4. Required gates on `0d6fe26e` (all success, attempt 1)

| Gate | Run |
|---|---|
| phase04-m1-r01 (incl. five Windows TLS E2E, lifetime) | 48763277567 |
| phase04-agent-ui | 48763282491 |
| phase04-win-agent-e2e | 48763287682 |
| phase03-build (Windows stubs 70/70, release 164/164, debug-asserts 164/164) | 48763011137 |
| phase03-e2e | 48763010884 |
| phase03-win-e2e | 48763010859 |
| phase03-w03a-calendar | 48763292430 |
| server-ci | 48763001720 (push) / 48763010916 (PR) |
| contracts-v1 | 48763001658 (push) / 48763010838 (PR) |
| qa-phase03-backend-validation (69 passed = 50 + 1 + 18) | 48763010845 |

Artifacts (GitHub digests; deliverables and evidence separate):
- Deliverable `blueberry-ph04-m1r01-win64-0d6fe26e0b2b` 16512322271 `sha256:e78fa248c573ab27c5d86eb3892a8e148e355f92241b732b6b61a7b21e81735f`
- Deliverable `blueberry-ph03-win64-0e15930ba408` (merge-tree, same tree) 16513571384 `sha256:a799da9a136e4354a04dcfc6bcc9ec6d14e256e78702320f7246cef948bdfe64`
- Evidence: phase03-build release 16513521695 `sha256:702e9ac9…66d4`, debug-asserts 16513442669 `sha256:fc5004f5…0d79`,
  stubs 16510399612 `sha256:dd5f82fa…95b0b4`; m1-r01 E2E runs 1–5 16512578416 / 16513493972 / 16511923998 /
  16512977477 / 16513673102; server 16512350091; lifetime 16512090332 / 16510729788; phase04-win-agent-e2e 16512126991.

## 5. Dispositions (INT02 §5, executed after promotion)

| PR | Disposition |
|---|---|
| #116 | Promoted by fast-forward (GitHub marks it merged into `phase03/integration`; not `main`) |
| #67, #42, #48 | Closed as incorporated (ancestors of the promoted head) |
| #63 | Closed as superseded by the agent-bridge records |
| #45, #70, #72, #92 | Historical independent QA records: closed unmerged, kept as the acceptance trail by SHA |
| #59 | Unchanged — owner decision (keep for `main` docs or close) |
| `integration/ph04-agent-int02-negctl-ip8` | Not merged; kept (deletion is an owner action) |

Open obligations unchanged from INT02 §5 (PH04-AG-DRAFT-PERSIST, F09 §12.1, PLAN-04 guide admission, Agent Undo,
physical accessibility, live providers / M1b / signing / release, BB-UX02 refinements, QA05-O4).
