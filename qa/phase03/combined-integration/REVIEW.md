# PH03-E-QA-INT01 — Independent combined acceptance of the Phase 03 integration candidate

| Field | Value |
|---|---|
| Reviewer | E-QA (independent; did not author any reviewed change) |
| Candidate | PR #55 `phase03/integration-candidate` @ `d9d12f0e58016af39d41163994aaa6e20c5571d1` |
| Tested executable | `7ab4fbf50d3330ecbf3b73c0e64e23a33882d4a9` (`7ab4fbf..d9d12f0` = docs only, verified) |
| QA branch / PR | `phase03/qa-combined-integration` → Draft PR #61 (target `phase03/integration-candidate`) |
| QA paths | `qa/phase03/combined-integration/**`, `.github/workflows/qa-phase03-combined-integration.yml` |
| Not done (by rule) | no implementation edit, no owner-profile access, no contract change, no provider call, no signing, no deployment, no force-push, no merge |
| Terminal state | **FINAL-INDEPENDENT-COMBINED-VERDICT** (§10) |

Companion files: `PROVENANCE.md` (sources, merges, runs), `MATRIX_R1_R11.md`, `MATRIX_OWNER_DECISIONS.md`,
`FINDINGS.md`, `HANDOFF.md`, `tests/` (E-QA boundary checks), `evidence/` (raw logs).

## 1. Method
1. Fresh clone; every SHA, branch tip, PR head and ancestry re-derived (`git cat-file`, `merge-base --is-ancestor`,
   `refs/pull/*/head`). Every INT1 merge re-computed with `git merge-tree --write-tree` and compared with the committed
   tree (detects manual edits inside merges).
2. Line-by-line review of the integration-specific diff `b617f09..7ab4fbf` (46 files, +4400/−24) — only the parts that
   are new at the composition boundary: `bbf_storage_sync.{h,c}` + stub, OD-4 storage code in `bb_stg_content.c`,
   `bbf_ui.h` 1.4.0 members, `bbf_app.c install_ops`/`rc_*`, `bbf_app_online.c` (sign-out, grants, sync engine entry
   points), `bb_workspace.c` / `bb_shell_workspace.c` / `bb_shell_packages.c` UI bindings, OD-3 contract delta.
   Previously accepted standalone component audits (#37, #43, #47, #41, #40) were **not** repeated.
3. Independent re-execution on the exact tree (Linux aarch64, Debian 13, GCC 14.2, CMake 3.31, Debug + BB_ASSERTS +
   BB_FAULT_INJECTION): full CTest (−heavy), the real-backend E2E against a backend stack E-QA started itself
   (PostgreSQL 17, Redis, SeaweedFS 4.57, FastAPI/Celery/relay from the hash-locked `server/requirements.lock`).
4. Focused independent additions: `tests/qa_int_storage_boundary.c` (20 checks: OD-4 identity negatives, size gates,
   OD-1 out-clearing under an injected mid-transaction fault, with a control) and two **mutation controls** on the E2E.
5. Windows: dedicated QA workflow re-executing the 1.4.0 suites and the E-QA checks on windows-2025 with the locked
   toolchain (§6). CI conclusions of the author's runs read from their public run pages (logs require auth).

## 2. Scope 1 — integration integrity: **PASS**
- All six inputs present at their exact accepted SHAs; branch tips = PR heads = recorded SHAs; all ancestors of the
  candidate; QA PR heads #37/#43/#47/#41/#40 match COMPONENT_BASELINES.md (PROVENANCE.md).
- Six `--no-ff` merges in plan order; **recomputed tree == committed tree for all six** (no evil merges).
- Reference tree `869f848` reproduced; storage/packages subtrees identical at `b617f09`; `bb_stg_pkgreg.c` byte-identical
  to #38. After INT2–INT6 only `src/storage` (+5 files, OD-1/OD-4) and `tests/storage` (+2) diverge — see F-INT-03.
- Contract delta boundary: `contracts/` vs accepted Backend #32 differs by exactly one line (`SPEC.md` §4.3 OD-3 text);
  `CONTRACT_DELTA_P1_P2.sha256` changes only the SPEC.md pin; `contract_delta.py` (venv) prints
  `contracts/v1 = baseline 001b5419ecad + approved P-1/P-2 delta (10 files)`. Native wire header `bbf_api_client_v1.h` unchanged.

### 1.4.0 native interfaces
| Check | Result | Evidence |
|---|---|---|
| Additive only; no existing layout/prototype/status/ABI number changed | PASS | diff review of `include/bbf/*`; `native_abi_test` CT_ASSERTs (module 1, core 1, contract 1.4); `test_abi_layout` PASS (Linux; Windows in 48387759356) |
| `bbf_ui_context` members appended, `BBF_UI_CONTEXT_V1_SIZE` = old prefix | PASS | CT_ASSERT `ui_ctx_v1_prefix`/`ui_ctx_appended`; UI reads them only via `BBF_STRUCT_HAS(ctx, …)` **and** `ops->abi == 1` **and** `BBF_STRUCT_HAS(ops, …, last member)` (bb_workspace.c:41/62, bb_shell_packages.c:364) |
| Size negotiation `bbf_rev_ref`/`bbf_pull_stats` | PASS | abi≠1 / size<v1 → `BBF_E_ARG`, nothing written (m0006 + QA OD4-03/04/06) |
| Exported symbols | PASS | 40 `BBF_API` declarations in `bbf_storage_sync.h` == 40 global symbols of the real object == 40 of the stub object (nm, exact set equality); `bbf_app_packages_resume` exported from `libbbf_app.a` |
| Stub behaviour | PASS | every stub returns `BBF_E_NOT_IMPLEMENTED`, NULL + err for owned results, outs cleared (code review; `test_storage_seed` seed asserts; stubs config 61/61 in 48387759356) |
| Output clearing "on EVERY path, failure included" | **FAIL (Low)** | `bbf_sync_quarantine_retry` returns failure with `*applied = 1` after its transaction rolled back (QA OD1-05, reproducible; control OD1-06 PASS). Same pattern by code reading for `bbf_purge_tombstoned_payloads` and `out_state` of `push_result`/`reconcile_result` on a failed COMMIT → **F-INT-01** |

## 3. Scope 2 — combined behaviour (R1–R11): **PASS at the composition boundary**
Full matrix: `MATRIX_R1_R11.md`. Summary:
- **Independent reproduction**: `test_e2e_backend` against E-QA's own backend stack → `e2e_backend=checked steps=17
  failures=0`, `PASS test_e2e_backend: 112 passed, 0 failed` (`evidence/e2e_local.log`). This is a second platform
  (aarch64) and a second backend instance; it does **not** add Windows evidence.
- **The E2E has teeth (mutation controls, reverted after the run, never committed)**:
  M1 — sign-out keeps the online workspace open/linked → step 16 FAILS (`g_ctx->workspace == NULL`);
  M2 — `bbf_approval_check_ref` accepts a stale ref → step 9 FAILS. Both mutants killed
  (`evidence/e2e_mutation_M1_M2.log`, 110/112).
- Harness/environment failure preserved, not a product defect: the first local run failed at step 3 because the
  harness' `httpx` honoured the sandbox HTTP proxy (`Forbidden` from the proxy, not the server); with
  `NO_PROXY=127.0.0.1` (as the workflow sets) 17/17 (`evidence/e2e_local_run1_proxy_env_failure.log`).
- Local CTest: 121/122 PASS; `test_file` F-26 hard-link check fails **only** because the build tree sits on a JuiceFS FUSE
  mount whose `fstat` reports a stale `st_nlink` (shown directly: `ln`+`rm`, then `os.fstat` → 2). Environment; the
  same suite is PASS on Windows (48387759356). `test_app_recovery` 62/0 (`app_recovery=checked`),
  `test_ui_live_services` 73/0, `test_storage_m0006` 203/0, `test_storage_sync` PASS.
- O-OD2 interim preserved: E2E step 11 (cancelled in flight → `unknown` → `/sync/reconcile` → exact head; failed/blocked
  unchanged); storage obsolete still requires proof (`effect IN ('unsent','no_effect')`, m0006 triggers). E-QA found no
  path that classifies an uncertain effect as unsent or obsolete.

## 4. Integration-specific code review notes
- `bb_approval_grant_ref` (new storage code by the integrator, F-INT-03): head read inside `BEGIN IMMEDIATE`;
  byte-exact rev+sha256 comparison; tombstone → STATE; purged revision → STATE; the frozen binding is re-read and must
  equal the request, else INTERNAL + rollback. `bb_approval_check_ref`: revoked/unbound/purged → STATE, moved head →
  CONFLICT, cross-brand → refused. Verified by QA OD4-01..14 (incl. upper-case digest, unterminated buffer, short
  out-gate, tombstone).
- Header text vs behaviour (F-INT-05): "a legacy counter-only approval never passes this check" — a counter approval
  made through the still-public `bbf_approval_grant` on schema 6 is trigger-bound to that content revision's entity ref
  and passes `check_ref` while that ref is the head (QA OD4-08), and goes stale exactly like a ref approval (OD4-09).
  Identity remains exact, so this is a documentation defect, not a bypass.
- `rc_exec`: `BB_REC_ACT_SET_ASIDE` (0) is disjoint from `BBF_PKG_RESUME_COMPLETE/ROLLBACK` (1/2); `rc_resume` refuses
  any other action; confirmation required; execution re-diagnoses and maps a token mismatch to CONFLICT.
- UI recovery panel: diagnosis only on the user's request; actions disabled until the confirm switch; CONFLICT shows
  the new diagnosis; every other outcome clears the diagnosis (fresh diagnosis required); nothing automatic.
- `bb_online_sign_out`: `keep_local_data` is ignored by design (local data always kept); documented in code.
- DECISION_LOG has **duplicate IDs** P03-D-05…P03-D-10 with different meanings (F-INT-04). The owner decisions under
  review are the second-block entries P03-D-09…P03-D-17 (OD-1…OD-9); the first-block P03-D-09/P03-D-10 (CI trigger,
  refresh replay) are different decisions with the same IDs.

## 5. Scope 5 — regression and negative evidence (summary)
| Item | Result |
|---|---|
| Full CTest −heavy, Linux, Debug+asserts+fault injection | 121/122; 1 environment failure (JuiceFS nlink), explained |
| E2E real backend, E-QA stack | 17/17, 112/0 |
| Mutation controls M1, M2 | both killed |
| E-QA boundary checks | 19 PASS / 1 FAIL (OD1-05 = F-INT-01, preserved) |
| Windows re-execution (QA workflow) | see §6 |

## 6. Scope 3 — Windows product acceptance
**What exists on Windows (author runs on `7ab4fbf`, conclusions verified):** phase03-build 48387759356 — release,
debug-asserts, stubs on windows-2025 (WinHTTP backend, `test_api_transport` against loopback fixtures, TLS fail-closed
`tls_plain_port=BBF_E_NETWORK`, `test_app_recovery` with a real child, `test_ui_live_services` with **ops doubles**
for OD-6/OD-8 binding and scripted OD-9 outcomes), A04 48383692134, A03 48383699844, n13 48383707256.

**E-QA Windows re-execution:** workflow `qa-phase03-combined-integration.yml`, final run **48399946718** on QA head `619b113`
(tree outside qa/** identical to `d9d12f0`, asserted in-job), windows-2025, locked MinGW-UCRT toolchain: build 584/584;
**1.4.0 suites 8/8 PASS** (test_status, test_abi_layout, test_app_recovery, test_api_transport, test_ui_live_services,
test_storage_sync, test_storage_m0006, qa_cr003); **E-QA boundary 19 PASS / 1 FAIL** — OD1-05 (`quarantine_retry`
rc=-14 with `applied=1`), identical to Linux, so F-INT-01 is platform-independent. The job is red by design (preserved
defect). Earlier runs 48396622974 / 48397622997 / 48399172584 failed only in the QA harness (exit 127 / link rc=2
from command-wrapper handling), fixed without touching product code. Artifact sha256:eca63b06…a8801.

**Not available — Windows desktop ↔ real backend E2E: NOT RUN.** Precise limitation:
1. The backend stack is Linux-only as shipped: `server/requirements.lock` is hash-pinned (`--require-hashes
   --only-binary`) and the E2E relies on Linux service containers (PostgreSQL 17 + Redis); Windows runners have no
   service containers, and Celery/SeaweedFS on Windows would be an unreviewed new deployment shape.
2. A Windows client against a backend on another host needs an **https** origin (`origin_ok`/net policy allow plain
   http only to loopback) with a certificate Windows trusts → a staging TLS origin or a test-only trust anchor; both
   were excluded by decision (no deployment) and are outside a QA task.
3. Therefore: the real `bbf_app` root's context ops (`install_ops`) driven end-to-end are exercised **only on Linux**
   (`bbf_net_posix`, plain HTTP loopback); on Windows the UI binding is proven with doubles and the transport with
   fixtures. Linux loopback evidence is **not** represented here as Windows product E2E.
**Remaining gate (G-WIN-E2E):** one Windows-hosted run of `test_e2e_backend` (all 17 steps) against a controlled
backend reachable over TLS with a test-only trust anchor (or a staging origin), plus a manual UI smoke of the
reachable functions below on the Windows ZIP. Blocks Phase 03 product completeness and production activation; does
not block the combined foundation or Phase 04 development.

### Reachable product functions vs composition-only (actual UI bindings, `7ab4fbf`)
| Function | Composition op | UI binding | User-reachable in the Windows product? |
|---|---|---|---|
| List / create / open workspace; list / create brand; switch brand | `workspace_ops.list_json/create/open/brands_json/brand_create` | bound (`bb_workspace.c`) | **Yes** (when storage is available) |
| Close workspace; last selection | `workspace_ops.close/last_selection` | **not bound** in `bb_ws_service` | No (composition only) |
| Sign in, sign out, recover, account card, sync status | `account_ops.*` | bound (`bb_shell_workspace.c`) | **Only if `api.origin` is set**; no UI or default sets it → in a stock build sign-in returns "no Blueberry server is configured" (F-INT-02) |
| Register account (+ verification) | `account_ops.register_account` | **not bound** (`bb_account_service` has no register member) | No (composition/E2E only) |
| Link workspace, sync now, live updates, account export | `bb_online_link/sync_now/stream_start/export_*` (internal) | none — **OD-10** | No |
| Conflict list / resolve | `bbf_conflict_*` (storage API) | no UI route | No |
| RevisionRef approvals | `bbf_approval_grant_ref/check_ref` | no approval UI route (R-10) | No |
| Registry recovery diagnose / set aside / complete / roll back | `recovery_ops.*` | bound (packages page recovery panel) | **Yes** |
| Job Center outcome / cancel for sync & export | trackers in `bbf_app_online.c` | Job Center shows them | Only once sync/export can be started (OD-10) |
Also: the UI text `acct.no_auto_upload` / `acct.local_body` tells the user "Sync starts only when you turn it on for a
workspace", but no control to turn it on exists (F-INT-02).

## 7. Scope 4 — outstanding obligations (classification)
| Obligation | Status at `7ab4fbf` | Combined foundation | Feature activation | Phase 03 completion | Production release |
|---|---|---|---|---|---|
| **OD-10** UI entry points (link, sync now, live, export) | open; composition ops pass E2E; no UI | not blocking | **BLOCKS** online sync/export activation | **BLOCKS** (legitimate product requirement; not waived) | **BLOCKS** |
| **O-OD2** coordinated F-1 amendment (F policy → C m0007 → QA) | open; interim safe and preserved (§3) | not blocking | not blocking (interim never obsoletes without proof) | **BLOCKS** (approved P03-D-15, unimplemented) | **BLOCKS** |
| **R-10** approval UI route | API + storage + E2E correct; no UI | not blocking | blocks approvals as a user feature | blocking **unless** the owner records a deferral to the OV-04 phase (as for OD-5) | blocks the approvals feature |
| Owner-profile recovery acceptance (read-only diagnosis on the real profile) | not done (correctly: no owner data touched) | not blocking | **BLOCKS** using the recovery panel on the owner's profile | **BLOCKS** | **BLOCKS** |
| PH03-CR-002 (interop) | separate CR, not enabled | not blocking | blocks engine activation | not blocking (out of 1.4.0 by decision) | blocks engine features |
| Production signing / trust (DEC-009) | roots empty, nothing signed | not blocking | — | not blocking | **BLOCKS** |
| G-WIN-E2E (§6) | NOT RUN | not blocking | blocks online activation on Windows | **BLOCKS** | **BLOCKS** |
| F-INT-02 UI reachability (api.origin, register, close, misleading copy) | open | not blocking | blocks online activation | **BLOCKS** (with OD-10) | **BLOCKS** |

## 8. Findings
See `FINDINGS.md` (severity, evidence, finite remediation). Summary: F-INT-01 Low (defect), F-INT-02 Medium
(product reachability), F-INT-03 Low (ownership/process), F-INT-04 Low (docs), F-INT-05 Low (docs), F-INT-06 Medium
(evidence gap = G-WIN-E2E), F-INT-07 Info (harness proxy sensitivity), F-INT-08 Info (JuiceFS environment).
No Critical or High finding.

## 9. Owner decisions
See `MATRIX_OWNER_DECISIONS.md`: P03-D-09…P03-D-17 (OD-1…OD-9) all implemented as decided or correctly not implemented
(OD-2 interim, OD-5 deferred, OD-7 no rename); one deviation from a header promise (F-INT-01, OD-1 out-clearing) and
one header wording issue (F-INT-05, OD-4).

## 10. FINAL-INDEPENDENT-COMBINED-VERDICT
| Verdict | Decision | Conditions / reason |
|---|---|---|
| **Combined foundation** (`7ab4fbf`, carried by `d9d12f0`) | **GO** | Provenance exact, no evil merges, 1.4.0 additive and size-gated, R1–R11 hold at the composition boundary on two independent backend runs, mutation controls killed. Track F-INT-01 (Low) to closure in the next storage change; it does not affect any composition path (no caller uses the affected outs). |
| **Phase 03 product completeness** | **NO-GO** | OD-10 UI entry points absent; F-INT-02 (no `api.origin` path, no register, misleading sync copy); O-OD2 unimplemented; owner-profile recovery acceptance pending; G-WIN-E2E not run; R-10 needs a recorded deferral or a route. |
| **Phase 04 development readiness** | **GO** | Phase 04 work may branch from the combined foundation with engine activation still disabled; it must not depend on OD-10/O-OD2 behaviour and must re-run phase03-build + contracts-v1 on its heads. CR-002 remains a separate gate for any interop/engine activation. |
| **Production activation** | **NO-GO** | All Phase 03 completeness blockers, plus production signing/trust (DEC-009), CR-002 for engines, Windows TLS E2E against a controlled backend, and owner-profile acceptance. |

FINAL-INDEPENDENT-COMBINED-VERDICT
