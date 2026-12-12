# PH03-W06-I01 — PLAN-03 Plan Builder: I01 record

**Disposition: READY-FOR-PLAN-BUILDER-ACCEPTANCE** (engineering scope; Draft PR, not merged, not admitted, not released).

| | |
|---|---|
| Branch | `phase03/plan-builder-w06` |
| Base | `integration/w04-planning-int01` @ `f980c75cf2df6e0ffe59499c2412b5af7e625174` |
| Draft PR | https://github.com/hassan-anari/Blueberry/pull/119 |
| **Final executable head** | **`933c606953ac79dba854b298c108f9dc379806b8`** (all CI below ran on exactly this SHA) |
| Later commits | docs-only (this record, HANDOFF.md); no source, test, build or workflow change after `933c6069` |
| Contract | `BBF_CONTRACT_VERSION` "1.5.0" and `contracts/` unchanged; N-14..N-16 are an opt-in candidate header (`include/bbf/bbf_content_batch.h`) — see [BATCH_ADMISSION_PROPOSAL.md](BATCH_ADMISSION_PROPOSAL.md) |

## 1. What the slice delivers
- **PLAN-03 page** (`src/ui/bb_shell_plan.{h,c}`, route `work/plan`, 107 `pb.*` EN/FA strings): horizon week / 30 days /
  custom (≤ 92 days, validated), publishing days, item format, typed blocked dates (holiday, day off, crew, equipment,
  travel, other; note ≤ 200 code points), proposed-changes diff against the board (New / Unchanged / Conflict with
  reasons; never replaces an existing item), editable draft titles, selection, Save plan, exact local Approve plan
  (OD-PL-02), **one Apply plan** (all selected items created as Planned in one transaction, all or nothing), created
  items listed with links that open Content Detail (PLAN-04) on the exact UUID. System time zone (OD-PL-01; no guessed
  UTC when unavailable). Linked workspaces: approval unavailable (OD-PL-04), authority-gated apply.
- **Model** `src/ui/bb_plan.{h,c}`: settings ↔ PlanData (S-W06-1 members), slot generation, diff, apply input.
- **Storage candidate N-14..N-16** (`src/storage/bb_stg_batch.{h,c}`, public wrapper + stub): one `BEGIN IMMEDIATE`
  transaction, all preconditions before any write, per-item OD-CD-02 B path, k-of-n test hook (test builds only).

## 2. Changes since cp2 (`d9722fea`)
| Commit | Change |
|---|---|
| `a7cbc33e` cp3 | **a11y defect fixed**: four `bb_a11y(…, 0, …)` notes followed plain text (no id widget) and attached to whatever widget came last — the week heading after the Apply panel overwrote the **Apply plan** node at 1280×720 (EN/FA), reason lines overwrote the title inputs' EDIT role, the summary and blocked rows mislabelled neighbours. Each now annotates its own id'd box. `test_ui_plan_w06` 155/157 → 157/157. |
| `a3611e7f`, `96316c43` cp4 | BATCH_ADMISSION_PROPOSAL.md (docs) |
| `83930571` cp5 | Opt-in UIA **invoke by name** in the self-test client (`bb_uia_walk_start_invoke`; `bb_uia_walk_start` unchanged for every existing caller), `bb_shell_selftest_invokes` (parallel opt-in array; default off), route-NULL shots (keep the current page). New `tests/ui/test_ui_plan_w06_window.c`. |
| `7871616c` cp6 | CI: new `.github/workflows/phase03-w06-plan.yml`; branch added to the push-trigger lists of phase03-build, phase03-cr002-linux, phase03-win-e2e (their jobs unchanged; `workflow_dispatch` is unavailable while those files are not on the default branch). First run: gcc `-Werror=format-truncation` in `test_ui_plan_w06.c` (both MinGW and Linux gcc). |
| `933c6069` cp7 | Fix: link-name buffer in `test_ui_plan_w06.c` sized for its parts. **Final executable head.** |

## 3. CI on `933c6069` (all green)
| Workflow | Run | Jobs (result) |
|---|---|---|
| phase03-w06-plan (push) | [48771328333](https://github.com/hassan-anari/Blueberry/actions/runs/48771328333) | [W06 Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48771328333/job/149935922622) success · [W06 Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48771328333/job/149935922090) success |
| phase03-build (push) | [48771328434](https://github.com/hassan-anari/Blueberry/actions/runs/48771328434) | [release](https://github.com/hassan-anari/Blueberry/actions/runs/48771328434/job/149935922937) success, 154/154 · [debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48771328434/job/149935923634) success, 154/154 · [stubs](https://github.com/hassan-anari/Blueberry/actions/runs/48771328434/job/149935923299) success, 67/67 |
| phase03-cr002-linux (push) | [48771328457](https://github.com/hassan-anari/Blueberry/actions/runs/48771328457) | [gcc native strict](https://github.com/hassan-anari/Blueberry/actions/runs/48771328457/job/149935923660) success, 154/154 · [gcc ASan+UBSan](https://github.com/hassan-anari/Blueberry/actions/runs/48771328457/job/149935924836) success (153/154; `qa_dll` DLL-13 classified `SANITIZER-DIAGNOSTIC` by the existing G-4 gate — pre-existing, unchanged; no sanitizer report) |
| phase03-win-e2e (push) | [48771328769](https://github.com/hassan-anari/Blueberry/actions/runs/48771328769) | [Windows desktop ↔ real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48771328769/job/149936043126) success |
| contracts-v1 (push) | [48771328462](https://github.com/hassan-anari/Blueberry/actions/runs/48771328462) | [contracts](https://github.com/hassan-anari/Blueberry/actions/runs/48771328462/job/149935923288) success |
| contracts-v1 (pull_request) | [48771342158](https://github.com/hassan-anari/Blueberry/actions/runs/48771342158) | [contracts](https://github.com/hassan-anari/Blueberry/actions/runs/48771342158/job/149935966091) success |
| server-ci (pull_request) | [48771342378](https://github.com/hassan-anari/Blueberry/actions/runs/48771342378) | [test](https://github.com/hassan-anari/Blueberry/actions/runs/48771342378/job/149935967309) success · [compose](https://github.com/hassan-anari/Blueberry/actions/runs/48771342378/job/149935967971) success |

Superseded: runs on `7871616c` (w06-plan 48770740202, cr002-linux 48770740130, phase03-build 48770740398 failed on the
gcc warning above; win-e2e 48770740067 cancelled by me as superseded).

## 4. Artifacts (SHA-256 of the downloadable ZIP = GitHub artifact digest; the starred ones were downloaded and re-hashed)
**Deliverables** (runtime, licences, usage notes only; engineering builds, unsigned, NOT releases)
| Artifact | SHA-256 |
|---|---|
| [blueberry-w06-win64-933c606953ac](https://github.com/hassan-anari/Blueberry/actions/runs/48771328333/artifacts/16516167889) * | `86009037e704a1e0832467c59f5398458a5f3f365be1284b834b3cd68717b405` |
| — contained `blueberry.exe` | `0e046feb3306f0cdcbf6acdc8a7c642d0b40aeeba90f9a74db526a25b0c7ce4f` |
| [blueberry-ph03-win64-933c606953ac](https://github.com/hassan-anari/Blueberry/actions/runs/48771328434/artifacts/16517730910) * (phase03-build) | `c4822c129954d0eae0146a23d015ed95c49f17bb4f675deee2f2cafb2b7d8cb1` |

Contents of the W06 deliverable: `blueberry.exe`, `BUILD_CONFIG.txt`, `README_ENGINEERING_BUILD.txt` (usage notes),
`THIRD_PARTY_NOTICES.md`, `licenses/` (14 files), `SHA256SUMS.txt`. No screenshots, logs or reports.

**Evidence** (separate artifacts)
| Artifact | SHA-256 |
|---|---|
| [blueberry-w06-evidence-release-1](https://github.com/hassan-anari/Blueberry/actions/runs/48771328333/artifacts/16516058221) * | `1f5fa8aca422295f6a22ac4b8dd997946bbaeb5510ec5a794f815b621fc994d2` |
| [blueberry-w06-evidence-debug-asserts-1](https://github.com/hassan-anari/Blueberry/actions/runs/48771328333/artifacts/16517486957) * | `7886fa1a3875d20622ba061b75d1936a8c9a93d13e6f5ef1765c340918e996d3` |
| [blueberry-ph03-evidence-release-1](https://github.com/hassan-anari/Blueberry/actions/runs/48771328434/artifacts/16516963541) | `6ee87bc2d227856ef620e1aa3f393a346456a336c7f8d5cc690f673e18416851` |
| [blueberry-ph03-evidence-debug-asserts-1](https://github.com/hassan-anari/Blueberry/actions/runs/48771328434/artifacts/16517930630) | `fa8d71d514d31f30f19396aebb7940ee046fdba6d3d0e63bf6cd0674c21d3418` |
| [blueberry-ph03-evidence-stubs-1](https://github.com/hassan-anari/Blueberry/actions/runs/48771328434/artifacts/16516526627) * | `6681c4568c8c4e3b64e96d5d05662fb61e009bdd71b51efba72559c0f9ce5536` |
| [cr002-linux-native-1](https://github.com/hassan-anari/Blueberry/actions/runs/48771328457/artifacts/16516872297) | `f26cedebc927a6f3c484c451471d4705d02920b5c43e9edfdb96d7729a557b81` |
| [cr002-linux-sanitizers-1](https://github.com/hassan-anari/Blueberry/actions/runs/48771328457/artifacts/16517827686) | `9d606b624b6812249a490d72a9c782662c54dc79c68798d9f0af95227b08e602` |
| [phase03-win-e2e-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48771328769/artifacts/16516923319) * | `479bb4a59600a26066ebed182d61957d1688ca6fcce6b215c6c62968bfcfca17` |

W06 evidence holds: `ctest-w06.log`, `ctest-w06-junit.xml`, `w06_summary.txt`, `ui-window-w06/` (20 PNG, `manifest.tsv`,
5 UIA TSVs, `w06_window_storage.txt`), `ui/` headless captures (11 `W06_*.png` from `test_ui_plan_w06`, the rest from the other suites of the run), build/toolchain logs, `SHA256SUMS.txt`.

## 5. Test results (CI, Windows x64 MinGW-w64 UCRT64, release and debug-asserts — identical)
| Suite | Result |
|---|---|
| `test_storage_batch` (N-14..N-16, real SQLite) | 87/87 |
| `test_ui_plan_w06` (PLAN-03 headless, real storage, P01–P09) | 157/157 |
| `test_ui_plan_w06_window` (real Win32 window, UIA invoke, storage checked directly) | 23/23; screenshots 20/20, UIA walks 5/5 |
| `test_ui_plan_w04` / `test_ui_plan_w04_window` (regression) | 132/132 / 63/63 |
| `test_storage_policy_api`, `test_ui_router`, `test_ui_i18n` | 36/36, 348/348, 3873/3873 |
| full phase03-build ctest (heavy excluded) | 154/154 release, 154/154 debug-asserts, 67/67 stubs |
| Linux gcc native / ASan+UBSan | 154/154 / 153/154 with the pre-existing DLL-13 G-4 diagnostic |

**k-of-n failure injection** (BA-05, n = 6, on CI): k = 0 (first item), 1, 3, 5 (last item), 6 (plan record write) —
each `rc=BBF_E_IO failed_index=k created=0 content_items 7->7 revisions 20->20 plan_revisions 2->2 ops 0->0`; the same
application without injection then commits 6 items + 1 plan revision.

**Window interaction (UIA, real storage)**: `# invoke Apply plan → Apply plan OK`; `# invoke Open Reel for* → Open Reel
for Sat 12 Dec OK`; storage afterwards: 1 plan, 17 PlanItems = 17 expected default publishing days (Mon/Wed/Thu/Sat in
11 Dec 2026 – 9 Jan 2027, system zone Etc/UTC, no override), each item `planned` r2, the 2 pre-existing drafts
untouched (r1), board = 17 + 2; final route `work/content/<uuid>` = the item on the earliest slot (2026-12-12).
Screens inspected: PLAN-03 review/applied (EN/FA, Dark/Light, 1600×1000 and 1280×720) and PLAN-04 on the created item.

## 6. Remaining obligations (finite)
1. **Owner admission decision on N-14..N-16 and schema delta S-W06-1** (D-B1..D-B5 in BATCH_ADMISSION_PROPOSAL.md,
   including the 1000-head board precondition bound).
2. **W-5 linked plan approval** — stays unavailable (OD-PL-04) until decided.
3. **G-OWNER physical test** of PLAN-03 on the owner's Windows machine (the CI window test is engineering evidence, not
   G-OWNER).
4. Existing **O-1..O-7** (W04 ADMISSION_PROPOSAL §5 / O-7 clock persistence) and the **schema 9 / m0009** release
   decisions — unchanged by this slice.

Next integration target: `integration/w04-planning-int01` (PR #119 base), after owner review and explicit merge approval.

## 7. Deviations and notes
- Three existing workflows got this branch added to their `push.branches` lists (same pattern as the W04 branch);
  no job, step or check changed. `phase03-w01-content.yml` is untouched; W06 has its own workflow.
- `bb_selftest_shot` is unchanged (adding a member would raise `-Wmissing-field-initializers` on every positional
  initializer); invoke targets are a separate opt-in array.
- The evidence file `w06_window_storage.txt` prints the board line as `board_items=<plan items>+2`; the board count
  itself is asserted in the test (`n_items == expected + 2`), the printed text is a summary only.
- Local development used zig cc on Linux; gcc/MinGW were exercised only on CI.
