# PH04-DISC-I01 / PH04-DISC-INT01 — Discovery Workspace and Research Foundation — HANDOFF

Status: **READY-FOR-DISCOVERY-FINAL-ADMISSION** (engineering candidate on the promoted baseline). Branch
`phase04/discovery-i01`, Draft PR #121 to `phase03/integration`. Not merged, not promoted, no production activation,
no provider activation, research API **not admitted** (PROPOSED), migration step 10 **provisional**.

| Item | Value |
|---|---|
| Functional foundation | accepted on `d623304d69c9a73a586350e3f49fe9d654db7102` (records `ee0bc22d`), [PR #121 comment 7623748332](https://github.com/hassan-anari/Blueberry/pull/121#issuecomment-7623748332); not reopened |
| Promoted baseline integrated | `phase03/integration` @ **`33631e176d03702f22b77a5499a60167804af8bd`** (BB-PLAN-BRAND-INT01: W04 Board/Content Detail + W05 Brand Profile); branch is 0 behind |
| **Final executable source SHA** | **`0d9c196b7b0bc502fa032933898dd6382e01244f`** |
| Final Discovery CI | run [48823508332](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332) — success (4/4 jobs) |
| Later commits | docs only (this HANDOFF, PLAN, INTERFACE_DELTA) — no executable change after `0d9c196b` |
| Plan / interface | [PLAN.md](PLAN.md) · [INTERFACE_DELTA.md](INTERFACE_DELTA.md) |

## Commits of PH04-DISC-INT01 (oldest first, fast-forward, no force-push)

| SHA | Content |
|---|---|
| `72901a84f5711dcce8b7c9e9d654ab67c82cc3b3` | merge of `33631e17` into `ee0bc22d` (parents `ee0bc22d`, `33631e17`); the 5 recorded conflicts resolved as the union, nothing else decided `[skip ci]` |
| `64fab41acc33f0c69ab5ce2ae4919882a502d5b0` | B-2 records + RS-X restore regression; C-1 race test; C-2 source key; C-3 metrics; C-4 evidence fields; C-7 archived-brand parity; O-1 / O-3 / O-4; workflow requires the W04/W05/storage suites by name — CI run [48817385553](https://github.com/hassan-anari/Blueberry/actions/runs/48817385553) success 4/4 |
| `0d9c196b7b0bc502fa032933898dd6382e01244f` | O-3 completed: the 48817385553 FA capture still showed `jangal.gard@` (CUI bidi treats isolates as boundary-neutral); the run is now bounded by LRMs inside the isolate — CI run [48823508332](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332) success 4/4 |

### A — B-1 closed: forward integration

Conflicts (as QA recorded, resolved as the union): `src/storage/CMakeLists.txt` (real + stub lists),
`src/ui/CMakeLists.txt` (`bb_ui` sources), `src/ui/bb_router.c` (available set), `src/ui/bb_shell.c` (header actions in
one block for Content, Calendar, Brand, Discovery; view dispatch `BRAND-01`, `AUTH-04`, then Discovery),
`tests/ui/test_ui_router.c` (integrated list). Everything else auto-merged; EN/FA JSON merged without duplicate keys.

| Check on the integrated tree | Result |
|---|---|
| Route inventory | `test_ui_router` 390/0: exactly **20** available routes = HOME-01, SET-01, SET-02, SET-05, OV-02, OV-03, OV-05, AUTH-01..03, PLAN-01, PLAN-04, PLAN-02, AGENT-01, BRAND-01, AUTH-04, DISC-01..03, LIB-01; PLAN-03, BRAND-02/04 still not implemented |
| Brief handoff | `bb_brief_find` / `bb_brief_save` / `bb_content_list_json` unchanged on `33631e17`; DT-09 (`test_ui_discovery` 205/0) and the real-window DW-U run: brief on the linked content item, topic/hook/audience/cta filled, `brief_refs_https=2 brief_refs_http=0` |
| Brand Profile linkage | Discovery binds to the `brand` entity / `bbf_scope` only, does not read BRAND-01; `test_ui_brand` 214/0, `test_ui_brand_bounds` 346/0, `test_ui_brand_window` 29/0 (BRAND-01 UIA walks 2/2) on the same tree |
| Planning (W04) | `test_ui_plan_w04` 132/0, `test_ui_plan_w04_window` 63/0 (UIA walks 3/3), `test_ui_content` 154/0, `test_ui_content_bounds`, `test_storage_policy_api` 36/0 |
| Storage regression | `test_storage_research` 323/0, `test_storage_revision` 217/0, `test_qa_w02_r01r02` 56/0, storage label 25/25 under ASan+UBSan |
| Shared UIA mechanism | one mechanism: W06's `bb_uia_selftest_win32.c` (adopted byte-identical) drives the Discovery, W01, W03-A, W04 and W05 window tests and the shipped self-test (17/17 UIA walks); W06 itself is still unpromoted |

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

## Deliverable and evidence (separate artifacts, run 48823508332, each with its own SHA256SUMS)

| Kind | Artifact | Artifact zip digest | Notes |
|---|---|---|---|
| **Portable Windows x64 build (unsigned, engineering)** | [`blueberry-disc-i01-win64-0d9c196b7b0b`](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332/artifacts/16545490880) (id 16545490880) | `sha256:fe6c756e5e1d5fe0f74422767b51f88608f0d84eef4871c36ab254d725ce7ee1` | `blueberry.exe` SHA-256 **`ee01521f1d479d5920d92e503fb5bd0b36b9d2144857760c650ce991dd7d9a33`**; exe + BUILD_CONFIG + ENGINEERING_BUILD.txt + licenses/ + SHA256SUMS only; `--version`: `blueberry 0.2.0-ph02.dev contract=1.5.0 core_api=1 module_abi=1 platform=windows-x64 channel=engineering source=0d9c196b7b0bc502fa032933898dd6382e01244f` |
| Evidence Windows release | [`blueberry-disc-i01-evidence-win64-release-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332/artifacts/16544838324) (id 16544838324) | `sha256:1f187da08eddf83b9f014ff3a7fe75045193ad0ae8d50f95709b00f9d43eaae2` | inner `SHA256SUMS.txt` (711 files, re-verified after download) SHA-256 `b182c217477d9849d786222bc3c1438199a83fe603914f0b73d7b33a47fbff02`; `runnable_exe.sha256` = the exe above; `ui-window-disc/` 46 PNG + UIA TSVs + `dw_result.txt`; `ui/DISC_*.png` 39 |
| Evidence Windows debug-asserts | [`blueberry-disc-i01-evidence-win64-debug-asserts-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332/artifacts/16544984459) (id 16544984459) | `sha256:33a30ba740e5116bc6950b014fd894007ddfa41f4cbca7716745cde2a1fa6991` | same layout, asserts + fault injection |
| Evidence Linux native | [`blueberry-disc-i01-evidence-linux-native-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332/artifacts/16543193698) (id 16543193698) | `sha256:c6ddecd281803df978b40bed33a986623a3576c3eb5b7bb038848b01ba3107b8` | full ctest log + junit, 39 headless captures |
| Evidence Linux ASan+UBSan | [`blueberry-disc-i01-evidence-linux-asan-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332/artifacts/16544630676) (id 16544630676) | `sha256:8acfbc2913d5e409be330c1b1abfdd681d28d80d45f257b28f663654bf635a95` | storage label + Discovery/Content/Router/i18n/Brand/W04 UI suites |

Artifacts expire after 30 days (GitHub retention).

## Results on `0d9c196b` (run 48823508332)

| Job | Result |
|---|---|
| [Linux x64 gcc native, full regression](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332/job/150118433148) | **PASS** 166/166 non-heavy suites, 0 skipped |
| [Linux x64 gcc ASan+UBSan](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332/job/150118432793) | **PASS** storage label 25/25 + `test_ui_{discovery,content,content_bounds,router,i18n,brand,brand_bounds,plan_w04}` 8/8, no sanitizer report |
| [Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332/job/150118433319) | **PASS** 174/174, 0 skipped; smoke `--version`; shipped self-test 55/55 shots, 17/17 UIA walks |
| [Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48823508332/job/150118433507) | **PASS** 174/174, 0 skipped |

Real Win32 Discovery window (`test_ui_discovery_window` 35/0, release and debug-asserts): 46/46 frames (DISC-01/02/03
× EN/FA × dark/light × 1600×1000, 1280×800, 1280×720 + collapsed sidebar + 8 interaction frames), UIA walks 11/11
with every focusable element named, Invokes 5/5 OK (`Prepare brief`, `Apply to brief`, `Archive`, `بازگشایی`,
`Mark verified`), `real_storage=1 fixture=0 provider=none network=none`. CI DPI 100 % only.

Other workflows on the integrated tree (`64fab41a`, which differs from `0d9c196b` only in `src/ui/bb_shell_discovery.c`;
the O-3 push did not match their path filters), all **success**: phase03-build
[48817397415](https://github.com/hassan-anari/Blueberry/actions/runs/48817397415), phase03-win-e2e
[48817397339](https://github.com/hassan-anari/Blueberry/actions/runs/48817397339), phase03-e2e
[48817397460](https://github.com/hassan-anari/Blueberry/actions/runs/48817397460), server-ci
[48817397278](https://github.com/hassan-anari/Blueberry/actions/runs/48817397278), qa-phase03-backend-validation
[48817397520](https://github.com/hassan-anari/Blueberry/actions/runs/48817397520), contracts-v1
[48817397350](https://github.com/hassan-anari/Blueberry/actions/runs/48817397350) /
[48817385664](https://github.com/hassan-anari/Blueberry/actions/runs/48817385664); contracts-v1
[48823508244](https://github.com/hassan-anari/Blueberry/actions/runs/48823508244) on `0d9c196b`.

## Unchanged and still true

- Functional boundaries accepted on `d623304d` (persistence, workspace/brand isolation, exact-base handoff, authority,
  provenance, tombstones, local-only/no outbox) — Discovery code changed only for C-2, C-3, O-1, O-3, O-4.
- G01: live research modes and sources unavailable with the reason in EN and FA; storage refuses any basis other than
  `user_provided`; no fetch, scrape, provider, network or live data.
- Research API (`bbf_storage_research.h`, `blueberry.research.*.v1`) PROPOSED, not admitted; step 10 provisional
  (`33631e17` ends at step 9; no other open PR claims step 10).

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

Final admission decision on `0d9c196b`. At the coordinated contract change: admit or amend `bbf_storage_research.h` /
`blueberry.research.*.v1` and fix the step number. No merge, promotion or provider activation until approved.
