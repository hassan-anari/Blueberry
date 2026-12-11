# PH06-MA-I04 — Final Media Presentation Closure: evidence record

Final executable source (tested): **`b8978b95e8117ac652549df2486470b474e4cfb6`** on `ph06-ma-i04-media-presentation`
(Draft PR #117 → `ph06-ma-i01-media-workflow`). Later commits are documentation only (`[skip ci]`).
Engineering TEST trust only; unsigned; not a release; no merge.

## CI on the final executable SHA
| Workflow | Run | Event | Head | Result |
|---|---|---|---|---|
| phase06-ma-i01 | [48765182433](https://github.com/hassan-anari/Blueberry/actions/runs/48765182433) | workflow_dispatch (ref = branch, head = final SHA) | `b8978b95` | **SUCCESS** |
| ↳ Windows x64 (real product path) | [job 149915138166](https://github.com/hassan-anari/Blueberry/actions/runs/48765182433/job/149915138166) | | | success |
| ↳ Linux (engineering ON and default OFF) | [job 149914960096](https://github.com/hassan-anari/Blueberry/actions/runs/48765182433/job/149914960096) | | | success |
| ↳ MA-06 Studio kit | [job 149914959512](https://github.com/hassan-anari/Blueberry/actions/runs/48765182433/job/149914959512) | | | success |

Superseded run (not cancelled, completed): [48760447252](https://github.com/hassan-anari/Blueberry/actions/runs/48760447252)
on `facf6811` — FAILURE; its actual failures and their corrections are listed below.

Shared gates raised by the `pull_request` event on the final SHA `b8978b95`: contracts-v1
[48765163822](https://github.com/hassan-anari/Blueberry/actions/runs/48765163822) SUCCESS, server-ci
[48765163828](https://github.com/hassan-anari/Blueberry/actions/runs/48765163828) SUCCESS. phase03-build, phase03-win-e2e,
phase03-e2e and qa-phase03-backend-validation were **NOT RUN** for this delta (not dispatched; outside the assigned
scope, which named the phase06-ma-i01 workflow).

## Artifacts of run 48765182433 (deliverable and evidence separate)
| Kind | Name | Id | Digest (SHA-256 of the artifact ZIP) | Expires |
|---|---|---|---|---|
| **deliverable** (portable engineering build, no packages, no weights) | ph06-ma-i01-blueberry-engineering-win64 | 16513659880 | `8a2727f2a603e8f19e8204c8d33c21eded3fc939b5312d7dbc5ec67cc293893c` | 2027-01-10 |
| evidence (Windows) | ph06-ma-i01-evidence-win64 | 16513809766 | `c23a1e244f2a088c8626f9dae0b2292fa791bdb4ecc31796fef48cca9a421286` (verified on download) | 2027-01-10 |
| evidence (Linux) | ph06-ma-i01-linux-evidence | 16513746129 | `7c30d3a233fcda98dd2c93975e669283cce8dcf40a051532820464fa54da67b5` | 2027-03-11 |
| evidence (MA-06 kit) | ma06-studio-kit-evidence | 16512980665 | `927b3263ea9b5538fc98685268277d59c0bba0072344252d5a45e9f862f0ce28` | 2027-01-10 |
| internal (job hand-off, 7 days) | ma06-studio-kit | 16512601012 | `a5a922e34aad4a6f8a9033211eaaec940a6075e5014e08cd17e1373e1b308068` | 2026-12-18 |

Artifact URLs: `https://github.com/hassan-anari/Blueberry/actions/runs/48765182433/artifacts/<id>`.
Upload guard: no model weights and no packages in any upload. Toolchain line: `ev/toolchain.txt`
(`source_sha=b8978b95… run=…/48765182433 attempt=1`).

## Owner gates B1–B4 (verdict document not found; owner task text used — see HANDOFF)
| Gate | Result (Windows CI, real `blueberry.exe`, Win32 backend) | Evidence file |
|---|---|---|
| **B1** drawer containment + scroll | **PASS** — 14 OV-03 captures (MA-RUN EN/FA × light/dark × 1280×720 + 1600×1000 with 5 populated jobs; MA-JCEND list scrolled to its end ×4; MA-KEYJ1 12 jobs ×2); every capture: drawer inside the window, list viewport inside the drawer, footer inside the drawer and below the list, ≥ 5 jobs; list scrolls (content taller than the viewport) in all 14; coverage (1280, EN), (1280, FA), (1600, EN), (1600, FA). Headless `ma_present_test` (ctest) 114/0 incl. keyboard reveal of the last row | `ma_contrast.txt`, `ui-media/ma_contrast.json` (`b1`), `ui-present/MA-PRESENT_*.png`, `ctest.txt` |
| **B2** contrast, full results, zero exemptions | **PASS** — 71 captures, **4865 text nodes** (4.5:1; 3:1 large) + **305 non-text measurements** (3:1), **0 below the minimum**, lowest enabled text ratio **4.55**, **exemptions: none**; OV-03 drawer's own nodes measured: **228**; page nodes occluded by the drawer (not visible, not measured, not exempted): 264; list rows scrolled out of the viewport (measured on MA-JCEND): 38; inactive controls (WCAG 1.4.3 exception, per node): 260; progress bars with no fill rendered (0 %): 4; pairing 71 captures / 0 errors | `ma_contrast.txt`, `ui-media/ma_contrast.json` (`exemptions: []`) |
| **B3** playhead + 3:1 non-text | **PASS** — 15 MEDIA-02 captures at 1600×1000 (EN/FA × light/dark all covered): playhead handle and line 15.14:1 (dark) / 15.25:1 (light), waveform bars ≥ 3.54:1; progress fill vs track ≥ 7.12:1 (dark) / 10.44:1 (light) wherever a fill is rendered; timeline ruler labels gated as text (4.5:1). 2 captures at 1280×720 have the timeline below the fold (reported, not counted). Audio playback stays truthfully disabled ("No sound output in this build") | `ma_contrast.txt` (B3 lines), `ui-media/MA-DET*_1600x1000.png` |
| **B4** header at 1280×720 | **PASS** — 6 checks: Import media (EN 144 px, FA 142 px), Relink (97 / 121), Transcribe (128 / 103) as wide at 1280 as at 1600 and inside the window (no truncation) | `ma_contrast.txt` (B4 lines), `ui-media/MA-DET_*_1280x720.png`, `MA-LIB_*_1280x720.png` |
| Keyboard K1–K8 | **PASS** — 6 traversals: MEDIA-01 EN-dark / FA-light 49/49 stops; MEDIA-02 EN-dark / FA-light 34/34; OV-03 drawer open (12 jobs, 1280×720) EN-dark / FA-light 60/60 (11 drawer stops, 8 in the scrolling list, none out of view); K1 complete, K2 named, K3 ring visible, K4 reverse order, K5 reading order, K6 no repeat, K7 drawer list in view, K8 unique names | `ma_keyboard.txt`, `ui-media/ma_keyboard.json`, `ui-media/ma_keyboard_*.tsv` |
| Screenshots / UIA | 71 captures (≥ 71 required), uia_pass=9 | `ui-media/selftest_stdout.txt` |
| ctest (shared regression, heavy excluded) | Windows **145/145**; Linux ON **142/142**, default OFF **145/145** | `ctest.txt`; Linux job log |

## Functional evidence preserved (unchanged scope, re-run on the final SHA)
| Gate | Result |
|---|---|
| ma_core_test (real storage) | 243 / 0 |
| ma_func (real package manager, exact issued bytes, host jobs, engines, persisted records) | **41 / 0** (incl. F09 60-minute recording, F05 retry/history) |
| Issued packages (DUR-5 bundle recovery, no run-id download) + check_issued | RECOVERY OK; 6 packages, 0 refused |
| Model packages | reproduced from pinned upstream weights by the unchanged I02 step and identity-checked against the issued manifests (check_issued); **no package was rebuilt/issued by I04** |
| MA-06 producer → consumer handoff (throw-away merge with PR #93 pinned `44c3b108`) | ma_ss_handoff **25 / 0**, 4 recorded consumer findings (unchanged) |
| Transcript handoff schema (`transcript.v1.json`) | valid (`handoff_schema.txt`, `handoff_long_schema.txt`) |

## Before → after (non-gating re-measure of the frozen I02-FINAL evidence)
Frozen artifact 16474807546 (executable `44994093`, run 48684191228), digest verified in CI
(`b0958f5f29c4209dfa935aceeef05b13636817c2aa9679fa9b3f8a9b201c45dd`: OK), measured with this run's harnesses:

| | Before (44994093) | After (b8978b95) |
|---|---|---|
| Contrast below minimum | **20** (lowest enabled text 1.20:1); 0 drawer nodes measured | **0** (lowest 4.55:1); 228 drawer nodes measured |
| B1 | FAIL (no drawer geometry; fifth row + footer drawn outside the drawer) | PASS |
| B3 | FAIL (no playhead) | PASS |
| B4 | FAIL ×6 (Reli… / Transc… at 1280) | PASS ×6 |
| Keyboard | FAIL (K8: duplicate "Dismiss" on MEDIA-01) | PASS (6 traversals incl. OV-03) |

Side-by-side sheets (10): `i04-before/sheets/before_after_*.png`; before reports `i04-before/ma_contrast_before.{txt,json}`,
`i04-before/ma_keyboard_before.txt`.

## Failures on the way and their corrections (run 48760447252 on `facf6811`)
| Failure | Cause | Correction in `b8978b95` |
|---|---|---|
| ctest `ma_present_test` 109/4 (Linux) and 106/7 (Windows): `bb_shell_write_png` −2 | test relied on parallel UI suites to create `build/ui-evidence` | test creates its own evidence directory (`2447ca3f`) |
| B1 FAIL ×14 (`footer_below_list` / `footer_in_drawer`) | geometry record only: `cui_last_rect` after a text returned the last row's 16×16 icon; the drawer itself was correct in the pixels | footer is its own box; rectangle read by id |
| Contrast 8 × progress 1.15–1.23:1 | harness: at y = 173.7 the anti-aliased edge row of the track outnumbered a 9 % fill and was taken as the fill (real fill 7.12:1) | progress read only on fully covered pixel rows/columns; thresholds unchanged |
| Contrast 5 × "Notifications 0" 4.39:1 (light) | real defect: inactive tab label (kit secondary text) on the segmented track | that control's secondary token raised to ≥ 5:1 against the sRGB track (5.04:1 light, dark unchanged 6.41:1); shared theme untouched |
| Keyboard OV-03 K8 (and K4/K6) | real defect: 7 queued transcriptions of one file all named "Cancel: Transcribe “sp_off.mkv”"; harness keyed list stops by rectangle, which follows the scroll offset | ordinal added to the accessible names of rows sharing a title; list stops keyed by name + tree index (K7 still requires them in view) |
| MA-06 "combined tree could not be made" | I04 restructured the drawer in `bb_shell_jobs.c`; PR #93 changed three status texts in the old structure | `tools/ci/ma06_merge.py` keeps the I04 drawer blocks and re-applies PR #93's three text changes (each must match once); real reconciliation: B-UI owner |

No threshold was lowered and no exemption was introduced at any step.

## Open findings (non-blocking for B1–B4; owner disposition requested)
| Id | Finding | Scope / owner |
|---|---|---|
| I04-F1 | Progress **track** vs drawer background is 1.17:1 (dark) / ~1.15:1 (light). The fill vs track passes (≥ 7.12:1); at 0 % no fill is drawn and the value is conveyed by the "0 %" text of the row. Track boundary is drawn by the shared CUI `cui_progress` control | shared kit (B-UI / CUI) |
| I04-F2 | `bb_shell_jobs.c` drawer restructure (scroll area, pinned footer, named group/list/progress, unique names, tab label token) touches the shared Job Center: needs B-UI owner review; conflicts with PR #93's three status-text changes are resolved only in the throw-away MA-06 tree | B-UI owner |
| I04-F3 | Shared `bb_present.h` / `bb_ui_kit.h` (PR #109) are promoted in `phase03/integration` (record `d41a7017`) but not on this base; not adopted, to keep this delta independently mergeable. `SHARED_UI_HANDOFF` §2 Media row stays open | integration |
| I04-F4 | B3 is measured at 1600×1000 only; at 1280×720 the MEDIA-02 timeline is below the fold in the default capture (2 captures reported as not wholly visible) | Media (informational) |
| I04-F5 | phase03-build, phase03-win-e2e, phase03-e2e and qa-phase03-backend-validation were not dispatched for this delta (contracts-v1 and server-ci ran on `b8978b95`: SUCCESS) | owner decision at admission |

## Reproduce
```
gh workflow run phase06-ma-i01.yml --ref ph06-ma-i04-media-presentation      # head b8978b95
python tests/media_workflow/ma_contrast.py <evidence>/ui-media
python tests/media_workflow/ma_keyboard.py <evidence>/ui-media
ctest --test-dir build -R ma_present_test --output-on-failure                 # BB_ENG_MEDIA_WORKFLOW=ON
```
