# PH05-DS-QA02 — Final combined Director acceptance of PR #86

**FINAL-DIRECTOR-COMBINED-VERDICT: ENGINEERING ACCEPT WITH CONDITIONS — PRODUCT ACTIVATION NOT AUTHORIZED**

QA-only record. No implementation change, no change to #85/#86, no contract admission, no merge, no signing, no activation, no deployment.

## 1. Subject (exact identities)

| | |
|---|---|
| PR | #86 `phase05/director-studio` → `phase03/integration` (Draft, open, unmerged), head `523050e4b03c1db52546fe29b16d6ed63467a41f` |
| Executable SHA | `1a29f4ccc57588051dc6d9e014dcb0142adca3d4`; `1a29f4cc..523050e4` changes only `docs/.../M-DIRECTOR-STUDIO/HANDOFF.md` |
| Producer source | `1aedea2c`; `1aedea2c..1a29f4cc` changes only `.github/workflows/phase05-director-studio.yml` (designation) |
| bb.director **0.8.1** | archive `0554be4d5e70803d5c246f1a5ecf12be47fd984870c9161649a89c7772ce2d28`, manifest `e96dc1e2…67ba`, sig `7b4a9df5…9a73`; `bb_director.dll` `ede56937…f687` |
| bb.director.gpu.r3d **0.7.0** | archive `12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b`, manifest `f6de234c…82db`, sig `7902e4b8…44f8`; `bb3d_gpu_r3d.dll` `5547f840…1722` |
| Not used | 0.8.0 (`a5eb4241…`), 0.7.x engines, any rebuilt package. 0.8.1-test.1 used only where the brief's fault cases require it (§3) |

Byte identity checked by QA (local + in every QA run): 0.8.1 + packs identical in producer run 48646656304 (16456518930), verification run 48649791949 (16457997022), the kit (16458166833), the runnable kit `engineering/director/`; runtime identical to F4 run 48598081727 `director-gpu-packages` (16429669848) and to the testkit `rt/`. Manifest: capabilities `director@1, director_view@1`, `uses_gpu` true, runtime bound `=0.7.0`. DLL: PE timestamp 0, exports `bbf_module_entry` only, no `LoadLibrary*` import, runtime manifest pin `f6de234c…82db` compiled in (1 occurrence). Sums: `evidence/exact_bytes_sha256.txt`.

## 2. Runs

| Run | What | Result |
|---|---|---|
| 48638497034 (input) | Checkpoint A, B1 fix on 0.7.1 | success (author) |
| 48646656304 (input) | one producer of 0.8.1 | success (author) |
| 48649791949 (input) | verification on 1a29f4cc | success (author) |
| **48654893554** (QA dispatch, unchanged workflow, `ref=1a29f4cc`) | independent re-execution, reuse path, 0.8.1 verified | **all 3 jobs success** |
| **48655413749** (QA dispatch, unchanged workflow, `ref=63e6b5ba`) | trial merge of 1a29f4cc × latest `phase03/integration` `d16969a` (QA branch `qa/phase05/ds-qa02-merge-trial`, never merged) | **all 3 jobs success** |
| **48658114679** (QA workflow `qa-phase05-ds-qa02-f4.yml`) | frozen F4 matrix once on 0.8.1 + 12d4c0a4 | **GO**, rule_exit 0 |
| 48655097137, 48655760898 | F4 attempts 1–2 | aborted on QA harness setup (wrong shell for the sums check / harness built without the engineering candidate row; no `git` in msys2). No engine series measured; disclosed, not results |

## 3. Targeted acceptance

| Item | Evidence | Result |
|---|---|---|
| **B1 viewport, real Win32 pixels** | U072–U086 on 0.8.1 in 48649791949, 48654893554, 48655413749 (identical): 13 captures window 1 (EN/FA × Light/Dark × 1600×1000 / 1280×720, 1920×1080 collapsed, camera, orbit, pick, resize after pick) + 4 window 2 (context replaced, scene reopened); canvas == requested == frame size, empty-well 0.00; U072/U079 no-context frame not displayed; U074 context replacement; U075 resize; U078 every frame released exactly once. QA viewed all 17 captures: scene present in every viewport | PASS |
| CPU golden parity | `host_wide` `fdb66729…6941` ASCII + Unicode in all three 0.8.1 runs; lifecycle frames byte-identical ASCII vs Unicode | PASS |
| Verified runtime lease, exact pin | G001–G020 through real pm + trust gate; P002 validly signed 0.7.0 with other manifest → VERIFY, CPU, nothing held; G017 other version → DEPENDENCY; G018 tampered → VERIFY; G019 absent → CPU | PASS |
| Actual backend + truthful CPU fallback | G006/G007/G016 report backend + status; system GL (GDI 1.1) refused → CPU status −24, nothing held; U111–U113 Studio chips from `frame_info` | PASS |
| Hidden-view cleanup | U119 clean session closed, engine unloaded, leases 0; U120 resumed with real pixels | PASS (see F4) |
| Unsaved-session parking / recovery | U114 session kept on hide; U120 resume | PASS (see F4) |
| Session churn / generation teardown | G021 50 open/GPU/close cycles: Mesa +0 (QA re-run), +1 (trial merge), budget +8, modules +0; G013/G014 renderer closed per session, runtime released + unmapped at unload; G015/G016 new generation | PASS |
| Stall + delayed cleanup | K001–K007 (test identity 0.8.1-test.1, hung test double): CPU frame in ~2.2 s, TIMEOUT, GPU off for session + process, unload refused while hung (K004), reference returned at hang return (K006), teardown clean (K007) | PASS (test identity by design: the canonical pin refuses the test double) |
| Pin cleanup failure / partial acquisition | U115 rollback, U116 pending observable, U117 retry → 0 live pins, U118 save | PASS |
| Fault hooks engineering-only; capability refusal | runnable `fault_injection=0`, no hook symbol strings in `blueberry.exe`; U110; baseline A000 refuses `director_view@1` (also on the trial merge) | PASS |

## 4. F4 (frozen, unchanged, once)

Matrix, N (500 / 300), Mesa 26.3.1 ICD, `gpu_mem_rule.py` (`bc4d183e…`, unchanged since 47d910e) and `--min-switch 500 --expect-renderer llvmpipe` unchanged. Harnesses: `dir_gpu_mem.exe` = frozen F4 binary `1c97003d…`; `dir_host_gpu.exe` built from 1a29f4cc (`mem()` body unchanged since 47d910e). Engine dir = canonical 0.8.1 set; runtime = 12d4c0a4.

| Series | Original F4 (48598081727, 0.7.0-gpueng.1) | QA02 (48658114679, 0.8.1) |
|---|---|---|
| switch (acceptance) | VALID PASS, floor 68.96, maxima −0.56 MB | **VALID PASS**, floor 67.04, maxima +5.99 MB (+2.393/100), settled 19.99 (limit 128.84) |
| switch_pinned (diag) | INVALID (stall at iteration 284) | VALID PASS |
| cpu (neg. control) | PASS | PASS |
| precheck (neg. control) | FAIL | FAIL |
| raw (control) | FAIL | FAIL |
| raw_threads (diag) | PASS | FAIL (engine-independent frozen binary; driver/allocator variance, not attributable to 0.8.1) |

**Frozen criterion: GO — all rules hold.** The residency move does not change the F4 outcome. Controls behave as before; the M02 general GPU-memory NO-GO stays as recorded. Evidence in `evidence/f4_*`. No optimization cycle started (no blocker reproduced).

## 5. Findings

| # | Severity | Finding | Disposition |
|---|---|---|---|
| QA02-F1 | **HIGH (admission)** | A1 diverges from the admitted 1.5.0 optional-tail convention. The interop-minor rule (ABI-06, CONTRACT_DELTA §12.14, `pkg_engine.c` `nfn_minor`/`minor_feature`, e.g. media@1 72 + `reader_cancel`) refuses a table that reaches the minor member while the signed manifest declares only the base size. 0.8.1 publishes a 72-byte `director_view@1` table with `table_min_size` 64 and no feature; it passes only because the candidate row has `nfn_minor` 0. If A1 is admitted as a minor in the established style, the 0.8.1 manifest becomes non-conformant and a new engine identity is needed. | Owner decision with A1: either define A1 as an interop minor (feature, `table_min_size` 72) and accept a re-identified engine, or record an explicit exemption. Consumer-side check (`size >= INFO_SIZE && frame_info != NULL`) is correct. |
| QA02-F2 | LOW (admission) | `frame_info` before any successful `render()` returns `cpu/cpu/0` instead of an error; text says "LAST successful render". Fields otherwise truthful (updated only on success; aspect fallback reported `E_UNSUPPORTED` with reason) | Specify the no-render case in A1 |
| QA02-F3 | MEDIUM (integration) | HANDOFF records `ac7f57bf` as current baseline; actual tip is `d16969a` (199 commits past merge-base). Trial merge is clean and green, no file overlap. Semantic coupling: the new content-stage policy treats `document` as a child kind, and Studio scenes carry `content_id`, so saving a scene of approved content now demotes it to review, and of scheduled/published content is refused (`publication_active` / `published_content_protected`). Not covered by any Studio test | Before integration: Studio cases for save on approved / scheduled / published content and a visible reason; correct the baseline record |
| QA02-F4 | LOW (evidence) | Hidden + unsaved park with a live GPU renderer is not exercised on Windows (Studio runs without Mesa; GPU refused). The park is a 16×16 orbit render that becomes the engine's pick reference until the next viewport frame (possible mis-pick window, not reproduced) | Add a Mesa-ICD Studio park case; guard pick until the resume frame |
| QA02-F5 | LOW (evidence) | Real-window "orbit" and "picked" captures are pixel-identical to the default capture in the viewport (orbit returns to the default pose); the window run proves frame requests, context and pick, not a new pose in the window (headless U030 covers drag orbit). Captures are the backend render target of the real HWND, not a desktop composition grab (the same method exposed B1) | Accepted for engineering; physical HiDPI / desktop capture stays outstanding |
| QA02-F6 | INFO | `G011.switch_to_cpu_closes_renderer_runtime_session_scoped` name predates generation residency (lease now generation-held) | Rename when next touched |

## 6. Verdict

**Engineering: ACCEPT WITH CONDITIONS** for bb.director 0.8.1 `0554be4d…` + bb.director.gpu.r3d 0.7.0 `12d4c0a4…` at executable `1a29f4cc` (Windows, software GL):
1. A1 admission decision including QA02-F1 (and F2) — `director_view@1` stays engineering-only until then; admission remains pending owner approval.
2. QA02-F3 Studio save cases on the latest baseline before any integration merge.
3. TB-012 physical GPU (vendor drivers), physical HiDPI, IME, Narrator — unchanged, outstanding.
4. F4 GO on 0.8.1 is software GL (llvmpipe) evidence only.

**Product activation: NOT AUTHORIZED.** Preserved gates: DS-07 (IR-10 consent / approval binding), DS-08 (lighting persistence; session-only, labelled), director_view@1 + A1 admission, TB-008 production signing, G11 / TB-023 licensing, catalogue / install-on-demand UI (OD-7), BB-UX01 design delta NOT ACCEPTED (DIR-03 DM1 design blocker), physical checks.

QA branches: `qa/phase05/ds-qa02` (workflow + this record), `qa/phase05/ds-qa02-merge-trial` (trial merge `63e6b5ba`, tree `eb7f4f34`). Never merge either.
