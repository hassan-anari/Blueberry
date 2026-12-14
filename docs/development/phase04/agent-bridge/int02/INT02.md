# PH04-AB-INT02 — Final Agent product integration

**Status: READY-FOR-AGENT-PROMOTION.**

Nothing has been merged, promoted, admitted, activated or deployed. The common baseline `phase03/integration` was not
advanced.

## 1. Identity

| Item | Value |
|---|---|
| Integration candidate (executable + CI declarations) | **`0fc64ae553c135cdb354f970791a12f7d017fa24`** on `integration/ph04-agent-int02` |
| Integration merge | `08bff7d009803f3c1ded6de6b34c0c567fc8668f` = merge(`07efc78e`, `3055ea64`), both histories kept |
| First parent: Calendar candidate | `07efc78e0d7be1c0dbd6c9ae888a927cd960dd91` (`phase03/integration-candidate`, untouched) = promoted `d16969a0` + Calendar PLAN-02 |
| Second parent: accepted Agent | records `3055ea64f411d8573b6e70736700170e0f819987` over executable `5218271add1539631ce7af4a57e0b601e0271ef9` (PR #67) |
| Independent acceptance | QA05 PR #92 `9b0238d19f0ba5d8fc4eae907bc3e68c8d3baaef`, FINAL-AGENT-DELTA-VERDICT ACCEPTED |
| Commits after the merge | `8dfc4850`: phase03-win-e2e sets the test-only navigation TTL. `0fc64ae5`: declared E2E step counts. Both are workflow files only; executable identical to `08bff7d0`. |
| Promoted baseline at the time of this record | `phase03/integration` = `d16969a0` (Calendar **not yet promoted**) |

### Baseline coordination

- Calendar is accepted but not promoted. The candidate therefore sits **on top of the Calendar candidate `07efc78e`**,
  which is the baseline that exists after Calendar promotion (a fast-forward of `phase03/integration` to `07efc78e`).
- If Calendar is promoted as that fast-forward, this candidate is a direct descendant of the new baseline. Agent
  promotion is then a fast-forward as well, with no re-merge.
- If Calendar lands at any other SHA, re-merge `3055ea64` and the two INT02 fix commits onto that SHA and repeat §4.
- Promotion order: Calendar first, then the Agent. The two must not advance `phase03/integration` concurrently. Shared UX
  (PR #109) is promoted separately (§6).

## 2. Integration requirements (IP-1..IP-8, QA05 corrections)

Trial-merge conflicts: the 7 files QA05 predicted, no others. `server/tests/test_f1_bootstrap.py`,
`src/app/bbf_app_online.c`, `src/ui/CMakeLists.txt`, `src/ui/bb_router.c`, `src/ui/bb_shell.c` (×4),
`src/ui/bb_shell_priv.h`, `tests/ui/test_ui_router.c`.

| # | Resolution | Proof |
|---|---|---|
| IP-1 | One self-test API: the shared W01 form `bb_selftest_shot {route, light, fa, w, h, collapsed, jobs, uia; label}` + `bb_shell_selftest_shots(shots, n)` (`bb_shell_priv.h`). Its Content and Calendar callers are unchanged. The Agent preview is ported to it: label `<route>_<state>` keeps the evidence file names, and `bb_shell_selftest_set_prepare(fn, user)` is new. The built-in list is W01 + the Agent shots. The OV-01 dock flag lives in a private wrapper of the built-in list, so the shared type is not widened (a wider type would raise `-Wmissing-field-initializers` errors in existing callers). The Agent's `bb_shell_selftest_override` and its `bb_shell.h` type are removed. | agent-ui 48694917473: product self-test 47/47 (W01 + 4 AGENT-01 + 8 dock), UIA 17/17. Agent preview: 59 states, 59/59, UIA 17/17. `test_ui_content_window` 148/0, `test_ui_calendar_window` 30/0, `test_ui_calendar_pref_window` 28/0. |
| IP-2 | `k_available` = calendar base + `AGENT-01`. `test_ui_router` derives the available set from one list of the integrated features (Foundation, AUTH-01..03, PLAN-01/04, PLAN-02, AGENT-01, LIB-01; 15 items). It asserts each item and `avail == n`; there is no bare count. | 375/0. Negative control: the Calendar-base router fails 2 (`NEG_test_ui_router-calendar-base-router.log`). |
| IP-3 | Refusal fixtures move from PLAN-04 to `ANL-03` (analytics/review) in `test_bridge`, `test_bridge_ctl`, `test_ui_local_action`, `agent_preview_main` (state `local-action-unavailable`), `test_e2e_agent_ui` C8 and `test_e2e_backend` R7. Every router-backed fixture first asserts `NOT_IMPLEMENTED` and fails with "pick another unavailable route" if a later feature implements it. Contract examples and `local_action_golden.json` are unchanged. | Suites green locally and on CI. |
| IP-4 | **Integration defect found.** PLAN-04 (`work/content/:id`) is AVAILABLE in the combined router, and M1 navigation passes no identity. The old gate therefore offered **Open** for a screen it cannot open. Fix: `route_available` may return `2` (available, its pattern needs a parameter: `bb_router_route_needs_param`). The gate then refuses `invalid_args` without an id, and `route_not_available` with one, because PLAN-04 guide admission is still owner-gated. The change is 3 lines in `bb_br_gate` plus 2 in the shell's route callback (`bb_shell_agent.c ctl_route_available`). Nothing changes in the ledger, the controller or the contract. Positive: `ui.navigate PLAN-01` confirms, navigates once, succeeded, reported (test_bridge, test_ui_local_action, E2E C8c). | `test_bridge` 682/0, `test_ui_local_action` 85/0, E2E C8b/C8c. Negative control with the pre-INT02 gate: `test_bridge` 3 failures, `test_ui_local_action` 3 failures (Open offered for PLAN-04). |
| IP-5 | No-op forward-only merge revision **`mg01`** (`down_revision = ("0007", "ag06")`, downgrade raises). It is not named `0*`, so the QS-07 pin holds. `test_f1_bootstrap` expects `mg01` and one row. `test_k02_migration_chain` expects head `mg01` and lists `revision_provenance` among the new tables. It adds: single head in the script directory; upgrade to `mg01` from empty, from `0007` only and from `ag06` only; idempotent at head; downgrade to `0007`, `ag06` and `0006` refused with `alembic_version` unchanged. `test_qa_w02_r01r02` QS-07: the injected interruption is pinned to `upgrade(cfg, "0007")` (`calls["n"] == 2` unchanged), then head is `mg01`. Downgrades are refused. The older build excludes `0007_*` and `mg01_*`. Bytes of 0001..0006 are unchanged. | server-ci 48694890722: 340 passed, 2 skipped (pre-existing). `alembic heads` = `mg01`. |
| IP-6 | Both includes kept (`bb_stg_policy.h`, `bb_agent_host.h`). | Builds. |
| IP-7 | CUI 0001-0006 (base) + 0007-0008 (Agent). No collision; 0008 hash unchanged. | Builds. |
| IP-8 | **Integration defect found.** Agent proposals apply only through `domain.apply_op`, which now enforces the W02 stage policy. But `agent/proposals.py` turned every domain refusal into `409 revision_conflict` "the proposal is stale". It also read the refusal code from `error` instead of `problem`, so `forbidden` could never surface. Fix: a `validation_failed` refusal is answered as 422 `validation_failed` with the domain's own errors. Nothing is applied (the savepoint rolls back), and the proposal stays `pending`, so it can still be rejected. `forbidden` is read correctly. Every other refusal is unchanged (stale + 409). 422 and 403 are already declared for `decideProposal`, so there is no contract change. | New `server/tests/test_int02_agent_stage_authority.py`: (a) **negative control**: an Agent proposal `review` → `approved` is refused `validation_failed` / `linked_approval_unavailable`; head and revision unchanged; still pending; deterministic on retry; rejectable. (b) A permitted edge `review` → `editing` applies through apply_op. (c) With only `_check_stage_policy` disabled (test instrument), the same proposal applies, so the refusal is the domain rule. Old-code control: branch `integration/ph04-agent-int02-negctl-ip8` `fe168eb8` (pre-INT02 `proposals.py`, never to be merged), server-ci 48686336930: **1 failed** (409 `revision_conflict` "stale"), 339 passed. |

Other integration defect: the shared Windows E2E (`phase03-win-e2e`) did not set the test-only navigation TTL that the
combined `test_e2e_backend` R7 step needs. The run on `08bff7d0` failed 4 checks in that step
(`CI_phase03-win-e2e-08bff7d0-TTL-missing.txt`). `8dfc4850` sets it, as `phase03-e2e` and `phase04-m1-r01` already
do. `0fc64ae5` updates the declared step counts: backend 17 → 20 on phase03-win-e2e (the Linux workflow already
declares 20), and Agent UI E2E 12 → 14 (C8b, C8c).

Not changed: Agent C01–C05, R03 account isolation, ledger, recovery, controller lifetime and approval boundaries
(`bb_agent.c/.h`, `bb_bridge_ctl.c`, the ledger code and the Agent strings are byte-identical to `5218271a`). Authority stays with `apply_op`; the Agent writes no domain
table directly (QA05 §5).

## 3. Shared UX (PR #109) coordination

- PR #109 (`78a8c23f`) is open, unpromoted and based on `ac7f57b`. It adds `bb_present.*` (statuses, display names,
  date/number formatting) and `bb_ui_kit.*` (Details, capability notice, region-unavailable, breadcrumbs, inspector).
- It touches `bb_shell.c`, `bb_shell_priv.h` and `src/ui/CMakeLists.txt`.
- INT02 adds **no** presentation helper. The only presentation-adjacent change is the self-test API, which keeps the
  W01 form that UX02 itself keeps ("keep bb_selftest_shot layout", `964811f9`). So no competing implementation exists.
- Expected overlap when UX02 lands after the Agent: the `bb_shell_priv.h` struct and includes, the `CMakeLists.txt`
  source list, and self-test scrolling by label. All of it is mechanical.
- The Agent's own notice and status strings (`bb_shell_agent_strings.h`) are candidates for `bb_status_*` adoption under
  BB-UX02. That is a follow-up, not part of this integration.

## 4. Combined verification on the exact candidate `0fc64ae5`

| Gate | Run | Result |
|---|---|---|
| phase04-m1-r01 (Agent core, bridge, lifetime, **five real-backend Windows TLS E2E**, server delta guard) | 48694913103 | **12/12 success**. Linux lifetime (ASan+UBSan, `MALLOC_PERTURB_`): `test_agent_core` 363/0, `test_bridge` 682/0, `test_bridge_ctl` 101/0, `test_bridge_lifetime` 20/0, QA probes 45/0. Windows lifetime (full page heap): 363/0, 681/0, 101/0, 20/0, QA 45/0. Windows TLS runs 1..5: each `test_e2e_backend` 175/0 (21 steps) + `test_e2e_agent_ui` 136/0 (14 steps, 27 shots). Linux E2E: 172/0 + 136/0. |
| phase04-agent-ui (Agent UI, bidi, L02, product + preview self-test, QA probes) | 48694917473 | success. `test_agent_core` 363/0, `test_ui_agent` 123/0, `test_ui_agent_bidi` 97/0, `test_ui_agent_l02` 181/0, `test_ui_router` 375/0, Calendar/Content window suites green. Product self-test 47/47 with UIA 17/17. Preview 59/59 with UIA 17/17. QA probes pass=124 fail=0 finding=1 (U-05, known, unchanged). |
| phase04-win-agent-e2e | 48694922067 | success |
| phase03-build (shared Windows build) | 48694926364 | success |
| phase03-e2e (Linux E2E) | 48694930945 | success |
| phase03-win-e2e (Windows E2E) | 48694935723 | success (backend 20 steps, UI 12 steps) |
| phase03-w03a-calendar | 48694939987 | success |
| server-ci (migration upgrade, combined authority, full suite) | 48694890722 | success: 340 passed, 2 skipped |
| contracts-v1 | 48694890643 | success |

Local Linux (aarch64, gcc 14.2, Debug + asserts, `-Werror`) on the merge: suites as above. ctest 155/158 at `-j6`. The
three failures: `test_file` (sandbox only); `test_ui_overlay` (timeout under load, known); `qa_registry_real` (passes
serially). Logs: `evidence/`.

Observation (unchanged from the accepted head): in the m1-r01 server job, the QA module's strict-xfail probe
`test_qs06_racing_contradicting_reports…` (QA-M1-F08) XPASSes. The same happened on `5218271a` (run 48664801569). The
job does not gate on it.

### Artifacts (exact head `0fc64ae5`; GitHub digests)

- **Runnable ZIP** `blueberry-ph04-m1r01-win64-0fc64ae553c1`: artifact **16478968983**, `sha256:270ee8e472898faa7462dfdef461abf73529ef95f9c94c54ad117b231a3ddfe1`.
- Agent UI review build `blueberry-ph04-agent-ui-review-win64-0fc64ae553c1`: artifact 16480011584, `sha256:dfef2360…5cab861da1`.
- Shared Windows build `blueberry-ph03-win64-0fc64ae553c1`: artifact 16479708005, `sha256:f3d38505…aa31382061`.
- Calendar build `blueberry-w03a-win64-0fc64ae553c1`: artifact 16478802984.
- Windows TLS E2E evidence, runs 1..5: 16480665092, 16479193573, 16479432813, 16479597389, 16479432669.
- Lifetime evidence: Windows 16480035256, Linux 16478696865.
- Server evidence: 16478549258.

### Reused evidence

QA05's independent findings on `5218271a` apply unchanged to the Agent model, the bridge, the controller and the
ledger, because those files are byte-identical in the candidate. The only executable Agent deltas against `5218271a` are the IP-4 gate branch (`bb_bridge.c/.h`, `bb_shell_agent.c`; +9/-2) and the IP-8 decision mapping (`proposals.py`; +8/-1). Accepted
visual goldens are reused for the unchanged Agent surfaces.

## 5. Closure

Remaining obligations (finite, unchanged in scope; none introduced by INT02):
1. **PH04-AG-DRAFT-PERSIST** (R03 §6): drafts, Not-sent / Not-confirmed records and uncertain-create identities are kept
   in memory only. No restart recovery is claimed. No persistent replay subsystem was introduced. QA05-O2 (shared
   16-draft bound) is noted here.
2. **F09 §12.1** owner annotation.
3. **PLAN-04 guide admission** (owner). Until it is granted, PLAN-04 navigation is refused (IP-4). Admission also needs
   M1 navigation to pass the id to the router; then invert `test_bridge.c` `bb_guide_screen(g, "PLAN-04")`.
4. **Agent Undo**.
5. **Physical accessibility**: Narrator, keyboard, IME (incl. QA03-O1), per-monitor DPI.
6. **Live providers / provider enablement**; M1b, signing, release, deployment.
7. **BB-UX02** visual refinements: Dismiss / Not confirmed, QA05-O1 (unmodified open edit restored), and adoption of
   `bb_present` / `bb_ui_kit` by the Agent surfaces.
8. QA05-O4: fixture leak in `bb_agent_fixture.c` `ev_run_status()`. Test fixture only, not a gate.

Stale references:
- PR #81 is **merged through PR #103** (`3e549f73`, CONTENT-DOMAIN-INTEGRATED). It is no longer "separately gated" or
  "untouched".
- R01 §5, R02 §1/§8, R03 §8 and HANDOFF name `3e549f73` as the latest baseline. That is superseded by §1 of this
  record (promoted `d16969a0`; candidate base `07efc78e`). Each of those records now carries a pointer here.

### Administrative disposition (proposal; owner executes after promotion)

| PR | Disposition |
|---|---|
| #67 `phase04/agent-bridge-m1` (Agent M1 + UI, Draft) | **Incorporated**: `3055ea64` is the second parent of the candidate. Close as superseded by the integration PR once the Agent is promoted. |
| #42 `phase04/agent-backend` (K) | **Incorporated** (head `10b92318` is an ancestor of the candidate). Close as incorporated. |
| #48 `phase04/agent-ui` (L) | **Incorporated** (head `1ff36a15` is an ancestor). Close as incorporated. |
| #63 `phase04/agent-bridge-design` (design only) | **Superseded** by the M1 records under `docs/development/phase04/agent-bridge/`. Close as superseded. |
| #59 docs → `main` (owner-approved V1 Agent docs) | Not in the candidate history. Owner decision: keep for `main` documentation, or close as superseded by the agent-bridge records. |
| #45, #70, #72, #92 (independent QA records: K-QA01, L-QA01, AB-M1-QA01, AB-QA03..QA05) | **Records, not product code.** None is merged into the product. Keep them as the acceptance trail, cited by SHA here. Close them unmerged after promotion, or archive their `qa/` trees through a QA records PR (owner choice). |
| `integration/ph04-agent-int02-negctl-ip8` | Negative-control branch only. **Never merge**; delete after QA review. |

No merge, contract admission, provider activation, signing or deployment was performed.
