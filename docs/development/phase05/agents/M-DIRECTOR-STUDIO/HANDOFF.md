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
| **Status** | **READY-FOR-DIRECTOR-STUDIO-I01-ACCEPTANCE** (engineering scope; owner decisions DS-01/DS-08 and gate DS-07 open, see §6) |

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
