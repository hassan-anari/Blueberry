# PH04-AG-DRAFT-PERSIST-I02 (latest): READY-FOR-AGENT-PERSISTENCE-FINAL-DELTA-ACCEPTANCE

Executable `4b9d0a03b53e940ddc8dc9f2864e36bbc7141b86` on `phase04/agent-draft-persistence` (Draft PR #129, forward-integrated
promoted `3e6a2517`). Closes QA01 B-1 (single-writer recovery ownership: no merge, read once, no eviction), B-2 (a failed
write-ahead POSTs nothing; persistent EN/FA recovery-unavailable state with Retry) and R-1 (InitOnceExecuteOnce DPAPI);
permanent negative controls gated in CI. Record: `draft-persist/PERSIST.md` §I02. (I01 `5448cd34`: superseded.)

# PH04-AB-INT02 (latest): READY-FOR-AGENT-PROMOTION

Integration candidate **`0fc64ae553c135cdb354f970791a12f7d017fa24`** on `integration/ph04-agent-int02`.
- It is the merge `08bff7d0` of the Calendar candidate `07efc78e` (promoted `d16969a0` + Calendar PLAN-02) and the
  accepted Agent `3055ea64` (executable `5218271a`; QA05 PR #92 ACCEPTED).
- Two commits after the merge change workflow files only.
- Calendar is not promoted yet. Promote Calendar first (fast-forward to `07efc78e`); Agent promotion is then a
  fast-forward too.

Record: `int02/INT02.md`.
- IP-1..IP-8 with the QA05 corrections.
- Integration defects fixed:
  - IP-4: PLAN-04 was offered without an identity.
  - IP-8: a domain stage refusal was reported as "stale".
  - The shared Windows E2E lacked the test-only TTL.
- Negative controls; Shared UX coordination; PR dispositions.

CI on the exact head:
- phase04-m1-r01 48694913103: 12/12, including five Windows TLS runs.
- phase04-agent-ui 48694917473, phase04-win-agent-e2e 48694922067, phase03-build 48694926364, phase03-e2e
  48694930945, phase03-win-e2e 48694935723, phase03-w03a-calendar 48694939987, server-ci 48694890722, contracts-v1
  48694890643: all success.

Runnable ZIP: artifact 16478968983.

Open obligations (INT02 §5): PH04-AG-DRAFT-PERSIST, F09 §12.1, PLAN-04 guide admission, Agent Undo, physical
accessibility, live providers, BB-UX02 refinements. PR #81 landed through PR #103; earlier "PR #81 untouched / gated"
lines below are historical.

# PH04-AB-INT01-R03 (latest): READY-FOR-FINAL-AGENT-DELTA-ACCEPTANCE

Final candidate `5218271add1539631ce7af4a57e0b601e0271ef9`. Agent drafts are bound to account + workspace + brand +
conversation:
- An account change or sign-out settles the work in flight under the origin account and drops its late answers.
- Text waiting for consent and unsaved edits go back to the origin draft.
- Returning to an account restores its in-memory drafts.

Record: `int01/r03/R03.md`. It covers the negative controls against R02 code (core 9 failures, UI 2 failures).

CI on the exact head:
- phase04-m1-r01 48664801569: 12/12 on attempt 2. Attempt 1 failed on the SeaweedFS download, before any product step.
- phase04-agent-ui 48664836701, phase04-win-agent-e2e 48668979420, server-ci 48668995925: success.
- Runnable ZIP: artifact 16463449602.

Restart: drafts and retained records are still in memory only. Obligation **PH04-AG-DRAFT-PERSIST** is open (R03 §6).
No durable recovery is claimed.

R02 items stay open:
- QA recheck;
- integration PR (IP-1..IP-8);
- BB-UX01 review;
- IME/Narrator/DPI pass;
- F09 §12.1.

# PH04-AB-INT01-R02: READY-FOR-AGENT-C03-C05-DELTA-ACCEPTANCE

Candidate `37aa7c7c2a07374aa3c2b1cbc343d3cb1e19c5d0`. Status:
- C-03 (QA04-F01) FIXED: BB-CUI-008 draws RTL pieces through the shaper, with no byte-wise UTF-8 reversal.
- C-04 (QA04-F02) FIXED: unsent text is retained with its origin until copied, dismissed or reconciled.
- C-05 (QA04-F03) FIXED: a scope change or sign-out settles the work in flight, and the create identity is kept per
  origin.

Record: `int01/r02/R02.md`. It covers the negative controls, the in-memory-only restart limitation (§6), CI (§7) and
the integration preparation against the baseline `3e549f73` (§8; 7 conflicted files, IP-1..IP-8 unchanged).

CI: phase04-m1-r01 48650302293 (12/12), phase04-agent-ui 48650416461. Runnable ZIP: artifact 16459127277.

Open:
- targeted QA recheck;
- integration PR after acceptance;
- BB-UX01 review of the Dismiss and Not confirmed controls;
- physical IME/Narrator/DPI pass;
- F09 §12.1 owner approval.

PLAN-04 guide admission, Agent Undo and live providers stay separately gated. PR #81 is untouched.

# PH04-AB-INT01-R01 (latest): READY-FOR-COMBINED-AGENT-DELTA-ACCEPTANCE

Candidate `9997bde0e25673197db1563f4072fd29aa33fb3c`. C-01 (QA03-F01) FIXED, C-02 (QA03-F02) FIXED via shared CUI
patch BB-CUI-008 + first-strong user bubbles. Record: `int01/r01/R01.md`. CI: phase04-m1-r01 48619620266 (12/12),
phase04-agent-ui 48619627395. Runnable ZIP artifact 16444350005. Open: targeted QA delta, physical IME/Narrator/DPI,
F09 §12.1 owner approval; integration items in R01 §5 (not resolved here).

# PH04-AB-INT01 (current) — HANDOFF

Status: **READY-FOR-COMBINED-AGENT-PRODUCT-ACCEPTANCE**. Combined candidate (M1 bridge + native Agent UI on Foundation
1.5.0): **`e28d3307f6b7a9254b90aaacabbc882fd0e08f4f`** on `phase04/agent-bridge-m1` (Draft PR #67). Full record:
`int01/INTEGRATION.md` (inputs, merges, preservation checks, D01 closure, INT01-D02 fix, F09, CI run ids 48586268189 /
48586301407, artifacts + digests, dispositions, remaining gates). Not merged into any shared baseline or `main`; no live
provider.

The PH04-AB-M1-R01 record follows unchanged.

# PH04-AB-M1 — HANDOFF

Status: **READY-FOR-TARGETED-M1-DELTA-REVIEW** (PH04-AB-M1-R01 targeted remediation of QA PR #72; engineering class
E1; not E2, not merged). Delta under review: `1affa09..c1f6877` (executable) plus the records commit on top.

## Identity

| Item | Value |
|---|---|
| Branch / PR | `phase04/agent-bridge-m1`, Draft PR #67 → `phase03/integration-candidate` (no replacement branch or PR) |
| Previous reviewed executable | `4c78929fd10433dd25cfae8f3fc672ef6302a4bb` (QA PR #72 @ `53b6037`) |
| R01 start (remote head) | `1affa09466d23af56c16e9f78b85c805f3c37fe0` (docs only over `4c78929`) |
| **Final executable SHA** | `c1f68774803ba1fc7590a04b60dfe266bfde7ef4` |
| Final head | records commit on top of `c1f6877` (docs only; SHA in the PR description) |
| Authoritative CI | `phase04-m1-r01` run 48529053815 on exact `c1f6877`: success, 12/12 jobs |
| Records | M1_R01_REMEDIATION.md (what and why), M1_EVIDENCE.md (runs, CE/MT, artifacts + SHA-256), EXECUTION_PROTOCOL §12.7, FOUNDATION_REPORT_ONLINE_LINK_LIFETIME.md |
| Decisions | DECISIONS_M1.md (OD-AB-01..16 + Amendments A/B/C) — binding, not reopened |

## Checkpoints of R01 (fast-forward, remote SHA verified after each push)

| SHA | Content | CI |
|---|---|---|
| `65893fa` | R1 ownership API, test_bridge_lifetime | `[skip ci]` — unverified at the time |
| `ef9c006` | R4 durable catalogue binding, R2 `r6_sync` diagnosis | `[skip ci]` — unverified at the time |
| `028ddf5` | R3, R5, F07, workflow `phase04-m1-r01` | 48523881301 failure (lifetime: found the ledger UAF); rest success |
| `defc817` | `[lifetime-only]` pre-fix witness + regression | 48527938254 failure as expected (witness) |
| `c1f6877` | ledger lifetime fix + records → **final executable** | 48529053815 **success** |

## Done in R01

| Finding | Result |
|---|---|
| QA-M1-F02 controller lifetime | fixed: `bb_agent_raw_owner` / `bb_agent_raw_release`, `bb_brc_attach`; plus `bb_br_ledger_get` read-after-free (found by the new loops, M1-owned, fixed, regression) |
| QA-M1-F01 Windows R6 sync | cause confirmed: explicit sync during a stream-started round → BUSY; the old assertion skipped the wait. 10/10 Windows CE runs PASS on R01 sources (3 of 20 syncs met BUSY, all handled) |
| QA-M1-F04 numbers | explicit Agent domain |v| ≤ 2^53−1, `unsafe_number`; cross-language vectors; no contract amendment |
| QA-M1-F05 catalogue binding | durable per account+device, `catalogue_unverified` when unknown |
| QA-M1-F06 outcomes | single-transaction decision + evidence + idempotent 409 |
| F03, F07, F08, F09, F10, F11 | recorded (provenance CE/MT, README, ledger limit, expiry mapping, naming map, simulated vs real interruption) |

## Remaining gates (finite)
1. **INT02 combined head** (mandatory): after combining with `phase03/integration-candidate`, run `phase04-m1-r01`
   (or its jobs), `phase03-win-e2e`, `phase04-win-agent-e2e`, `phase04-agent-ui`, `phase03-build` on the combined SHA;
   ≥5 independent Windows real-backend E2E there too; reconcile F-M1-01 with the shared-core correction if present.
2. **Foundation `bbf_app_online.c:687` link-body read after free** — owner A-CORE/PH03-INT; reported with evidence and
   a suggested one-line fix; not dynamically reproduced (ASan witness rc 0); must be fixed or accepted on the combined head.
3. **QA-M1-F09 owner decision**: admit `expired_unexecuted` in the outcome schema, or amend §12.1 to the `timed_out`
   behaviour (no change made; QA QS-04 remains XFAIL).
4. **F-M1-06** distinct TLS-refusal presentation (release obligation, Phase 03 / UI owner).
5. **F-M1-07** local-action card visuals / UIA walk — independent Agent UI acceptance (out of scope here).
6. **R6 UI gates** unchanged: no AVAILABLE content screen (PLAN-04 NOT_IMPLEMENTED), no approved Undo control in OV-04.
7. **QA re-review** of the R01 delta (targeted M1 delta review), and E2 classes (release candidate, admitted provider,
   physical Windows, owner profile).

Not in scope and not started: M1b, engine adapters, engine activation, live providers, PR #76 content.

## Commands
- Re-run evidence: push to `phase04/agent-bridge-m1` touching a workflow path (or `workflow_dispatch` once the
  workflow is on the default branch); `[lifetime-only]` in the commit message runs only the two lifetime jobs.
- Local: `cmake -S . -B b -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON -DBB_BUILD_TESTS=ON
  -DCMAKE_PROJECT_INCLUDE=<qa>/qa_hook.cmake`; run `test_bridge`, `test_bridge_ctl`, `test_bridge_lifetime`,
  `qa_ctl_teardown_*` with `GLIBC_TUNABLES=glibc.malloc.tcache_count=0 MALLOC_PERTURB_=165`.
- Server: `cd server && pytest tests/test_m1_local_actions.py tests/test_m1_number_domain.py tests/test_m1_bridge_golden.py`
  (PostgreSQL, Redis, SeaweedFS as in the workflow).

## Method notes
- Pushes through the GitHub Git Data API (fast-forward only, tree verified per commit). No force-push, no merge, no
  other branch or PR touched, no deployment, no signing, no paid provider calls (MockProvider only), no engine activation.
- Cross-owner edit (documented): `.github/workflows/phase04-agent-ui.yml` README text only (QA-M1-F07); that workflow does
  not run on this branch.
- Local builds: zig cc (clang) on Linux aarch64, Debug + asserts + fault injection. CI on windows-2025 / ubuntu-24.04 is
  the reference; nothing here is physical Windows.
