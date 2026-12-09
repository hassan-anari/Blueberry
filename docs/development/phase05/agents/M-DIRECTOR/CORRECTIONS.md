# PH05-M02 — corrections register (QA validation copy and evidence handling)

This file lists every change made to the verbatim QA copy (`tests/qa-validation/phase05/director/`, first added
byte-identical to PR #54 `phase05/qa-director` @ `4d30a96a71b8dea69c16da1ded71cc2ce52fc8fb` in `9f90e46`) and every
evidence-handling correction of PH05-M02. Harness corrections are kept separate from engine changes: no file under
`engines/`, `tools/director/`, `contracts/`, `include/` or `src/` is touched by any entry below. The QA branch and PR #54
are not modified. The QA checks keep their original pass criteria; an entry either retargets a literal to the remediated
artifacts, removes a work-around that the remediation made unnecessary, or makes a check stricter. None weakens a check.

Diff of record: `git diff 9f90e46 -- tests/qa-validation/phase05/director .github/workflows/phase05-director-qa-validation.yml`
(the active workflow is compared against `tests/qa-validation/phase05/director/upstream/qa-phase05-director.yml`).

## Harness corrections (QA validation copy)

| ID | File | Change | Reason | Effect on the check |
|---|---|---|---|---|
| C-01 | `tools/fetch_artifacts.ps1` | Reviewed set = run 48372999699 at tested SHA `757e2da0a37efa19cf375346f1fcf5704809a813`: engine-cpu 16316469747, asset-packs 16318254435, gpu-r3d 16320115770, evidence cpu 16318930192 / gpu 16320415490 / contract 16316469832 / pm 16319280403, memory verdict 16323301599 (zip digests as GitHub recorded them, see TEST_EVIDENCE.md). The superseded 8912a46 artifacts stay as historical controls. | QA pinned the PH05-M01 artifacts of run 48343456856 (bb.director 0.5.0, packs 1.0.0), which are not the remediated packages. | Same verification (digest = GitHub digest = recorded digest, producing run, head SHA, per-file SHA256SUMS). |
| C-02 | `host/qa_dir_host.c` | Version literals `0.5.0` → `0.5.2` (D002, D009, U001/U002 layout); pins `bb.assets.interior` / `bb.materials.core` `1.0.0` → `1.0.1` with the 1.0.1 pack identities `1728aa42…4159` / `7ff54f91…100c` (SHA-256 of the archived `pack.json`); P006/P007 now pin the NOT-installed version `1.0.0` (was `1.0.1` while 1.0.0 was installed). Header comment notes the retarget. The synthetic `qa.packN 1.0.0` pins (33-pin case) are unchanged. | The engine and packs under test are bb.director 0.5.2 and packs 1.0.1. P006/P007 test "another version is never substituted"; the other version must be one that is not installed. | Identical criteria. |
| C-03 | `pm/qa_dir_pm.c` | Versions `0.5.0` → `0.5.2`, packs `1.0.0` → `1.0.1`, scene pins → 1.0.1 identities. HIST argument = a QA diagnostic bb.director 0.5.2 (C-04) instead of the superseded 8912a46 0.5.0. QAVAR = `-`. PM10's skip branch is now **FAIL** instead of INFO. | No superseded build of 0.5.2 exists; the canonical 1.0.1 manifests are schema-1 conformant (F2), so the re-signed asset variant (PM20/PM21) is no longer needed; with F2/F3 remediated, the canonical packs must import and PM10 must run. | PM08 keeps its meaning (same id@version, different bytes, refused); PM10 becomes stricter. PM20/PM21 not run (work-around for F2 only). |
| C-04 | `tools/qa_resign.py` | Works on 1.0.1; writes a re-signed asset variant only if a top-level `pack_identity_sha256` is still present (it is not); new optional HIST output: bb.director 0.5.2 with identical payload entries but different archive bytes (zip comment), manifest archive hash/size updated, signed with the same public test key, `provenance.qa_diagnostic` set. Never canonical, never published. | PM08 negative control for the 0.5.2 identity. | Diagnostic input only. |
| C-05 | `tools/qa_pkg_static.py` | Authoritative list = the four canonical archives of run 48372999699 (bb.director 0.5.2 `8b0d47e2…`, bb.director.gpu.r3d 0.5.2 `2d352829…`, bb.materials.core 1.0.1 `8f97d808…`, bb.assets.interior 1.0.1 `37ef1d9c…`); K04 dependency 0.5.2; K05 reads the identity from `provenance.pack_identity_sha256` and additionally FAILS if a top-level key is present; K07 reports superseded id@versions that the canonical set no longer uses instead of indexing them. | F2 moved the identity into the free-form `provenance` object; new immutable versions. | K05 stricter; K07 stays INFO. Verified locally on the downloaded artifacts: 8 PASS, 0 FAIL. |
| C-06 | active workflow, provenance step | `TESTED_SHA = 757e2da…`; the run fails unless every file changed after it is under `docs/development/phase05/agents/M-DIRECTOR/`, `tests/qa-validation/phase05/director/` or is this workflow. | The QA copy lives on the implementation branch, not on a QA branch. | Same guarantee: no executable source change after the tested revision. |
| C-07 | active workflow, GPU job | Mesa DLLs placed beside a copy of the exact backend (`gpupkg_mesa/`), not beside the harness; Windows-style paths (`cygpath -w`); system-GL refusal uses the untouched extraction. Backend hash check `b4e80240…56c5` on both copies. | Author R1 (run 48372999699): the backend is loaded with `LoadLibraryExW(LOAD_WITH_ALTERED_SEARCH_PATH)`; its `opengl32.dll` import resolves from the backend directory then System32. The QA layout would otherwise test the runner's system GL. | F011 (renderer must be llvmpipe) unchanged and now meaningful. |
| C-08 | active workflow, GPU job | The QA memory experiments step (`switch 150`, `steady 300`, `raw 150`, `precheck 150`) and its gate entry are removed. | Owner instruction (PH05-M02 continuation): the frozen F4 experiments of run 48372999699 are final and are not re-run; GPU memory remains NO-GO. | F4 evidence comes only from run 48372999699 (REMEDIATION_M02.md §F4). |
| C-09 | active workflow | Artifact names prefixed `qa-validation-m02-*`; a gate step added to the PM job (`pm_exit=0`). | Distinguish from QA's own artifacts; upstream PM job had no gate. | Stricter. |

Files of the copy that are unchanged: `gpu/qa_dir_gpu.c`, `gpu/CMakeLists.txt`, `pm/qa_inject.cmake`, `pm/qa_targets.cmake`,
`tools/qa_images.py`, `tools/qa_gpu_mem.py` (kept, not executed), `tools/make_scene.py`, `upstream/qa-phase05-director.yml`.
`gpu/qa_dir_gpu.c` is rebuilt against `bb3d_core` from the tested revision 757e2da (unmodified engine source), as QA did
against 839bfb6.

## Evidence-handling corrections (PH05-M02)

| ID | Correction | Where |
|---|---|---|
| E-01 | Run 48365714262 GPU memory series re-classified as INVALID EVIDENCE (Mesa not proven mapped; backend loaded the runner's system GL). Superseded by the valid series of run 48372999699. | commit 757e2da, `tools/director/gpu_mem_rule.py`, REMEDIATION_M02.md §F4 |
| E-02 | CPU control +497 handles in run 48365714262 attributed to `dir_gpu_open` refused paths freeing the handle object without `pthread_mutex_destroy`; fixed in 757e2da; corrected control 0 handle growth over 500 iterations (run 48372999699). | REMEDIATION_M02.md §R2 |
| E-03 | The author half-envelope memory gate of PH05-M01 (`8912a46`) is demoted to report-only; the frozen criterion `GPU_MEMORY_ACCEPTANCE_M02.md` is the only GPU memory acceptance rule. | commit 0f17e0b |
| E-04 | No change to the frozen criterion since it was committed (`GPU_MEMORY_ACCEPTANCE_M02.md`: only cdc3b19). Its implementation constants (`W, WARM, GROW_MB, SLOPE = 25, 2, 8.0, 2.0`, settled +8 MB, OS deltas) are unchanged since 0f17e0b; 757e2da only added the evidence-validity layer (a missing or invalid required series is NO-GO, never a pass). | `git log -- docs/development/phase05/agents/M-DIRECTOR/GPU_MEMORY_ACCEPTANCE_M02.md tools/director/gpu_mem_rule.py` |
