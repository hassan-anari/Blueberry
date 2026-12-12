# PH03-W06-I03 — Plan contract compatibility (S-W06-1): record

**Executable head `8ad071c915253326a6d0a38a61d05ac9319ce1ab`** (branch `phase03/plan-builder-w06`, Draft PR #119), one
commit on top of the I02 records head `66d4587c` (I02 executable `257794d3`).

Input: QA02 final admission verdict (ACCEPTED, S-W06-1 conditional on AC-1..AC-4; observations O-1, O-2). This iteration
implements exactly those amendments. Native contract 1.6.0 / 1.5.0 untouched; N-14..N-16 and S-W06-1 stay separately
tracked candidates.

**Not admitted, not promoted.** Nothing in this iteration admits N-14..N-16 or S-W06-1, changes the frozen native 1.6.0
ABI, promotes an artifact or merges PR #119.

## AC mapping

| AC | Change | Evidence |
|---|---|---|
| AC-1 schema + server on one head | `contracts/v1/schemas/domain.v1.json` 1.1.0 → **1.2.0**: `PlanData` gains `horizon_kind`, `publishing_days` (uniqueItems), `blocked_dates` (≤ 64), `item_format`, each `x-since: 1.2.0`, optional. *(Corrected by BB-SYNC-I01, ADMISSION04 A-R1: this line previously named the members `horizon_days` and `format`; the schema, code and emission gate always used `horizon_kind` / `item_format`.)* `contracts/v1/policy/compat.v1.json` 1.1.0 (new extensible enum). Valid example `entity-plan-builder.json`; invalid `entity-plan-blocked-reversed.json`, `entity-plan-blocked-span.json`, `entity-plan-days-duplicate.json`; compat fixtures in `fixtures/compat/cases.json`; semantic rule in `tools/contracts/contractlib.py`. Server advertises domain 1.2.0; server-ci contract pin re-pinned (`CONTRACT_DELTA_P1_P2.sha256`, `server/scripts/contract_delta.py`). | contracts-v1 (PR) 4050/0, 13 checks; server-ci 203 passed / 1 skipped incl. `test_capabilities_advertise_domain_1_2`, `test_plan03_members_accepted_and_kept_verbatim`, `test_plan03_members_through_direct_rest`, `test_schema_bounds` |
| AC-2 native emission gate | `bb_plan_emit_check` → `plan_schema_unsupported` (EN/FA) when a linked store's recorded server domain version is missing or < 1.2.0: PLAN-03 refuses Save/Apply of the four members, nothing written or queued, settings kept. `sync.server.domain_version` recorded from capabilities (`bbf_app_online.c`). `bb_stg_plan_link_gate` in `bb_sync_link` refuses to link a workspace holding a never-synced PLAN-03 plan under the same condition. | `test_storage_batch` BA-18 (absent / empty / 1.1.0 / 1.1.9 / `1.2` / `v1.2.0` / `1.2.0-rc1` refused; 1.2.0 linked + op queued; controls); `test_ui_plan_w06` P14 (old / unknown version refused EN/FA, 1.2.0 accepted, reconnect 1.2.0 → 1.1.0 refused → 1.3.0 accepted) |
| AC-3 extensible kind | `blocked_dates[].kind` is the six-value enum in `compat.v1.json` `extensible_enums` (fallback `other`); `bb_blk_kind_stored_ok` aligned with the reader `token_pattern` `^[a-z][a-z0-9_.]{0,63}$` (allows `.`). Verbatim preservation unchanged. | server `test_reader_profile_keeps_unknown_blocked_kind`; P13 unchanged and green |
| AC-4 server structural rules | `server/blueberry_server/domain.py` `plan_structural_errors`: `blocked_range_reversed` (end < start), `blocked_range_too_long` (> 366 days); ≤ 64 ranges and unique `publishing_days` through the schema. | `server/tests/test_w06_plan_schema.py` 7/7 (`test_structural_rules_blocked_ranges`, `test_structural_rule_unit`, …) |
| O-1 | `BATCH_ADMISSION_PROPOSAL.md` (W06-I01 folder): I03 banner, §4 kind, §5 counts corrected, §6 D-B1 order corrected, §7 I03 inventory. | records |
| O-2 | `include/bbf/bbf_content_batch.h` (candidate, not admitted): `BBF_BATCH_EXPECT_MAX` = 10 500 + admitted-layout note (I02 layout only). P15: exactly 10 000 heads through `bb_plan_apply` with the full 10 000-head diagnostic inventory; afterwards permanently `board_too_large` (tombstones counted). | `test_ui_plan_w06` P15 |

## CI on the exact head `8ad071c9`

| Workflow | Run | Result |
|---|---|---|
| phase03-w06-plan (dedicated Windows) | [48819508747](https://github.com/hassan-anari/Blueberry/actions/runs/48819508747) | success. release and debug-asserts, 8/8 suites each: test_storage_batch **259/259**, test_ui_plan_w06 **319/319**, test_ui_plan_w06_window 23/23 (UIA `invoked[Apply plan]=OK`, `invoked[Open Reel for Sat 12 Dec]=OK`), test_ui_plan_w04 132/132, test_ui_plan_w04_window 63/63, test_storage_policy_api 36/36, test_ui_router 348/348, test_ui_i18n 3889/3889 |
| phase03-cr002-linux (sanitizer gate) | [48819508884](https://github.com/hassan-anari/Blueberry/actions/runs/48819508884) | success. ASan+UBSan 153/154: the sole failure is the pre-existing `qa_dll` DLL-13 G-4 diagnostic, `dll13_classification=SANITIZER-DIAGNOSTIC` by the gate (negative controls REFUSED as expected); test_storage_batch 259/259, test_ui_plan_w06 319/319 under sanitizers. gcc native strict (`BB_WERROR=ON`) **154/154** |
| phase03-build | [48819508715](https://github.com/hassan-anari/Blueberry/actions/runs/48819508715) | success. release 161/161, debug-asserts 161/161, stubs 67/67 |
| phase03-win-e2e | [48819508753](https://github.com/hassan-anari/Blueberry/actions/runs/48819508753) | success. test_e2e_backend 111/111, test_e2e_ui 81/81 |
| server-ci (pull_request) | [48819518902](https://github.com/hassan-anari/Blueberry/actions/runs/48819518902) | success. compose + test: 203 passed, 1 skipped (junit 204), incl. the 7 `test_w06_plan_schema` tests; contract_delta pin OK |
| contracts-v1 (pull_request) | [48819519047](https://github.com/hassan-anari/Blueberry/actions/runs/48819519047) | success. native ABI fixture Linux (executed) + Windows (cross-compiled); contract v1 **4050 assertions, 0 failed, 13 checks** |
| contracts-v1 (push) | [48819508773](https://github.com/hassan-anari/Blueberry/actions/runs/48819508773) | **cancelled, infra**: attempts 1 and 2 both hit the job's 15-minute `timeout-minutes` inside the Toolchain step (`apt-get install gcc-mingw-w64-x86-64`); validation steps never ran. The identical workflow on the same SHA (pull_request run above) passed every step. One re-run used as allowed. |

Artifacts (Actions API digests): `blueberry-w06-win64-8ad071c91525` sha256:47ac6ae75608f35fc99765e6936e81caccd0f2e54ca0e3641bdbbfd6da34a668;
`blueberry-w06-evidence-release-1` sha256:6ceba108a5972869e265d0a2ca4242301f8e24b4bb8a00d82356a44bbcc9a71a;
`blueberry-w06-evidence-debug-asserts-1` sha256:b9b69374ecc926a383b281ecf4850c04b8ab2ab8e7403c20510a68ae9e2b97f0;
`cr002-linux-sanitizers-1` sha256:089dde46c43b3464c84408b4fb098e3b2e4ee132f5cbe409cf11388258376b07;
`cr002-linux-native-1` sha256:9b51696508d813192cb7b246da84f60d30d206a1505527edfdf9a8a36b1dbb59;
`server-ci-evidence` sha256:caa1b88c0ebf6d4ae41c332d09b23eb0fd663b505cb9cb7ca305f05a8b7be93b;
`contracts-v1-report` sha256:5c5a3830fca63d492f0b98e850ea27d58182540c72dce8f5e7c6c28761ca5f10.

## Local verification before the commit
- Linux aarch64, zig cc (clang 22), `BB_ASSERTS=ON BB_FAULT_INJECTION=ON`: test_storage_batch 259/259, test_ui_plan_w06
  319/319; `tools/contracts/validate.py` pass; server `test_w06_plan_schema.py` 7/7.
- gcc 14.2 with the CI's strict flags (`-std=c99 -Wall -Wextra -Wpedantic -Wno-unused-parameter -Wshadow
  -Wstrict-prototypes -Wmissing-prototypes -Wformat=2 -Werror`; tests `-Wall -Wextra -Wno-unused-parameter -Werror`) on
  every changed C source and every source including a changed header, at -O0, -O2 and with ASan+UBSan: 0 diagnostics.
  `native_abi_test` C99 pedantic -Werror: clean. No source fix was needed.

## Caveats
- `bbf_sync_link` now refuses to link a workspace holding a never-synced PLAN-03 plan when the server's domain version is
  missing or older than 1.2.0. The ABI is unchanged (existing error path and codes).
- The server-ci contract pin (`CONTRACT_DELTA_P1_P2.sha256`) was re-pinned for domain 1.2.0 / compat 1.1.0 and needs
  owner acknowledgement.
- The `server/qa_validation` copy still pins domain 1.1.0; QA must re-pin it at admission.
- The recorded server domain version (`sync.server.domain_version`) can be stale after a workspace switch until the next
  capabilities read; it fails closed (refuses) when none was recorded.

## Remaining owner obligations (unchanged, not engineering blockers)
D-B1 (separate additive transition after 1.6.0), D-B2 (S-W06-1 per AC-1..AC-4), D-B3 (confirm 10 000, tombstone
permanence), D-B4, D-B5, W-5 (OD-PL-04), G-OWNER physical test, O-1..O-7, schema 9 / m0009.
