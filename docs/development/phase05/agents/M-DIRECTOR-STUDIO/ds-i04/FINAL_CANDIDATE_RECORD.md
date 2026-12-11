# PH05-DS-I04 — Director final integration closure — final candidate record

**Status: READY-FOR-DIRECTOR-FINAL-INTEGRATION** (author record; not independent acceptance, not a merge, not activation)

## 1. Identities

| Item | Value |
|---|---|
| PR / branch | #86 `phase05/director-studio` → `phase03/integration` (Draft, do not merge) |
| **Final executable SHA** | **`dc6ec514c2644dd23ec7da515b21e207e7875a2f`** (later commits on the branch are records only, `[skip ci]`) |
| Inputs | executable `fd131600`, records `17bcab7c`, QA #111 `95dc234a` (QA03 FINAL-DIRECTOR-PRODUCT-DELTA-VERDICT), BB-UX02 #109 head `78a8c23f`, native 1.6.0 / A1 admission candidate #115 `ae315eb9` (read only) |
| Baseline integrated | `phase03/integration` **`d41a7017`** (= promoted `48edf0f5` BB-UX02-INT01 + Calendar W03-A `07efc78e` + promotion record). Merge-base with the PR head = `d41a7017`; PR mergeable (fast-forward) |
| bb.director **0.8.1** | **unchanged, reused** (producer run 48646656304, never rebuilt): zip `0554be4d5e70803d5c246f1a5ecf12be47fd984870c9161649a89c7772ce2d28`, manifest `e96dc1e2c55f0b652fc0cfdde276fe76627ce446958611aa84b1d5fc638367ba`, sig `7b4a9df5718ae1ccea7480a5fed9a96adf7b8ed319663df72493338343e79a73` — verified by digest in run 48695911203 (`evidence/canonical_verify_run48695911203.txt`, statuses `ds/id/*`) |
| bb.director.gpu.r3d **0.7.0** | **unchanged, reused** (F4 run 48598081727): archive `12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b`, verified by digest in run 48695911203 |
| Engine / contract sources | `engines/director/src`, `engines/director/gpu`, `src/packages`, `include/`, `contracts/` **byte-identical to `fd131600`** (`git diff fd131600 dc6ec514 -- engines/director/src engines/director/gpu src/packages contracts include` is empty) |
| Packs 1.0.1 | canonical bytes (`PACK_CANONICAL_SUMS`), verified |
| No 0.8.2 | not issued; `director_view@1` not admitted; public contract not modified |

## 2. CI on the exact final executable `dc6ec514`

| Workflow / job | Run | Result |
|---|---|---|
| phase05-director-studio (dispatch, ref = `dc6ec514`) — all 4 jobs | [48695911203](https://github.com/hassan-anari/Blueberry/actions/runs/48695911203) | **success** |
| · Windows engine (0.6.0-config `dir_tests` 208/0, canonical 0.8.1 reuse, packaging rules, runtime 0.7.0 identity) | 149682888680 | success |
| · Windows combined Studio + GPU (lifecycle ASCII 39/0, Unicode 39/0, byte-identical frames + CPU golden, **ds_studio_ui 194/0** incl. real Win32 window U079–U086, 70 PNG, smoke; GPU sysgl 18/0, pin 3/0, fake 21/0, hang 7/0, Mesa ASCII 21/0, Mesa Unicode 21/0; **Studio on Mesa GPU 45/0 incl. U166/U167 + negative controls**) | 149685048328 | success |
| · Windows shared baseline, option OFF (A000 `director_view@1` refused, 3/0) | 149685048272 | success |
| · **Linux ASan + UBSan** (fatal, no suppressions): ds_studio_ui **168/0**, ds_lifecycle **39/0**, shared UI suites `ctest -L ui` **30/30** (Calendar W03-A, BB-UX02 foundation, shell, router …), 0 sanitizer reports | 149682887767 | success |
| phase03-build (PR #86 merge ref): Windows stubs / debug-asserts / release | [48695855174](https://github.com/hassan-anari/Blueberry/actions/runs/48695855174) | success (3/3) |
| phase03-e2e / phase03-win-e2e (PR) | 48695854999 / 48695855769 | success |
| contracts-v1 (PR + push) / server-ci / qa-phase03-backend-validation | 48695856473 + 48695847685 / 48695856292 / 48695856586 | success |

Superseded runs (own, documented): 48691820907 on `2a56eb5e` (failure: Win32 window close crash, see §4 A4, and a U085 harness counter), 48695545411 on `51e6409a` (cancelled: superseded by the baseline forward-merge).

## 3. Artifacts of run 48695911203 (separate deliverables and evidence)

| Artifact | Kind | Id | Digest |
|---|---|---|---|
| `director-combined-engineering-win64` (runnable `blueberry.exe` engineering build + kit + licences; no evidence inside; exe `4e6753db93b18ca03a2cecc17928ff4074a36f116dc9f6be9696f788016e95da`) | **runnable** | [16480700389](https://github.com/hassan-anari/Blueberry/actions/runs/48695911203/artifacts/16480700389) | `sha256:fd2445b6e10eaf2c90a6dd03f879623dd179dcf359bb3c934066715f8853ff3f` |
| `director-combined-packages-0.8.1` (the reused canonical 0.8.1 bytes, verified) | deliverable (unchanged identity) | 16479236551 | `sha256:3acf4def49fd7ce6e3ebb4f9590ea80727b9796bda598580074f31a4d77cbe4f` |
| `director-combined-evidence-win64` (Studio CPU + Win32 + GPU/Mesa logs, captures, UIA, lifecycle, status lines) | evidence | [16480755247](https://github.com/hassan-anari/Blueberry/actions/runs/48695911203/artifacts/16480755247) | `sha256:0140a36429547480ea72559d67d98c3f3d53a38299f5dfe5e3e102fe0363839c` |
| `director-studio-evidence-linux-sanitizers` | evidence | [16479749524](https://github.com/hassan-anari/Blueberry/actions/runs/48695911203/artifacts/16479749524) | `sha256:c3bfad58a279dad1556b4a65c6cefd5b74e8bd001fcd5ed0d344720aa63d7a9e` |
| `director-studio-evidence-engine` | evidence | 16478743634 | `sha256:4223828ec06958027d98e4066c1d6a3990e017e8e82d43b4b4fe00d6b0c078d3` |
| `director-studio-evidence-baseline` | evidence | 16478729436 | `sha256:05211491f4ae3577a649c96495fe8040f08b76b14d4841024cce1312d6171e63` |
| `director-combined-kit` / `-testkit` (CI inputs) | CI internal | 16478743612 / 16479166577 | `sha256:f851525a…8fd5` / `sha256:4a870e22…c18a` |

Excerpts committed under `ds-i04/evidence/` (status lines, U166/U167 GPU and CPU lines, Win32 cases, ASan summary, canonical verification) and `ds-i04/evidence/captures/` (Win32 + headless JPGs).

## 4. What changed (A–C), presentation and picking only

**A — QA03-F4 picking on the displayed frame (`src/ui/bb_director.{c,h}`).**
- A1. Every displayed viewport frame carries a stamp: orbit camera (`vp_yaw/pitch/dist`), working-copy generation (`vp_gen`; `scene_gen` +1 on every accepted edit / undo / redo / open / session drop) and size (`vp_w/h`).
- A2. A click is accepted only while the stamp equals the current camera, working copy and requested viewport size, with no edit queued or running and the frame still displayed (`displayed_frame_current`); otherwise `BBF_E_STATE`, nothing selected (`picks_refused_stale_frame`). The check is repeated when the pick job starts (an edit queued before the pick runs first → refused, never re-targeted).
- A3. The CPU pick reference of a GPU frame renders the **stamped** camera at the **stamped** size — never the newer working copy. A pick result naming an object the working copy does not have selects nothing and keeps the selection (`picks_refused_stale_object`). Park / resume guard (QA02-F4) unchanged.
- A4. Win32 lifetime defect found by this candidate's first Windows run: the window's CUI context is destroyed inside `bb_shell_run`, and the later `bb_shell_destroy` quiesce destroyed shot-strip thumbnails on that dead context (exit 139 after window 1). `bb_shell_run` now quiesces the Studio and forgets its textures before `cui_app_destroy` (Studio build only).
- Tests: U166 (setup, a orbit→click refused, b fresh frame selects what it shows, c viewport change→click refused, d resized fresh frame, e restored size, f hidden-session resume) and U167 (setup, a edit→click refused, b fresh frame, c click then edit before the pick job → refused, d frame no longer displayed, e deleted/stale object identity (fault-injected result id), f consistent again), on CPU frames (Windows + Linux ASan) and on live GPU frames (Mesa ICD).
- **Negative control** (`bb_ds_test_pick_legacy`, fault-injection builds only): the PH05-DS-I03 rule accepts the same clicks on GPU frames and selects what the displayed frame does **not** show (U166n: orbit + click → selected "-" where the displayed frame shows sofa; U167n: edit + click → "-" vs sofa) — the previous implementation fails U166a/U167a. On CPU frames the old rule is not wrong (the engine's id buffer is the displayed frame); recorded as INFO.

**B — QA03-F1/F2 integration and shared UX.** Forward-merged `07efc78e` then `d41a7017` (one include conflict) and #109 `78a8c23f`; conflicts in `src/ui/CMakeLists.txt`, `bb_shell.c` and en/fa i18n resolved additively (JSON valid, no duplicate keys). The Studio's own `editor_rail` / `editor_rail_prev` mechanism is **removed**; DIR-03 uses the shell's shared focused-editor rail (`sidebar_collapsed_now`, saved preference untouched) and the shared `bb_inspector_pane` (column ≥ 1366 px, 44 px strip + side sheet below — closes the DM6 column deviation). No third presentation implementation. Kept: 9:16 letterbox + safe guides, shot-strip geometry (uncropped 9:16 cards — L-2 still open in the kit), working-copy Undo/Redo, one Apply per section, the `ds_notice` id'd anchor for capability notices (L-1 still open in the kit). Tests U140 (shared rail + strip at 1280), U141 (side sheet in view, no escapes, all named).

**C — QA03-F3/F5/F6.** Refusal copy (EN/FA) says only what is true: nothing saved, edits stay open until the scene is closed, the schedule is managed by publishing / the published scene is kept — no "Unschedule in Publishing", no "create a new version" (U156/U157). `ds.agent_gated` without "(DS-07)", `ds.noengine.desc` without `director_view@1`; U130 denylist adds a gate-id pattern (DS-07, IR-10, TB-012, QA03-F4, name@1). Shot tiles show "FOV 55°" / «دید ۵۵°» (full sentence as accessible value + tooltip); scene-tree column 264 pt below 1600 px plus tooltips; U142 measures every object name and FOV label at 1280×720 EN/FA (20 labels, 0 truncated).

**D — Admission compatibility.** The Studio's candidate table `engines/director/studio/candidate/director_view_v1/bbf_director_view_v1.h` is structurally identical to the #115 (native 1.6.0) `director_view@1` block (same members after normalising comments and whitespace, `MIN_SIZE` 8+7 ptrs, `INFO_SIZE` 8+8 ptrs, feature `frame_info`). As QA03 confirmed, A1 refuses 0.8.1 (`table_min_size` 64 with the feature), so admission still needs one designated 0.8.2 run landed together with the row — owner decision, not done here. Production and physical gates unchanged.

## 5. QA03-F1 … F8 reconciliation

| # | Disposition |
|---|---|
| F1 baseline | **CLOSED** — on `d41a7017` (latest promoted); Calendar suites green under ASan (shared `ctest -L ui` 30/30) and in phase03-build; Studio suites green |
| F2 rail / pane | **CLOSED** — one rail (shared), shared `bb_inspector_pane`; Studio mechanism removed (U140/U141; promotion record L-3 resolved) |
| F3 refusal copy | **CLOSED** — truthful EN/FA, U156/U157 check the text |
| F4 GPU pick camera/scene | **CLOSED** — stamped displayed-frame rule, U166/U167 on CPU + GPU, negative controls fail the previous rule |
| F5 gate ids | **CLOSED** — strings fixed, U130 gate-id denylist |
| F6 truncation | **CLOSED** — short FOV label, wider tree column, tooltips; U142 |
| F7 shared kit (a) notice a11y naming, (b) 9:16 thumb | **OPEN in the kit (tracked as promotion record L-1 / L-2, no duplicate issue)** — Studio keeps the safe `ds_notice` anchor and its uncropped 9:16 card; adopt when the kit fixes land |
| F8 PR metadata | **CLOSED** — PR #86 title/body, this record and HANDOFF updated |

## 6. Remaining gates (unchanged, not touched)
Owner admission decision on `director_view@1` + 0.8.2 (with #115); DS-07 (IR-10 consent / approval binding); DS-08 lighting session-only; TB-012 physical GPU; physical HiDPI / IME / Narrator; TB-008 production signing; G11 / TB-023 licensing; OD-7 catalogue / install-on-demand; production activation **NOT AUTHORIZED**. Linux kit in the sanitizer job is a per-run engineering identity, never issued.
