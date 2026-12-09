# DELTA_REVIEW — PH03-INT-QA02 — independent targeted combined delta acceptance of PH03-INT02 (PR #55)

| Field | Value |
|---|---|
| Reviewer | E-QA (independent; not an author of PR #55) |
| QA branch / PR | `phase03/qa-combined-integration` (verified as the head ref of Draft PR #61 before writing) → `phase03/integration-candidate` — do not merge |
| Previous independent QA HEAD | `650bc2e13c870b4f98004c84a41c4544b598b77e` (PH03-E-QA-INT01; REVIEW.md, FINDINGS.md, matrices and Windows run 48399946718 kept unchanged) |
| Reviewed candidate (PR #55) | final documentation HEAD `374d616ad52b63e5152dda9323af5d785ac94cba`; tested executable `5382803f9ccf28b11e01c0cba7bfa5a22b523f7d` |
| Previous combined baseline | `d9d12f0e58016af39d41163994aaa6e20c5571d1` (tested executable `7ab4fbf`) |
| Delta reviewed | `d9d12f0..5382803` (13 commits, 32 non-doc files, +1825/−45) and `5382803..374d616` (docs only) |
| Scope | R1–R5 of REMEDIATION_INT02.md, ODR-INT02-01…07, the E-QA guard update. Not a new comprehensive audit. |
| State | **FINAL-TARGETED-COMBINED-DELTA-VERDICT** (§9) |

Nothing merged, no force-push, no deployment, no provider call, no signing, no implementation edit. E-QA additions are
confined to `qa/phase03/combined-integration/delta/**`; the guard update is prepared as an exact patch for the E-owned
path `server/qa_validation/tests/test_qa_contract_compat.py` (§R3.4).

## 1. Provenance (independently re-derived)

| Check | Result |
|---|---|
| PR #55 head | `374d616` (`refs/pull/55/head`), parent `5382803`; `git diff --name-only 5382803 374d616` = `docs/development/phase03/integration/HANDOFF.md` only (+41) → **docs-only checkpoint confirmed** |
| `5382803` vs `5cb9e42` | differ only under `docs/development/phase03/integration/**` → executable source identical, as claimed |
| Windows probe tree | probe commit `187feb2` (aux branch `phase03/int02-win-e2e-probe`) tree `534782f6…` **==** `5cb9e42` tree → probe evidence is tree-exact for the executable candidate |
| PR #61 head before this review | `650bc2e` (= previous QA HEAD); branch name `phase03/qa-combined-integration` confirmed via the PR API |
| PR-event checkout | `pull_request` runs check out `github.sha` = `refs/pull/55/merge`. Base `phase03/integration` = `823c40a` is an ancestor of `5382803` and unchanged since 2026-12-09 04:15 UTC, so every PR-event run's merge tree == the candidate tree. Provenance of those runs is **tree-exact, not commit-exact** (their `identity.txt` / source_sha records the merge SHA). QA02-O6. |
| Contract version | `BBF_CONTRACT_VERSION` stays `"1.4.0"`; `bbf_contract.h` delta = one comment line (decision IDs) |

### Final-head CI on `5382803` (read via the Actions API; no rerun started by E-QA)
| Run | Workflow | Jobs | Result |
|---|---|---|---|
| 48418707291 | phase03-build | Windows x64 release, debug-asserts, stubs (windows-2025, locked MinGW-UCRT64) | success (3/3) |
| 48418707493 | phase03-win-e2e | Windows desktop ↔ real backend over TLS (windows-2025); 14 steps success; artifact `phase03-win-e2e-evidence` sha256:65c65213…f64912 | success |
| 48418707359 | phase03-e2e | e2e (ubuntu-24.04; backend 17 steps + UI flow + m0006/m0007/sync/recovery suites) | success |
| 48418707348 | server-ci | test, compose | success (2/2) |
| 48418707323 / 48418697603 | contracts-v1 (PR / push) | contracts | success / success |
| 48418726894 | phase03-native-remediation | A03 release, A03 debug-asserts (windows-2025) | success (2/2) |
| 48418732982 | phase03-n13-script | pwsh, powershell (windows-2022) | success (2/2) |
| 48418719773 | phase03-native-a04 | 6 jobs (candidate, combined, negative × release, debug-asserts) | **success (6/6)** — final result collected by E-QA, §1.1 |
| 48418707305 | qa-phase03-backend-validation | qa | **failure — expected and preserved**: 49 passed / 1 failed, `test_qa_contract_compat.py::test_delta_is_exactly_the_pinned_files`, independently reproduced (§R3.4) |

Supplementary (docs head `374d616`, PR check runs read via the GitHub MCP): phase03-e2e 48420107231, phase03-build
48420107271 (3/3), phase03-win-e2e 48420107307, server-ci 48420107237, contracts-v1 48420107195 / 48420095159 — all
success; qa-phase03-backend-validation 48420107238 — failure (the same preserved guard assertion).

### 1.1 Native A04 (48418719773) — final result
**Completed — success** (collected by E-QA; it was `in_progress` at the INT02 checkpoint and still at the start of this
review). workflow_dispatch on `phase03/integration-candidate` @ `5382803`, total 31 m 57 s; 6/6 jobs success: candidate
release, candidate debug-asserts, combined release, combined debug-asserts, negative release, negative debug-asserts.
The candidate-release job stayed in step 6 (read-only parity, PowerShell 5.1 / 7) longer than on `7ab4fbf` (run
48383692134, ~21 min) but concluded success. The 4 error annotations ("exit code 1") belong to the two **negative-control**
jobs (A03 executable `3e276f2`, `continue-on-error` evidence steps reproducing QA-D-1/QA-D-2 by design); 6 warnings are
the Node.js 20 deprecation notice.

| Artifact | Size | Digest |
|---|---|---|
| a04-evidence-candidate-debug-asserts-1 | 16.4 MB | sha256:f4c5faacca58ccb11e73ea7e3e25b7eba905e6e77b0df8b8fa2f0dd1d1001601 |
| a04-evidence-candidate-release-1 | 16.4 MB | sha256:c221c15c64ea64896a2a8538cf2ece563ca6417c78d8b890bef74e7486b4a6d8 |
| a04-evidence-combined-debug-asserts-1 | 16.4 MB | sha256:715bd0acfc16982d9a2f0886f7b13d6fcee1ad58970d4c2522d6b966433968e6 |
| a04-evidence-combined-release-1 | 16.4 MB | sha256:2fcd149fdd718386813ed97b651e1f1a695d205c71638bedbe09912668cc9d9c |
| a04-evidence-negative-debug-asserts-1 | 14.6 KB | sha256:93fa889e82d70e38f52f6b8ab61d0f1baf33833116caca26e1497753703f555b |
| a04-evidence-negative-release-1 | 14.3 KB | sha256:997ee9afbfd4afd0930acbf92d4ffbd4505025a9d47577a2e7a1ec3a14cd431f |

Artifact contents were not downloaded (the Actions artifact API needs an authenticated token that was not available to
E-QA in this session); the verdict rests on the job conclusions.

### 1.2 Independent local execution (E-QA sandbox; Linux aarch64, Debian 13, gcc 14.2, CMake 3.31, Ninja)
Debug + `BB_ASSERTS` + `BB_FAULT_INJECTION` + tests, `-DBB_SOURCE_SHA=5382803…`, build directory on local tmp (avoids
F-INT-08): build 585/585; `ctest -LE heavy` **125/125** (`evidence/ctest_local_5382803_linux.log`; the two E2E CTest
entries self-skip without a backend — E2E evidence is the CI runs above). Contract toolchain (hash-pinned
`tools/contracts/requirements.txt`): `validate.py --native-abi` **3964/0, 13 checks**; `contract_delta.py 001b5419` OK, 12
files (`evidence/R3_contracts_5382803.log`).

## 2. Prior finding dispositions (PH03-E-QA-INT01 FINDINGS.md @650bc2e — preserved, not edited)

| ID | Was | Disposition now | Evidence |
|---|---|---|---|
| F-INT-01 | Low, OD1-05 FAIL | **CLOSED (verified)** | original `qa_int_storage_boundary.c` (unmodified, sha256 recorded in the log) on `5382803`: **20 PASS / 0 FAIL**, OD1-05 PASS, control OD1-06 PASS; author `test_f_int_01` 243/0 re-run; code review §R1 |
| F-INT-02 | Medium | **REMEDIATED — decision-gated** (no technical blocker): every function reachable from the product UI; OD-10 part awaits ODR-INT02-01, server origins await ODR-INT02-02 | §R2; `test_e2e_ui` Linux + Windows/TLS; QA OD-10 gate 14/0 + mutant killed |
| F-INT-03 | Low, ownership | **OPEN** — the acknowledgement in `agents/C-STORAGE/HANDOFF.md` § Integration-authored storage code was written by integration (author "Hark (PH03-INT02)", commit `980b528`) as an *obligation*; C-STORAGE has **not** acknowledged. Coverage is complete (§R1.3). | ODR-INT02-06 |
| F-INT-04 | Low, records | **CLOSED** — 23 unique IDs P03-D-01…23; renumbering note; references updated | §R4 |
| F-INT-05 | Low, header text | **CLOSED** — header, m0006 test comment and adoption record use the exact unbound/bound wording; behaviour re-confirmed (OD4-08/09 PASS) | §R4 |
| F-INT-06 | Medium, gate G-WIN-E2E | **CLOSED as automated G-WIN-E2E evidence** (arrangement acceptance = ODR-INT02-05). Manual/physical GUI smoke and staging remain separate gates. | §R5 |
| F-INT-07 | Info | unchanged (harness still `trust_env` default; workflows set `NO_PROXY`) | — |
| F-INT-08 | Info | unchanged; avoided locally by building outside JuiceFS (125/125 incl. `test_file`) | §1.2 |

## R1 — Storage output correctness (F-INT-01)

**R1.1 Replay.** The PH03-E-QA-INT01 source, unchanged, compiled with the exact flags of `test_storage_sync.c` and linked
with its exact link line, on `5382803`: OD4-01…14 PASS, OD1-01…06 PASS → `QA-SUMMARY pass=20 fail=0`
(`evidence/R1_qa_int_storage_boundary_replay_5382803_linux.log`). The original FAIL logs (Linux and Windows 48399946718)
stay in `../evidence/` as history.

**R1.2 Committed-only outs (code review, `980b528`).** `src/storage/bb_stg_sync.c`:
- `bb_sync_quarantine_retry`: error mapped **before** `sqlite3_finalize` (fixes "constraint: not an error"); `*applied = rc ? 0 : n` **after** `bb_stg_wend`.
- `bb_purge_tombstoned_payloads`: `*purged = rc ? 0 : n` after `bb_stg_wend` (was set before the COMMIT).
- `bb_sync_push_result`, `bb_sync_reconcile_result` (main and malformed paths): `out_state[0]=0` when `bb_stg_wend` fails.
- `src/storage/bbf_storage_sync.c`: the four public wrappers clear their outs when `rc != BBF_OK` (defence in depth).
No schema/ABI change. Author regression re-run by E-QA (`evidence/R1_test_storage_m0006_5382803_linux.log`, 243/0):
statement fault (`applied=0`, real text `constraint: f01 fault`), forced COMMIT failure for retry / push / reconcile /
purge (`rc=-15`, outs `0`/`''`, real cause `commit: reference outside scope…`), at both the public `bbf_` and internal
`bb_` layers, each with a successful no-fault control.

**R1.3 Coverage of integration-authored storage code.** `da03137` (approval ref) — OD4-01…14 re-run PASS; R1 — replay +
`test_f_int_01`; R3 m0007 + `bb_conflict_resolve` — `test_storage_m0007` 118/0, mutation replays, QA probe (§R3.3).
Ownership acknowledgement: **open** (F-INT-03 / ODR-INT02-06).

**R1 verdict: PASS.**

## R2 — Online product reachability (F-INT-02, OD-10 proposal)

**R2.1 UI → composition paths (code reading of `9bd31ec`, `1e19d69`; executed by `test_e2e_ui` in CI).**
| Function | UI | Composition | Gate / truthfulness |
|---|---|---|---|
| Server origin | AUTH-01 `server_panel`: `bb_origin_valid` (https origin, http only to loopback), `bbf_settings_set("api.origin")`; input disabled while signed in/signing in | `origin_source` → setting, else `BB_API_ORIGIN_DEFAULT` (CMake: empty; non-empty must match `^https://host(:port)?$`; recorded as `api_origin_default=` in BUILD_CONFIG.txt) | saving connects nothing; `status_json.server.source` |
| Create account / verify e-mail | `register_account` (OD-8, bound in `9bd31ec`) / `verify_email` (OD-10) | `bb_online_register` / `bb_online_verify_email` (POST /auth/verify-email, async, public client) | `account.request` / `account.verify` states |
| Sign-in / sign-out | OD-8 (unchanged) | grant from the click; released on sign-out (E2E step 11/16) | — |
| Link / close / reopen-last | `link_workspace` (OD-10); OD-6 `close`, `last_selection` (bound in `9bd31ec`) | `bb_online_link`; reopen offered, never implicit (UI step 12) | `workspace.linked/linking/other_account` |
| Sync now → exact ACK | `sync_now` (OD-10) | `bb_online_sync_now` (same engine as INT3) | Job Center entry; `pending_ops 0` (UI step 7, backend step 7) |
| Live updates | `set_live` switch (OD-10) | `bb_online_stream_start/stop` | `live.mode` (`live` reached, step 8) |
| Verified export | `export_start` (OD-10) | `bb_online_export_start` | `export.state=verified`, sha256 + size (step 9 / backend 14) |
| Connection, conflict, error | `bb_ws_online_controls`, `bb_account_error_detail` | `status_json`, `sync_json.conflicts`, `account.last_error` | unavailable → `sync.online_unavailable`; status failure → `sync.error`; never a synthetic success |
Offline-first startup and explicit authorisation: startup holds no grant (`network:false`, UI step 1, backend step 1);
every network use follows a click. No deletion path and no approval screen were added (`git diff d9d12f0 5382803 -- src include`).

**R2.2 OD-10 members (`1e19d69`, PROPOSAL — not adopted; `BBF_CONTRACT_VERSION` unchanged).** Six members appended after
`sync_json` exactly as `OD10_CONTRACT_PROPOSAL.md`; `BBF_UI_ACCOUNT_OPS_V1_SIZE = offsetof(verify_email)`.
- *ABI prefix*: sizeof/offsets compiled from both headers (`evidence/R2_abi_prefix_d9d12f0_vs_5382803.txt`): every
  1.4.0 member at the same offset (8…64), old sizeof 72 = V1 size, new sizeof 120; `sizeof(bbf_ui_context)` unchanged (248).
- *Size gate / unavailable behaviour*: `tests/qa_int02_od10_gate.c` (E-QA) **14/0**: full size binds all six; V1 size
  (1.4.0 root) binds OD-8 and leaves all six NULL; a size short of `status_json` binds none (all-or-nothing); no stale
  pointer after a shrink (struct re-zeroed per read); below `sync_json`, `abi=2`, or no `account_ops` → unavailable with
  a reason; binding performs no call. **Mutation control**: removing the `BBF_STRUCT_HAS(…, status_json)` gate → 3
  failures (G-02/03/04) — killed (`evidence/R2_qa_int02_od10_gate_and_mutant_5382803_linux.log`).
- *Older context sizes*: `bb_services_bind` refuses any `bbf_ui_context` shorter than the current `sizeof` (pre-1.4.0
  V1 size, or short of `recovery_ops`) — fail-closed, nothing reachable (G-08/G-08b). Pre-existing 1.4.0 behaviour, not
  changed by INT02; it is stricter than the header text "an older root's context simply has none" (QA02-O3).
- *Caller ownership*: `status_json` returns a `bbf_alloc` buffer; the UI frees it with `bbf_free` immediately after
  parsing (`online_status`); parse is bounded (fixed-size copies, unknown keys ignored).
- *Threading*: UI calls on the main thread between frames; composition operations are asynchronous (results via
  `status_json`/Job Center); `set_live(0)` stops synchronously — as the proposal states.
- *Contract tooling*: `native_abi_test.c` pins only `{abi,size}` of `bbf_ui_account_ops`, not member offsets (QA02-O2).

**R2 verdict: PASS (technical).** OD-10 remains a candidate awaiting adoption (ODR-INT02-01).

## R3 — O-OD2 coordinated amendment (P03-D-15)

**R3.1 Policy and fixtures (exact).** `git diff d9d12f0 5382803 -- contracts/` = exactly two files. `state-machines.v1.json`
outbox_op gains the two transitions **verbatim** as OD2_F1_DELTA.md §1 (`from`, `to`, `on`, `since_phase 3`, guard
strings byte-equal); the optional `terminal += failed` was not taken; one additional sentence was appended to the
machine's `notes` (descriptive, inside the pinned digest; QA02-O1). `fixtures/state/sequences.json` +5 sequences.
Digests: `state-machines.v1.json` **`a1fa5d3eabad69180c79bb6526802f4cf47c1058523e80a3f40f8ca9a4c8a2db`**,
`sequences.json` **`332bdc695da8e968831726803d3f0ba862137dbf55259752eb3a77a0d4524891`** (sha256 of the committed blobs)
== the two lines added to `CONTRACT_DELTA_P1_P2.sha256` (pin diff = exactly +2 lines) == ODR-INT02-04.

**R3.2 Parity.** `refmodel.py outbox_obsolete(state, effect)` + `validate.py check_states` (policy edges == model edges,
every state × effect agrees): independent run 3964/0 (states 229/0).

**R3.3 Storage m0007 (code review + re-run + independent probe).** One `BEGIN IMMEDIATE` step, no table rebuild: drop the
two interim triggers → convert `blocked/obsolete` rows (`effect IN ('unsent','no_effect')` re-checked) to `failed` →
create the `failed` forms + `pending_operation_obsolete_edge`. `bb_conflict_resolve` writes `failed` on schema ≥ 7 with
the same proof predicate; schema 6 keeps the interim form. `test_storage_m0007` **118/0** re-run (upgrade with
pre-migration backup, steps 1–6 checksums unchanged, identity byte-equal, interruption at `v7.mid` and
`v7.before_commit` leaves schema 6 and reopen completes). Author mutation controls **independently replayed**: no
conversion → 114/4, no edge guard → 115/3 — identical to the author's files (`evidence/R3_m0007_mutation_controls_replay.log`).

Independent probe `tests/qa_int02_m0007_probe.c` (each case isolated by SAVEPOINT/ROLLBACK): single-statement
obsolete of an `unknown/uncertain` op, and evidence forged in the same statement → refused; `uncertain→unsent`
refused. **Finding QA02-F1**: a raw `UPDATE … SET state='failed'` on an `unknown/uncertain` revision-aware op is
**accepted** (not a policy edge), and the accepted m0006 AFTER trigger `pending_operation_effect_none` then derives
`effect='no_effect'` → `failed/no_effect`. No product/API path performs `unknown→failed` (`bbf_outbox_fail` requires
`in_flight`; `move_op`/`set_state` callers reviewed), so unknown-effect operations **remain protected at every API
boundary**; the gap is in database-level defence in depth, pre-dates INT02 (m0006, accepted with QA #43), and makes the
m0007 header sentence "an op whose effect is uncertain … can never become failed/no-effect/obsolete without proof"
broader than the trigger it describes. Two-step raw SQL that first records `no_effect` then `unknown→pending` is also
accepted — that shape is indistinguishable at trigger level from legitimate reconcile evidence (recorded as observation).

**R3.4 Independent contract guard (ODR-INT02-07).**
1. *Preserved failure*: run 48418707305 (and 48420107238 on `374d616`) fails exactly at
   `assert changed == PINNED`. Reproduced locally on `5382803` with the unmodified guard: extra items exactly
   `contracts/v1/policy/state-machines.v1.json`, `contracts/v1/fixtures/state/sequences.json`
   (`evidence/guard/1_before_unmodified_guard_FAILS.log`). The CI failure is not rewritten.
2. *Admission criteria met*: exactly two added files, both named by OD2_F1_DELTA.md / P03-D-15; content verified
   (R3.1); digests equal the owner-confirmation request ODR-INT02-04.
3. *Update* (`evidence/guard/guard_update.patch`, sha256 `251f20f8…51172d`; full file
   `test_qa_contract_compat.py.updated`, sha256 `6230b9a4…f26f85b`): `PINNED` unchanged; a new exact dict
   `O_OD2_AMENDMENT` = {path: sha256} for the two files only; assertion `changed == PINNED | set(O_OD2_AMENDMENT)` (exact set
   equality, no pattern) plus an E-QA-owned sha256 check of each amendment file, independent of the F-owned pin file; the
   `contract_delta.py` call kept. Attributed in the code comment to PH03-INT-QA02 and this file.
4. *Evidence on `5382803`*: after → PASSED; negative controls on scratch commits (never pushed): N1 edit of an already
   pinned unrelated file → FAILED (`contract_delta.py` pin); N1b new unrelated file under `contracts/` → FAILED (extra
   item); N2 one-character edit of `state-machines.v1.json` → FAILED (digest `cd722153…` ≠ `a1fa5d3e…`); N3 amendment
   file absent → FAILED (missing item) (`evidence/guard/2…6_*.log`).
5. *Application*: the change belongs on the candidate tree (the QA branch tree is still `d9d12f0` + `qa/**`, where the
   amendment does not exist, so it is not applied to this branch's `server/` copy). Apply `guard_update.patch` unmodified
   on PR #55 as one commit attributed to E-QA/PH03-INT-QA02; then qa-phase03-backend-validation must show 50/50.

**R3 verdict: PASS** (amendment exact and correctly implemented; QA02-F1 Low, pre-existing, non-blocking for the
foundation, must close before production).

## R4 — Records and owner decisions (F-INT-04, F-INT-05)

- `DECISION_LOG.md`: IDs P03-D-01…P03-D-23 each exactly once; identity note maps second-use 05…10 → 18…23 with
  dates/text unchanged. No stale second-use reference left in `include/`, `src/`, integration docs (`P03-D-07` in the
  OD-10 proposal correctly cites the *first* P03-D-07).
- Legacy RevisionRef wording (header `bbf_storage_sync.h`, m0006 test comment, CONTRACT_1_4_ADOPTION.md): "an approval
  without a RevisionRef binding (granted before schema 6, the unbound legacy case) never passes"; "a counter grant … on
  schema ≥ 6 is bound … passes only while that ref is the head and goes stale" — exact and matches behaviour (OD4-08/09).
- ODR-INT02-03 (approval UI) is recorded as REQUESTED/DEFER, not approved; no screen added. OD-5 (P03-D-17) deferral kept;
  no deletion path anywhere.

**R4 verdict: PASS.**

## R5 — Windows TLS E2E (G-WIN-E2E / F-INT-06)

| Requirement | Evidence | Assessment |
|---|---|---|
| Real backend | same `server/` code and hash-pinned lock; PostgreSQL 17 service, SeaweedFS (sha256-pinned), API + Celery worker (`--pool=solo`) + relay on loopback; `capabilities.json` from the live API | met |
| Actual WinHTTP transport | Windows build of `test_e2e_backend`/`test_e2e_ui` with `bbf_net_winhttp.c` (unchanged since `d9d12f0`: no `src/platform` delta) | met |
| Chain + CRL | throw-away CA imported into the runner's LocalMachine Root only, CA key deleted after signing; leaf `CN=localhost`, SAN DNS:localhost/IP:127.0.0.1, CDP `http://127.0.0.1:8099/ca.crl`; `crl.err: GET /ca.crl 200` | chain validation and revocation checking **exercised**; hard-fail on a revoked or unreachable CRL is **not** exercised in E2E (rests on the F-30 transport code/tests) — QA02-O5 |
| Untrusted negative control | 8444 self-signed: real transport → `account.state=error`, nothing signed in, `network:false`; curl/schannel `SEC_E_UNTRUSTED_ROOT` | met; user-facing text is `last_error:"offline"`, not certificate-specific (QA02-O4) |
| Composition 17 steps | `e2e_backend=checked steps=17 failures=0`, 112/0 (probe 48417271283; final run gate greps the exact 17) | met |
| UI-driven 12 steps | `e2e_ui=checked steps=12 failures=0`, 81/0 (probe); final-run gate accepts `steps=\d+` (QA02-O7) | met (headless) |
| Exact candidate provenance | probe tree == `5cb9e42` tree == executable `5382803`; final 48418707493 on the PR merge tree == `5382803` tree | tree-exact (QA02-O6) |
| Isolated runner, nothing deployed | one disposable `windows-2025` runner, loopback only, `permissions: contents: read`, no secrets, no paid infra | met |

**Test-only vs production.** Windows has no Redis: the Celery broker is `BLUEBERRY_CELERY_BROKER_URL` on the same
PostgreSQL (kombu SQLAlchemy transport); the relay's Redis wake publish fails and is retried. Production architecture
remains Redis (broker + wake channel) as in server-ci/compose; the substitution is a test arrangement only and proves
nothing about Redis behaviour on Windows hosts. Further differences: `--pool=solo`, loopback S3 over plain HTTP
(`storage_origins http://127.0.0.1:18333`), test CA in the runner's Root store, `tests/e2e/win-test-extra.lock`
(tzdata, colorama), no staging/production origin, no signing.

**Not claimed.** The UI evidence is a headless, software-rendered CUI driven by real input events and accessible names. It
is **not** manual or physical GUI acceptance. A person must repeat the online steps on the Windows engineering ZIP
against an owner-approved staging origin (REMEDIATION_INT02 §R5) — a separate gate.

**R5 verdict: PASS as automated G-WIN-E2E evidence** (arrangement acceptance = ODR-INT02-05).

## 6. New findings and observations (this delta review)

| ID | Sev | Finding | Evidence | Finite remediation (owner) | Blocks |
|---|---|---|---|---|---|
| **QA02-F1** | Low | DB-level guard gap: raw `unknown→failed` on a revision-aware op is accepted, and m0006 `pending_operation_effect_none` derives `effect='no_effect'`; m0007 header overstates the guarantee. No API path. Pre-existing (m0006), not an INT02 regression. | `tests/qa_int02_m0007_probe.c` P-04, P-04b FAIL (preserved); `evidence/R3_qa_int02_m0007_probe_5382803_linux.log` | C-STORAGE: refuse `unknown→failed` for `op_kind IS NOT NULL` (e.g. extend `pending_operation_obsolete_edge` to `OLD.state='unknown'`, or a new trigger) in m0007 before any release or a new step; keep conversion semantics; add P-04/P-04b to `test_storage_m0007`; fix the header sentence. ~1 commit. | production / before any caller or tool writes raw SQL; not the foundation |
| **QA02-F2** | Low | OD-10 rejection path is not "drop commit `1e19d69`": `git revert 1e19d69` on `5382803` conflicts in `assets/i18n/en.json`/`fa.json`, and `test_e2e_ui.c` (`5f0e007`) requires OD-10 (`CHECK(BBF_STRUCT_HAS(…, status_json))`, line 208) | local revert attempt (not pushed) | A: if ODR-INT02-01 is rejected, a prepared revert commit that also removes the OD-10 UI steps from `test_e2e_ui` and changes `acct.no_auto_upload`/`acct.local_body`; correct OD10_CONTRACT_PROPOSAL.md wording | decision clarity only |
| QA02-O1 | Info | `state-machines.v1.json` also changes the outbox_op `notes` text (not in OD2_F1_DELTA §1) | diff | owner sees it when confirming the digest (ODR-INT02-04) | nothing |
| QA02-O2 | Info | `native_abi_test.c` pins only `{abi,size}` of `bbf_ui_account_ops`; OD-10 member layout is not guarded by contract tooling | `tools/contracts/native_abi_test.c:23` | on adoption: add member offsets and `BBF_UI_ACCOUNT_OPS_V1_SIZE` assertions (E-QA gate L-01…04 covers it now) | nothing |
| QA02-O3 | Info | `bb_services_bind` refuses any shorter `bbf_ui_context` (fail-closed) — stricter than the header's "older root simply has none" | G-08/G-08b | A-CORE docs: align text (pre-existing 1.4.0) | nothing |
| QA02-O4 | Info | untrusted certificate surfaces as `last_error:"offline"` | probe `e2e_ui.log` step 3 | B/A: optional certificate-specific message; check in staging smoke | nothing |
| QA02-O5 | Info | revoked/unreachable-CRL hard-fail not exercised in the Windows E2E | R5 table | optional negative control (revoked leaf or CRL server down) in `phase03-win-e2e` | nothing |
| QA02-O6 | Info | PR-event runs are tree-exact (merge ref), not commit-exact | §1 | A: `ref: ${{ github.event.pull_request.head.sha || inputs.ref || github.sha }}` for evidence workflows | nothing |
| QA02-O7 | Info | Windows/Linux UI gates accept `steps=\d+` / `steps=.*` instead of exactly 12 | `phase03-win-e2e.yml:186`, `phase03-e2e.yml` | A: pin `steps=12` | nothing |

## 7. Owner decision recommendations (decision-ready)

| ID | Recommendation | Basis (exact) |
|---|---|---|
| ODR-INT02-01 OD-10 | **ADOPT** the six members exactly as `OD10_CONTRACT_PROPOSAL.md` / `1e19d69`, with the version step chosen together with the CR-002 1.5.0 foundation (do not assign independently). On adoption: add QA02-O2 assertions; F/E move exact version assertions. **Until recorded, OD-10 is NOT adopted.** If rejected: QA02-F2 procedure. | §R2.2: prefix offsets equal, V1 size = old sizeof 72, all-or-nothing gate, mutant killed, ownership/threading as stated; E2E Linux + Windows/TLS |
| ODR-INT02-02 server origin | **APPROVE (a) the mechanism** as implemented; **approve (b) the table in principle**, naming staging/production origins only when they exist (public CA or owner-approved trust; never a test CA). | §R2.1: empty default, CMake https-only check, BUILD_CONFIG `api_origin_default=`, signed-out-only edit, save connects nothing |
| ODR-INT02-03 approval UI | **APPROVE the deferral to Phase 04** as an explicit Phase 03 scope exception: R-10 = API + storage + E2E step 9 only; annotate the closure checklist; no screen in Phase 03. | OD4-01…14 PASS; no approval UI/screen in the delta |
| ODR-INT02-04 O-OD2 digests | **CONFIRM** `a1fa5d3e…c8a2db` and `332bdc69…524891` (note QA02-O1). | §R3.1–R3.2 |
| ODR-INT02-05 Windows arrangement | **ACCEPT as automated G-WIN-E2E evidence only**, with the listed test-only differences; it does **not** replace staging or physical GUI acceptance. | §R5 |
| ODR-INT02-06 C-STORAGE ownership | **REQUIRE** C-STORAGE to acknowledge (or object) in its HANDOFF, and to take QA02-F1. Currently open. | §R1.3 |
| ODR-INT02-07 E-QA guard | **DONE by E-QA (prepared)**: apply `guard_update.patch` unmodified on PR #55 as an E-QA-attributed commit, then expect qa-phase03-backend-validation 50/50. The failures of 48418707305/48420107238 stay recorded. | §R3.4 |

## 8. Remaining gates (not closed by this review)

Manual/physical: Windows ZIP smoke of server origin → create account → verify → sign in → turn on sync → Sync now →
live → export against an owner-approved staging origin; owner-profile read-only `blueberry --diagnose-packages`.
Decisions: ODR-INT02-01…06 (and the version step with CR-002). Ownership: C-STORAGE acknowledgement. Code: QA02-F1
(before production), guard patch application. Production: staging/production origins, DEC-009 signing/trust, production
Redis/Celery deployment, real CA/CRL/OCSP behaviour, PH03-CR-002. Engine activation stays disabled.

## 9. FINAL-TARGETED-COMBINED-DELTA-VERDICT

| Scope | Verdict |
|---|---|
| **Combined foundation** (`5382803`) | **GO** — R1 closed (OD1-05 PASS on the original QA source), R3 storage amendment correct and mutation-checked, contract tooling 3964/0, local CTest 125/125, all final-head CI green incl. the collected A04 (6/6); the only red run is the preserved, explained E-QA guard assertion with its exact update prepared. Track QA02-F1 (Low, pre-existing) and F-INT-03 acknowledgement. |
| **Product integration** (PH03-INT02 R1–R5) | **TECHNICALLY ACCEPTED — completion NO-GO until owner decisions**: every remediation verified; no technical blocker. Phase 03 product completeness still requires ODR-INT02-01 (OD-10 adoption), -02 (origin), -03 (approval UI deferral), -06 (C-STORAGE acknowledgement), application of the guard patch, and the manual Windows/staging smoke. |
| **Activation** (online/production) | **NO-GO** — no approved origin, no staging, no signing (DEC-009), manual GUI smoke not done, QA02-F1 open, production Redis path not exercised on Windows; engine activation disabled. |
