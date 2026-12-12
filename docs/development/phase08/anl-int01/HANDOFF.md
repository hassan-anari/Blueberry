# PH08-ANL-INT01 — HANDOFF: canonical emission adoption and final presentation closure

**Disposition: READY-FOR-ANALYTICS-SHARED-EMISSION-ACCEPTANCE.** Not admitted, not merged, not promoted. The prerequisite
(BB-SYNC-I01 canonical sync, PR #119 checkpoint `d57530f8`) is still under independent acceptance; this branch prepares
the consumer integration only.

## 1. Exact prepared checkpoint

| | |
|---|---|
| PR | #123 (Draft), `phase08/anl-i01-analytics-workspace` → `phase03/integration` |
| Prepared executable | **`74a1347093772930f89d45f2423cfddb43c114e8`** |
| Canonical merge | `69ca53ed` (parents `cecdba66` I02 records, `d57530f8` BB-SYNC-I01 cp2) |
| Previous accepted executable | `cb8bfb7c` (QA02: calculations/provenance accepted; sync conditional on C-1) |
| Records | this commit (docs only, `[skip ci]`) |

## 2. Adoption delta

ADOPTION_DELTA.md (+ `ADOPTION_DELTA.storage.diff`). Summary: two class rows registered; the four interim checkpoint calls
and every module emission predicate removed; `bb_stg_anl_policy_write` unchanged; canonical files byte-identical to
`d57530f8`. F08 UI: `bb_shell_analytics.c` (empty states), `bb_shell_workspace.c` (sync line), `bb_uia_selftest_win32.c`
(enabled/read_only columns), EN/FA catalogues.

## 3. Test evidence

Head-exact CI on `74a13470` (push runs, attempt 1, all success):

| Run | Result |
|---|---|
| phase08-anl-i01 [48966929048](https://github.com/hassan-anari/Blueberry/actions/runs/48966929048) | Windows release + debug-asserts: 12/12 suites each (adds `test_storage_emit`), `test_ui_analytics_window` 39/0, 19 Win32 captures, 7 UIA walks, 25 headless captures; Linux ASan+UBSan 9/9; negative control FAILS as required (151/31); schema fixtures 17/17 |
| phase03-build 48966928997 | release 185/185, debug-asserts 185/185, stubs 76/76 |
| phase03-win-e2e 48966929050 | success |
| contracts-v1 48966928994 | success |

Suite counts (identical in release, debug-asserts and sanitizers where run): test_storage_anl 182/0, test_storage_emit 65/0,
test_storage_sync 151/0, test_storage_outbox 130/0, test_storage_stage 178/0, test_anl_metrics 162/0, test_ui_analytics
278/0, test_ui_router 392/0, test_ui_i18n 4975/0, test_ui_content 154/0, test_ui_content_bounds 1280/0,
test_ui_analytics_window 39/0 (Windows).

Artifacts (run 48966929048):

| Artifact | id | sha256 (zip) |
|---|---|---|
| `blueberry-anl-i01-win64-74a134709377` (unsigned engineering build, not a release) | 16614087695 | `594e8d0136fc32ac795a4f603678709110d7eb5f379d5a58a50780158b429289` |
| `blueberry-anl-i01-evidence-release-1` | 16613713225 | `4b6d6342325eb90452743db12b1ef5a9df0f302a7db232f8a99309a473c8826e` |
| `blueberry-anl-i01-evidence-debug-asserts-1` | 16613821869 | `27183cc29f2e036e01cef8892b7957c248f04c47181f69ea8deea3d402fd4e4b` |
| `blueberry-anl-i02-evidence-linux-sanitizers-1` | 16612739801 | `389e3f61c4e3b154de703bb75205524e83e7302e8140526fbd03f6212b85bd68` |

`blueberry.exe` sha256 `f6e2800002f54286b5a6d4c910d414cb7435d2c2026ce59797a08b31fb0c3f52`.

Committed excerpts: `evidence/ci/` (suite summaries, negative-control log and summary, AS evidence lines, F08 UIA values and
the two UIA walks), `evidence/linux-local/` (`INT01_NEGCTL.patch`, local negative-control log).

Local (Linux aarch64, zig clang 22 ASan+UBSan): the 13 focused suites above plus test_storage_batch 293/0 and
test_ui_plan_w06 320/0, all passing. A local full `ctest -j8` under sanitizers was not usable (load timeouts in unrelated
UI suites); phase03-build above is the full-suite authority.

## 4. Remaining dependency and limitations

1. **Prerequisite:** independent acceptance and promotion of BB-SYNC-I01 (#119, checkpoint `d57530f8`). Until then this is a
   prepared consumer, not an admission; then a targeted sync-admission delta check (QA02 C-1 §5) on this head.
2. **Baseline moved:** `phase03/integration` is now `3e6a2517` (PH06-MS-INT03 promoted 2026-12-12). PR #123 shows conflicts
   with it (`assets/i18n/{en,fa}.json`, `tests/ui/test_ui_router.c`; union-type). Per instruction I did not forward-integrate
   an intermediate baseline; forward integration happens once, onto the baseline that carries the promoted canonical sync.
3. UIA `read_only`: the CUI UIA provider answers ValuePattern.IsReadOnly = TRUE for every edit (typing goes through the
   keyboard/IME path), local and linked alike; the column records that actual value. Read-only state of the linked editor
   is evidenced by the disabled save/verify/new controls (IsEnabled 0), the status, and storage refusal (AS-02). A
   discriminating IsReadOnly needs a CUI provider change (out of scope).
4. A disabled button still exposes the Invoke pattern (CUI); Invoke on it is refused by the provider.
5. Owner decisions still open: ANL-CR-01/02 r2 acceptance (records/findings stay unadmitted), G-OWNER GUI gate. Artifacts
   unsigned; not a release. No live Insights, provider activation, contract admission, deployment or promotion.
