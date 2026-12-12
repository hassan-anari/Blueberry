# Native contract 1.7.0 — coordinated additive admission (BB-PRODUCT-INT05)

Owner decisions: OD-1..OD-9 and DA-1..DA-8 as delivered with the BB-PRODUCT-INT05 instruction (2026-12-12), on the
prepared record `docs/development/phase03/contracts/admission04/ADMISSION04_RECORD.md` and
`DISCOVERY_ADMISSION_PACKAGE.md` §9 (PR #128 `7e50a32d`). Previous version: 1.6.0 (promoted, unchanged here).

**Status.** Implemented on the integration branch `integration/native-1.7.0-int05`. Formal completion = the single
controlled fast-forward of `phase03/integration` after the independent QA pin is reconciled and the final exact candidate
passes every applicable gate. Nothing is signed, issued, activated, released or merged to main.

## 1. Admission set (12 functions, 3 structs)

| Id | Function | Header | Implementation | Stub |
|---|---|---|---|---|
| N-14 | `bbf_content_create_staged_batch` | `include/bbf/bbf_content_batch.h` | `src/storage/bbf_content_batch.c`, `bb_stg_batch.c` | `bbf_content_batch_stub.c` |
| N-15 | `bbf_plan_approve` | idem | idem | idem |
| N-16 | `bbf_plan_approval_state_json` | idem | idem | idem |
| N-14 I02 | `bbf_board_snapshot_json`, `bbf_board_digest` | idem | idem | idem |
| R-1..R-6 | `bbf_research_create`, `_update`, `_delete`, `_get_json`, `_list_json`, `_history_json` | `include/bbf/bbf_storage_research.h` | `src/storage/bb_stg_research.c` | `bbf_storage_research_stub.c` |
| R-7 | `bbf_research_source_key` | idem | `bb_stg_research_key.c` (pure; compiled in both configurations, DA-5) | real function |

Structs (OD-1, A-C1/A-C2; identical on LP64 and LLP64, pinned by `tools/contracts/native_abi_test.c` and
`test_storage_batch` BA-ABI): `bbf_batch_expect` 32; `bbf_content_batch` 96 (`board_digest` @88, required);
`bbf_content_batch_result` 152 (`int64_t failed_index` @16, `plan_id` @24, `plan_ref` @64). Research adds no struct
(uses admitted `bbf_rev_ref` 88, DA-8).

Constants: `BBF_CONTENT_BATCH_MAX 200`, `BBF_BOARD_MAX 10000`, `BBF_BATCH_EXPECT_MAX 10500`; `BBF_STORAGE_SCHEMA_RESEARCH 10`,
`BBF_RESEARCH_KEY_MAX 2049`, `BBF_RESEARCH_PAGE_MAX 100`, `BBF_RESEARCH_PAGE_BYTES_MAX 1048576`,
`BBF_RESEARCH_CURSOR_MAX 96`. Engineering markers `BBF_CONTENT_BATCH_CANDIDATE` and `BBF_STORAGE_RESEARCH_PROPOSAL`
removed (no user). No `BBF_RESEARCH_HEADS_MAX` (OD-5: no permanent creation cap).

## 2. Decisions as applied

| Decision | Applied as |
|---|---|
| OD-1 | 5 PLAN-03 functions + 3 structs, `int64_t failed_index` |
| OD-2 | `domain.v1` 1.2.0, `compat.v1` 1.1.0: S-W06-1 only (PlanData `horizon_kind`, `publishing_days`, `item_format`, `blocked_dates`, x-since 1.2.0; extensible `blocked_dates[].kind`) |
| OD-3, DA-1..DA-8 | 7 research functions; L-B bounded keyset pages; delete without `bbf_rev_ref` (DA-2); duplicate id via `out_id` (DA-3); `identity_key` read-only envelope member (DA-4); real key in the stub (DA-5); minified storage vs JCS digest (DA-6); step 10 (DA-7); header mirrored, no new layout assert (DA-8) |
| OD-4 | workspace step 10 = `0010_research` fixed; next claimant takes 11 |
| OD-5 | all prepared bounds retained (10 000 board heads, 200 / 500, 10 500 expected heads, 64 blocked ranges, span ≤ 366, note ≤ 200; research 200 sources/session, 20 sources/finding, 20 tags, URL ≤ 2048; pages 100 items / 1 MiB) |
| OD-6 | version-gated plan emission (`BB_STG_EMIT_GATES` row `plan.s_w06_1`, refusal `plan_schema_unsupported`, push hold `version_gated`); research local-only (own tables, never `entity_head`, never outbox); Analytics local-only rows; Publishing rows on its adoption |
| OD-7 | one engineering pin transition (`CONTRACT_DELTA_P1_P2.sha256`, 48 files); independent QA pin handed off, not modified (`QA_PIN_HANDOFF_1_7_0.md`) |
| OD-8 | 200 / 500 retained; test hook only under `BB_STG_TEST_HOOKS` |
| OD-9 | `BBF_CONTRACT_VERSION` "1.7.0", minor 7 |

## 3. Unchanged (verified)

- `BBF_STORAGE_SYNC_ABI` 1, `bbf_rev_ref`, module ABI 1, core API 1, `BBF_INTEROP_ABI` 1, every 1.5.0 layout (G-2 guard
  now pins 1.5..1.7 with identical values), every 1.6.0 prototype, struct, status value and admitted behaviour.
- `bbf_asset_register`: `src/storage/bb_stg_assets.c` and `include/bbf/bbf_storage_ext.h` byte-identical to `829e4509`
  before Publishing; re-verified after the Publishing merge (INT05 record §5).
- No new `DocumentKind`, no research wire `EntityKind`, no server (Alembic) migration, no linked plan approval
  (`linked_approval_unavailable`), no provider activation, no online publishing.
- PUB-CR-01/02 and ANL-CR-01/02 remain unadmitted future proposals; Publishing and Analytics stay local product
  functionality.
- Accepted DLL-13 diagnostic disposition (cr002-linux ASan) unchanged; gated product capabilities unchanged.

## 4. Files of the delta (admission commit)

Headers `bbf_contract.h`, `bbf_content_batch.h`, `bbf_storage_research.h` (status text; no API change). Mirrors
`contracts/v1/native/bbf_content_batch.h`, `bbf_storage_research.h` (byte-identical, `test_native_mirror_*`). Tooling
`native_abi_test.c`, `native_abi_1_5.c`, `validate.py`. Storage comments `bb_stg_migrate.c`, `m0010_research.h`,
`bb_stg_batch.h`. Tests `test_status.c`, `qa_cr003.c` AB-01, `tests/contract/CMakeLists.txt`. Pin
`CONTRACT_DELTA_P1_P2.sha256`, `server/scripts/contract_delta.py` (docstring). Schema files of S-W06-1 arrive unchanged
from #119 (`domain.v1.json` 377cd4eb…, `compat.v1.json` 61dda17a…, examples and compat cases).
