# PH05-M02 — remediation of the PH05-M-QA01 findings (M-DIRECTOR)

| Field | Value |
|---|---|
| Task | PH05-M02 (remediation of PR #54 QA findings F1–F8, F11) on PR #49 |
| Branch / PR | `phase05/director` → Draft PR #49 (base `phase03/integration`); not merged, not activated |
| QA input | PR #54 `phase05/qa-director` @ `4d30a96a71b8dea69c16da1ded71cc2ce52fc8fb`, REVIEW.md (FINAL-QA-VERDICT), QA run 48353718987 |
| Tested executable SHA | `757e2da0a37efa19cf375346f1fcf5704809a813` — Windows run [48372999699](https://github.com/hassan-anari/Blueberry/actions/runs/48372999699), 11/11 jobs success |
| Targeted QA validation | workflow `phase05-director-qa-validation.yml` on the exact artifacts of run 48372999699 — see §QA validation |
| Status | **READY-FOR-TARGETED-DELTA-REVIEW** — CPU-only Director and optional GPU reported separately (§Readiness) |

## Readiness (reported separately; CPU acceptance never depends on the GPU)

| Track | Verdict | Basis |
|---|---|---|
| **CPU-only Director** (bb.director 0.5.2 + asset packs 1.0.1) | **READY for targeted delta review** | F1, F2, F3, F5, F6, F7, F11 remediated and verified by the author's Windows suites (run 48372999699) and by the QA validation copy on the exact artifacts; CPU handle-ownership regression fixed and verified; real `bbf_pkg` import + engine from the store PASS. Remaining CPU items are owner/host decisions (IR-05 adoption, N-12, IR-01..IR-10), not engine defects. |
| **Optional GPU activation** (bb.director.gpu.r3d 0.5.2) | **NO-GO — stays disabled** | F4: the valid frozen GPU memory experiment fails (switch series, ≥ 500 iterations). F8: no product load route (proposal only). TB-012 physical-GPU acceptance and owner hardware: NOT RUN. GPU functional behaviour on Mesa llvmpipe and every fallback path remain PASS but do not make the GPU path activatable. |

## Findings and status

| ID | QA severity | Remediation (commit) | Verification | Status |
|---|---|---|---|---|
| F1 non-ASCII paths | Medium | UTF-8 → UTF-16 wrappers for every path API (`bb3d_fopen`, `bb3d_replace_file`, `bb3d_mkdir1`, `bb3d_remove`, `FindFirstFileW`, `LoadLibraryExW`) in bb3d_sys, dir_catalog, bb3d_material, bb3d_proc, dir_gpu; GPU textures via the UTF-8 reader (cdc3b19, 0f17e0b) | `m02.f1_u001..u003` byte-identical renders under ASCII / Persian / mixed-Unicode dirs + invalid UTF-8 refused; installed-layout smoke under `C:/bb u002 پوشه‌ها ü ✓/` 5/0; **QA U002 PASS** (was FAIL) | **Resolved** |
| F2 asset manifests | Medium | Identity moved into `provenance.pack_identity_sha256`; packs re-identified as **1.0.1** (immutable versions; 1.0.0 stays as produced) (cdc3b19); 1.0.1 re-produced with their defining revision and checked byte-for-byte (757e2da) | real `bbf_pkg` P005/P006 PASS, `schema1.*` packaging cases; **QA PM04/PM05 PASS, K06 PASS** (were FAIL) | **Resolved** |
| F3 pack discovery in the store | Medium | Engine indexes the `bbf_pkg` store `<store>/<id>/<ver>/payload` (from `package_dir` or `host->path(BBF_ROOT_PACKAGES)/store`) only where a committed `manifest.json` + `manifest.sig` names that id@version; exact pins (version + SHA-256 of `pack.json`) still decide use (cdc3b19) | `m02.f3_*` 8 cases; real `bbf_pkg` P011–P014 (render from the store byte-identical to the dev layout; wrong identity → placeholders, never substituted); **QA PM10 PASS** (made a FAIL-on-skip check, C-03) | **Resolved for the engine; IR-05 stays open** (below) |
| F4 GPU memory | Medium | Frozen criterion committed before any experiment (cdc3b19); experiments + verdict in CI (0f17e0b); evidence validity (Mesa beside the backend, mapped-DLL proof, invalid evidence = NO-GO) and CPU handle ownership (757e2da) | Valid experiment, run 48372999699: **NO-GO** | **Unresolved — valid optional GPU acceptance gate** (§F4) |
| F5 retained buffers | Low | `active_work()` and `resources.open_handles` count outstanding result buffers module-wide (atomic, decremented in `free_mem`) | `m02.f5_*` 4 cases; **QA D010 PASS** (was FAIL) | **Resolved** |
| F6 nil request_id | Low | Nil UUID refused (`BBF_E_FORMAT`, no result), also as output handle | `m02.f6_*` 3 cases; **QA D037 PASS** (was FAIL) | **Resolved** |
| F7 deadline in render | Low | Absolute deadline polled in the rasteriser with the cancel flags; partial frame discarded | `m02.f7_*` 5 cases (69/144/446 ms for 1/100/400 ms); **QA C020–C022 PASS** (2/105/425 ms, was ~6.2 s) | **Resolved** |
| F8 GPU package load route | Low | No code change (owner: no dummy native module entry). Runtime-compatibility proposal written | P009/P010, QA PM06/PM07; test-only resolver Mesa 12/12, system GL 5/5 | **Open — owner decision** (F8_RUNTIME_COMPATIBILITY_PROPOSAL.md) |
| F11 host table | Info | `create()` refuses a host table it cannot read (abi ≠ 1 or shorter than through `path`) with `BBF_E_INCOMPATIBLE`; NULL host accepted (no services) | `m02.f11_*` 4 cases; **QA D004** now `-7` (refused, no instance); D005 NULL host tolerated (documented) | **Resolved** |
| F9, F10, F12 | Info | Not in PH05-M02 scope (IR-01/IR-08, host policy, IR-07) | unchanged | Open as IR items |

## IR-05 — active verified asset selection stays a host interface requirement
The engine-side F3 resolver is an interim, engine-local behaviour: it scans the store layout and requires a committed
manifest naming the same id@version, then uses a pack only for an exact pin (version + SHA-256 of `pack.json`). It does
**not** verify manifest signatures, does not know which version the package manager considers *active*, and does not
read the package database. Those are package-manager facts. Until A-CORE / D-PACKAGES adopt IR-05 (host-provided,
trust-gate-verified pack roots or a `require`-based lookup), active verified asset selection remains **IR-05: required
for product integration**, not claimed as done. No shared contract or host change was made.

## R2 — CPU handle ownership (corrected control)
Run 48365714262's CPU control (the `switch` loop with no backend installed) grew **+497 handles** over 500 iterations.
Root cause: `dir_gpu_open`'s refused paths freed the handle object without `pthread_mutex_destroy(&g->hostmu)`;
winpthreads backs an initialised mutex with a kernel object, so every refused open leaked one handle. Fix (757e2da):
`handle_free()` on every exit path. Verification on Windows (run 48372999699):
- `dir_tests` regression `gpu.refused_open_releases_resources.{none_installed,missing_file,dll_without_backend_symbol}`:
  3 × 300 refused opens, handles +0, private bytes +0.00 MB, no GPU thread; attribution case: init/free without destroy
  +300 handles over 300, with destroy +0.
- Frozen experiment `cpu` control: 500/500 iterations, **handles +0, threads +0, GDI +0, USER +0, modules +0**, private
  bytes flat 32.01 MB, `opengl32.dll` never mapped.

## §F4 — GPU memory (frozen criterion `GPU_MEMORY_ACCEPTANCE_M02.md`, unchanged)
All six series of run 48372999699 are **VALID** (exit 0, zero operation failures, complete, required length, renderer
`Mesa | llvmpipe (LLVM 23.1.5, 256 bits) | GL 4.6`, mapped `OPENGL32.dll` SHA-256 `82899c97…b12a` = pinned Mesa 26.3.1,
backend `bb3d_gpu_r3d.dll` `b4e80240…56c5` from archive `2d352829…c8f3`). The verdict re-applied locally to the
downloaded series reproduces `gpu_mem_verdict.json` exactly. Experiments were **not** re-run in PH05-M02 continuation.

| Series (role) | n | Private bytes envelope first→last window (min / max) | Rule 4 (500) | First 150 | Settled vs limit | OS (rule 6) | Result |
|---|---|---|---|---|---|---|---|
| switch (**acceptance**) | 500 | 49.72→50.13 / 101.21→113.11 MB (max +11.90, slope +1.62/100) | no continued growth | **private max +8.59 MB, +8.28/100 → continued growth** | **110.35 > 109.21 MB** | threads −1, handles −4, GDI 0, USER −2, modules 0; GL + backend unmapped | **FAIL** |
| raw (control) | 500 | 55.61→55.73 / 98.55→112.06 (max +13.51, +2.06/100) | continued growth | growth | 109.12 > 106.55 | ok | FAIL |
| precheck (negative control) | 500 | 37.03→37.39 / 52.28→65.43 (max +13.15, +1.98/100); WS max +11.63, +2.19/100 | WS continued growth | growth | 65.23 > 60.28 | ok | FAIL |
| cpu (negative control) | 500 | 32.01 flat | none | none | 32.01 ≤ 40.01 | all +0 | **PASS** |
| switch_pinned (diagnostic) | 300 | max +15.46 MB | growth | growth | 110.80 > 107.98 | USER +2 | FAIL (diagnostic only) |
| raw_threads (diagnostic) | 300 | max +12.20 MB | growth | growth | 112.10 > 110.53 | ok | FAIL (diagnostic only) |

**Verdict: NO-GO** — `GPU MEMORY ACCEPTANCE (frozen criterion, product switch path, >= 500 iterations): NO-GO — a rule failed`.
Interpretation (explains, never excuses): the engine's CPU path is clean (cpu control PASS), and the backend-only `raw`
control and the WGL-only `precheck` control (no raylib/R3D) also grow, so accumulation in the R3D/raylib + Mesa llvmpipe
layers on Windows software GL cannot be excluded. Per the frozen rule the optional GPU path **stays disabled for product
activation**, CPU-only remains the accepted renderer, and physical-hardware acceptance (TB-012) stays **open**. No broad
Mesa investigation, no rule change and no renderer redesign were done (scope limits of the criterion and owner
instruction).

Integrity notes checked: `switch` records `opengl32_ever_mapped = 0` because samples are taken after each close (product
path unmaps); the renderer and the mapped-DLL hash are captured at open (`GL_DLL`, `gl_dll_matches_mesa=1`). Run
48365714262's series are INVALID EVIDENCE (Mesa not proven mapped) and superseded (CORRECTIONS.md E-01).

## Real package manager (run 48372999699, windows-pm, `bb_packages_testtrust`)
17/17: untrusted refused; bb.director 0.5.2 imports and its entry re-verifies; pack before its dependency refused; both
1.0.1 packs import (F2); idempotent re-import; store `pack.json` = signed provenance identity; gpu.r3d imports, depends on
bb.director 0.5.2, entry is a runtime library (F8); engine from the store resolves the pinned packs via `package_dir` and
via `host->path(BBF_ROOT_PACKAGES)` with a render byte-identical to the development layout (F3); wrong identity never
substituted; gpu.r3d without bb.director refused; flipped byte refused with nothing active. Test-only resolver: Mesa 12/12,
system GL 5/5.

## QA validation (targeted copy of the PR #54 harness)
Retargeted to the exact artifacts of run 48372999699; every harness change is in CORRECTIONS.md (C-01..C-10). QA memory
experiments are not run (C-08). Authoritative validation run [48386223379](https://github.com/hassan-anari/Blueberry/actions/runs/48386223379)
(head 5e54fff; first run 48385157539 @ 445a31f):

| QA suite | Result | Finding checks now PASS |
|---|---|---|
| MSVC host on the exact `bb_director.dll` | 151 PASS / 1 FAIL / 9 INFO (QA reference on 0.5.0: 145 / 7) | D010 (F5), D037 (F6), C020–C022 (F7), U001/U002 (F1); D004 refused (F11) |
| real package manager | 11 PASS / 0 FAIL (reference 9 / 3) | PM04/PM05 (F2), PM10 (F3), PM08 (identity conflict), PM07 INFO (F8) |
| static packages / images / contract validation / 30 load cycles | 8/0 · 18/0 · 4/0 · PASS | K06 (F2) |
| GPU on Mesa (exact backend) / system GL / fake backends | 13/0 · 1/0 · 1/0 + 5/0 | — (functional only; not GPU acceptance) |
| interactive session (rebuilt core) | 11 / 1 | — |

The remaining FAILs (L001, I013; L002 once in run 48385157539 and not reproduced) are the QA baseline artifacts QA itself
disclosed as not engine findings (REVIEW §8); classification and evidence in TEST_EVIDENCE.md. No QA criterion was relaxed.

## Not changed / out of scope
No architecture redesign, no shared contract change (`contracts/`, `include/bbf/*` untouched), no Core host or package
manager change, no production activation or signing, no force-push, no merge. The frozen numerical rule is unchanged.
