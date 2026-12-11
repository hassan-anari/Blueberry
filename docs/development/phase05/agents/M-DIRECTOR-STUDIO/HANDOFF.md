# PH05-DS-I01 / I01-CONT — Director Studio product implementation — handoff

| Field | Value |
|---|---|
| Task | PH05-DS-I01-CONT: completion of Director Studio in the real Blueberry desktop application (DS-01..DS-08 of `docs/development/phase05/agents/M-DIRECTOR/DIRECTOR_STUDIO_TRACKING.md`) |
| Baseline (frozen input) | `1b9270d0e1011bf7f86df5ca2b210d786cdddd20` (= `phase03/integration` at PR #84 merge) |
| Branch / PR | `phase05/director-studio` → Draft PR #86 into `phase03/integration` (**no merge, no activation, no signing, no deployment**) |
| Starting point | handover `8e40f1e2aa583886381638a6816b0f77be72780b` (on top of `51de6da7…`). Confirmed present: `engines/director/studio/tests/ds_studio_ui.c`, `bb_ds_pending()` (`src/ui/bb_director.{c,h}`), BB_UI_SELFTEST Studio frame wait (`src/ui/bb_shell.c`). Nothing was missing; no sandbox-only work was assumed |
| **Candidate executable SHA** | **`30f6f481a80e93b6822371ea1805dfcb63d97f1b`** (later commits are docs-only, `[skip ci]`) |
| **Windows CI** | `phase05-director-studio` run **48620805694** — all 3 jobs success: <https://github.com/hassan-anari/Blueberry/actions/runs/48620805694> |
| Other CI on the candidate | contracts-v1, server-ci, qa-phase03-backend-validation, phase03-e2e, phase03-win-e2e: success (phase03-build was still running when this was written) |
| **Status** | I01: READY-FOR-DIRECTOR-STUDIO-I01-ACCEPTANCE (superseded). **Current: PH05-DS-INT01 READY-FOR-ATOMIC-DIRECTOR-ADMISSION** on branch `phase05/director-admission-candidate` (executable `6d4f42ad`; 0.8.2 NOT issued). PR #86 itself stays at the accepted I04 configuration — final executable `dc6ec514`, see the last section and `ds-i04/FINAL_CANDIDATE_RECORD.md` |

## 1. Package identities
| Package | Identity | Notes |
|---|---|---|
| bb.director **0.6.0** | archive `1dde7de8…0d9a`, manifest `060b8ea6…8d27`, DLL `0ba9d9e3…233f` | **untouched**: never rebuilt as a package, re-signed or re-emitted. CI compiles the 0.6.0 *configuration* of the shared engine sources only to re-run the accepted `dir_tests` (194/0) |
| bb.director **0.7.0** | archive `7db530c5aab4808b22fd775aacf2f2175dee7553e9506b82beb5ce6bbd4b5c90`, manifest `b25abea23acf74dcc2ede6552133d0443652fe718ec58430a1b9788746327f27`, sig `1b491fb125e45b4cbe3dc4178fa45b91d4c7e515b439f3006e54bda54c6eb299` | produced once (run 48607030589, source `5b5bdbcf…`). **SUPERSEDED, not for use**: leaks 3 process handles per load/unload on Windows (L005) |
| bb.director **0.7.1** (candidate) | archive `23a3efa5b46f897fcb07d08ffb5f88d62185f1852d6dc7e9e59a4621b5d756b6`, manifest `8955e228029a8b0a9636a055fb0df5621cd567aa309f3656b9137148883d7820`, sig `7b97929ea821aca776de85ec472a25c0abf69e626c7ce8d3f2ffcb85efd63f38` | produced **once** by run 48618151558 (source `bca282f0f01b0e170c4dce3cdd807faab9ff38cc`, `provenance.task` PH05-DS-I01, capabilities `director@1, director_view@1`, TEST signature). Pinned in the workflow (`CANON_070_*`): every later run downloads and verifies these bytes; run 48620805694 tested exactly them |
| bb.materials.core / bb.assets.interior **1.0.1** | canonical accepted bytes (`PACK_CANONICAL_SUMS`) | **reused**: the producing run re-created them from `0f17e0b3` and verified every file byte-for-byte; no new pack identity |

## 2. Artifacts (separate deliverables and evidence)
| Artifact | Kind | Run / id | Artifact digest |
|---|---|---|---|
| `director-studio-packages-0.7.1` (canonical kit: 0.7.1 + packs 1.0.1 + packages.json + SHA256SUMS) | deliverable | 48618151558 / [16439659405](https://github.com/hassan-anari/Blueberry/actions/runs/48618151558/artifacts/16439659405) | `sha256:6ef007ca…72d14` |
| `director-studio-engineering-win64` (runnable `blueberry.exe` engineering build + `engineering/director` kit + licences, no evidence) | deliverable | 48620805694 / [16443050932](https://github.com/hassan-anari/Blueberry/actions/runs/48620805694/artifacts/16443050932) | `sha256:0c98d31a…c1593` |
| `director-studio-evidence-win64` (ds_lifecycle ASCII/Unicode + frames + compare, ds_studio_ui log + 40 PNGs incl. real Win32 window captures + UIA TSVs, smoke) | evidence | 48620805694 / [16442996024](https://github.com/hassan-anari/Blueberry/actions/runs/48620805694/artifacts/16442996024) | `sha256:1bbd60eb…050c0` |
| `director-studio-evidence-engine` (toolchain, dir_tests 0.6.0-config, pack identity check, packaging rules) | evidence | 48620805694 / [16439729634](https://github.com/hassan-anari/Blueberry/actions/runs/48620805694/artifacts/16439729634) | `sha256:7ba09ad3…f4f5` |
| `director-studio-evidence-baseline` (A000 probe) | evidence | 48620805694 / [16443865192](https://github.com/hassan-anari/Blueberry/actions/runs/48620805694/artifacts/16443865192) | `sha256:1dd7f84a…b6407` |
Results are also posted as commit statuses `ds/*` on the tested SHA.

## 3. Windows results (run 48620805694 on 30f6f48)
| Job / suite | Result |
|---|---|
| engine: accepted `dir_tests`, 0.6.0 configuration of the shared sources | 194 pass / 0 fail |
| engine: designated 0.7.1 bytes + canonical packs verified; capabilities + task; packaging rules | PASS |
| baseline (option OFF): `ds_lifecycle baseline` (A000 director_view@1 refused) | 3 / 0 |
| `ds_lifecycle engineering`, ASCII root `C:/bb ds ascii` | 39 / 0 |
| `ds_lifecycle engineering`, root `C:/bb ds پوشه‌ها ü ✓` | 39 / 0 |
| frames ASCII vs Unicode installation (host_wide, studio_orbit, after-edit, shot, 9:16) | byte-identical |
| `ds_studio_ui` (shipped shell headless + REAL Win32 window, root `C:/bb studio پوشه‌ها ü ✓`) | 81 / 0, 40 PNG |
| Win32: U080 window created, U081 self-test captures + UIA walks (EN/FA × Light/Dark), U082 teardown 0 leases | PASS |
| engineering `blueberry.exe` smoke (native self-test) | PASS |

## 4. What changed in I01-CONT (and why)
**Product (`src/ui`)**
- Viewport showed nothing: `cui_color` is 8-bit RGBA but the paint used 0..1 floats, so the engine frame was drawn with alpha 1/255. Fixed; the selection / shot label is now a shaped text badge (correct FA/RTL bidi) instead of glyphs painted into the canvas.
- Number fields: one per row with the unit, wide enough for values; every field has an accessible name ("Position (m) X", "Field of view", …) and exposes its committed value. Typed values commit on Enter (U032a/U032/U034).
- Inspector is an independently scrollable column (wide layout); viewport height leaves room for the status row (two lines) at every size.
- Lighting intensity slider was the one unnamed focusable element in the Win32 UIA walk: named + valued.
- DS-06 failure atomicity: verified pins are taken **before** the document write and released again when the write fails; a failed pin writes nothing; the scene the engine already committed is kept and stored exactly once on retry (no second engine commit, no revision gap); edits after a commit stay unsaved.
**Engine (`engines/director`)**
- `dir_dllmain.c`: bb_director.dll destroys its 3 static winpthreads mutexes at FreeLibrary (L005 on Windows: +3 handles per load/unload). → new identity 0.7.1.
**Tests / harness**
- `ds_studio_ui`: registry bound to storage as the composition root does (U041); real Ctrl release before typing; shot **list item** vs toolbar segment (U033); real wheel scroll of the inspector (U036a); the "other writer" fixture writes a valid revision chain (cause of U050–U05x / U060 / U061 / U070: reopen got FORMAT); failure-atomicity cases U039/U048a-c; DPI 1.25/1.5/2.0 (U055); text overflow (U05y) and named focusable elements (U05z) in every variant; EN/FA × Light/Dark × 1600×1000 / 1280×720 (+1920×1080 collapsed) headless and in the Win32 window; UTF-8 argv on Windows.
- `ds_lifecycle`: compiled on Windows for the first time (windef.h `OUT` macro clash fixed); **S022 kept as the original DS-05 engine requirement** (destroy() with an open session closes it and releases every lease — verified on the canonical installed DLL, engine-contract probe); the host unload refusal is a **separate finding S022H** (not a redefinition); L005 per-phase handle diagnostics.
**Repository hygiene**
- The candidate header had been placed under `contracts/proposals/` (handover, `[skip ci]`), which the server contract gate rejects as an unapproved contract change; moved unchanged to `engines/director/studio/candidate/director_view_v1/`. `contracts/` equals the admitted baseline.

## 5. DS criteria (author evidence; exit criteria unchanged)
| DS | State |
|---|---|
| DS-01 | candidate behind `BB_ENG_DIRECTOR_STUDIO` (default OFF); baseline refusal A000 on Windows; **admission proposal** `engines/director/studio/candidate/director_view_v1/ADMISSION.md` |
| DS-02 | 0.7.1 produced once, digests §1; 0.6.0 untouched; 0.7.0 superseded; packs reused |
| DS-03 | S001–S022 + X002 through the real host on the canonical 0.7.1 DLL, ASCII + Persian/mixed-Unicode, byte-identical |
| DS-04 | viewport/frames released exactly once/picking/editing/NOT_FOUND vs VERIFY in the shipped shell, headless + real Win32 window |
| DS-05 | S022 (engine destroy with open session) PASS; S022H host refusal PASS; L001–L005 (no lease/handle growth) PASS |
| DS-06 | exact-base save/update, stale base refused (nothing written), verified pins, failure atomicity, reopen byte-identical |
| DS-07 | GATED — no Agent-proposed edit path exists; UI says so |
| DS-08 | session-only, labelled (option A); owner decision record `DS08_LIGHTING_DECISION.md` |
| GPU | disabled (not built, not run) |

## 6. Remaining dependencies
1. Owner: DS-01 admission decision (ADMISSION.md §5) and contract text admission by its owner.
2. Owner: DS-08 choice (A recommended).
3. DS-07: IR-10 consent / approval binding (unchanged gate).
4. One focused independent QA of the product path (DS-01..DS-06) on the candidate SHA and the pinned 0.7.1 bytes.
5. Production signing (TB-008), licensing G11/TB-023, GPU (F4 NO-GO) — unchanged external gates.
6. DPI on Windows: real Win32 captures ran at the runner's 96 DPI; 125/150/200 % were verified on the shipped shell headless (U055). A physical HiDPI owner check is still recommended.

## 7. Reproduction (Linux, local)
```
# engine candidate (Linux local identity only; the canonical 0.7.1 is the Windows artifact above)
cmake -S $R/engines/director -B bd7 -G Ninja -DDIR_ENGINE_VERSION=0.7.1 -DDIR_ADVERTISE_VIEW=ON && ninja -C bd7 bb_director dir_describe
bd7/dir_describe em.json
python3 $R/tools/director/package.py --engine-dll bd7/bb_director.so --engine-entry bb_director.so --platform linux-arm64 --engine-manifest em.json \
  --packs $R/engines/director/packs --version 0.7.1 --out canon --source-sha local --packs-source-sha 0f17e0b3abd540a715f055a57aecc098a82a8bdd --task PH05-DS-I01
cmake -S $R -B be -G Ninja -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DBB_WERROR=OFF -DBB_ENG_DIRECTOR_STUDIO=ON -DCMAKE_PROJECT_INCLUDE=$R/engines/director/studio/tests/ds_inject.cmake
ninja -C be blueberry ds_lifecycle ds_studio_ui
be/ds_lifecycle engineering /tmp/dsl/root "$PWD/canon" /tmp/dsl/out 0.7.1 1.0.1
be/ds_studio_ui /tmp/dsu/root "$PWD/canon" /tmp/dsu/ev
```
(Linux packs re-produced locally differ from the canonical bytes only because of the platform's zlib; Windows CI verifies the canonical identity.)

## 8. Checkpoints (I01-CONT)
| Commit | Content | CI |
|---|---|---|
| `b635d03` / `ea98e42` | product fixes / test fixes | `[skip ci]` |
| `5b5bdbc` | Windows workflow | run 48607030589 (engine PASS; gate script bug) |
| `bce39cf` … `ced6f25` | 0.7.0 designation, docs, header moved out of contracts/ | run 48608443101 (Windows compile break found) |
| `a6cc9b0` | ds_lifecycle Windows compile fix | run 48611359899 (L005, argv found) |
| `1128105`, `a104f56`, `bca282f` | UTF-8 argv, engine L005 fix → 0.7.1, workflow fix | run 48618151558 (0.7.1 produced; UIA one unnamed element) |
| **`30f6f48`** | UIA slider name, U05z, 0.7.1 designated | **run 48620805694 — all green (candidate)** |

---

# PH05-DS-I02 — Checkpoint A (B1: empty real Win32 viewport) — VERIFIED ON WINDOWS

| Field | Value |
|---|---|
| Checkpoint A executable SHA | **`b951066ca35d178bbe2fc3e15896c31c2eb11bf4`** (this records commit is docs-only, `[skip ci]`) |
| Windows CI | `phase05-director-studio` run **48638497034** — engine, baseline, studio: all success <https://github.com/hassan-anari/Blueberry/actions/runs/48638497034> |
| Engine bytes | canonical **bb.director 0.7.1 unchanged** (verified by digest in the run: archive `23a3efa5…56b6`) |
| ds_studio_ui (Windows, mixed-Unicode root) | **131 passed / 0 failed** (was 81) |
| Evidence artifact | `director-studio-evidence-win64` 16452996674 `sha256:29aaaae29610abcce8cbf70eb07706531e9cb214327996a304413741e368c179` |
| Runnable artifact | `director-studio-engineering-win64` 16452911681 `sha256:818f61765707269f33f1da485d8c5d5631d0b41ae016ab7ac086772620fd40da` |
| Engine / baseline evidence | 16452108462 `sha256:cff41b1e…ca50` / 16453136146 `sha256:1ea59f07…eef1` |

## B1 root cause (both product and harness)
Reproduced from run 48620805694 `studio/window/DS-WIN_*`: the viewport well was empty in every real-window capture while
the status row said `687 × 660 BGRA8 · 39/39` and the 1280×720 captures still reported the 1600×1000 frame size.
1. **Product (resize/size request):** the viewport asked for its render size as canvas points × `sh->scale`; `sh->scale`
   is the headless shell's pixel ratio and **0 in the Win32 window**, so the window never requested a frame of its own
   canvas (initial size or resize).
2. **Product (context lifecycle):** a frame received with **no UI context** (`bb_ds_poll(NULL…)`) still set the displayed
   size / sequence and counted as shown; a context attached later had no texture and never asked for a frame.
3. **Harness:** `ds_studio_ui` opened the window's scene with `bb_ds_wait_idle(NULL)` (a frame without a context) and
   judged the window only by frame counters (`frames_released == frames_received`).

## Fix
- Render size = drawable canvas × (headless scale, else the window's DPI scale) (`bb_shell_director.c`).
- A frame is **displayed** only when uploaded into a texture of the live context (`frames_displayed` /
  `frames_undisplayed`); with no context it is released exactly once, keeps no displayed size/sequence (nothing to pick)
  and is requested again when a context attaches. The textures' context is tracked: attaching or replacing a context
  invalidates stale texture state and re-requests the viewport and the shot preview (`bb_director.c`).
- Frame ownership unchanged: every frame released exactly once (U078: received 43 = released 43 = displayed 42 + undisplayed 1).

## Regressions (real pixels, not counters)
- `U100` every populated headless snapshot (DS06–DS13, DS20 variants incl. 1920×1080 collapsed / 1366×768, DS21 at
  125/150/200 %): the viewport region located through the accessibility tree, aspect-fit as painted, rounded corners
  excluded (badges/text are outside the canvas), compared with the displayed frame: mean abs diff, luma spread, colour
  count, empty-well fraction, and frame size == drawable canvas in device pixels.
- `U072–U078` no-context frame not displayed; attach requests a frame; context replacement (second shell, 1280×720);
  resize follows the canvas; restore; pick on the restored context's displayed frame; exactly-once release.
- `U079–U086` real Win32 window (via the BB_UI_SELFTEST observer hook `bb_shell_selftest_observe`, selftest only):
  13 captures in window 1 (EN/FA × Light/Dark × 1600×1000 and 1280×720, 1920×1080 collapsed, shot camera, orbit, pick,
  resize after pick) + 4 in a second window (context replaced, scene reopened): **every capture PASS** with mean abs
  diff 0.00 against the expected frame; camera/orbit/pick PASS (sofa picked).
- Known evidence nit: the second window rewrites `studio/window/manifest.tsv` (window 1 rows lost; PNGs and log intact) —
  fixed in checkpoint B (separate directory).

---

# PH05-DS-I02 — Checkpoint B (Studio + GPU consolidation) — READY-FOR-DIRECTOR-COMBINED-TARGETED-ACCEPTANCE

| Field | Value |
|---|---|
| Checkpoint A (B1) | executable `b951066ca35d178bbe2fc3e15896c31c2eb11bf4`, Windows run 48638497034 (records `92ff12f9`) |
| **Checkpoint B executable SHA** | **`1a29f4ccc57588051dc6d9e014dcb0142adca3d4`** (designation of the 0.8.1 producer; later commits are docs-only `[skip ci]`) |
| Producing run of bb.director 0.8.1 | **48646656304** @ `1aedea2cfe1d64d7645d33738071a9f616408be0` — all jobs success |
| Verification run on the final SHA | **48649791949 — all 3 jobs success, <https://github.com/hassan-anari/Blueberry/actions/runs/48649791949>** (reuse path: downloads + verifies the 0.8.1 bytes, all suites again) |
| Merged inputs | GPU PR #85 head `64afe0854dc99f1f29da23d853c0a2c90077bb1a` (accepted by QA PR #94, `421f9a2a`); Studio base = checkpoint A |
| Promoted baseline | `ac7f57bf` = current `phase03/integration`; the combined branch merges into it **without conflicts** (`git merge-tree`); not merged (no shared-baseline merge) |

## 1. Identities
| Package | Identity | Status |
|---|---|---|
| **bb.director 0.8.1** (combined candidate) | archive `0554be4d5e70803d5c246f1a5ecf12be47fd984870c9161649a89c7772ce2d28`, manifest `e96dc1e2c55f0b652fc0cfdde276fe76627ce446958611aa84b1d5fc638367ba`, sig `7b4a9df5718ae1ccea7480a5fed9a96adf7b8ed319663df72493338343e79a73` | produced **once** by run 48646656304 (source `1aedea2c`, `provenance.task` PH05-DS-I02, capabilities `director@1, director_view@1`, `uses_gpu` true, runtime bound `=0.7.0`, runtime package-manifest digest `f6de234c…82db` compiled in, no PE timestamp, TEST signature); designated in the workflow (`CANON_*`) |
| bb.director 0.8.0 | archive `a5eb42414d60315d…`, manifest `e9ab3322…`, sig `d932c8ff…` (run 48643086342, source `e9b43ed1`) | **SUPERSEDED, not for use**: session-resident GPU runtime grew +50 OS handles over 50 Studio session cycles on the Mesa ICD (G021). Never reused |
| bb.director 0.8.1-test.1 | rebuilt per run (`DIR_TEST_HOOKS`, no digest pin) | **TEST identity, NOT FOR USE**: only for the test-double runtime cases (fake, hang) |
| bb.director.gpu.r3d **0.7.0** | archive **`12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b`**, manifest `f6de234c45c902b5e53f589a6cb65fdbafe2d39c38b3c6069f10503671af82db`, sig `7902e4b8…44f8` | **exact accepted bytes reused** (downloaded from F4 run 48598081727 artifact `director-gpu-packages`, verified by SHA-256 in every run; never rebuilt) |
| bb.director 0.6.0 / 0.7.0 (all three byte sets) / 0.7.1 | unchanged | never rebuilt, re-signed or re-emitted |
| bb.materials.core / bb.assets.interior 1.0.1 | canonical bytes | reused, verified byte-for-byte |

## 2. Artifacts of the verification run 48649791949 on the final SHA (packages = the 0.8.1 bytes of producer run 48646656304, verified; the container digests differ from the producer run's artifacts 16456518930 `e33b8f22…` / 16456417253 `a8c620bc…`, the files inside are identical)
| Artifact | Kind | Id | Digest |
|---|---|---|---|
| `director-combined-packages-0.8.1` (0.8.1 + packs + packages.json + SHA256SUMS) | deliverable (package set) | 16457997022 | `sha256:1bc3787455ee6ee23c15d5ee1a78a448cdf3bf445b5b7636395c6b4292b462cb` |
| `director-combined-engineering-win64` (runnable `blueberry.exe`, fault injection compiled out, + `engineering/director` kit with the optional runtime 0.7.0) | deliverable (runnable) | 16458442335 | `sha256:cbd020dd7ff17989908ee76a6c6a3c35c0d73027161af81c4277b9b1b890be3b` |
| `director-combined-kit` (0.8.1 + packs + runtime 0.7.0, one packages.json) | deliverable (install kit) | 16458166833 | `sha256:07a02c8ba447a110ba5be0e3b8b5674c5d7a9b63638412f7ed8b2bcb6050e920` |
| `director-combined-evidence-win64` (lifecycle, CPU golden, Studio suite + 55 PNG incl. real Win32 windows, GPU route logs + GPU PNG, Mesa ICD record, gate) | evidence | 16458134456 | `sha256:ddbcaa9786484e8e95cb7dba70f001794e9d9834cdba36f8e6158225bea67950` |
| `director-studio-evidence-engine` (toolchain, dir_tests 0.6.0-config 208/0, manifest check, identities) | evidence | 16457997076 | `sha256:3e354a70d610ee37f29f34fb80baf914ee970a2e31380058a01375f70aa95efa` |
| `director-studio-evidence-baseline` (A000) | evidence | 16457422187 | `sha256:febf83acf0a66d62f4a3d3c24b75842fea55180ebdb8f00789c89f683a32b639` |
| `director-combined-testkit` (test identity, runtime + refusal identity, test-double runtime) | test input (not a deliverable) | 16458340630 | `sha256:b30ad514…8f84` |

## 3. GPU / Studio acceptance matrix (Windows; producer run 48646656304 and verification run 48649791949, identical outcomes; author evidence, not independent acceptance)
| Requirement | Evidence | Result |
|---|---|---|
| CPU golden render preserved | `host_wide.png` = `fdb66729…6941` ASCII + Unicode on 0.8.1; all lifecycle frames byte-identical ASCII vs Unicode | PASS |
| Accepted engine regression | `dir_tests` 0.6.0 configuration of the combined sources 208 / 0 | PASS |
| Studio lifecycle (DS-03/04/05, S022 and S022H separate) | `ds_lifecycle` 39/0 ASCII + 39/0 Persian/mixed-Unicode on the 0.8.1 DLL | PASS |
| Studio suite + real Win32 pixels (B1 regressions kept) | `ds_studio_ui` **145 / 0**: U100 every populated headless capture, U083 17 real-window captures (EN/FA × Light/Dark × 1280×720 and 1600×1000, 1920×1080, camera, orbit, pick, resize, second window + reopen) | PASS |
| One director_view switch, unadmitted | engine `DIR_ADVERTISE_VIEW` only (PR #85 `DIR_ENGINEERING_VIEW` removed); product `BB_ENG_DIRECTOR_STUDIO`; baseline option OFF refuses `director_view@1` (A000) | PASS |
| No legacy unrestricted GPU loading | `bb3d_dl_open` / path loading removed from the engine; no `LoadLibrary` import in `bb_director.dll`; export surface `bbf_module_entry` only; system-only closure | PASS |
| GPU through the verified host lease | G001–G020 on canonical 0.8.1 + runtime `12d4c0a4`: Mesa ICD 21/0 ASCII + 21/0 Persian root; GPU frame ≠ CPU frame, shots 16:9 / 9:16 | PASS (software GL) |
| Actual backend-used reporting (C2) | amendment A1 `frame_info`: G006/G007/G011/G016–G019/G021, P002, K002 assert reported backend + status; Studio chips from the report (U111–U113) | PASS — **declaration change isolated as proposal ADMISSION_AMENDMENT_A1.md** |
| Truthful CPU fallback / refusals | system GL refused by precheck → CPU, status −24, nothing held (sysgl 18/0); other runtime version (DEPENDENCY), tampered runtime (VERIFY), not installed (UNAVAILABLE) → CPU, reported | PASS |
| Exact digest pinning (C5) | canonical engine accepts only runtime package manifest `f6de234c…`; validly signed 0.7.0 runtime with another manifest → VERIFY, CPU, nothing held (P001–P003); Studio installs the optional runtime only at archive `12d4c0a4` | PASS |
| Optional runtime | absent → Studio shows "runtime not installed (CPU)", no prompt (Linux/headless U112); present + no GL 3.3 → "GPU unavailable: rendered on CPU" (Windows U112) | PASS |
| Bounded stall (C4) | per-command budget 2 s floor + 1 ms / 1000 px, cap 8 s; hung test-double: CPU frame in 2283 ms, status TIMEOUT, GPU off for session + process, teardown clean (K001–K007 7/0) | PASS |
| Hidden-view cleanup (C3) | Studio not drawn: clean stored session closed + idle engine unloaded (runtime, opengl32, driver unmapped; leases 0), reopened when shown (U119/U120); unsaved session kept, GPU renderer parked (U114) | PASS |
| 50 session cycles, handle budget | G021: Mesa +0 / +0 handles in run 48649791949 (+1 / +1 in 48646656304; budget +8), modules +0; test double +0; sysgl +0 | PASS |
| Lifecycle / package protections | leased runtime remove → BUSY (G010); unload refused while a hung backend is held (K004); module work counted | PASS |
| Fault injection out of product builds | runnable build `fault_injection=0` (hooks compiled out, `bb_ds_test_fail_next` → UNSUPPORTED); suites built separately with `BB_FAULT_INJECTION=ON` | PASS |
| Failed pin cleanup observable + recoverable; partial pin acquisition | U115 (2nd pin refused → 1st released, nothing stored), U116 (release fails → `pin_cleanup_pending` 1, badge), U117 (retry → 0 live pins), U118 (save) | PASS |
| FA/RTL fixes | Persian scene title in FA UI, revision badges as locale format strings ("ذخیره‌شده · نسخهٔ 4"), FOV subtitle translated, GPU states translated | PASS (visual: DS40 FA capture) |
| F4 | accepted F4 evidence preserved (merged unchanged under `docs/.../evidence/gpu01`); frozen F4 **not re-run** — see §5 | owner decision |

## 4. What changed in checkpoint B
- **Merge** of GPU PR #85 onto the Studio base; conflicts resolved in `engines/director/CMakeLists.txt` and `dir_engine.c`.
- **Engine**: one switch; amendment-A1 `frame_info`; per-command GPU budget; process-wide refusal after a driver precheck
  refusal or a stall (no re-probe per session); exact runtime manifest digest pin; **runtime residency per engine load
  generation** (sessions and renderers hold references, `destroy()` releases, a refusal releases at once); manifest
  `uses_gpu` true and title fix (R-5); deterministic PE link (R-6).
- **Studio**: GPU choice + chips from the engine's report; hidden-view cleanup (close + idle unload / park); host reaper run on
  the main thread (`bbf_host_refresh` in poll and quiesce: released runtime sets were never unmapped by the UI before);
  optional runtime install with archive pin; fault hooks only with `BB_FAULT_INJECTION`; orphan pin tracking + retry;
  FA strings. Lighting stays session-only and labelled (DS-08); DS-07 stays gated.
- **Workflow**: `phase05-director-studio` renamed labels (0.8.x), one designated producer, reused runtime, separate
  runnable / kit / package / evidence / test-input artifacts, Mesa ICD as the last step (engineering test control, OD-7).

## 5. Remaining owner decisions / gates (finite)
1. **director_view@1 admission** (ADMISSION.md) **and amendment A1** (`frame_info`) in the coordinated native-contract decision. Until then the capability stays engineering-only.
2. **DS-08** lighting persistence choice (A recommended); lighting remains session-only and labelled.
3. **DS-07** stays gated on IR-10 consent / approval binding.
4. **F4 re-run decision**: the combined engine moves runtime residency from Studio session to engine load generation (fixes G021). The F4-measured CPU↔GPU switch path inside a session (renderer teardown per switch, heap return, lease held during switches) is unchanged, so F4 was not re-run; if the owner judges the residency move material, dispatch the unchanged frozen matrix once on 0.8.1.
5. **Physical checks outstanding**: TB-012 physical GPU (vendor drivers), physical HiDPI (125/150/200 % verified headless only), IME, Narrator.
6. Production signing (TB-008), licensing (G11 / TB-023), catalogue / install-on-demand UI (OD-7), activation — unchanged external gates.
7. One focused independent targeted acceptance of the combined candidate (0.8.1 + runtime `12d4c0a4`).

## 6. Shared-UI coordination (Calendar #87, Agent #67, Subtitle #93, Media #101)
`git merge-tree` of the combined head against each PR head shows **no new conflict file** compared with the Studio base
before this task (pre-existing adjacent-hunk conflicts only: `bb_shell.c`, `bb_router.c`, `bb_shell_priv.h`, i18n JSON,
`src/ui/CMakeLists.txt`, root `CMakeLists.txt`). This task adds only `#ifdef BB_ENG_DIRECTOR_STUDIO` hooks in
`bb_shell.c` (frame-end call), an additive selftest observer in `bb_shell.c`/`bb_shell_priv.h`, and new `ds.*` keys. No
route, localisation key, selftest pending condition or shutdown / quiescence handler of another workstream was changed.
Integration order remains an owner decision; resolve by keeping both sides.

## 7. Reproduction (Linux headless, local; Windows CI is authoritative)
```
cmake -S $R/engines/director -B b8 -G Ninja -DDIR_ENGINE_VERSION=0.8.1 -DDIR_ADVERTISE_VIEW=ON -DDIR_GPU_RUNTIME_MANIFEST_SHA256=f6de234c45c902b5e53f589a6cb65fdbafe2d39c38b3c6069f10503671af82db && ninja -C b8
cmake -S $R -B be -G Ninja -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DBB_WERROR=OFF -DBB_ENG_DIRECTOR_STUDIO=ON -DBB_FAULT_INJECTION=ON -DCMAKE_PROJECT_INCLUDE=$R/engines/director/studio/tests/ds_inject.cmake
ninja -C be ds_studio_ui ds_lifecycle dir_host_gpu    # then package with tools/director/package.py (--platform linux-arm64) and run as in §7 above
```
Local (aarch64) results on the final sources: ds_studio_ui 121/0 (no runtime installed), ds_lifecycle 39/0, CPU golden identical.

---

# PH05-DS-I03 — Final Director product delta — READY-FOR-DIRECTOR-PRODUCT-DELTA-ACCEPTANCE

Author evidence, not independent acceptance. Draft PR #86 (do not merge). Inputs: accepted executable `1a29f4cc`, QA #111 @
`dcb32666` (QA02 ENGINEERING ACCEPT WITH CONDITIONS), BB-UX01 delta PR #106 @ `ecf568ea` (DM1–DM6), BB-UX02 shared UI PR #109 @
`b668ae8d`, promoted baseline `phase03/integration` @ `d16969a` (**baseline record corrected**: I02 recorded `ac7f57bf`;
the current tip merged here is `d16969a`, QA02-F3).

## 1. Identities
| | |
|---|---|
| Final executable SHA | `fd1316002899f9d5e387cbbfa963e08c02d54d14` (checkpoints `f89c932` → `c67aaa7` → `fd13160`; merges `c96250b` baseline d16969a, `b5a7e67` PR #109 b668ae8d, i18n union) |
| Windows run on the final SHA | **48678341040**: engine job success (0.6.0-config 208/0, 0.8.1 reuse verified), Studio + GPU job success, shared baseline refuses `director_view@1` success |
| Engine | bb.director **0.8.1 unchanged** — archive `0554be4d…2d28`, manifest `e96dc1e2…67ba`, sig `7b4a9df5…9a73`, TEST signature; reused from producer run 48646656304, not rebuilt, not re-declared. `engines/director/src`, `include/bbf` director headers, `src/packages` unchanged vs `1a29f4cc` |
| GPU runtime | bb.director.gpu.r3d 0.7.0 `12d4c0a4…e10b` unchanged |
| Artifacts (run 48678341040) | engineering-win64 16471707592 `sha256:ee191d27…8cc2`; packages-0.8.1 16471695059 `sha256:46ef4738…611d`; evidence-win64 16471252542 `sha256:65144fcf…a2af`; kit 16470184689 `sha256:5be60863…9c50`; testkit 16470872007 `sha256:a1eceb97…35c0`; studio-evidence-engine 16469604068 `sha256:aa5c9f91…9abd`; studio-evidence-baseline 16471206321 `sha256:efc17b86…56b0` |

Deliverable (runnable engineering build, `director-combined-engineering-win64`) and evidence (`director-combined-evidence-win64`)
are separate artifacts. Comparisons and functional captures in this branch: `ds-i03/evidence/compare/` (6 approved-vs-real
Win32), `ds-i03/evidence/functional/` (7 headless state captures incl. live-GPU park/resume on the Mesa ICD).

## 2. A — Product design (DM1–DM6), presentation only
| # | Change | Evidence (run 48678341040) |
|---|---|---|
| DM1 | Shot views letterboxed to **9:16** with frame, action-safe 5 %, title-safe 10 %, caption band 20 %; the engine renders the shot at 9:16 (existing capability; no engine change). Portrait preview in the inspector at 9:16 with the same guides | U134 (338×600 in a 687×600 canvas, real pixels), U083 Win32 `DS-WIN_shot-9x16` EN 1280×720 + FA 1600×1000, U033 preview 9:16 |
| DM2 | Bottom **shot strip** of 9:16 renders per shot (name, FOV, 9:16); asset library region kept in place as **unavailable** (`bb_region_unavailable`) | U132, U133, U131 |
| DM3 | Build / admission badges, renderer chip, frame counter, units, revision hash removed from the page → `bb_details_*` ("Details"); GPU choice in a view-options menu; one status line ("Selected: …"); GPU fallback only as a one-line limitation when the user asked for GPU | U130 (a11y walk: no ids, no `BGRA8`, `director_view@1`, `bb.director`, `sha256`, engineering badge) |
| DM4 | Objects by localized catalogue names (12 assets, EN/FA; `bb_humanize_key` fallback), shots «نمای باز / بسته / کناری» / Wide shot / Close-up / Side shot; ids only in Details; scene list shows "Saved · revision N" | U130, U135 |
| DM5 | Distinct **orbit glyphs** (drawn orbit + travel arrow, focusable, named), separate from **scene undo / redo** (header, Ctrl+Z / Ctrl+Shift+Z) of the working copy: undo is an ordinary session edit, never touches a stored revision, cleared on open / reopen / close, refused across a save in flight. One Apply per inspector section, enabled only when the section has a change (or a field is being edited); **UX-P03 (live apply) not adopted** | U136–U139 |
| DM6 | Below 1600 px the sidebar becomes the rail while the editor is shown (`bb_layout_editor_rail`, the user's preference is not changed); the inspector is its own scrolling column (never below the fold); left / inspector columns narrow below 1600 | U140 (1280×720: rail, inspector title in view), U083 Win32 1280×720 EN/FA |

Approved structure kept (scene tree + asset library | toolbar, viewport, shot strip | preview + inspector + revisions).
Shared components used: `bb_breadcrumb`, `bb_inspector_section`, `bb_details_*`, `bb_capability_notice`, `bb_region_unavailable`,
`bb_status_sentence_s`, `bb_layout_editor_rail`/`bb_layout_breakpoint`, `bb_humanize_key`, `bb_looks_like_id` (tests).
Not used, by design: `bb_thumb_tile` caps portrait frames at 1.2:1, which distorts a 9:16 render; the strip uses the same card
conventions with an uncropped 9:16 frame (request to BB-UX02: an uncropped 9:16 option). **Kit defect reported to BB-UX02
(#109):** `bb_capability_notice` annotates the *previous* id'd component for assistive technology (it renamed the header Save
button); the Studio places an id'd anchor before each notice (`ds_notice`). Shell: `bb_shell.c` / `bb_shell_priv.h` gain a
per-frame `editor_rail` request (additive, other pages unaffected).

## 3. B — Content Domain compatibility (QA02-F3), canonical policy only
Studio saves go through the unchanged storage policy of `d16969a` (`document` is a child kind). The Studio reads the content
stage through the content service, tells the user what the policy did or refused, and never predicts or bypasses it.
| Case | Result |
|---|---|
| U150 draft content | saved |
| U151–U152 approved (reached with the policy's own edges + `bb_content_approve`) | saved **and demoted to review in the same write**; "Saved. The content went back to review" + why |
| U153 scheduled (server-only stage, storage test fixture hook as `tests/storage` AP-10) | refused `publication_active`; **nothing written** (document head unchanged), pins unchanged, edits kept unsaved; localized EN/FA explanation |
| U154 published | refused `published_content_protected`; same atomicity; localized EN/FA |
| U155 | FA explanations present (both) |
The test-hook storage variant is linked only into `ds_studio_ui` (test executable); the product links `bb_storage`.

## 4. C — Targeted conditions
- **A1 admission proposal** (`engines/director/studio/candidate/director_view_v1/ADMISSION_AMENDMENT_A1.md`): interop minor in
  the ABI-06 / §12.14 style — feature `frame_info`, signed `table_min_size` 72, candidate row
  `{ "director_view@1", 1, 7, { "frame_info" }, …, 0, 8, "frame_info" }`; no exemption. `frame_info` before the first
  successful render: `BBF_E_STATE`, `*out_json` NULL (QA02-F2). 0.8.1 is conformant only with today's candidate row and stays
  the accepted engineering package; if A1 is admitted, **bb.director 0.8.2** (same sources + the declaration + the pre-render
  rule) is produced once by one designated run, after owner approval. Neither is made here.
- **QA02-F4** (Mesa ICD, `ds_studio_ui … gpu`, step `t_studio_gpu`, 29/0): U160 live GPU frames; U161 hidden unsaved session
  parked (session kept, GPU worker threads 0, pick guard on); U162 pick refused while parked; U163 resumed GPU frame displayed
  before any pick (pick before it refused); U164 pick after the resume frame selects the same object; U165 pick on a new GPU
  frame. Found and fixed while doing this: the engine picks on the id buffer of its **last CPU orbit render**, which GPU
  frames never update (the park only made it worst) — a pick on a displayed GPU frame now first renders a CPU orbit
  reference of the same view and size (not displayed, released at once). Studio-only; the engine is unchanged.

## 5. D — Boundaries
F4 GO (QA02 run 48658114679) and historical controls untouched: no runtime / teardown / GPU path change, F4 not re-run. Revalidated
only what changed: Studio (Windows 175/0 incl. 15 Win32 captures + 4 second-window, Linux headless 149/0), lifecycle 39/0 ×2
(ASCII / Unicode) and golden parity unchanged, GPU suites sysgl 18/0, pin 3/0, test double 21/0, hang 7/0, Mesa 21/0 ×2,
baseline refusal. Gates kept explicit and unchanged: DS-07 (IR-10 consent / approval binding), DS-08 (lighting session-only),
`director_view@1` + A1 admission and any 0.8.2 identity (owner), TB-012 physical GPU, physical HiDPI, IME, Narrator, TB-008
signing, G11 / TB-023 licensing, OD-7 catalogue, production activation. No merge, admission, signing, activation, deployment.

Status: **READY-FOR-DIRECTOR-PRODUCT-DELTA-ACCEPTANCE** (author evidence; independent product-delta acceptance pending).


---

# PH05-DS-I04 — Director final integration closure — READY-FOR-DIRECTOR-FINAL-INTEGRATION

Full record: [`ds-i04/FINAL_CANDIDATE_RECORD.md`](ds-i04/FINAL_CANDIDATE_RECORD.md) (identities, CI, artifacts, A–D changes, QA03-F1…F8).

| Field | Value |
|---|---|
| Final executable SHA | **`dc6ec514c2644dd23ec7da515b21e207e7875a2f`** (later commits: records only, `[skip ci]`) |
| Baseline | `phase03/integration` `d41a7017` (promoted `48edf0f5` BB-UX02-INT01 incl. #109, Calendar W03-A `07efc78e`); also merged #109 head `78a8c23f` |
| Engines | bb.director **0.8.1** `0554be4d…2d28` and runtime **0.7.0** `12d4c0a4…e10b` reused and verified; engine/contract paths unchanged since `fd131600`; no 0.8.2, no admission |
| CI | phase05-director-studio **48695911203** (4/4 success: engine, Studio+GPU Windows, baseline, Linux ASan+UBSan); phase03-build 48695855174, phase03-e2e 48695854999, phase03-win-e2e 48695855769, contracts-v1, server-ci, qa-phase03-backend-validation — all success on `dc6ec514` |
| Results | ds_studio_ui Windows **194/0** (Win32 U079–U086 PASS), GPU/Mesa Studio **45/0** with U166n/U167n negative controls PASS; lifecycle 39/0 ×2; Linux ASan ds_studio_ui 168/0, ds_lifecycle 39/0, shared `ctest -L ui` 30/30, 0 sanitizer reports |
| Runnable | `director-combined-engineering-win64` 16480700389 `sha256:fd2445b6…3ff3f` (exe `4e6753db…95da`) |
| Evidence | `director-combined-evidence-win64` 16480755247 `sha256:0140a364…839c`; `director-studio-evidence-linux-sanitizers` 16479749524 `sha256:c3bfad58…7a9e`; engine 16478743634; baseline 16478729436 |

## Checkpoints (I04)
| Commit | Content | CI |
|---|---|---|
| `30d3d915` | forward-merge `07efc78e` (QA03-F1 conflicts) | `[skip ci]` |
| `01e67307` | merge #109 `78a8c23f` (QA03-F2 conflicts) | `[skip ci]` |
| `e2abe1b3` | A (stamped displayed-frame picking, U166/U167, negative-control hook), B (shared rail + pane), C (copy, FOV, names), workflow (gates + Linux ASan job) | `[skip ci]` |
| `2a56eb5e` | QA03-F6 column width, U142 measurement | run 48691820907: failure (Win32 close crash, U085 counter) |
| `51e6409a` | Win32 close: textures released while the context lives; U085 counter from its own pick | run 48695545411 cancelled (superseded) |
| **`dc6ec514`** | forward-merge newly promoted `d41a7017` (docs-only delta, one include conflict) | **run 48695911203 + PR runs: all green** |

## Commands (Linux, local reproduction; Windows CI is authoritative)
```
cmake -S engines/director -B bd -G Ninja -DDIR_ENGINE_VERSION=0.8.1 -DDIR_ADVERTISE_VIEW=ON && ninja -C bd bb_director dir_describe
bd/dir_describe em.json && python3 tools/director/package.py --engine-dll bd/bb_director.so --engine-entry bb_director.so --platform linux-arm64 \
  --engine-manifest em.json --packs engines/director/packs --version 0.8.1 --out kit --source-sha local --packs-source-sha 0f17e0b3abd540a715f055a57aecc098a82a8bdd --task PH05-DS-I04
cmake -S . -B bt -G Ninja -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DBB_ENG_DIRECTOR_STUDIO=ON -DBB_FAULT_INJECTION=ON -DCMAKE_PROJECT_INCLUDE=$PWD/engines/director/studio/tests/ds_inject.cmake
ninja -C bt ds_studio_ui ds_lifecycle
bt/ds_studio_ui /tmp/dsu/root $PWD/kit /tmp/dsu/ev          # local: 168/0
bt/ds_lifecycle engineering /tmp/dsl/root $PWD/kit /tmp/dsl/out 0.8.1 1.0.1   # local: 39/0
```
Note: pushes in this task went through the GitHub REST git-data API (commits recreated with identical SHAs; fast-forward only), the CI run on the final SHA was a `workflow_dispatch` with `ref = dc6ec514` because its push touched docs only.

## Next action
Independent final integration QA of `dc6ec514` (#111 continuation). Owner: `director_view@1` admission with #115 (0.8.2 by one designated run, landed with the row). Kit follow-ups L-1/L-2 (QA03-F7) then Studio adoption. Activation NOT AUTHORIZED.


## PH05-DS-INT01 — coordinated admission integration (prepared; 0.8.2 issuance NOT executed)

- Status: **READY-FOR-ATOMIC-DIRECTOR-ADMISSION**. Details, sequence and acceptance: `ds-int01/ATOMIC_ADMISSION_SEQUENCE.md`.
- Candidate branch `phase05/director-admission-candidate` (no PR; not a second native admission): `3ed1fea5` + merge of
  #115 `0f2baeff` (`afc47751`) + Director switch (`f89cebb0`, `6d4f42ad` = executable) + this records commit (docs only).
- QA04-F1: producer base = `dc6ec514` (+ records) + #115; patch `8f23caf4…5db` verified on the three engine files and
  applied unchanged. QA04-F2: A1 admission, APPROVED row, ENG_CANDIDATES/BBF_ENG_DIRECTOR_VIEW removal, 0.8.2 switch,
  isolation job (A000 admit-by-row, A00R 0.8.1 refused) and compatibility tests (S002b/S003b) are one change.
- Workflow: DIR_VERSION 0.8.2 / TEST 0.8.2-test.1 / DIR_TASK PH05-DS-INT01; 0.8.1 → HIST_081_* (verified, refused);
  CANON_* empty; `issuance-gate` blocks every Windows job until `ISSUANCE_AUTHORIZATION` = the #79 authorization comment.
- Pre-verification on `6d4f42ad`: phase05-director-studio 48751841556 success (gate blocked, Windows skipped; Linux ASan
  ds_lifecycle 42/0, ds_studio_ui 168/0, DV-01..06 + interop 2/2, baseline 4/0, shared ui 30/30, 0 sanitizer reports);
  phase03-build 48751894460, phase03-e2e 48751899715, phase03-win-e2e 48751905187, contracts-v1 48751910648, server-ci
  48751916125 success; qa-phase03-backend-validation 48751920732 failure = the QA-pin failure inherited from #115
  (expected; closes with QA's re-pin, #115 step 1).
- Unchanged: 0.8.1 identity, GPU runtime 0.7.0, packs 1.0.1, L-1/L-2 workarounds, physical and activation gates.
  Production activation NOT AUTHORIZED.
