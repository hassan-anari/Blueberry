# BB-PRODUCT-INT05 — Final coordinated Native 1.7.0 integration

**Status: PREPARED — checkpoint `3dc527f3` accepted by the owner (2026-12-12). WAITING FOR: Publishing #120 final accepted
identity (`5977244c` is not final: its Publishing gates fail; not integrated), Semantic #132 final accepted D4 identity,
and the independent E-QA Native 1.7.0 pin correction.** All completed inputs are
merged and the 1.7.0 admission is implemented. No gate matrix has been run (instruction B). Not promoted.

Branch `integration/native-1.7.0-int05`, created from the exact promoted baseline
`829e4509701991bff978d1bd4fa7e8f94f33a032` (no force, no replay, no recreated package identity).

## 1. Merge provenance (genuine ancestry-preserving merges, first parent = integration line)

| # | Commit | Parents | Input |
|---|---|---|---|
| M1 | `fe69859fc84e8e8d89c9a112ff28fd16d0eee252` | `829e4509` + `416fc06f` | #119 Canonical Sync + PLAN-03 (exec `44df926b`, records `416fc06f`) |
| M2 | `b575665b3acbe728c6227c8dce82bcaab345ca44` | M1 + `9701cd90` | #121 Discovery (exec `a584f02b`, records `9701cd90`) |
| M3 | `b65f2a467bafd97e59231c01784d3455587ac951` | M2 + `9f1ca66f` | #123 Analytics (exec `74a13470`, records `9f1ca66f`) |
| M4 | `7d2689fe5cdc16ac1c6d5bc9c105e60f2432d08a` | M3 + `68251d25` | #129 Agent persistence (exec `8dc8bd93`, records `68251d25`; B-3 accepted under QA02) |
| M5 | `2019f2a5e1ccd48dedf08fcb29093cc4ccdf7636` | M4 + `7e50a32d` | #128 admission preparation records |
| A1 | `26d6338c2cb0e77b950c25c3ba52b53dba9930cd` | M5 | Native 1.7.0 admission (CONTRACT_DELTA_1_7_0.md) |
| R1 | this record | A1 | records [skip ci] |
| M6 | pending | — | #120 Publishing, final PH07-PUB-INT03 checkpoint only (`688ee431` / `720f08e9` / `5977244c` not substituted) |
| M7 | pending | — | #132 Semantic engineering closure incl. D4 (final accepted identity to be supplied; current draft head `fff5e8ef`, based on `829e4509`) |
| M8 | pending | — | independent E-QA pin correction (QA-owned commit, merged as supplied) |

Each input tip equals its stated records commit; each records commit's parent chain contains its stated executable.
#123 already contains #119's earlier checkpoint `d57530f8` (shared history, merged once).

## 2. Conflicts resolved (all union-type)

| File | Resolution |
|---|---|
| `src/ui/bb_router.c` | available list = baseline + DISC-01..03 + AGENT-01 + ANL-01..03 + PLAN-03 |
| `src/ui/bb_shell.c` | includes (plan, discovery), top-bar headers (plan, discovery), tab rail (Subtitle Studio row + DISC-03 detail), view dispatch (discovery, ANL-01..03), self-test client call |
| `src/ui/bb_uia_selftest_win32.c` | one `bb_uia_walk_start_full(hwnd, tsv, ext, invoke)`: UX03 bounds TSV (INT02), W06 Invoke-by-name (#119; #121 carries the same blob `d22ed39d`), #123 `enabled`/`read_only` columns before the name; `_ex`, `_invoke` and plain wrappers kept |
| `tests/ui/test_ui_router.c` | integrated list = 24 routes in the product configuration + engineering-module routes (INT04 shape) |
| `src/ui/CMakeLists.txt` | + `bb_shell_plan.c bb_plan.c bb_shell_discovery.c bb_discovery.c bb_shell_analytics.c bb_analytics.c` beside `bb_shell_nav.c` |
| `src/storage/CMakeLists.txt` | emission boundary + research sources; stubs: batch, emit, research, real pure key |
| `tests/ui/CMakeLists.txt` | `test_ui_product_nav` + `test_ui_plan_w06` |
| `assets/i18n/en.json`, `fa.json` | key-level union, no conflicting duplicate key; EN/FA parity 2518 / 2518 |

Auto-merged and checked: workflow trigger unions (`phase03-build`, `phase03-win-e2e`, `phase03-cr002-linux`,
`phase04-m1-r01` adds `test_agent_recovery` incl. ASan+LSan and negative controls), Agent recovery composition (#129 —
no textual conflict; `test_agent_recovery`, `test_ui_agent_recovery`, `test_agent_lifetime` pass locally), storage
emission registry.

## 3. Registry inventory (canonical emission boundary, `src/storage/bb_stg_emit_classes.c`)

| Registry | Row | Owner | Kind / rule |
|---|---|---|---|
| class | `performance_record` | PH08-ANL | document, schema `blueberry.performance_record.v1`, local-only |
| class | `analytics_findings` | PH08-ANL | document, schema `blueberry.analytics_findings.v1`, local-only |
| class | `publication_draft`, `publication_asset`, `publication_asset_unresolved` | PH07-PUB | pending M6 (CONSUMER_ADOPTION.md §2) |
| gate | `plan.s_w06_1` | PLAN-03 | plan members `horizon_kind`, `publishing_days`, `item_format`, `blocked_dates`, since 1.2.0, refusal `plan_schema_unsupported` |
| — | Discovery research | PH04-DISC | structurally local-only (own tables), no row |

No consumer-specific emission predicate remains: `bb_stg_anl_emission_check`, `BB_STG_ANL_LOCAL_ONLY_SQL`,
`BB_STG_PUB_EMIT_HOLD_SQL`, `BB_STG_LOCAL_ONLY_SQL("o.`/`("entity_head` absent from `src/` (re-checked after M6).

## 4. INT04 boundary preserved

`check_restricted_boundary.py workflows`: PASS (0 findings). No run-id package download and no package cache added; the
new workflows' `actions/cache` steps are toolchain caches of the allowlisted kind. INT04 acquisition workflows,
`stage_from_release.py`, `acquire_integrated_engineering.py` and `package-inventory.v1.json` byte-identical to `829e4509`.

## 5. Admission delta

See `docs/development/phase03/contracts/native-1.7.0/CONTRACT_DELTA_1_7_0.md` (12 functions, 3 structs, version 1.7.0,
step 10, S-W06-1) and `RELEASE_NOTES_1_7_0.md`. `bbf_asset_register`: `bb_stg_assets.c`, `bbf_storage_ext.h` identical
to `829e4509` at A1; to be re-verified on M6. Independent QA pin: `QA_PIN_HANDOFF_1_7_0.md` (7 new + 3 superseding
digests, domain advertisement 1.2.0), not modified by engineering.

## 6. Local verification (Linux x64 Debug, not a gate)

186 ctest: all pass except `test_file` (hard-link check on the sandbox's JuiceFS; `src/core` and `tests/core` identical
to the baseline) — the five UI/storage tests that timed out under `-j8` pass serially. Contract: native ABI fixture
`contract_version 1.7.0`, `validate.py --native-abi` 4613/0, transcript fixtures current, `contract_delta.py` 48/48 OK.
Push runs on A1 (contracts-v1 48998315196, server-ci 48998315230) are informational only.

## 7. Architecture policy carried (PR #31 comment 7655409679; Issue #105 comment 7655376728)

Lightweight core, modular acquisition, lazy initialization, existing Resource Admission / Job Center, bounded retention.
INT05 adds no engine, package, loader or admission code: `engines/`, `packaging/`, `src/packages`, the Media / Subtitle /
Director UI engine modules are byte-identical to `829e4509`. The only composition-root changes are #129's device-local
`agent-recovery` directory path (legitimate active-work recovery; no provider started) and #119's capability re-read at
sign-in / sync round / link / open (lightweight HTTP metadata when online; no engine). No eager engine loading, model
payload I/O, GPU context or resource lease is introduced at launch or workspace restore. #132 is checked against the
same rule on merge (Rules default; FP32 inactive at launch; no warmup; no silent substitution).

## 8. Proposed final gate matrix (head-exact, on the final candidate after M6)

INT04's 20: phase03-build, phase03-cr002-linux, phase03-e2e, phase03-win-e2e, phase03-w01-content, phase03-w03a-calendar,
phase03-w05-brand (push-only: trigger commit as in INT04), phase04-agent-ui, phase04-win-agent-e2e, phase04-m1-r01,
qa-phase03-backend-validation (after the QA pin), qa-phase04-agent-backend-validation, contracts-v1, server-ci,
phase05-director-studio, phase06-ma-i01, phase06-subtitle-studio, product-i01-integrated, ph09-pkg-release-access,
ph09-pkg-preserve. Plus the inputs' own suites: phase03-w06-plan, phase04-discovery-i01, phase08-anl-i01,
phase07-pub-i01. Semantic component gates affected by #132 (no repeat of accepted model benchmarks): phase06-subtitle
(engines/semantic component tests, Rules-only build, N2 probe) and, if the accepted identity carries the D4 pin,
phase06-semantic-int06-pin (component tests, services route, recovered exact runtime pin, boundary; push-only, so a
trigger-union / trigger-file commit as for w05). **25–26 workflows**, dispatched only once #120, #132 and the QA pin are
in the exact candidate; then a full artifact boundary re-scan (0 restricted bytes) and custody audit. Legacy Semantic
workflows retired by #132 are not re-added.
