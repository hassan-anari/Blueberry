# BB-SYNC-I01 — Canonical emission boundary and PLAN-03 closure (record)

Status: **READY-FOR-CANONICAL-SYNC-CONSUMER-INTEGRATION** (BB-SYNC-I02, §8; I01 status was
READY-FOR-CANONICAL-SYNC-AND-PLAN-ADMISSION, independently accepted with one condition, QA01-C1, now closed). Engineering
only; nothing admitted, merged, promoted, re-pinned by QA or deployed. Native 1.7.0 is not admitted; `BBF_CONTRACT_VERSION` stays 1.6.0. Inputs: ADMISSION04 record
(`7f62c014`, PR #128) §A, §B.4, §B.9; #119 exec `8ad071c9`, records `e690237f`; promoted baseline `3c5b00ea`.

## 1. Integration checkpoint

| | |
|---|---|
| Branch | `phase03/plan-builder-w06` (PR #119) |
| Forward integration | merge `98ead42cd952e3e108495e13a63fe79402c6afee` of `3c5b00ea` (Native 1.6.0 + Director) into `e690237f` |
| Corrected consumer checkpoint | **`44df926b630b9ad04a6e5afcebf2adc280bc746b`** (BB-SYNC-I02 cp5, §8) — immutable consumer integration point; supersedes `d57530f8` for consumers, additively |
| Executable checkpoint (I01) | **`d57530f8a539dfb3b06c33396330055c790cf7e0`** (cp2; source tree identical to cp1 `4de7c2da572ac257f60e435ff04014793d813290`, cp2 changes only the phase03-w06-plan suite-count guard 8 → 11) — immutable consumer integration point |
| Private interface | `src/storage/bb_stg_emit.h` (+ registry `bb_stg_emit_classes.c`) — [CONSUMER_ADOPTION.md](CONSUMER_ADOPTION.md) |

## 2. Defects closed

| ID | Closure | Evidence |
|---|---|---|
| A-D1 | One storage emission boundary (`bb_stg_emit.c`). `bb_sync_push_begin` and `bbf_outbox_claim` materialise the held set (`temp.bb_emit_held`) inside their write transaction and never select a held op. A queued op whose revision carries S-W06-1 members is **held** (`version_gated`) unless the current session's evidence establishes `blueberry.domain >= 1.2.0`; it stays `pending`, durable, counted, never rewritten, failed or dropped. Later ops of the same entity and ops that structurally reference a held/local-only entity are held (`dependency`), transitively, so nothing dependent escapes. If the computation cannot run, nothing is claimed. | `test_storage_emit` EM-01/02/03/10; `test_e2e_sync_emit` SE-03/04/05/08 (real downgrade of the same origin; the baseline server's 422 on the member is the negative control) |
| A-D2 | `sync.server.domain_version` is gone as a source of truth (reserved, never read). Evidence = `{origin, account_id, tenant_id, domain_version, read_ms}` in the reserved setting `syncap/v1` **plus** the recording handle's session. Compatible only when recorded by this handle in this process, not superseded, bound, identity == the workspace's linked account/tenant (or the account/tenant being linked), not invalidated, and the version parses and is ≥ since. The composition root re-reads `/capabilities` at sign-in (bound by `/me`), at the start of **every** sync round, before every link PUT and when a workspace is opened/switched to; a failed read, sign-out, workspace close/switch and logout invalidate it. Unknown fails closed. | `test_storage_batch` BA-18 (13 non-establishing cases incl. restart, superseded, other tenant/account), `test_storage_emit` EM-04..08, `test_e2e_sync_emit` SE-01, SE-04..09 |
| A-D3 | P14 / BA-18 no longer write settings; storage tests record evidence through storage's own entry point and assert the I03 key and `syncap/` are refused (`reserved_setting`); the real paths are proven by `test_e2e_sync_emit` against real servers of two source trees (current 1.2.0, baseline 1.1.0): sign-in, open/switch, link, rounds, restart, downgrade, upgrade, unreachable server, second origin, another tenant. | as above |
| A-C1 | `bbf_content_batch_result.failed_index` is `int64_t` (also the storage-private `bb_batch_out` and the UI's `bb_plan_apply`). Layout 152 on LP64 and LLP64: `failed_index @16 (8 B)`, `plan_id @24`, `plan_ref @64`. | `native_abi_test.c` CT asserts (x86_64-linux, x86_64-windows-gnu, aarch64); negative control: with `long` the Windows target fails `ct_assert_p03_result_off` |
| A-C2 | Maintained probes: compile-time in `tools/contracts/native_abi_test.c` (contracts-v1 builds it with gcc and x86_64-w64-mingw32-gcc), run-time in `test_storage_batch` BA-ABI (MSVC on windows-2025 via phase03-w06-plan, gcc/clang + sanitizers on Linux). The `contracts/v1/native` mirror is added at admission, not now. | |
| A-R1 | I03_RECORD AC-1 row names `horizon_kind` / `item_format` (correction noted in place). | |

## 3. Forward integration onto `3c5b00ea`

Ten conflicts, all union except the pin (ADMISSION04 §B overlapping responsibilities): workflow triggers
(phase03-build, phase03-win-e2e), storage/ui/tests CMake lists, router available list (+PLAN-03 after AGENT-01; the
integrated list in `test_ui_router` is 18), shell route dispatch, self-test invoke + observe hooks. Native 1.6.0 made
`set_authority` storage-private: #119's tests now use `bb_store_set_authority` (no public writer reintroduced).
No admitted 1.6.0 prototype, struct, constant or behaviour changed.

Pins (B.9, OD-7 owner acknowledgement still required): P1_P2 keeps the baseline native fixtures and takes the merged
`domain.v1` `377cd4eb…`; the Agent 1.1.0 override entries for `compat.v1` (`61dda17a…`) and `examples/index.json`
(`57c5ca40…`) are the merged S-W06-1-on-Agent-1.1.0 files. `contract_delta.py 001b5419` passes. **The QA copy
(`test_qa_contract_compat.py`, domain `c9ac8dc9…`, asserts 1.1.0) is untouched: QA re-pins it independently.**

## 4. Behaviour preserved

- Ordinary admitted synchronisation: with no gated member and no class, the held set is empty and the claim/push SQL
  selects exactly as before (EM-11; `test_storage_sync` 151/151, `test_storage_outbox` 130/130; `test_e2e_backend` link,
  push/ACK, pull, conflict, cancel-in-flight `unknown` → reconcile, snapshot, stream).
- Link of workspaces without gated content needs no evidence (BA-18 control).
- Batch atomicity (k-of-n injection, SQLITE_FULL, crash), board digest and preview snapshot: `test_storage_batch` BA-01..BA-17 unchanged.
- PLAN-03 page: `test_ui_plan_w06` 320/320 (P14 now on recorded evidence), `test_ui_plan_w04`, router, i18n.

## 5. Consumers

[CONSUMER_ADOPTION.md](CONSUMER_ADOPTION.md): exact class rows and deletions for Publishing #120 (re-based by I02 to
INT02 `688ee431`: three rows) and Analytics #123 (`cb8bfb7c`, closes AN-D1 on adoption). Neither branch is merged into #119. `local_only` stays reserved;
#119 registers no class.

## 6. Not done here (owner / independent decisions)

Public admission (OD-1/OD-2), the Native 1.7.0 decision (OD-9), the final coordinated pin transition and the QA pin
(OD-7), Discovery DA-1..DA-8, baseline promotion, deployment.

## 7. Verification

Local (aarch64 sandbox, zig/clang 22, real SQLite; real PostgreSQL 17 + Redis; uvicorn servers of this head and of
`3c5b00ea`): `test_storage_emit` 65/0, `test_storage_batch` 293/0, `test_storage_sync` 151/0, `test_storage_outbox`
130/0 (also under UBSan: clean), `test_ui_plan_w06` 320/0, `test_ui_router` 386/0, `test_ui_plan_w04` 132/0,
`test_ui_i18n` 4555/0, `test_online_link_lifetime` 15/0, `test_e2e_sync_emit` 9 steps / 0 failures (63 checks), server
`test_w06_plan_schema` 7/7, `contract_delta.py` OK. Full local ctest 140/141 (`test_file` fails identically on the
unmodified baseline: sandbox filesystem). CI on the pushed heads (all attempt 1):

| Workflow | Head | Run | Result |
|---|---|---|---|
| phase03-w06-plan (Windows x64 MSVC release + debug-asserts, 11 suites incl. real Win32 window + UIA) | `d57530f8` | 48958181805 | success (11/11; storage_emit 65/0, storage_batch 293/0) |
| phase03-w06-plan | `4de7c2da` | 48954285928 | failure: 11/11 suites passed, stale count guard expected 8 (fixed in cp2) |
| phase03-e2e (real PostgreSQL/Redis servers: e2e_backend 20 steps 173/0, e2e_ui 11 steps 74/0, **e2e_sync_emit 9 steps 63/0** against this head 1.2.0 + baseline 1.1.0) | `d57530f8` / `4de7c2da` | 48958181763 / 48954285941 | success / success |
| phase03-win-e2e | `d57530f8` / `4de7c2da` | 48958181758 / 48954285938 | success / success |
| phase03-cr002-linux (gcc native strict; gcc ASan+UBSan 172/173, `qa_dll` DLL-13 classified SANITIZER-DIAGNOSTIC as on the baseline, no sanitizer report; storage emit/batch/sync/outbox all pass) | `4de7c2da` | 48954285906 | success |
| phase03-build (Windows) | `4de7c2da` | 48954285980 | success |
| contracts-v1 (native_abi_test incl. P03 layout probes, gcc + mingw) | `d57530f8` push / PR | 48958181768 / 48958186063 | success / success |
| server-ci | `d57530f8` | 48958186107 | success |

phase03-build and phase03-cr002-linux are path-filtered and did not re-run for cp2 (workflow-file-only change); their
`4de7c2da` evidence covers the identical source tree.

## 8. BB-SYNC-I02 — QA01-C1 closure and corrected consumer checkpoint

Inputs: QA verdict PR #119 comment 7650373473 (ACCEPTED WITH ONE CONDITION, QA01-C1); QA branch
`qa/bb-sync-qa01-canonical-emission` @ `755c7c68` (`C1_hold_cond_extension.patch`, `qa_sync_qa01_probe.c`, NC1..NC4,
NC-X1); Publishing #120 INT02 exec `688ee431` / records `720f08e9` (`EMISSION_ADOPTION.md`); Analytics #123 adoption
`74a13470` (on `d57530f8`); observation 7650374543. Base: records `9f5b3231`.

| | |
|---|---|
| cp3 `8f95747dde5abfe1705011e2ce9c3b0d0fd1be25` | the change below |
| cp4 `bf52820f2195316b3186b6b302b0cbff68b650dc` | test only: `test_storage_emit_hold` path buffer (gcc `-Werror=format-truncation`, not diagnosed by clang) |
| **cp5 `44df926b630b9ad04a6e5afcebf2adc280bc746b`** | test only: `test_storage_emit_conc` buffers (MinGW gcc `-O2` `-Werror=format-truncation`). **The corrected checkpoint.** `git diff 8f95747d 44df926b -- src` is empty |

### 8.1 Change (storage-private, additive; no public header, contract, migration or outbox state change)

| File | Change |
|---|---|
| `src/storage/bb_stg_emit.h` | QA patch adopted verbatim: appended `bb_emit_class.hold_cond`, reason `BB_EMIT_UNRESOLVED "ownership_unresolved"`; header text for the three ownership states; test hook `bb_stg_test_emit_classes` (≤ 4 extra rows, tests only) |
| `src/storage/bb_stg_emit.c` | QA patch adopted verbatim (`temp.bb_emit_pend` filled after and excluding `temp.bb_emit_lo`; seed 1b holds its ops `ownership_unresolved`; link refusal for a live never-acknowledged one; summary count). Two additions: **seed 3b** holds an op that structurally references a never-acknowledged unresolved entity even when that entity has no open op of its own (the QA patch only propagated from held ops); summary `ownership_unresolved_entities` |
| `src/storage/CMakeLists.txt` | `bb_stg_emit_classes.c` alone compiled with `-Wno-missing-field-initializers` (GNU/Clang), so six-field rows (`d57530f8` shape, #123) stay valid under `-Werror`; MSVC has no such warning |
| `tests/storage/test_storage_emit.c` | EM-09 test row spells the seventh field |
| `tests/storage/test_storage_emit_conc.c` (new, maintained) | QA01 probes QB-1..QB-5, QC-1 adopted unchanged in assertions (Win32 thread shim added); QB-5 extended to the new set (`bb_emit_pend` shadowed: push and claim fail closed) |
| `tests/storage/test_storage_emit_hold.c` (new, maintained) | QA01-C1 regression on a **real asset** (file on disk, `bbf_asset_register`, asset entity of the same id) with the exact three Publishing rows (row 3 = `688ee431` `BB_STG_PUB_UNRESOLVED_SQL` byte for byte): HO-1..HO-5 |
| `tools/storage/emit_negative_controls.py` (new) | NC1..NC4 (QA's mutations verbatim) and NC-X1, apply → rebuild → run guard suite → restore |
| `tests/e2e/test_e2e_backend.c` | step "push cancelled in flight" accepts both exact reconcile settlements (§8.4) |
| `.github/workflows/phase03-w06-plan.yml` | runs the two new suites on Windows MSVC (Win32 thread shim); suite guard 11 → 13 |
| docs | CONSUMER_ADOPTION.md (§1 seven-field row, §1.1 three states, §2 re-based to INT02, §3 compatibility note), this section |

Admitted ABI: `git diff 9f5b3231 <cp3> -- include contracts server` is empty; `BBF_CONTRACT_VERSION` stays "1.6.0".

### 8.2 Three-state ownership on a real asset (`test_storage_emit_hold`, 108/0)

| Case | Evidence |
|---|---|
| HO-1 unresolved, unlinked | local write accepted (rev 2); link refused `publication_asset_unresolved: asset <id> (ownership_unresolved, class publication_asset_unresolved)`, nothing queued, link_state stays local; a deleted unresolved asset never blocks link and is not queued |
| HO-2 unresolved, linked by an older build | two writes enqueued (never refused); both held `ownership_unresolved`, a structural dependant held `dependency`, the draft held `local_only`; the Phase 02 claim never selects a held op, push sends only ordinary content; held rows byte-identical after push, claim and re-open |
| HO-3 Keep on this device (marker) | the same ops held `local_only`, **not** `ownership_unresolved`, also beside a second hold class matching every asset (precedence is the mechanism's); a further write refused `local_only`; rows unchanged |
| HO-4 Allow it to sync (resolution) | released unchanged; emitted asset rev 2 → dependant → asset rev 3 (original order; the dependant after the op it follows); the draft stays held |
| HO-5 resolutions before link | Allow → link succeeds, asset queued; Keep → link succeeds, asset and draft not queued |

### 8.3 Maintained concurrency surface and negative controls

`test_storage_emit_conc` 54/0 (empty registry; 51/0 with #123's rows, QC-1 then self-skips as on QA's run): QB-1 30 ops
each once across push ∥ claim, 0 gated / dependants claimed, held rows byte-identical; QB-2a/2b 0 claimed after the
downgrade / invalidation committed (9 legitimately in flight); QB-3 0 claimed after the marker commit; QB-4 held ops not
acknowledgeable through any entry point; QB-5.1..5.3 push and claim `BBF_E_DB`, nothing claimed, healthy connection
continues.

`python3 tools/storage/emit_negative_controls.py build` (each mutation alone, rebuilt, restored):

| NC | Mutation | Result |
|---|---|---|
| NC1 | durable invalidation / supersession / binding ignored | DETECTED by test_storage_emit_conc (52/2) |
| NC2 | prepare failure swallowed, not-held predicate dropped at both claim sites | DETECTED (32/22) |
| NC3 | marker classification not materialised at claim | DETECTED (53/1) |
| NC4 | no propagation | DETECTED (49/5) |
| NC-X1 | seed 1b (unresolved ops) removed | DETECTED by test_storage_emit_hold (89/19) |

Restored source: both suites pass.

### 8.4 Cancelled-in-flight reconciliation observation (7650374543)

**Cause (exact).** Run 48956054778 job 150574204216 is on `5448cd34` (PR #129), whose base does not contain the
canonical boundary (`bbf_app_online.c` there has no `SR_CAPS`). Its server access log (artifact 16610521917, `api.log`)
shows **no `POST /sync/push` between the step-12 resolution push and the `/sync/reconcile`** of step 13: the Job Center
cancel landed after the ops were claimed (`in_flight`) but before the batch left the client. The op was correctly
marked `unknown` (test output `unknown=1`). In the next round the server answered `not_applied` with
`revision_history` (head rev below the op's rev, no record of the key), and `bbf_sync_reconcile_result` correctly moved
the op back to `pending` with its idempotency key. A round runs PUSH → RECONCILE → PULL, so the re-pended op is sent by
the **following** round, not the one that proved it. The step asserted `unknown == 0 && pending == 0` after a single
round, so it failed, and the later steps on the same content item (`after-purge`, `via-stream`, the paused check)
failed as consequences of the still-pending local op. In the passing runs and the re-run the batch reached the server
before the cancel, reconcile answered `applied`, and one round settled it.

**Reproduction on the canonical implementation.** Deterministic, storage level on this head: claim → `UNKNOWN`
("cancelled while in flight") → reconcile `not_applied`/`revision_history`, server head rev 1 < op rev 2 → `pending`,
`unknown=0 pending=1`; the next push carries the op with the same key. The canonical head has the same race window
(the step waits for `in_flight` ≥ 1, which is set before the request leaves).

**Scope / classification.** Not a defect of the emission boundary, the outbox state machine or reconcile: nothing is
lost, nothing is resent blindly, nothing is marked obsolete, and the op is sent by the next round with its key. It is a
**test-assumption defect** in `test_e2e_backend` (intermittent when the cancel precedes transmission). Fixed in the
step: it now requires `unknown == 0`, and when reconcile proved the op not applied it requires the next round to send it
and the server head to equal the local head (exact convergence still asserted). A product-level liveness improvement
(re-entering PUSH in the same round after a not-applied reconcile) is a behaviour change of the composition root and is
deliberately not made here.

### 8.5 Gates

Local (aarch64, zig/clang 22.1, `-Werror`, Debug + asserts + fault injection, real SQLite): full build 544/544;
`ctest -L storage` 30/30; `test_storage_emit` 65/0, `test_storage_emit_conc` 54/0, `test_storage_emit_hold` 108/0,
`test_storage_sync` 151/0, `test_storage_outbox` 130/0, `test_storage_batch` 293/0; `test_ui_plan_w06`, `test_ui_plan_w04`,
`test_ui_router`, `test_online_link_lifetime` pass; `native_abi_test.c` (`-std=c99 -pedantic -Werror`) passes. Analytics
compatibility: #123's `bb_stg_emit_classes.c` @ `74a13470` built unchanged with `-Werror`, emit 65/0, emit_hold 108/0,
emit_conc 51/0. e2e suites run only in CI (no local server).

CI on `44df926b` (push, attempt 1, all success):

| Workflow | Run | Result |
|---|---|---|
| phase03-w06-plan (Windows MSVC release + debug-asserts) | 48975687332 | success: 13/13 suites (guard 13), storage_emit 65/0, **storage_emit_conc 54/0, storage_emit_hold 108/0** on both |
| phase03-e2e (real servers) | 48975687352 | success: e2e_backend 174/0 (`reconcile: applied` branch this run), e2e_ui, e2e_sync_emit 9 steps / 0 failures |
| phase03-win-e2e (WinHTTP TLS) | 48975687443 | success: e2e_backend 174/0, 20 steps |
| phase03-build (MinGW release / debug-asserts / stubs) | 48975687345 | success: 183/183, 183/183, 76/76 |
| phase03-cr002-linux (gcc native strict; gcc ASan+UBSan) | 48975687414 | success / success |
| contracts-v1 push / PR | 48975687462 / 48975691454 | success / success |
| server-ci | 48975691427 | success |

cp3 / cp4 runs (48970641582/669/715, 48971839698/699) failed only on the two test-buffer diagnostics fixed in cp4 / cp5;
their e2e and win-e2e runs passed.

### 8.6 Not done (unchanged)

No public admission, no Native 1.7.0 issuance, no coordinated re-pin, no merge into main, no baseline promotion. The
Publishing and Analytics branches are not modified.
