# PH04-DISC-I01 / PH04-DISC-INT01 — Discovery Workspace and Research Foundation — HANDOFF

Status: **READY-FOR-DISCOVERY-FINAL-ADMISSION** (engineering candidate on the promoted baseline). Branch
`phase04/discovery-i01`, Draft PR #121 to `phase03/integration`. Not merged, not promoted, no production activation,
no provider activation, research API **not admitted** (PROPOSED), migration step 10 **provisional**.

| Item | Value |
|---|---|
| Functional foundation | accepted on `d623304d69c9a73a586350e3f49fe9d654db7102` (records `ee0bc22d`), [PR #121 comment 7623748332](https://github.com/hassan-anari/Blueberry/pull/121#issuecomment-7623748332); not reopened |
| Promoted baseline integrated | `phase03/integration` @ **`3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb`** (PH05-DS-INT03: Native 1.6.0 + Director, on top of BB-PLAN-BRAND-INT01 `33631e17`: W04 Board/Content Detail + W05 Brand Profile); branch is 0 behind (checked 2026-12-11 20:48 +0330) |
| **Final executable source SHA** | **`e6953cc61aaf55761d12f1d6757baeef0200aa4d`** |
| Final Discovery CI | run [48830404732](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732) — success (4/4 jobs) |
| Later commits | docs only (this HANDOFF, PLAN, INTERFACE_DELTA) — no executable change after `e6953cc6` |
| Plan / interface | [PLAN.md](PLAN.md) · [INTERFACE_DELTA.md](INTERFACE_DELTA.md) |

## Commits of PH04-DISC-INT01 (oldest first, fast-forward, no force-push)

| SHA | Content |
|---|---|
| `72901a84f5711dcce8b7c9e9d654ab67c82cc3b3` | merge of `33631e17` into `ee0bc22d` (parents `ee0bc22d`, `33631e17`); the 5 recorded conflicts resolved as the union, nothing else decided `[skip ci]` |
| `64fab41acc33f0c69ab5ce2ae4919882a502d5b0` | B-2 records + RS-X restore regression; C-1 race test; C-2 source key; C-3 metrics; C-4 evidence fields; C-7 archived-brand parity; O-1 / O-3 / O-4; workflow requires the W04/W05/storage suites by name — CI run [48817385553](https://github.com/hassan-anari/Blueberry/actions/runs/48817385553) success 4/4 |
| `0d9c196b7b0bc502fa032933898dd6382e01244f` | O-3 completed: the 48817385553 FA capture still showed `jangal.gard@` (CUI bidi treats isolates as boundary-neutral); the run is now bounded by LRMs inside the isolate — CI run [48823508332](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332) success 4/4 |
| `57f69094fa330a51cb8a994666e64b16cb8e7acb` | records for `0d9c196b` `[skip ci]` (docs only) |
| `e6953cc61aaf55761d12f1d6757baeef0200aa4d` | second forward integration: merge of `3c5b00ea` (parents `57f69094`, `3c5b00ea`; `phase03/integration` moved at 19:21 +0330 while the first integration was being verified); 3 textual conflicts resolved as the union — CI run [48830404732](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732) success 4/4 |

### A — B-1 closed: forward integration (two steps)

Step 1, `33631e17`. Conflicts (as QA recorded, resolved as the union): `src/storage/CMakeLists.txt` (real + stub lists),
`src/ui/CMakeLists.txt` (`bb_ui` sources), `src/ui/bb_router.c` (available set), `src/ui/bb_shell.c` (header actions in
one block for Content, Calendar, Brand, Discovery; view dispatch `BRAND-01`, `AUTH-04`, then Discovery),
`tests/ui/test_ui_router.c` (integrated list). Everything else auto-merged; EN/FA JSON merged without duplicate keys.

Step 2, `3c5b00ea` (Native 1.6.0 + Director, `BBF_CONTRACT_VERSION` 1.6.0). Conflicts resolved as the union:
`src/storage/CMakeLists.txt` (N-1..N-13 public forms and stubs + research sources), `src/ui/bb_shell.c` and
`src/ui/bb_shell_priv.h` (W06 `bb_shell_selftest_invokes` **and** Director `bb_shell_selftest_observe`). `3c5b00ea`
touches no migration, no `bb_uia_selftest_win32.c`, no `bb_content.{c,h}`; DIR-03 is available only in the
`BB_ENG_DIRECTOR_STUDIO` engineering configuration (default OFF). The merged tree was compared file by file with the
local merge result (identical). Detail: INTERFACE_DELTA §5.

All checks below are on the final integrated executable `e6953cc6` (run 48830404732).

| Check on the integrated tree | Result |
|---|---|
| Route inventory | `test_ui_router` 390/0: exactly **20** available routes = HOME-01, SET-01, SET-02, SET-05, OV-02, OV-03, OV-05, AUTH-01..03, PLAN-01, PLAN-04, PLAN-02, AGENT-01, BRAND-01, AUTH-04, DISC-01..03, LIB-01; PLAN-03, BRAND-02/04 still not implemented |
| Brief handoff | `bb_brief_find` / `bb_brief_save` / `bb_content_list_json` unchanged on `33631e17`; DT-09 (`test_ui_discovery` 205/0) and the real-window DW-U run: brief on the linked content item, topic/hook/audience/cta filled, `brief_refs_https=2 brief_refs_http=0` |
| Brand Profile linkage | Discovery binds to the `brand` entity / `bbf_scope` only, does not read BRAND-01; `test_ui_brand` 214/0, `test_ui_brand_bounds` 346/0, `test_ui_brand_window` 29/0 (BRAND-01 UIA walks 2/2 PASS) on the same tree |
| Planning (W04) | `test_ui_plan_w04` 132/0, `test_ui_plan_w04_window` 63/0 (UIA walks 3/3), `test_ui_content` 154/0, `test_ui_content_bounds`, `test_storage_policy_api` 36/0 |
| Storage regression | `test_storage_research` 323/0, `test_storage_revision` 217/0, `test_qa_w02_r01r02` 56/0, `test_storage_migrate` 92/0, storage label 27/27 under ASan+UBSan |
| Shared UIA mechanism | one mechanism: W06's `bb_uia_selftest_win32.c` (adopted byte-identical) drives the Discovery, W01, W03-A, W04 and W05 window tests and the shipped self-test (17/17 UIA walks); the Director self-test observers sit beside it in the same loop; W06 itself is still unpromoted |

### B — B-2 closed: restore consequence

- INTERFACE_DELTA §7 and the `m0010_research.h` comment corrected: restoring the pre-migration backup returns the
  **whole workspace database to the backup instant**; every write after the 9 → 10 upgrade is reverted (briefs,
  including Discovery handoff briefs; content; Brand Profile; calendar; settings; sync outbox; research).
- Recovery path documented: the verified `pre-restore-<ms>.db` snapshot `bbf_store_restore` writes before replacing
  the live database; restoring it returns the post-upgrade state exactly.
- Regression RS-X `test_restore_consequence` (all four jobs): after the upgrade a handoff-shaped brief, a content
  edit, a new content item and research records are written; pre-migration restore → schema 9 with all of them
  reverted; pre-restore snapshot restore → schema 10 with identical rev + sha256; a second `pre-restore` snapshot kept.
- Recovery subsystem unchanged.

### C — finite improvements

| Item | Change | Evidence |
|---|---|---|
| C-1 concurrent duplicate creation | two threads, own store handles, same page in two spellings, 12 rounds | RS-X race: 12/12 one OK + one CONFLICT carrying the winner's `out_id`; one live source and one revision per key |
| C-2 URL identity | only established equivalences (RFC 3986 everywhere; `www.`/`m.`, scheme fold, fragment, trailing slash and share tags only on named platforms); fragments, the other scheme's port, scheme and subdomains kept elsewhere; `si` only on YouTube/Spotify; IPv6 literal accepted; key carries its scheme | RS-I `test_keys`: 21 vectors, 6 keep-apart pairs (`#/post/1`≠`#/post/2`, http≠https, `http://h:443`≠`https://h`, `m.me`≠`me`, `/a/`≠`/a`, `si=1`≠`si=2`), 13 refusals; INTERFACE_DELTA §3 table |
| C-3 missing metrics | card shows views/likes (— when absent) plus every other entered metric; "user entered on" / basis line counts any metric | DISC-02 card, DISC-03 basis line (`any_metric`) |
| C-4 evidence fields | `dw_result.txt`: `… source_rev=2 source_verification=user_verified source_basis=user_provided` | release evidence `ui-window-disc/dw_result.txt` |
| C-7 archived brand | existing rule documented: `archived_at` is a brand attribute, not an authority boundary; no archive action exists; Discovery behaves like Content/Brand Profile | INTERFACE_DELTA §4; RS-AB parity test |
| O-1 plural | `disc.sub_session_one`, `disc.sub_ref_one`, `disc.sub_library_one`, `disc.results_local_one` (EN singular; FA keeps the singular noun) | `test_ui_i18n` 4441/0 (EN/FA parity) |
| O-3 handle in RTL | Discovery `ltr()`: LRM-bounded isolate on the card author line and the DISC-03 Author fact | FA DISC-02 window capture shows `@jangal.gard` |
| O-4 Persian separator | Discovery `num()`: with Persian digits the group separator is U+066C (`۱۸۲٬۴۰۰`); shared formatter unchanged | FA captures |

## Deliverable and evidence (separate artifacts, run 48830404732, each with its own SHA256SUMS)

| Kind | Artifact | Artifact zip digest | Notes |
|---|---|---|---|
| **Portable Windows x64 build (unsigned, engineering)** | [`blueberry-disc-i01-win64-e6953cc61aaf`](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732/artifacts/16548336558) (id 16548336558) | `sha256:536d58b8b2b2088c5826c488d3839ef5b1c16124943b5f8ad2aafec1a7eb8f50` | `blueberry.exe` SHA-256 **`4995ebfdfe99330a73fac6ba691ed48bbbe89201c99bd2918f092567f036a764`**; exe + BUILD_CONFIG + ENGINEERING_BUILD.txt + licenses/ + SHA256SUMS only (re-verified after download); `--version`: `blueberry 0.2.0-ph02.dev contract=1.6.0 core_api=1 module_abi=1 platform=windows-x64 channel=engineering source=e6953cc61aaf55761d12f1d6757baeef0200aa4d` |
| Evidence Windows release | [`blueberry-disc-i01-evidence-win64-release-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732/artifacts/16548071739) (id 16548071739) | `sha256:7c1e9c04e231b25e2dd6fd0e6f033c52241f3a64535cdd34daeafc83a5ab2800` | inner `SHA256SUMS.txt` (711 files, re-verified) SHA-256 `62796c325112f2042255c01bb2c4f54bba17fdadc1e27c5c5b05290430c16559`; `runnable_exe.sha256` = the exe above; `ui-window-disc/` 46 PNG + UIA TSVs + `dw_result.txt`; `ui/DISC_*.png` 39 |
| Evidence Windows debug-asserts | [`blueberry-disc-i01-evidence-win64-debug-asserts-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732/artifacts/16551505786) (id 16551505786) | `sha256:79c5bb88386afbf9dc51464afec45336ce1af0402be2ca4d63ee4153d3368dde` | same layout, asserts + fault injection |
| Evidence Linux native | [`blueberry-disc-i01-evidence-linux-native-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732/artifacts/16548350118) (id 16548350118) | `sha256:52dcc80f051360c0b9d227b9c07b39cb777f0057c231d2dc2c1a3664237cbe5a` | full ctest log + junit, 39 headless captures |
| Evidence Linux ASan+UBSan | [`blueberry-disc-i01-evidence-linux-asan-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732/artifacts/16546858730) (id 16546858730) | `sha256:a8ced2c1add157a07f138528131f4a01fa219091b5feff50bf2bd258e3a2f54d` | storage label + Discovery/Content/Router/i18n/Brand/W04 UI suites |

`dw_result.txt`: `brief_refs_https=2 brief_refs_http=0 session_revisions=6 archived_at=5 last_open=1 source_rev=2
source_verification=user_verified source_basis=user_provided`. Artifacts expire after 30 days (GitHub retention).
Run 48823508332 (`0d9c196b`, on `33631e17`) and its artifacts remain the evidence of the first integration step.

## Results on `e6953cc6` (run 48830404732)

| Job | Result |
|---|---|
| [Linux x64 gcc native, full regression](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732/job/150142948444) | **PASS** 171/171 non-heavy suites, 0 skipped |
| [Linux x64 gcc ASan+UBSan](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732/job/150142947508) | **PASS** storage label 27/27 + `test_ui_{discovery,content,content_bounds,router,i18n,brand,brand_bounds,plan_w04}` 8/8, no sanitizer report |
| [Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732/job/150142948476) | **PASS** 179/179, 0 skipped; smoke `--version` (contract=1.6.0); shipped self-test 55/55 shots, 17/17 UIA walks |
| [Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48830404732/job/150142948055) | **PASS** 179/179, 0 skipped |

Key suites (identical across the configurations that run them): `test_storage_research` 323/0, `test_ui_discovery`
205/0, `test_ui_discovery_window` 35/0, `test_ui_router` 390/0, `test_ui_i18n` 4781/0, `test_ui_brand` 214/0,
`test_ui_brand_bounds` 346/0, `test_ui_brand_window` 29/0, `test_ui_plan_w04` 132/0, `test_ui_plan_w04_window` 63/0,
`test_ui_content` 154/0, `test_storage_revision` 217/0, `test_qa_w02_r01r02` 56/0, `test_storage_policy_api` 36/0,
`test_storage_migrate` 92/0.

Real Win32 Discovery window (`test_ui_discovery_window`, release and debug-asserts): 46/46 frames (DISC-01/02/03
× EN/FA × dark/light × 1600×1000, 1280×800, 1280×720 + collapsed sidebar + 8 interaction frames), UIA walks 11/11
with every focusable element named, Invokes 5/5 OK (`Prepare brief`, `Apply to brief`, `Archive`, `بازگشایی`,
`Mark verified`), `real_storage=1 fixture=0 provider=none network=none`. CI DPI 100 % only.

Other workflows on `e6953cc6`, all **success**: phase03-build
[48830416476](https://github.com/hassan-anari/Blueberry/actions/runs/48830416476), phase03-win-e2e
[48830416653](https://github.com/hassan-anari/Blueberry/actions/runs/48830416653), phase03-e2e
[48830417305](https://github.com/hassan-anari/Blueberry/actions/runs/48830417305), server-ci
[48830417007](https://github.com/hassan-anari/Blueberry/actions/runs/48830417007), qa-phase03-backend-validation
[48830417285](https://github.com/hassan-anari/Blueberry/actions/runs/48830417285), contracts-v1
[48830416784](https://github.com/hassan-anari/Blueberry/actions/runs/48830416784) /
[48830404655](https://github.com/hassan-anari/Blueberry/actions/runs/48830404655).

## Unchanged and still true

- Functional boundaries accepted on `d623304d` (persistence, workspace/brand isolation, exact-base handoff, authority,
  provenance, tombstones, local-only/no outbox) — Discovery code changed only for C-2, C-3, O-1, O-3, O-4.
- G01: live research modes and sources unavailable with the reason in EN and FA; storage refuses any basis other than
  `user_provided`; no fetch, scrape, provider, network or live data.
- Research API (`bbf_storage_research.h`, `blueberry.research.*.v1`) PROPOSED, not admitted; step 10 provisional
  (`33631e17` and `3c5b00ea` end at step 9; no other open PR claims step 10). The native contract on the baseline is
  now 1.6.0; the research header is not part of it.

## Remaining observations (non-blocking, preserved)

- C-5 UIA walk TSVs record G01 "disabled" as `focusable=0`; no explicit IsEnabled column (the TSV writer is the shared
  W06 file, kept byte-identical).
- C-6 handoff preview says research is local; once linked-workspace authority lands, state that the brief is synced.
- Admission points from QA: `delete` returns no `bbf_rev_ref`; `create` reports a duplicate's id via `out_id`;
  `list_json` unpaged; `identity_key` exposed in the envelope; stub `bbf_research_source_key` NOT_IMPLEMENTED although pure;
  data stored as minified `json()` (digest over JCS).
- Adding a platform or tracking parameter to the C-2 lists is an owner decision (INTERFACE_DELTA §3).
- O-2 window-test harness sidebar reads "Untitled workspace / Untitled brand" (harness, not Discovery).
- O-5 DISC-03 Provenance "Link" value ~3 px left of the other values.
- 125 % / 150 % DPI and physical monitors not exercised (G-OWNER).

## Exact commands

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_WERROR=ON -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON
cmake --build build -j4
ctest --test-dir build --output-on-failure -LE heavy
ctest --test-dir build -R '^test_(storage_research|ui_discovery|ui_discovery_window|ui_router|ui_brand.*|ui_plan_w04.*)$' -V
```
CI: `.github/workflows/phase04-discovery-i01.yml` (push to this branch, or workflow_dispatch with `ref`).

## Next action (owner)

Final admission decision on `e6953cc6`. At the coordinated contract change: admit or amend `bbf_storage_research.h` /
`blueberry.research.*.v1` and fix the step number. No merge, promotion or provider activation until approved.
