# PH04-AB-INT01 — Combined Agent product integration (M1 bridge + native Agent UI on Foundation 1.5.0)

Status: **READY-FOR-COMBINED-AGENT-PRODUCT-ACCEPTANCE** (engineering integration; not E2 product acceptance). Branch `phase04/agent-bridge-m1` (Draft PR #67, base
`phase03/integration-candidate`), continued by forward merges; history preserved; nothing merged into a shared baseline
or `main`; no live provider activated (MockProvider only in every run).

## 1. Exact inputs

| Input | SHA |
|---|---|
| Promoted Foundation (Native 1.5.0) | `c2572623458c30697067e02d8f22e0acbda2e91a` |
| M1 PR #67 executable / records | `c1f68774803ba1fc7590a04b60dfe266bfde7ef4` / `f63696fe84476e1b39d04e4fa46247e17e7325e6` |
| Independent M1 QA #72 | `b2279bee26a2e5ecc2a0e86b91a436461a30fef9` (FINAL-M1-DELTA-VERDICT: ACCEPTED; follow-ups D01, F09 annotation) |
| Agent UI PR #76 executable / records | `d7591436ff95b2a276573be5cadb0ade8649c028` / `161fa369f0886fdb3442cb3cf1f6346919d123d4` |
| Independent UI QA #70 | `caa985ebf870f1e4c86ddba9aafc3d5dcecdc0b6` (FINAL-AGENT-UI-DELTA-VERDICT: CONDITIONAL GO, condition = this integration) |
| Owner-approved scope | Issue #60 |

## 2. Integration commits (all on `phase04/agent-bridge-m1`, fast-forward from `f63696f`)

| Commit | Kind | Content |
|---|---|---|
| `6c735ec` | merge | Foundation `c2572623` into M1 records `f63696f`. 2 conflicts, both sides kept: `src/app/bbf_app_online.h` (M1 R4 transport decls + Foundation `bb_online__link_body`), `src/net/bbf_json.c` (identical empty-container depth fix: M1 F-M1-01 == CR-002 I01; one copy). |
| `c2909ad` | merge | PR #76 records head `161fa36` (exec `d759143`). Clean; 5 auto-merged files (as QA #70 §6 predicted). Bridge sources byte-identical to `c1f6877` (the pre-fix `1affa09` bridge carried by `d759143` is NOT taken). **Records the incorporation of PR #76.** |
| `8525e2e` | fix | QA-M1-D01 closed (§4). |
| `f32f9ca`, `ef7d6e6`, `cbe48b1`, `44284b8`, `e28d330` | test / CI | Connected Agent UI E2E `tests/e2e/test_e2e_agent_ui.c`, wired into `phase04-m1-r01` linux-e2e + every windows-e2e run (§7). |
| `47bd403` | fix | INT01-D02, found by the connected UI E2E (§5). |

Git transport note: commits were pushed through the GitHub Git Data API (blobs/trees/commits recreated with identical
author/committer/message; every remote SHA asserted equal to the local SHA) because HTTPS git push credentials are not
available to the integration environment; the ref was fast-forwarded (`force: false`).

## 3. Preservation checks

| Requirement | Evidence |
|---|---|
| Native 1.5.0 consistently | `BBF_CONTRACT_VERSION "1.5.0"` (include/bbf/bbf_contract.h); `test_status` 472/0 asserts it; Windows build gates "1.5.0 ABI executed on Windows" in phase03-build-equivalent windows-build jobs. No 1.4-only assertion left in agent code/tests/workflows. |
| Foundation lifetime correction `1876d22` survives | `bb_online__link_body` + `bb_online_link` consuming it unchanged; `test_online_link_lifetime` 15/0 (Linux local, and in CI ctest). |
| Accepted M1 bridge / controller / ledger / teardown | `git diff c1f6877 HEAD -- src/ui/agent/bb_bridge*` = only the D01 hunks; shell teardown keeps `bb_agent_free` then `bb_brc_free`; `test_bridge`, `test_bridge_ctl` 101/0, `test_bridge_lifetime` 20/0; lifetime jobs (ASan+UBSan / MALLOC_PERTURB_ / Windows full page heap) green. |
| Eight action-card states truthful | `test_ui_local_action` 70/0 on Windows (waiting, awaiting, cancelled, unavailable, expired, refused, effect_unknown, succeeded); connected: awaiting, succeeded, cancelled (declined), unavailable, effect_unknown against the real backend (§7). |
| Unknown effects never auto-redispatched | C9: ledger `effect_unknown` attempt 1 after restart, router never navigates, server `effect_unknown`; `test_bridge` reconcile; D01 regression shows a corrupt DISPATCHING row cannot be re-received. |
| Approval / account+device binding / exact revisions / offline | unchanged M1 gate code; controller refusal paths (`account_mismatch`, `catalogue_*`) in `test_bridge_ctl`; e2e_backend R6/R7 (revision handoff, approvals) 5/5 Windows TLS + Linux; C1 not-connected while signed out. |
| No simulated successful local action | C6 success is the real router navigating to HOME-01 and the server recording `succeeded`; the only side channel (C9) moves a row to DISPATCHING, never to success. |

## 4. QA-M1-D01 — fail closed on an unreadable ledger row (CLOSED)

`bb_br_ledger_receive`: any `bb_br_ledger_get` result other than `BBF_OK`/`BBF_E_NOT_FOUND` refuses with `BBF_E_FORMAT`,
writes nothing (row bytes and index unchanged). `index_add`: only an absent row (`BBF_E_NOT_FOUND`) or a readable
terminal+reported row is evictable. Controller shows the local refusal as `refused` / `ledger_unreadable` (local only;
never recorded, acknowledged or reported; no wire status added).
Regression `test_ledger_unreadable_row` (3 corruption shapes incl. a truncated DISPATCHING row; full index with a corrupt
oldest row). Mutation control with the pre-fix `bb_bridge.c`: 24 failures (re-received, re-confirmed, re-dispatched,
corrupt row evicted) — `evidence/linux-test_bridge-D01-mutant-prefix.log`; fixed `evidence/linux-test_bridge-fixed.log`.

## 5. INT01-D02 — Retry did not follow the new attempt (FOUND AND FIXED)

Connected C3 on the real backend: `POST /agent/runs/{id}/retry` answers 202 with a **Run** (contracts/v1 openapi
`retryRun` → `agent.v1.json#/$defs/Run`, member `id`). `on_send_accepted` read only SendAccepted's `run_id`, so the
model kept the failed run attached and showed its failure + Retry on the retry's new branch ("Version 2 / 2") while the
new attempt ran unseen (not truthful). Fix in `src/ui/agent/bb_agent.c`: for RQ_RETRY take the Run's `id`. The labelled
fixture hid it (it creates the output message synchronously). Regression in `test_agent_core` (state right after the 202):
201/0; mutation control 1 failure (`evidence/linux-test_agent_core-retry-mutant-prefix.log`). No contract change.

## 6. F09 — pre-dispatch expiration (PRESERVED; documentation discrepancy recorded)

Behaviour kept exactly as accepted by QA #72 §7: the desktop reports an action that expired before it was dispatched as
`timed_out` with error `expired` (only from RECEIVED/PENDING); `effect_unknown` stays distinct.
Discrepancy (recorded, not resolved here): EXECUTION_PROTOCOL §12.1 (normative) lists `terminal:expired_unexecuted` as a
reachable terminal from `delivery_uncertain`; §12.7 (informative) and the implementation use `timed_out` + `expired`, and
`expired_unexecuted` is not reportable by `LocalActionOutcome`. No wire status was invented. The §12.1 annotation
proposed by QA #72 ("M1: reported as `timed_out` with error `expired`; `expired_unexecuted` is reserved and not
reportable") needs owner approval (normative, docs-only) and remains an open gate.


## 7. Exact merged candidate and regression evidence

**Final executable candidate: `e28d3307f6b7a9254b90aaacabbc882fd0e08f4f`** (records commit on top is docs-only, `[skip ci]`).
Every run below checked out exactly this SHA (push / workflow_dispatch; the `phase04-win-agent-e2e`, `server-ci`,
`contracts-v1` pull_request runs are PR merge-tree runs and are supplementary).

| Run | Workflow | Result |
|---|---|---|
| 48586268189 | phase04-m1-r01 (push, commit-exact, 12 jobs) | **success 12/12** |
| 48586301407 | phase04-agent-ui (workflow_dispatch ref=e28d330) | **success** |
| 48586284162 / 48586283988 / 48586283704 / 48586268123 | phase04-win-agent-e2e (PR) / server-ci (PR) / contracts-v1 (PR, push) | success |

phase04-m1-r01 @ e28d330:
- Windows x64 **release**, **debug-asserts**, stubs (MinGW-w64 UCRT64, locked toolchain, warnings as errors): CTest 100% of
  148 (release, debug-asserts); `blueberry.exe --version` → `contract=1.5.0 ... source=e28d330...`.
- Lifetime: Linux ASan+UBSan / MALLOC_PERTURB_ suites (`test_bridge` 671/0, `test_bridge_ctl` 101/0,
  `test_bridge_lifetime` 20/0, `test_agent_core` 201/0) + QA #72 probes; Windows full page heap loops (`test_bridge_ctl`,
  `test_bridge_lifetime`, `qa_ctl_teardown` as-is/defer 20/20 each, `test_bridge` 10/10, nonzero 0).
- Server: R3/R5 cases, full suite, contract delta guard (no contracts/v1 change), golden, QA module, digest parity.
- **Linux real-backend** (PostgreSQL 17, Redis, SeaweedFS, API/worker/relay): `e2e_backend=checked steps=20 failures=0`
  (172/0) and `e2e_agent_ui=checked steps=11 failures=0` (110/0).
- **Windows TLS Agent E2E, five independently initialised windows-2025 runners** (throw-away CA + CRL, untrusted control):
  run 1..5 each `test_e2e_backend` 175/0 (`r6_failures=0`, no crash) **and** `test_e2e_agent_ui` 110/0, 24 captures.

phase04-agent-ui @ e28d330 (the three UI suites missing from the QA #70 trial merge are included and pass):
CTest 32/32 — `test_ui_agent` 70/0 (35 shots), `test_ui_agent_l02` 181/0 (38), `test_ui_local_action` 70/0 (17),
`test_agent_core` 201/0, `test_bridge` 670/0, `test_bridge_ctl` 101/0, `test_bridge_lifetime` 20/0; independent QA
probes (PR #70 `1aa4b1b`, byte-exact) pass=124 fail=0 finding=1 (U-05, the probe-definition artefact dispositioned by
QA #70 §5) info=32; product selftest real Win32 window captures 43/43 + UIA walks 15/15; Agent preview selftest 59/59 +
UIA 17/17.

### Connected Agent UI (real product shell + real composition + real backend over TLS, MockProvider)
`tests/e2e/test_e2e_agent_ui.c`, steps C1..C9 (see the file header), on Linux and on each of the five Windows TLS runs:
connected/signed-out, conversation state (C2 conversation restored from the server after restart in C9), streaming
(captured mid-stream with the run RUNNING: "mid-stream: 61..95 bytes of the reply shown"), retry (new linked attempt
followed, failed again truthfully), stop, version isolation (2/2 with "versions known on this device"; new conversation
without a selector), local action awaiting → Open → real router → server `succeeded`, Don't open → `cancelled`,
refusal PLAN-04 → `refused`/`route_not_available`, interruption mid-dispatch → restart → `effect_unknown`, attempt 1,
never re-run. Captures are PNG renders of the real shell (EN dark / FA light 1600x1000) produced on the Windows runner;
the separate real Win32-window captures are the product selftest (43/43). A selection from Windows run 1 with its log
and identity is in `evidence/windows-run1-e28d330/` (SHA256SUMS.txt); all 24 per run are in the run artifacts.

## 8. Artifacts (run 48586268189 / 48586301407; GitHub digests)

| Artifact | ID | Digest |
|---|---|---|
| **Runnable product ZIP** `blueberry-ph04-m1r01-win64-e28d3307f6b7` (separate from evidence) | 16424077926 | `sha256:55983cd42f60d92414f611190cc959996abe70e1b89cbf2a2959b9ff8a6bd74b` |
| Agent UI review build `blueberry-ph04-agent-ui-review-win64-e28d3307f6b7` (product + preview exes, screenshots, UIA) | 16426620660 | `sha256:7bdc0845538d486026d4bdcac3faf734a15efd4aeaba342d54c6d1218b7dd449` |
| m1r01-evidence-windows-e2e-run1 … run5 | 16424668846, 16426811237, 16424789018, 16424743490, 16426676200 | `sha256:c8db2550…`, `9c8d9853…`, `df298178…`, `d21207e2…`, `10a5002c…` |
| m1r01-evidence-linux-e2e | 16424996385 | `sha256:40a3263b67ab6a3316491411e3a5421bc3eb0111c557b2d35e7bbfb6869aed12` |
| m1r01-evidence-windows-build-release / debug-asserts / stubs | 16424586911 / 16426601194 / 16424966558 | `sha256:887f67a1…` / `54ee1998…` / `abcdd8c3…` |
| m1r01-evidence-linux-lifetime / windows-lifetime / server | 16425090483 / 16424207058 / 16424211782 | `sha256:f3cc298b…` / `79613334…` / `bca3cb17…` |

Engineering builds, unsigned, not a release.

## 9. Dispositions

| Item | Disposition |
|---|---|
| QA-M1-D01 (Low) | **CLOSED** — fixed + regression + mutation control (§4). |
| F09 | **PRESERVED** — `timed_out` + `expired`; §12.1 discrepancy recorded, owner annotation pending (§6). No new wire status. |
| QA-M1-D02 (Info, evidence cap 20) | unchanged (QA-owned). |
| QA #70 condition (integrate on M1 c1f6877 with combined exact-head regression green) | **MET** at e28d330 (§7). |
| QA-L2-P01 / U-05 | unchanged: probe-definition artefact (finding=1 as at d759143). |
| QA-L2-I01 (Regenerate under an effect-unknown card) | unchanged Info. |
| INT01-D02 Retry follow-up (new) | **FIXED** (§5). |
| INT01-O1 (Info, new, not fixed) | After a send refused with a definitive problem (seen: `not_found` when the brand was not yet synced), the user bubble keeps the label "Sending..." while the notice states the problem. Pre-existing UI behaviour, nothing is re-sent; owner of L-AGENT-UI to decide. |
| CI note | Run 48558528961 (8525e2e) windows-e2e run 1: tests passed, `actions/upload-artifact` step failed (infrastructure); superseded. Runs 48567631762, 48571827187, 48576242317 were cancelled as superseded by newer heads. |

## 10. Genuine blockers and remaining gates

Blockers for combined product acceptance review: **none known**.

Remaining gates (not part of this integration):
1. Independent combined product acceptance (E-QA) on `e28d330` — this handoff's target.
2. Owner approval of the F09 §12.1 annotation (normative docs).
3. Physical Windows checks: Narrator, IME, per-monitor DPI, manual pointer/keyboard (deferred by QA #70 §8).
4. Out of scope and untouched: PLAN-04, full Undo UI, M1b, engine adapters, live providers (MockProvider only),
   Content Domain implementation, new shared contract versions; no merge into a shared baseline or `main`.

HANDOFF: **READY-FOR-COMBINED-AGENT-PRODUCT-ACCEPTANCE** — candidate `e28d3307f6b7a9254b90aaacabbc882fd0e08f4f`.
