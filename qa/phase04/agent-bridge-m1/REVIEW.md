# PH04-AB-M1-QA01 — Independent engineering acceptance of Agent Capability Bridge M1

| Field | Value |
|---|---|
| Reviewed PR | #67 `phase04/agent-bridge-m1` → `phase03/integration-candidate` (Draft) |
| Final documentation head | `1affa09466d23af56c16e9f78b85c805f3c37fe0` (docs-only over the executable; verified PV-02) |
| Exact executable source | `4c78929fd10433dd25cfae8f3fc672ef6302a4bb` |
| Reviewed artifact | 16349618110 (run 48435698262) zip `c812e3a5…4b33`; inner `ff9c371e…32c9`; `blueberry.exe` `aee58beb759c62f0e4435d902abf8f6c2a178dffe121f2d2219527d2603cc6d3`; `blueberry-agent-preview.exe` `b7d49f7b494deaba13d39cbf016ba49424500822c07e80dcee4e1a51e5fd4050` (both embed 4c78929) |
| QA branch / PR | `phase04/qa-agent-bridge-m1` (from `1affa09`), Draft PR #72 → `phase04/agent-bridge-m1` |
| QA workflow | `.github/workflows/qa-phase04-agent-bridge-m1.yml` — every job checks out and verifies the exact source; QA code is mounted (CMAKE_PROJECT_INCLUDE) or copied into the runner checkout only |
| Scope rules kept | no reviewed implementation edit, no contract change, no provider call (MockProvider only), no activation, no merge, no force-push; PR #70 and its evidence untouched |
| Date | 2026-12-10 |

## 1. Provenance (commit-exact vs PR merge tree kept separate)

All seven author runs are `completed/success`, attempt 1, `head_sha` 4c78929. What each job **actually checked out**
(read from its own log, `verify_provenance.py`):

| Run | Workflow | Event | Checked out | Class |
|---|---|---|---|---|
| 48433863373 | phase04-win-agent-e2e (Windows TLS E2E) | pull_request | `1904c59` = merge of 4c78929 into `ae1ebf1` | **merge tree** |
| 48433854870 | phase03-e2e (Linux E2E, 20/0, 172 checks) | workflow_dispatch | 4c78929 | commit-exact |
| 48435698262 | phase04-agent-ui (test_bridge 484/0, test_bridge_ctl 78/0, idle PASS) | workflow_dispatch | 4c78929 | commit-exact |
| 48435703839 | phase03-build (release, debug-asserts, stubs) | workflow_dispatch | 4c78929 | commit-exact |
| 48433863537 | server-ci (289 passed, 2 skipped) | pull_request | `1904c59` | **merge tree** |
| 48433863396 | contracts-v1 | pull_request | `1904c59` | **merge tree** |
| 48433855401 | contracts-v1 | push | 4c78929 | commit-exact |

`1904c59` adds 70 files / 2 775 lines of INT02 (storage sync, m0007, `bbf_app_online.c`, `bbf_ui.h`, E2E UI test) to
4c78929; the Windows run's own `identity.txt` records `source_sha=1904c59`. M1_EVIDENCE's "every run below: 4c78929"
is therefore inaccurate for three runs (QA-M1-F03). All six artifact digests match M1_EVIDENCE; artifact 16349618110
was downloaded and its inner zip and both executables hash to the author's SHA256SUMS. Its README-REVIEW text is stale
(QA-M1-F07). Contracts: `contracts/v1` carries the approved Agent 1.1.0 candidate (ba8aab3/d76b485/1f0d5e9); no
contract change after `0954cfe`; contracts-v1 passes both commit-exact (push) and merge-tree.

## 2. Independent operational acceptance (bounded cases; full component QA not repeated)

QA cases run at 4c78929 on Linux and Windows (`qa_m1_bridge`: **44 PASS / 0 FAIL / 1 FINDING** on both), real
workspace store, real controller and model raw-request path, scripted server answers:

- **Binding** (account, workspace, brand, device, revision): receipt refusals for another device (`device_mismatch`),
  another brand (`scope_changed`), another account, catalogue mismatch (`catalogue_changed`), injected/malformed routes
  (`invalid_args`), engine op (`op_not_ready`), unknown op (`op_unknown`); id reuse with another valid digest never
  replaces the record. **Binding is re-checked at confirmation**: another signed-in account, sign-out, workspace
  switch, route no longer available and expiry all refuse Confirm and navigate nothing (CB-01..05). Gap: after a rebind
  the advertised catalogue digest is forgotten until the next send (QA-M1-F05, Low).
- **Digest parity (F-M1-02)**: an independent RFC 8785 implementation written by QA agrees byte-for-byte with the server
  canonicaliser and the desktop `bb_ag_jcs` on 20 013 of 20 015 documents (Persian, ZWNJ, astral keys sorted by UTF-16
  units, escapes, controls, number forms, random doubles); the only divergence class is integers beyond ±2^53, where
  the server is not RFC 8785 (QA-M1-F04, Low, fail-safe). Golden vectors 8/8 and both catalogues recomputed
  independently; the desktop request path accepts as-sent / ASCII-escaped / reordered forms and refuses every tampered
  member (95 variants). F-M1-02 closed.
- **Explicit confirmation**: 50 ticks after an acknowledged request nothing navigates; Confirm navigates exactly once;
  cancel and a second Confirm afterwards are refused.
- **Durable acknowledgement and outcome accounting**: a 2xx naming another state is not "reported" (conflict shown);
  an outcome without HTTP answer is read back (GET) before any resend and resent with the same Idempotency-Key; ack
  404 stops all further sends; outcome 409 keeps the local record and stops reporting. Server (real PostgreSQL/RLS,
  commit-exact, QA QS-01..10 + author suites 15/15): non-terminal states refused, other-device reports 409,
  late ack after `delivery_uncertain` accepted, same key with another body refused, other action's digest refused,
  summary types enforced, other accounts get 404 and change nothing. Racing contradicting reports: one terminal state
  is kept, but the loser gets 200 and no evidence (QA-M1-F06, Low). `expired_unexecuted` is unreachable (QA-M1-F09).
- **Expiry, cancellation, restart reconciliation, unknown effects**: covered by the author (Linux E2E, test_bridge child
  exits at B0..B5) and QA: a store crash **inside** the atomic revision+ledger commit leaves neither half; reconciliation
  without evidence yields `effect_unknown` and never re-executes; `EFFECT_UNKNOWN` can only go to a terminal state by
  evidence (LG-03/04). Ledger capacity 64 rows with unresolved rows never evicted (QA-M1-F08, Info).
- **Isolation across account/workspace switches**: CB-01/05, CR-03, QS-09.
- **Job Center fixture recovery B0–B5**: author `test_bridge` (child process exits, 484/0 CE on Windows and Linux) +
  QA BX-01..03.
- **Navigation away from AGENT-01 / lifetime**: the controller ticks from `frame()` on every route (code + Linux E2E
  step 15 CE). Shutdown: the shell unregisters the wake, frees the model, then the controller — correct order. But the
  controller API is not teardown-safe: **freeing the controller while the model holds its raw requests is a
  use-after-free** (QA-M1-F02, Medium), reproduced deterministically with freed-memory poisoning on Linux and as
  intermittent access violations on Windows in the author's own `test_bridge_ctl` (6/10, 1/10, 1/10 in three loops) and E2E (1 crash); the deferred-free variant never crashed (0/30).
- **Capability catalogue**: with every capability reporting READY, every engine op stays
  `blocked engine_activation_gate` and only `ui.navigate` is ready; the context carries the originating device, not
  the account; nothing is advertised signed out.

## 3. Real backend and UI evidence

- **Deterministic-provider path, request → authorised local execution → server receipt**: PASS commit-exact on Linux
  (author 48433854870 step 15). On Windows the author's PASS is merge-tree only.
- **Windows at the exact source: not reliable.** The author's E2E at 4c78929 on windows-2025: 1 PASS (21/0, 175 checks,
  clean verbatim arrangement, run 48514024409), 2 FAIL in the R6 step (`test_e2e_backend.c:846/848`, first sync after
  approval; one of them in the clean arrangement), 1 access-violation crash (QA-M1-F02), plus one contaminated run after
  that crash. The merge commit 1904c59 passed 3/3. The local-action step (16) passed in every non-crashed Windows run;
  the failures are in the proposal round trip's sync and in the teardown crash (QA-M1-F01, High).
- **TLS arrangement**: throw-away CA in the runner's LocalMachine Root only, CA key destroyed, CRL served on loopback,
  WinHTTP revocation HARD-FAIL unchanged (`WINHTTP_ENABLE_SSL_REVOCATION`, no security-flag relaxation). QA controls
  through the product composition at 4c78929: trusted server reached (server answers `credentials_invalid`);
  untrusted, **revoked (CRL, keyCompromise)** and **wrong-host** certificates refused before any request (0 requests
  served; curl/schannel confirms CRYPT_E_REVOKED and SEC_E_WRONG_PRINCIPAL). All refusals surface as `offline`
  (F-M1-06 confirmed).
- **Controller/card state mapping** (code review of `local_action_card`): RECEIVED+gate→awaiting (Open / Don't open,
  named for UIA), REFUSED→refused, refused by availability→unavailable, TIMED_OUT→expired, PENDING/DISPATCHING→
  executing (spinner), SUCCEEDED/FAILED/CANCELLED, EFFECT_UNKNOWN→"may have run, not repeated", not recordable→waiting;
  server side shown as reporting / recorded / not yet recorded / conflict. Consistent with the controller. Observations:
  the card names the route id (e.g. "Open screen HOME-01") rather than a screen title; the waiting text appears twice
  (badge + note).
- **F-M1-07 (separate)**: no rendering, screenshot, contrast, keyboard or UIA evidence exists for any local-action card
  state (none in `test_ui_agent`, preview or the reviewed artifact). NOT RUN.
- PR #70 findings (QA-L-01/03 conditions, QA-L-02/04/06, L-O7, L-O8, QA-L-05) remain open; not re-tested.
- The #48 "not connected" finding is not used as evidence: at 4c78929 the product binds the composition's transport
  while signed in (R4; Linux E2E step 6 and Windows E2E step 7 exercise it).

## 4. Proposal workflow

Linux commit-exact (author step 16) and server suite (commit-exact): proposal → local digest equals server digest →
wrong digest 409 → exact-digest approval → server revision → sync → item updated → PLAN-04 navigation truthfully
refused (`route_not_available`, reported) → CP-K6 revert proposal approved with its own digest → sync → content
restored. **PASS (Linux CE, E1).** Windows: PASS merge-tree 3/3; commit-exact 1 PASS / 2 FAIL at the sync after
approval (QA-M1-F01). Product screen to open the changed item: NOT IMPLEMENTED (PLAN-04), not passed. Product Undo control: NOT
IMPLEMENTED (OV-04 `p.no_undo`); revert is supported only through the model + backend route.

## FINAL-INDEPENDENT-M1-VERDICT

Restricted to the frozen candidate (docs `1affa09`, executable `4c78929`). Evidence class E1 at most.

| Area | Verdict |
|---|---|
| Protocol and identity | **ACCEPTED (E1) with Low findings** QA-M1-F04, QA-M1-F05. F-M1-02 closed. |
| Ledger and recovery | **ACCEPTED WITH CONDITION** — durable ledger, B0–B5 and reconciliation verified; condition: fix QA-M1-F02 (controller/model teardown use-after-free) and re-run the controller suites on Windows. |
| Operational bridge | **ACCEPTED WITH CONDITION (E1, Linux commit-exact)** — confirmation, binding at confirm, ack/outcome accounting, isolation, catalogue verified; same condition QA-M1-F02; Low QA-M1-F06. |
| Real Windows/backend transport | **NOT ACCEPTED for the frozen candidate** — TLS arrangement and negative controls (untrusted, revoked, wrong host) PASS at 4c78929; the Windows real-backend E2E passed only 1 of 4 valid commit-exact runs (2 R6 sync failures, 1 crash) while the merge tree passed 3/3 (QA-M1-F01, QA-M1-F02); acceptance must be taken on the INT02 combined head with repeated runs. |
| Proposal/revision behaviour | **ACCEPTED for the supported backend/model portion on Linux (E1)**; Windows commit-exact unstable (1 PASS / 2 FAIL, QA-M1-F01); product content screen and Undo control NOT IMPLEMENTED (not passed). |
| UI and accessibility | **NOT ACCEPTED** — F-M1-07 card visuals/UIA NOT RUN; PR #70 conditions QA-L-01/QA-L-03 and tracked findings still open. |
| Combined product readiness | **NOT READY** — blocked by INT02 combined-head alignment (incl. QA-M1-F01), targeted UI remediation acceptance, QA-M1-F02. |
| E2 release acceptance | **NOT RUN / not eligible** (no release candidate, admitted provider, physical Windows or owner profile). |

Separate mandatory gates (unchanged): INT02 combined-head alignment (re-run phase03-e2e, phase03-win-e2e,
phase04-win-agent-e2e, phase04-agent-ui, phase03-build on the combined SHA; this review shows the Windows E2E depends
on it); targeted UI remediation acceptance (#70 findings + F-M1-07). Not reviewed: M1b orchestration, engine adapters,
engine activation.

NOT RUN: Narrator, physical IME, DPI/multi-monitor, manual pointer, live/paid providers, physical (non-runner) Windows,
E2. QA runs: 48504891209, 48507044041, 48511707711, **48514024409 (final, QA head c7bda4e, all five jobs success)** — see HANDOFF.md.
