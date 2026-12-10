# PH04-AB-M1-QA02: final targeted delta acceptance of Agent Capability Bridge M1

| Field | Value |
|---|---|
| Implementation PR | #67 `phase04/agent-bridge-m1` (Draft); head = records `f63696fe84476e1b39d04e4fa46247e17e7325e6` |
| Final executable | `c1f68774803ba1fc7590a04b60dfe266bfde7ef4` |
| `c1f6877..f63696f` | docs only: 6 files under `docs/development/phase04/agent-bridge/` |
| Delta reviewed | `4c78929..c1f6877`: 65893fa (R1, F02), ef9c006 (R4+R2, F05 + R6-DIAG), 028ddf5 (R3+R5, F04/F06/F07), defc817 (witness), c1f6877 (ledger UAF fix + §12.7) |
| Contracts | no change to `contracts/`, `include/`, `contract/` in `4c78929..c1f6877` (verified with git diff) |
| Authoritative CI | 48529053815: `phase04-m1-r01`, **push** on c1f6877, attempt 1, 12/12 success; each job asserts `git rev-parse HEAD == github.sha` (CE) |
| Pre-fix witness | 48527938254 (defc817): both lifetime jobs FAIL, the rest skipped |
| Earlier remediation | 48523881301 (028ddf5): lifetime jobs FAIL (ASan / page heap find the ledger UAF), everything else success |
| Previous QA head | `53b6037` (QA01 verdict for 4c78929, REVIEW.md, still valid for that SHA) |
| QA02 QA run | see §8 |

## 1. Provenance: PASS
- PR head and branch both point to `f63696f`. `c1f6877` is its parent's code.
- Final run 48529053815: push event, `head_sha` c1f6877. Every job's identity line reads `source_sha=c1f68774803b…`. The QA reference is mounted read-only at `53b6037`.
- The five Windows TLS runs ran on five distinct runners (`GitHub Actions 1000006084/85/87/88/91`).
- All 13 artifacts are present, unexpired, and belong to c1f6877. Their GitHub digests equal the M1_EVIDENCE table.
- Product artifact 16399530734 was downloaded:

  | Item | SHA-256 |
  |---|---|
  | zip | `21815a63…ed29` |
  | inner zip | `0357f896…0837` |
  | `blueberry.exe` | `e8df1b02e6d1456503d110824fca10c51f46a7ec49b9df146c77f2c04a6dc083` |

  `blueberry.exe` embeds c1f6877, and its README-REVIEW now describes the R4 binding. **QA-M1-F07 closed.**

## 2. Controller teardown and ledger use-after-free (F02 + R01 ledger fix): PASS
Independent QA evidence, local Linux aarch64 build with real SQLite storage, `GLIBC_TUNABLES=glibc.malloc.tcache_count=0 MALLOC_PERTURB_=165`:

| Build | Result |
|---|---|
| **c1f6877** | `test_bridge_ctl` 10/10 rc 0 (101 checks); `test_bridge_lifetime` 10/10 (20 checks); `test_bridge` 3/3 (558 checks); QA `qa_ctl_teardown_asis` 10/10; `qa_ctl_teardown_defer` 10/10; `qa_m1_bridge` 10/10 (45 pass / 0 fail / 0 finding) |
| **defc817** (witness: teardown fix in, ledger fix not) | `qa_ctl_teardown_asis` 5/5 crash; `qa_m1_bridge` 5/5 crash; `test_bridge_ctl` 5/5 crash; `test_bridge` `ledger_numeric_fields=FAILED` (26 failed) |

So the QA probes detect the pre-fix defect and pass on the fix.

Author CI 48529053815:
- ASan+UBSan and perturb loops: 20/20 or 10/10, all rc 0.
- Windows full page heap: `test_bridge_ctl`, `test_bridge_lifetime` and both QA probes 20/20; `test_bridge` 10/10.
- Witness 48527938254: page heap gdb frames `bj_int ← bb_br_ledger_get:344 ← send_due ← bb_brc_tick`.

Code review:
- `bb_br_ledger_get` now frees the row text after the last numeric read.
- `bb_brc_free` releases its raw requests with `bb_agent_raw_release(…, 0)`, which never cancels a server effect.
- The model notifies owners when it is freed (`model_gone`).
- `bb_brc_attach` is used by the shell and the E2E restart path.

QA01 note: the `bb_br_ledger_get` use-after-free was a product-path defect (reached from `send_due` in every tick), present at 4c78929 and not identified by QA01. QA01 attributed all Windows access violations to teardown order. Both defects are now fixed.

## 3. Windows TLS E2E ×5 and R6-DIAG: PASS
- Runs 1–5 each finished `steps=21 failures=0`, 175 checks, rc 0, no crash. Controller line identical in all five: `recorded 1 duplicates 4 acks 0/0 outcomes 2/2 reads 0 recovered 1 navigations 0`.
- R6-DIAG: 9 of 10 explicit syncs returned OK from idle.
- Run 1, revert: `before: running=1 state=syncing` → `sync_now#1 BBF_E_BUSY` → `cause=stream_round_running waited_idle=1 after 0.03s` → `sync_now#2 BBF_OK` → `result ok=1`.
- **BUSY handling does not weaken the assertions** (code review of `r6_sync`):
  - BUSY is tolerated only on the first call, and only when the state is re-read as `syncing` afterwards. Otherwise it fails.
  - That round must reach idle within 60 s.
  - A second explicit `sync_now` must then return `BBF_OK` and reach idle.
  - The unchanged content assertions follow: `has(j,"r6 approved")`; after revert, `!has(… "r6 approved") && has(title0)`.
- The root cause of QA-M1-F01 is evidenced: the explicit sync collided with a stream-triggered round, which is documented `BUSY` behaviour. **QA-M1-F01 closed for M1.**
- The exact combined-head E2E remains a deferred gate.

## 4. Number domain, catalogue binding, transactional conflicts: PASS

**Number domain (QA-M1-F04, closed).**
- QA `qa_numdomain.py` checked 3 031 documents: 31 boundary values (±(2^53−1), ±2^53, ±(2^53+1), 10^16, 2^63, `-0`, `1e16`, `9007199254740993.0`, nested arrays, strings, booleans) plus 3 000 random.
- Results: 2 296 admitted, 734 refused, 1 invalid JSON refused by both.
- Server `agent.numbers.unsafe_number` and desktop `bb_ag_jcs_sha256_agent` agree on every admit/refuse decision.
- Every admitted document's desktop digest equals sha256 of QA's independent RFC 8785.
- The refusal is applied before any digest on every path: local-action args/inputs, `tools.py`, and proposal op data on server (`proposals.py`) and desktop (strict proposal digest).
- The general canonicalisers still differ beyond ±2^53 outside Agent paths (sync domain). This is by design and documented, not an M1 issue.

**Catalogue binding (QA-M1-F05, closed).**
- QA CR-05b now passes: no request with an unknown digest is offered after a rebind.
- `bb_br_gate` refuses `catalogue_unverified` when the advertised digest is unknown, and never skips the comparison.
- The advertised digest is durable per account and device. Restart, same-identity rebind and account switch are covered by the author's `test_catalogue_binding`, which QA reviewed but did not re-implement.

**Conflicting outcomes (QA-M1-F06, closed).**
- QA's own race test QS-06 XPASSed(strict) in the author's server job: one terminal state is kept, the loser gets 409, and its report is kept as evidence.
- Code review: the decision, the evidence write and the 409 answer are stored under the row lock, in the same transaction as the Idempotency-Key record.

## 5. Historical provenance and evidence accounting: PASS (QA-M1-F03 closed)
M1_EVIDENCE now marks the three `pull_request` runs for 4c78929 as **MT** (`1904c59`). It records QA's commit-exact Windows outcome (1 pass, 2 R6 failures, 1 crash) and treats them as superseded by the R01 section. The PR-event runs on c1f6877 (48529065576, 48529065586, 48529065582) are listed as MT. Final evidence is CE only.

## 6. Uncertain effects (duplicates, eviction): PASS, with one Low residual
- `TIMED_OUT` is reachable only from `RECEIVED`/`PENDING`, before dispatch.
- `DISPATCHING` without evidence reconciles to `EFFECT_UNKNOWN`, which never returns to `PENDING`/`DISPATCHING` (QA LG-03/04, BX-01..03).
- Re-delivery renders the existing row and never re-gates or re-dispatches.
- Release on controller free never cancels the remote effect.
- Ledger index eviction removes only terminal **and** reported rows. A full ledger refuses with `ledger_full` (QA LG-05).
- Residual **QA-M1-D01 (Low, pre-existing, storage-corruption only)**: `index_add` treats an unreadable row as evictable, and `bb_br_ledger_receive` treats an unreadable row as absent and writes a fresh `RECEIVED` row. A corrupt `DISPATCHING` row could therefore be confirmed again. This needs on-disk corruption of an app-written row; it is not reachable through any API. Recommendation: fail closed, so any `get` result other than `BBF_E_NOT_FOUND` refuses. Not an M1 blocker.
- **QA-M1-D02 (Info):** server evidence keeps the last 20 contradicting reports (`ev[-20:]`). The 409 answers remain stored per key.

## 7. F09 assessment: retain `timed_out` + error `expired` (no schema change)
- Desktop: `expire()` sets `TIMED_OUT "expired"` only for `RECEIVED` rows. The ledger transition table admits `TIMED_OUT` only from `RECEIVED`/`PENDING` (confirmed but not dispatched).
- An action that may have started is always `DISPATCHING` → `EFFECT_UNKNOWN`, reported as `effect_unknown`.
- Server: `delivery_uncertain` → late `timed_out` (error `expired`) is accepted and attributed (author E2E, QA QS-03/04). `effect_unknown` is a distinct state.
- Expiry before execution therefore remains distinguishable from uncertain execution on both sides. A new wire state adds nothing.
- **Minimum documentation alignment:** in EXECUTION_PROTOCOL §12.1 (normative), annotate the `delivery_uncertain → expired_unexecuted` row: "M1: reported as `timed_out` with error `expired`; `expired_unexecuted` is reserved and not reportable." Optionally state that `timed_out` is only reported for actions that never reached `dispatching`. §12.7 already says this informatively. Moving it into §12.1 needs owner approval and is docs-only.

## 8. QA02 run
Run **48534881844** on QA commit `c24cc7c` was a push run: Linux job success, the other jobs skipped by design. It identified itself as `source_sha=c1f68774803b…` on ubuntu-24.04 x64:
- Server QA module on real PostgreSQL/RLS: QS-01/02/03/05/**06**/07/08/09/10 PASS; QS-04 XFAIL(strict) under the accepted F09 resolution; 28 passed, 1 xfailed.
- Number domain: ND-02/ND-03 PASS (3 031 documents).
- Parity: DP-01 20 013 of 20 015; DP-02/04/05/06 PASS; DP-03 FINDING (documented general-canonicaliser class).
- `qa_m1_bridge` 45/0/0. `test_bridge` 558/0. `test_bridge_ctl` 101/0.
- `qa_ctl_teardown_asis` and `qa_ctl_teardown_defer` exit 0 under `MALLOC_PERTURB_` 0 and 165.

The poisoned loop step covered only the two teardown probes, because the loop-list edit did not apply. The bounded loops for the other binaries rely on the local QA run in §2 and on author CE run 48529053815. QA01 jobs not re-run for the delta: provenance (verified by hand above) and Windows (author CE run 48529053815, 5/5 + page heap).

## FINAL-M1-DELTA-VERDICT

Scope: executable `c1f6877`, records `f63696f`; evidence class E1 (engineering).

| Area | QA01 (4c78929) | **QA02 (c1f6877)** |
|---|---|---|
| Protocol and identity | Accepted, Low F04/F05 | **ACCEPTED**: F04, F05 closed |
| Ledger and recovery | Accepted with condition F02 | **ACCEPTED**: F02 and ledger UAF closed; Low residual D01 |
| Operational bridge | Accepted with condition | **ACCEPTED**: F06 closed |
| Real Windows/backend transport (M1 scope) | Not accepted (F01) | **ACCEPTED (E1, CE)**: 5/5 Windows TLS E2E, TLS controls unchanged (WinHTTP revocation hard-fail; QA01 negative controls) |
| Proposal/revision (supported backend/model portion) | Linux only | **ACCEPTED** on Linux and Windows CE; content screen / Undo UI deferred (not passed) |
| Provenance / evidence accounting | F03 open | **CLOSED** |
| UI and accessibility | Not accepted | **Deferred** to PR #76 (not an M1 delta item) |
| Combined product readiness / E2 | Not ready / not run | **Deferred gates** (unchanged) |

**Independent M1 engineering acceptance: ACCEPTED for executable c1f6877.**

**Genuine blockers for M1: none.**

Non-blocking follow-ups:
1. QA-M1-D01: fail closed on an unreadable ledger row (Low).
2. F09 §12.1 annotation (docs, owner approval).
3. QA-M1-D02: evidence cap 20 (Info).

Deferred gates, not M1 defects:
- Combined Foundation integration and exact-head E2E.
- Foundation online-link lifetime report.
- Agent UI acceptance (#76).
- PLAN-04 / Undo UI.
- Release TLS presentation (F-M1-06 `offline` wording).
- E2.
- M1b and engine adapters.
