# BB-UX03 — Finite shared UI corrections: REVIEW (evidence record)

Branch `ux/ux03-shared-corrections` · Draft PR [#126](https://github.com/hassan-anari/Blueberry/pull/126) into `phase03/integration` (**Draft, do not merge; nothing promoted**).
Consumer steps: [MIGRATION.md](MIGRATION.md). Plan, checkpoints, commands: [HANDOFF.md](HANDOFF.md). Obligation register: `docs/development/ux02/PROMOTION_RECORD.md` § "Obligation register update — BB-UX03".

## 1. Identities

| Item | SHA |
|---|---|
| Frozen baseline (promoted `phase03/integration` at task start) | `33631e176d03702f22b77a5499a60167804af8bd` |
| **Final executable source** | **`6a772acd9552343c001e1fcc6c95db394dd99e4f`** (cp3; the only change after cp2 `a5dd3f3a` is a 5th probe case in `tests/ui/test_ui_ux03.c` + docs/evidence) |
| Records | the docs-only `[skip ci]` commit that adds this file (actual remote SHA in the PR body / final handoff) |
| Windows negative-control branch (no PR, never to be merged) | `ux/ux03-negctl` `37a8c9ba163aef5894a145f2238fb5d6e7d711c9` = `6a772acd` + fixes disabled (see §4) |

Executable delta vs baseline (only shared UI kit / shell / shared tests; no Director, Subtitle, Media, Publishing, contract, engine, route or storage file):
`src/ui/bb_shell.c` (sidebar keyboard reveal + Windows self-test UX03 checks), `src/ui/bb_shell_priv.h`, `src/ui/bb_shell_showcase.c` (9:16 specimen), `src/ui/bb_ui_kit.c/.h` (notice/region accessible element, `bb_thumb.frame`), `src/ui/bb_uia_selftest_win32.c` (UIA bounds TSV), `tests/ui/test_ui_ux03.c`, `tests/ui/CMakeLists.txt`.

## 2. Final CI on the exact final executable SHA `6a772acd`

PR #126 is `mergeable_state: dirty` against the **current** `phase03/integration` (`3c5b00ea`, which advanced after the frozen baseline with PH05-DS-INT03), so GitHub does not fire `pull_request` runs for it. The final gates were therefore run **head-exact** by `workflow_dispatch` on the branch with `ref = 6a772acd…` (each log shows `checkout … 6a772acd9552343c001e1fcc6c95db394dd99e4f` and `source=6a772acd…` in the binaries). The superseded PR run of `a5dd3f3a` (phase03-build 48816144326) was cancelled by this task; its other PR runs on `a5dd3f3a` were green.

| Workflow / job | Run | Result | Key evidence |
|---|---|---|---|
| phase03-build — Windows x64 **release** | [48821269125](https://github.com/hassan-anari/Blueberry/actions/runs/48821269125) / [job 150110462209](https://github.com/hassan-anari/Blueberry/actions/runs/48821269125/job/150110462209) | **PASS** | CTest 172/172 (skipped=0), incl. `test_ui_ux03` Passed; native self-test screenshots 73/73, UIA walks 31/31, **`ui selftest ux03: 34/34 checks PASS`**, gui_exit=0 |
| phase03-build — Windows x64 **debug-asserts** | same run / [job 150110460854](https://github.com/hassan-anari/Blueberry/actions/runs/48821269125/job/150110460854) | **PASS** | CTest 172/172 (skipped=0) incl. `test_ui_ux03`; screenshots 73/73, UIA 31/31, **UX03 34/34 PASS** |
| phase03-build — Windows x64 **stubs** | same run / [job 150110461681](https://github.com/hassan-anari/Blueberry/actions/runs/48821269125/job/150110461681) | **PASS** | CTest 71/71 (no native UI in this config, truthful exit 3) |
| contracts-v1 | [48821289751](https://github.com/hassan-anari/Blueberry/actions/runs/48821289751) | **PASS** | |
| qa-phase03-backend-validation | [48821296605](https://github.com/hassan-anari/Blueberry/actions/runs/48821296605) | **PASS** | |
| phase03-e2e | [48821275712](https://github.com/hassan-anari/Blueberry/actions/runs/48821275712) | **PASS** | |
| phase03-win-e2e (Windows desktop ↔ real backend over TLS) | [48821282919](https://github.com/hassan-anari/Blueberry/actions/runs/48821282919) | **PASS** | |
| server-ci (compose + test) | [48821301160](https://github.com/hassan-anari/Blueberry/actions/runs/48821301160) | **PASS** | |

### Artifacts (deliverable and evidence separate; SHA-256 of the downloaded ZIP = GitHub artifact digest, verified)

| Artifact | ID | SHA-256 (artifact ZIP) | Kind |
|---|---|---|---|
| [blueberry-ph03-win64-6a772acd9552](https://github.com/hassan-anari/Blueberry/actions/runs/48821269125/artifacts/16544358170) | 16544358170 | `bc05a190607c71d9b219356716b43c17ae3ec71b6f9d1b9c04b614b93de93e2a` | **Deliverable** — Windows x64 portable engineering build (test-only, unsigned, not a release); inner `blueberry.exe` SHA-256 `36e7a59d0f82ebe59f89573b4d96698412f1fbf0aef041c99274f958c0559721` (job log) |
| [blueberry-ph03-evidence-release-1](https://github.com/hassan-anari/Blueberry/actions/runs/48821269125/artifacts/16542543881) | 16542543881 | `b6f462f7a314d10af6c8a05a43fe64092b2da3e7c557acda9e3da0e7633ff5e0` | Evidence — ctest log/junit, `ui-selftest/` (18 UX03 screenshots, UIA TSVs, `uia-bounds_UX03-*.tsv`, `ux03_checks.tsv`) |
| [blueberry-ph03-evidence-debug-asserts-1](https://github.com/hassan-anari/Blueberry/actions/runs/48821269125/artifacts/16542448883) | 16542448883 | `a462944d147a2598a08f04e08fff506bef5230eb3148f646e2a159a0acaa6c54` | Evidence |
| [blueberry-ph03-evidence-stubs-1](https://github.com/hassan-anari/Blueberry/actions/runs/48821269125/artifacts/16541971622) | 16541971622 | `78731d549328331eefad627904637ee1b904259927c88d0cee297f8216ae2fbf` | Evidence |
| [phase03-win-e2e-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48821282919/artifacts/16542323238) | 16542323238 | `723b6f2be71e5b3e7502e2ee7ff5cd1e190836dbb16a9912773ce3aa6dfbbff1` | Evidence |
| [phase03-e2e-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48821275712/artifacts/16543281474) | 16543281474 | `b063b8897c5f5f7491f6af4e19e2d6f95483732caba998cddb0f1a212a21a27e` | Evidence |
| [server-ci-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48821301160/artifacts/16543496440) | 16543496440 | `02c51205ff57ff4071ff31e38ddccd2c6e33e3a8b266b152ca479c02b31b32c3` | Evidence |
| [server-compose-log](https://github.com/hassan-anari/Blueberry/actions/runs/48821301160/artifacts/16543236550) | 16543236550 | `c0824940fb44588ea51b0cbad82240e6cd46c54b620aa83384bd25d9ecd7cc8a` | Evidence |
| [qa-phase03-backend-validation-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48821296605/artifacts/16542011574) | 16542011574 | `5fa10f09c1e7f79b4af1b2e2b8d29acc297b98fb11f222ce75b179d7d083e537` | Evidence |
| [contracts-v1-report](https://github.com/hassan-anari/Blueberry/actions/runs/48821289751/artifacts/16541831316) | 16541831316 | `80bf047cef06d393a222012e7e22baf4b55c4004f95186a896fac8586a3023fb` | Evidence |

Copied into the repo (small text, safe): `evidence/windows/ux03_checks_release_6a772acd.tsv` (34 PASS; SHA-256 `9a7d8f54fdc5f7234db5837d1d8c040b39d775ab20cbccbec3941054709cf8f6`).

## 3. Coverage (Windows native self-test, release + debug-asserts; Linux headless `test_ui_ux03`)

| Check | Windows (Tab posted to the window, measured + UIA client bounds) | Linux headless |
|---|---|---|
| Sidebar keyboard reveal, expanded, **1280×720** | EN-dark, EN-light, FA-dark, FA-light: Packages row y=571–611, Settings y=575–615 inside viewport 62–615.3; UIA ListItem Settings 606..646 px inside viewport 93..646 px — PASS | EN/FA × light/dark — PASS (+ Overview back to top, wheel after reveal is not pulled back, pointer click does not scroll) |
| Collapsed rail, 1280×720 | EN-dark, FA-light: Packages 612–652, Settings 616–656 in viewport 62–656; UIA PASS | EN/FA × light/dark — PASS |
| **DIR-03** focused-editor rail, 1280×720 | EN-dark, FA-light — PASS (nav + UIA) | EN/FA × light/dark — PASS |
| **1366×768** expanded | EN-light, FA-dark — Packages 619–659, Settings 623–663 in viewport 62–663.3 — PASS | EN/FA × light/dark — PASS |
| Capability notice naming, SET-05 1280×720 | EN/FA × light/dark: Button "Export redacted logs" keeps its name, no focusable element named by a notice title, notice = own Text, region = named Group — PASS | PASS (+ focusable=29 unnamed=0) |
| Notice with action, LIB-01 1600×1000 | EN-dark, FA-light: Button "Retry" keeps its name, notices are Groups — PASS | PASS (+ kit probe: 5 notice/region shapes incl. region without header icon) |
| Uncropped 9:16 (`BB_THUMB_FRAME_FULL_9_16`) | LIB-01 specimen screenshots EN-light, FA-dark (visual evidence only) | geometry asserts: default clamp unchanged; full 9:16 184×327.11; fixed-height letterbox 124.2×220.8 (h/w 1.7778) — PASS |

## 4. Negative controls (the tests detect the original defects)

**Linux headless** — baseline `33631e17` + `tests/ui/test_ui_ux03.c` compiled with `-DBB_UX03_NEGCTL_BASELINE=1`: `FAIL test_ui_ux03: 131 passed, 90 failed` (`evidence/linux-headless/test_ui_ux03_negctl_baseline_33631e17.log`); fix tree: `PASS test_ui_ux03: 233 passed, 0 failed` (`evidence/linux-headless/test_ui_ux03_fix.log`).

**Windows** — branch `ux/ux03-negctl` `37a8c9ba` = final tree with `nav_reveal()` not called, `bb_capability_notice` annotating "the previous component" (id 0, baseline line) and the region frame not a named group; tests unchanged (only `WILL_FAIL` on `test_ui_ux03` so CTest reaches the self-test). Dispatched phase03-build [48821765369](https://github.com/hassan-anari/Blueberry/actions/runs/48821765369), release [job 150112253348](https://github.com/hassan-anari/Blueberry/actions/runs/48821765369/job/150112253348): **failure, as expected**:
- `test_ui_ux03.exe` on Windows: `FAIL test_ui_ux03: 143 passed, 90 failed` (inverted by WILL_FAIL).
- Native self-test: **`ui selftest ux03: 0/34 checks FAIL`**, gui_exit=4 (screenshots 73/73 and UIA walks 31/31 still complete).
- Original defects reproduced: at 1280×720 keyboard focus on **Packages y=711–751, Settings y=753–793, below the sidebar viewport ending at 615.3** (rail/DIR-03 viewport end 656; 1366×768 viewport end 663.3); UIA ListItem Settings at 784..824 px vs viewport 93..646 px. **Preceding control renamed**: LIB-01 Button "Retry"=0 (renamed to the notice title; focusable element named by a notice title = 1); SET-05 region Group missing and the notice text doubled.
- Evidence artifact [blueberry-ph03-evidence-release-1 (negctl)](https://github.com/hassan-anari/Blueberry/actions/runs/48821765369/artifacts/16542174594) id 16542174594, SHA-256 `f8b72b08447a2f5be8fb24871948f76a4d9270de0613787b1903f25d29732f91`; `ux03_checks.tsv` copied as `evidence/windows/ux03_checks_negctl_release_37a8c9ba.tsv` (34 FAIL; SHA-256 `d4311a85171beb72277d54a872196934c6646db9ad28b0bbe15d13e9f269e765`). Debug-asserts [job 150112254010](https://github.com/hassan-anari/Blueberry/actions/runs/48821765369/job/150112254010): **failure, as expected** — same `143 passed, 90 failed`, `ui selftest ux03: 0/34 checks FAIL`, gui_exit=4 (evidence artifact id 16543564984, digest `sha256:891d81759e7c6f29d210bda40e10fc36a55b564791c163e7565b370ce4ebf134`, GitHub-reported). Stubs job PASS (no native UI, UX03 not applicable).

## 5. Local Linux runs (aarch64 sandbox, zig cc, Debug, BB_ASSERTS=ON, BB_WERROR=OFF — CI keeps GCC -Werror)

- `test_ui_ux03` (final tree): PASS 233/0.
- `ctest -L ui -j2` on the final tree: **42/43 PASS; `test_ui_overlay` Timeout at its 300 s limit** (unchanged test, not touched by UX03; the sandbox is a slow emulated aarch64 debug build running two tests in parallel). The same test passes on Windows release and debug-asserts on `6a772acd` (172/172). Solo re-run of the same binary without the CTest limit: `PASS test_ui_overlay: 113 passed, 0 failed`, rc=0, 454 s. Recorded as a local-environment timing limitation (FAIL under the 300 s CTest limit locally, PASS on its own and on Windows CI).

## 6. Register updates

`docs/development/ux02/PROMOTION_RECORD.md` § BB-UX03: L-1 fixed in kit (candidate), L-1b `bb_region_unavailable` same defect confirmed and fixed, L-2 option added, **L-4 (new)** sidebar keyboard focus below the fold fixed in the shell; L-3, O-1…O-4 unchanged. `SHARED_UI_HANDOFF.md` carries a short BB-UX03 note. All dispositions are candidate (pending final delta acceptance and integration).

## 7. Limitations and open items

- **Integration conflict (not resolved here — no merge):** current `phase03/integration` `3c5b00ea` (PH05-DS-INT03) conflicts with this branch in one hunk of `src/ui/bb_shell.c` (`bb_shell_run` self-test failure path: UX03 adds the `ux03` summary line and `cap.ux03_pass != cap.ux03_run`; INT03 adds `studio_detach_ctx()`). Resolution is to keep both; the integrator must re-run the gates on the combined tree.
- 9:16 option is verified by geometry asserts and screenshots only; adoption by Director #86 / Subtitle #93 is theirs (MIGRATION §3).
- Consumer `ds_notice` anchors (Director #86) stay until MIGRATION §2 conditions are met.
- Physical owner test on a real Windows desktop with a screen reader: NOT RUN (CI UIA client only).
- The Windows evidence is from GitHub-hosted runners at 100% scale; other DPI scales NOT RUN.

## 8. BB-UX03-I02 correction (focus-name lifetime)

The integration checkpoint `2a6b77d8` (QA01 merge of `6a772acd` into `3c5b00ea`) was blocked by an ASan stack-use-after-return
in `test_ui_ux03` (run [48836839604](https://github.com/hassan-anari/Blueberry/actions/runs/48836839604)). The shell now owns the
focused control's name (bounded copy). Corrected integration checkpoint **`ae72f2ef6cf71cb6451898cbaefa6805a3aabe9c`**: phase03-cr002-linux
[48949379276](https://github.com/hassan-anari/Blueberry/actions/runs/48949379276) PASS, phase03-build
[48949381904](https://github.com/hassan-anari/Blueberry/actions/runs/48949381904) PASS (Windows UX03 UIA/keyboard 34/34).
The same source change is on this branch. Full record: [I02_FOCUS_LIFETIME.md](I02_FOCUS_LIFETIME.md).

## 9. BB-UX03-INT02 (final integration)
Integrated and promoted; see [INT02_INTEGRATION.md](INT02_INTEGRATION.md). One combined-tree finding (INT02-F1): the Media
keyboard oracle keyed shell sidebar stops by rectangle, which the accepted sidebar reveal makes direction-dependent;
corrected in the Media self-test evidence path (`4308e5bb`), no product behaviour change.
