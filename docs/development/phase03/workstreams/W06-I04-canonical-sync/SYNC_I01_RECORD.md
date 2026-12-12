# BB-SYNC-I01 — Canonical emission boundary and PLAN-03 closure (record)

Status: **READY-FOR-CANONICAL-SYNC-AND-PLAN-ADMISSION** (engineering; nothing admitted, merged, promoted, re-pinned by QA
or deployed). Native 1.7.0 is not admitted; `BBF_CONTRACT_VERSION` stays 1.6.0. Inputs: ADMISSION04 record
(`7f62c014`, PR #128) §A, §B.4, §B.9; #119 exec `8ad071c9`, records `e690237f`; promoted baseline `3c5b00ea`.

## 1. Integration checkpoint

| | |
|---|---|
| Branch | `phase03/plan-builder-w06` (PR #119) |
| Forward integration | merge `98ead42cd952e3e108495e13a63fe79402c6afee` of `3c5b00ea` (Native 1.6.0 + Director) into `e690237f` |
| Executable checkpoint | **`d57530f8a539dfb3b06c33396330055c790cf7e0`** (cp2; source tree identical to cp1 `4de7c2da572ac257f60e435ff04014793d813290`, cp2 changes only the phase03-w06-plan suite-count guard 8 → 11) — immutable consumer integration point |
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

[CONSUMER_ADOPTION.md](CONSUMER_ADOPTION.md): exact class rows and deletions for Publishing #120 (`bb431339`) and
Analytics #123 (`cb8bfb7c`, closes AN-D1 on adoption). Neither branch is merged into #119. `local_only` stays reserved;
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
