# PH04-DISC-I01 — Discovery Workspace and Research Foundation — HANDOFF

Status: **READY-FOR-DISCOVERY-FOUNDATION-ACCEPTANCE** (engineering candidate). Branch `phase04/discovery-i01`,
Draft PR #121 to `phase03/integration`. Not merged, not promoted, no production activation, research API **not
admitted**, migration number **provisional**.

| Item | Value |
|---|---|
| Base | `phase03/integration` @ `d64b27b4919062ade047cfb8a4f85ea6c2b34fd3` (still identical to `phase03/integration` on 2026-12-11) |
| Resumed from | `52ed6cea8bf860f16cbbad1d29a883058eac17ce` (DISC-01/02/03, storage step 10, unverified `[skip ci]` checkpoints) |
| **Final executable source SHA** | **`d623304d69c9a73a586350e3f49fe9d654db7102`** |
| Final Discovery CI | run [48791527692](https://github.com/hassan-anari/Blueberry/actions/runs/48791527692) — success (4/4 jobs) |
| Later commits | docs only (this HANDOFF, PLAN status) — no executable change after `d623304d` |
| Plan / interface | [PLAN.md](PLAN.md) · [INTERFACE_DELTA.md](INTERFACE_DELTA.md) |

## Commits of this resume (oldest first)

| SHA | Content |
|---|---|
| `0d47f53a` | RS-D: schema 9→10 crash recovery + rollback tests (`test_storage_research`) |
| `dde770fc` | real Win32 Discovery window test, UIA invoke, targeted CI workflow, headless captures at all sizes |
| `4db293cc` | adopt the PH03-W06-I01 UIA invoke implementation unchanged (no second API) |
| `94f26aec` | fixes from the first CI: 15 unnamed Discovery text fields (UIA Name), W02 suites pin schema 9, ASan leak in a test child, window-test setup |
| `d623304d` | window test uses the `DISC-01` screen id (a bare `discovery` is not a self-test route id) |

## Deliverable and evidence (separate artifacts, run 48791527692)

| Kind | Artifact | Artifact zip digest | Notes |
|---|---|---|---|
| **Portable Windows x64 build (unsigned, engineering)** | [`blueberry-disc-i01-win64-d623304d69c9`](https://github.com/hassan-anari/Blueberry/actions/runs/48791527692/artifacts/16528072345) (id 16528072345) | `sha256:940936889ca13332554943bba689528892f5ee49d12690670538997741017fa2` | `blueberry.exe` SHA-256 **`4f1488c0fe18e082c0a199614b9d3810d63df9024df0f3472a5f6e9ea35b60fe`**; exe + BUILD_CONFIG + ENGINEERING_BUILD.txt + licences + SHA256SUMS only; `--version`: `blueberry 0.2.0-ph02.dev contract=1.5.0 … platform=windows-x64 channel=engineering source=d623304d…` |
| Evidence Windows release | [`blueberry-disc-i01-evidence-win64-release-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48791527692/artifacts/16527901883) (id 16527901883) | `sha256:cd52c5528b9aefd7f06e1fe8743bb6c74801256a3c64a7fbe4c165190cae3a98` | inner `SHA256SUMS.txt` (632 files) SHA-256 `d3631a9ffd02eb06b087acb2575b44492b944bc26b660a09cdcb442810e38c38`; `ui-window-disc/` (46 PNG, 11 UIA TSV, manifest, `dw_result.txt`), `ui/DISC_*.png` (39 headless), junit, logs |
| Evidence Windows debug-asserts | [`blueberry-disc-i01-evidence-win64-debug-asserts-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48791527692/artifacts/16528861092) (id 16528861092) | `sha256:d455558ad9248725f0673273c86d1fe9077a1e7bab7af5b13f409d9e4be641a0` | same layout, asserts + fault injection |
| Evidence Linux native | [`blueberry-disc-i01-evidence-linux-native-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48791527692/artifacts/16526104011) (id 16526104011) | `sha256:3d47b27b073d7d5e6ca536c34e136156e0d65f2cebaa01f6c5b4d9f3b82801d6` | full ctest log + junit, 39 headless captures |
| Evidence Linux ASan+UBSan | [`blueberry-disc-i01-evidence-linux-asan-1`](https://github.com/hassan-anari/Blueberry/actions/runs/48791527692/artifacts/16525874338) (id 16525874338) | `sha256:cd1f8d8b06ea645b79ec94d2fc48cb0f63ca81c33c2929edcc21bad0f17a02d2` | storage + Discovery/Content/Router/i18n UI suites |

Every evidence artifact carries its own `SHA256SUMS.txt`; the build artifact carries its own `SHA256SUMS.txt`; the
evidence also records `runnable_exe.sha256`. Artifacts expire after 30 days (GitHub retention).

## Results on `d623304d`

| Job | Result |
|---|---|
| [Linux x64 gcc native, full regression](https://github.com/hassan-anari/Blueberry/actions/runs/48791527692/job/150005572260) (RelWithDebInfo, `-Werror`) | **PASS** 161/161 non-heavy suites, 0 skipped |
| [Linux x64 gcc ASan+UBSan](https://github.com/hassan-anari/Blueberry/actions/runs/48791527692/job/150005571796) (Debug, asserts, fault injection, fatal, no suppressions) | **PASS** storage label 24/24 + `test_ui_{discovery,content,content_bounds,router,i18n}` 5/5, no sanitizer report |
| [Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48791527692/job/150005572095) (locked MSYS2 UCRT64, static, `-Werror`) | **PASS** 167/167, 0 skipped; smoke + shipped self-test (55/55 shots, 17/17 UIA) |
| [Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48791527692/job/150005572220) | **PASS** 167/167, 0 skipped |

Key suites (identical on every configuration that runs them): `test_storage_research` 209/0, `test_ui_discovery`
205/0, `test_ui_discovery_window` 35/0 (Windows), `test_storage_revision` 217/0, `test_qa_w02_r01r02` 56/0,
`test_ui_content` 155/0, `test_ui_router` 381/0, `test_ui_i18n` 3899/0.

Other workflows triggered by the same push on `d623304d`, all **success**: phase03-build
[48791506558](https://github.com/hassan-anari/Blueberry/actions/runs/48791506558), phase03-win-e2e
[48791506585](https://github.com/hassan-anari/Blueberry/actions/runs/48791506585), phase03-e2e
[48791506631](https://github.com/hassan-anari/Blueberry/actions/runs/48791506631), server-ci
[48791506716](https://github.com/hassan-anari/Blueberry/actions/runs/48791506716), qa-phase03-backend-validation
[48791506776](https://github.com/hassan-anari/Blueberry/actions/runs/48791506776), contracts-v1
[48791506595](https://github.com/hassan-anari/Blueberry/actions/runs/48791506595) /
[48791496436](https://github.com/hassan-anari/Blueberry/actions/runs/48791496436).

### Real Win32 window + UIA interaction (`test_ui_discovery_window`, release and debug-asserts)

- Captures: DISC-01 / DISC-02 / DISC-03 × EN/FA × dark/light × 1600×1000, 1280×800, 1280×720 (36) + DISC-01
  collapsed sidebar 1280×800 EN/FA (2) + 8 interaction frames = **46/46** frames presented by the Win32 backend at the
  CI DPI (100 %). 125 % / 150 % physical scaling and physical monitors are not exercised (owner check, G-OWNER open).
- UIA walks **11/11 PASS**: every focusable CUI element named (e.g. DISC-02 42/42, DISC-03 32/32, DISC-01 56/56).
- UIA Invoke (in-process IUIAutomation client, `IUIAutomationInvokePattern::Invoke`): `Prepare brief` OK →
  `Apply to brief` OK → `Archive` OK → `بازگشایی` (Reopen, FA/RTL) OK → `Mark verified` (DISC-03) OK.
- Durable results read back from storage after the window closed (`dw_result.txt`): brief created on the linked
  content item with topic / hook / audience / cta filled and **2 https references, 0 http**; session history
  **6 revisions, archived at rev 5, open at rev 6**; reference rev 2 `verification: user_verified`,
  `basis: user_provided`.
- Headless captures (`test_ui_discovery`, Linux + Windows): 39 PNG incl. the three sizes × four looks × three pages.

### Migration 9 → 10, restart recovery, rollback (`test_storage_research`, all four jobs)

RS-R upgrade with data + verified pre-migration backup; RS-D crash inside the step-10 transaction at
`storage.migrate.v10.mid` and `.before_commit` → schema 9 intact, step re-applied once; empty step 10 →
`bbf_store_downgrade(9)` OK and re-applied; step 10 with data → plan not reversible, downgrade `UNSUPPORTED` with
nothing changed, `bbf_store_restore(pre-migration backup)` → schema 9 with v9 data, re-upgrade clean; crash between
revision and head leaves nothing. Details: INTERFACE_DELTA.md §7.

## Findings fixed during this resume

1. **A11y defect (product):** 15 text fields on DISC-01/02/03 were focusable controls without a UIA Name (first real
   window walk FAIL: DISC-02 35/42 named). Fixed with `bb_a11y(…, CUI_A11Y_EDIT, label, value, state)` after each
   field — the Content Workspace pattern. No layout or behaviour change.
2. **Regression from step 10:** `test_storage_revision` MG-03 and `test_qa_w02_r01r02` hard-coded "latest schema is 9".
   They now pin target schema 9 (as `test_storage_m0005` pins 5); every original assertion is kept, nothing weakened.
3. **ASan:** the `test_storage_research` crash child leaked its store handle on the clean path (test-only).

## Compatibility and integration notes

- Promoted Planning / Brand = the base (no promotion since): Discovery uses `bb_brief_find` / `bb_brief_save`,
  `bb_content_list_json`, the `brand` entity and `bbf_scope`; all regression suites of those pass on this head.
- Brand W05 (#110/#114), Board W04 (#108), Plan Builder W06 (#119) are unpromoted drafts. Expected text overlaps:
  i18n JSON, `bb_router.c`, `bb_shell.c`, `bb_shell_priv.h`, `tests/ui/CMakeLists.txt`, W04/W06 `bb_content.{c,h}`.
  The UIA invoke is **W06's implementation adopted byte-identical** (`bb_uia_selftest_win32.c`) with W06's shell
  wiring, so it merges as one mechanism. No open PR other than #121 touches the migration registry.
- Brand and workspace isolation unchanged and re-verified (RS-W, RS-B, DT-06).
- G01: live research modes / sources disabled with the reason in EN and FA (UIA state in the walk TSVs); storage
  refuses any basis other than `user_provided`; no fetch, scrape, provider, network or live data.

## Non-blocking observations (backlog candidates, not fixed here)

- O-1 EN header reads "1 research sessions" (no singular form in `disc.sub_sessions`); cosmetic i18n plural.
- O-2 In the window-test harness the sidebar workspace switcher shows "Untitled workspace / Untitled brand" while the
  page states the real names (harness binds the context directly; same as the other window tests). Not Discovery.

## Exact commands

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_WERROR=ON -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON
cmake --build build -j4
ctest --test-dir build --output-on-failure -LE heavy
ctest --test-dir build -R '^test_(storage_research|ui_discovery|ui_discovery_window)$' -V
```
CI: `.github/workflows/phase04-discovery-i01.yml` (push to this branch, or workflow_dispatch with `ref`).

## Next action (owner)

Discovery foundation acceptance on `d623304d` with the artifacts above. Then, at the coordinated contract change:
decide admission of `bbf_storage_research.h` / `blueberry.research.*.v1` and the final step number; integrate with
W04/W05/W06 in their promotion order (re-run this workflow on the combined tree). No merge until approved.
