# PH05-M-GPU01 — Director GPU runtime adoption and F4 closure (M-DIRECTOR record)

Status: **READY-FOR-DIRECTOR-GPU-TARGETED-ACCEPTANCE** (engineering evidence only; not independent acceptance).
Branch `phase05/director-gpu` (Draft PR #85, base `phase05/director`), branched from the CPU adoption docs head
`af8f555`. PR #49 and its tested SHA `9ee3102` are **not modified**. Foundation `c2572623` (native contract 1.5.0) is
used unchanged; no shared ABI declaration changed; nothing advertised; no production activation, signing or deployment.

## 1. Checkpoints

| CP | SHA | Content |
|---|---|---|
| G1 | `83c2712` | GPU backend only through the verified runtime lease (`dir_gpu_rt.c`), `bb.director` 0.7.0, path loading removed from the engine, tests |
| G2 | `4d79529` | workflow `phase05-director-gpu.yml` (Windows build, product-host GPU route, Mesa ICD test control, F4 diagnosis/acceptance split) |
| — | `3d318a9` | CI: fetch R3D with Git for Windows |
| — | `21ca208` | F4 diagnosis step 2 (handle attribution), handle accounting in G012 |
| G3 | `47d910e` | **F4 corrections** (a) session-scoped runtime residency, (b) heap return after GPU teardown — **acceptance SHA** |
| G4 | `66bb562` | a GPU refusal holds for the Studio session (refusal branch only) — **functional tested SHA** |
| G5 | this commit | record + evidence |

## 2. F8 / IR-11 — runtime route (disposition: **closed engine-side** through CR-002 RUNTIME_TRUST; production enablement stays gated)

```
dir_view (Studio session, host job)
  └─ dir_gpu_rt_acquire(src)  services->runtime_acquire(module_ctx, "bb.director.gpu.r3d")
        host+pm: signed runtime package re-verified, exact version bound by bb.director's SIGNED engine manifest
        (optional_packages {bb.director.gpu.r3d, runtime, version "0.7.0"}), every library re-hashed through held handles,
        mapped with System32-only search, mapping audited
     info.version == "0.7.0" && info.interface_abi == "bb3d_gpu@2"         checked by the engine, never trusted from the DLL
     runtime_symbol(lease, "bb3d_gpu_r3d.dll", "bb3d_gpu_get_backend")       the runtime manifest's declared interface
     backend->api_version == 2                                               backend ABI v2 unchanged
  └─ dir_gpu_rt_open(rt)  per CPU->GPU switch: GL thread, precheck, create (pack dirs = verified bbf-lease mounts)
  └─ "cpu" request        renderer closed completely (context, thread, targets, meshes, textures, material library)
  └─ session close        last reference -> runtime_release -> host main-thread reaper unmaps backend + opengl32 + driver
```

- Legacy loading removed: `bb3d_dl_open` (LoadLibraryExW + `LOAD_WITH_ALTERED_SEARCH_PATH`) is gone from the engine;
  CI checks that neither `bb_director.dll` (product, engineering) imports any `LoadLibrary*`. Path loading survives only
  in `tests/dir_testdl.c` for the accepted test-double harnesses.
- Lease release is reference counted (`dir_gpu_rt`): session 1 + each open renderer 1; a renderer abandoned after a
  stall keeps its reference until its call returns, so code is never unmapped under a running call. `active_work()` and
  `resources()` count held backends and GPU threads (the host refuses unload meanwhile).
- Refusals, each a truthful CPU fallback with nothing held: not installed `UNAVAILABLE`, not declared `FORBIDDEN`, other
  installed version `DEPENDENCY`, tampered `VERIFY`, closure `UNSAFE`, generation ended `STATE`, wrong version /
  interface / missing symbol / backend ABI 1 `INCOMPATIBLE`; system OpenGL below 3.3 refused by precheck.
- The runtime package does **not** depend on `bb.director` (RUNTIME_TRUST §2.3: the consumer's signed exact binding is the
  pairing; the reverse dependency is optional) so the engineering test identity can lease the same runtime.
- IR-03 (backend hint): engine-side only, `view_json "backend":"cpu"|"gpu"` on the unadvertised `director_view@1`; the
  `director@1` contract is unchanged (offline previews stay CPU).

## 3. Packages (new immutable identities; 0.5.2 stays as produced and is not importable on 1.5)

Acceptance run 48598081727 (SHA `47d910e`) — the identities the F4 series measured:

| Package | Kind | Archive SHA-256 | Notes |
|---|---|---|---|
| `bb.director.gpu.r3d` 0.7.0 | runtime | `12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b` | 1 821 125 B, 5 files: `bb3d_gpu_r3d.dll` `5547f840f310a82b72272bda95eb252e0390e7de27078f27e88bab1745e21722`, `runtime.manifest.json` (interface `bb3d_gpu@2`, `unload_policy` lease, `shadows_system` [], `system_imports` gdi32 kernel32 opengl32 shell32 user32 winmm), 3 licences; **no Mesa** |
| `bb.director` 0.7.0 | director-engine | `1b692848b38e60b5adb229b1b5d6b1e90147e41c8fcb8b9d77dc820a49c3634f` | product build, `bb_director.dll` `32e412efc85d01f1db9aead26686cd19ca662a335f54eca86fe5da9e2281ded2` |
| `bb.director` 0.7.0-gpueng.1 | director-engine | `bf8cd0d33ebeeffbad51dfd51d296562a956179cdf42fe7cee3d446fbe2ee57f` | ENGINEERING test identity (`DIR_ENGINEERING_VIEW`), `bb_director.dll` `e17e66d0a5a06e7ed0c88d725e9d27c174fdfd3acdb52f6e8b1400af509d3a1b`; never a product package |
| `bb.materials.core` / `bb.assets.interior` 1.0.1 | asset-pack | `8f97d808…3e4f` / `37ef1d9c…3f12c` | unchanged canonical identities (checked byte-for-byte) |

Test-only identities: `bb.director.gpu.r3d` 0.7.1-test.1 (binding refusal), test-double runtime (hang). Functional tested
SHA identities: §6. Signatures: TEST key `test-director-ci` only.

## 4. F4 — GPU memory (frozen criterion `GPU_MEMORY_ACCEPTANCE_M02.md`, unchanged; M02 NO-GO evidence preserved)

### 4.1 Test control
Mesa llvmpipe 26.3.1 (archive `c7d8c39f…09cf`) is an **engineering test control**: `libgallium_wgl.dll`
(`ee6a83b1…735b`) installed as the CI machine's OpenGL ICD (`System32\mesadrv.dll` + `OpenGLDrivers\MSOGL`), the way a
GPU driver is installed, never in a package (OD-7). The product path loads `opengl32.dll` from System32, which loads the
ICD. Validity (`gl_dll_matches_mesa=1`) = the ICD the process mapped is the pinned Mesa build; renderer
`Mesa | llvmpipe (LLVM 23.1.5, 256 bits) | GL 4.6`. `tools/director/gpu_mem_rule.py` unchanged.

### 4.2 Bounded diagnosis (attribution series only, never a verdict; `evidence/gpu01/diagnosis/`)
| Run | Series (150 it.) | Finding |
|---|---|---|
| 48591720667 | switch_phases | per-session peak flat (264-285 MB); post-close residual bimodal (~70 or 125-160 MB, upper mode drifting up); **+1 OS handle per cycle** surviving teardown (186 -> 433); full teardown settles at 20.8 MB |
| 48591720667 | switch_noprecheck | reusing the probe context does not change the growth (+13.7 MB plateau) |
| 48591720667 | precheck | WGL context churn on the ICD: no continued growth over 150 |
| 48595036298 | switch_fake | host runtime route without OpenGL (test-double runtime): handles +0, private bytes flat -> **route clean** |
| 48595036298 | cpu | refused acquisition: flat, handles +0 |
| 48595036298 | switch_pinned | backend kept mapped: handles +0 -> the handle comes from the **opengl32.dll + ICD load/unload cycle**; memory still grows -> retention after per-session GL teardown |

### 4.3 Corrections (CP-G3 `47d910e`)
(a) **Session-scoped runtime residency**: the verified runtime stays leased for the Studio session; a CPU<->GPU switch
closes and re-creates the renderer (context, GL thread, every GPU resource) but no longer unloads/reloads the driver
stack; the session's close releases the lease and the host unmaps. (b) **Heap return**: after a renderer's teardown the
serialized process heap is compacted (`HeapCompact`), returning freed GPU-session memory to the OS.

### 4.4 Acceptance matrix — run 48598081727 (dispatched once, `mem=acceptance`, SHA `47d910e`)
| Series (role) | n | Result | Private bytes envelope first->last window (min / max) | Settled vs limit | OS (rule 6) |
|---|---|---|---|---|---|
| switch (**acceptance**) | 500 | **PASS** (all 500 iterations successful) | 68.96->71.05 (+2.09, 0.47/100) / 127.98->127.42 (-0.56); first 150: +0.87 / +4.21 (4.26/100) no continued growth | 20.11 <= 135.98 | threads -4, handles -4, GDI 0, USER -2, modules 0; backend + opengl32 unmapped after close |
| raw (control) | 500 | FAIL (grows) | max +15.93 (3.16/100) | 112.31 > 110.41 | — |
| precheck (negative control) | 500 | FAIL | max +11.29, WS max +20.83 (4.55/100) | 65.7 > 62.73 | — |
| cpu (negative control) | 500 | PASS | flat 56.1 | 3.69 | +0 |
| switch_pinned (diagnostic) | 300 | INVALID (16 failures from it. 284: one GPU frame exceeded the Studio's 2 s per-command bound on llvmpipe -> engine disabled GPU for the process, CPU thereafter); rule arithmetic PASS | — | — | — |
| raw_threads (diagnostic) | 300 | PASS | — | — | — |

**Verdict: GO** — `GPU MEMORY ACCEPTANCE (frozen criterion, product switch path, >= 500 iterations): GO — all rules hold`
(`gpu_mem_verdict.json`). Controls explain, never excuse: `raw` and `precheck` still grow, i.e. per-context accumulation
in R3D/raylib + Mesa llvmpipe exists when contexts are churned in a loop; the corrected product path keeps it within the
frozen thresholds. The residual after close still alternates between ~70 and ~130 MB but no longer drifts. This verdict
is for **Windows software GL (Mesa llvmpipe ICD)** only. **TB-012 (physical GPU, owner hardware) is NOT RUN and stays
open; software rendering does not satisfy it.** The verdict does not activate the GPU path (production enablement, OD-7,
signing, catalogue remain owner gates).

Measurement note (stated, not hidden): the product switch path changed by correction (a), so rule 6 "after the last
close" is read after the Studio session closed and the engine unloaded (the point where the product now unmaps); the
iteration still creates and destroys the GL context, thread and all GPU resources per switch. The M02 NO-GO
(run 48372999699, Mesa beside the backend, per-toggle unmapping) stays valid history for the uncorrected path.

## 5. Functional evidence (Windows, real package manager + trust gate + native host)
- CPU regression: `dir_host` 52/0 under ASCII and Persian/mixed-Unicode roots on `bb.director` 0.7.0; `host_wide.png`
  `fdb66729…6941` = accepted PH05-M-ADOPT01 render (byte-identical); dir_tests (+14 `gpu_rt.*`), dir_interact, the
  accepted fallback doubles, packaging suite and closure checks green.
- GPU route `dir_host_gpu` (G001–G020): system OpenGL refused by precheck -> CPU, nothing held; Mesa ICD: GPU frames
  (orbit, 16:9, 9:16) through the verified lease, GPU != CPU frame, leased runtime remove `BUSY`, module work counted,
  switch closes renderer with the runtime session-held, 10 switch cycles handles <= +3, session close unmaps backend +
  opengl32, unload/reload = new generation acquires its own lease, other installed version refused (bound `=0.7.0`),
  tampered DLL refused (nothing mapped), not installed -> CPU, final teardown, no quarantine; same under the Unicode
  root; test-double runtime without OpenGL. Hang (K001–K007): bounded CPU fallback, abandoned call keeps its reference,
  unload refused while held, GPU disabled for the process after a hang, reference released when the call returns,
  teardown.

## 6. Functional tested SHA `66bb562` (run 48602844271, all jobs green; memory jobs not run - dispatch only)

| Item | Result / identity |
|---|---|
| dir_tests / dir_interact / packaging | 208/0 (incl. 14 `gpu_rt.*`) / 25/0 / 20/0; fallback doubles all PASS; engine imports no `LoadLibrary*`, exports only `bbf_module_entry`, closure system-only, product DLL without engineering marker |
| CPU regression (product host) | `dir_host` 52/0 ASCII + 52/0 Unicode; `host_wide.png` `fdb66729…6941` IDENTICAL to accepted 0.6.0 |
| GPU route (product host) | system GL 17/0, Mesa ICD ASCII 20/0, Mesa ICD Unicode 20/0, test-double runtime 20/0, hang 7/0; G012 handles +0 over 10 switches in every mode |
| GPU renders (ASCII = Unicode) | orbit `e820db05…b8ca`, 16:9 shot `0ffbc5bf…e5f8`, 9:16 shot `b9245b03…2f1c` (CPU orbit `58a63b0a…e4ee`) |
| `bb.director` 0.7.0 | archive `eeda26316059e2221f733b2230d15cc7cf562bdced68d2bb0605fae5cebe3640` (348 233 B), `bb_director.dll` `b7e190b092ca68c00ec07db9561f6c85b9e677f9947d9594e9bb654e16401abf` |
| `bb.director` 0.7.0-gpueng.1 (engineering) | archive `0510c18148d4561da42fe47c7df30f1e70e07f57cc7de6b9874fca66bd3985d8`, DLL `05fdfac7ba4a6c9b54fcf38aa6ef4a3f6d933c2e7dcdb4b4b21d053d5ec2818a` |
| `bb.director.gpu.r3d` 0.7.0 (rebuild) | archive `fe7073ff618ff24c9884590725636ed4d5fd1fe2ec719e6d44f874ec11338f78`, DLL `4945438a50e1b4e6959c057f39a24bf0fb2db38ddc4fdd0717d3f95d4e68b815` |
| packs 1.0.1 | unchanged canonical (`8f97d808…3e4f`, `37ef1d9c…3f12c`) |
| artifacts | packages zip `sha256:da56e32c…35a4`, engineering kit zip `sha256:ee41f5a5…f048` (`run_gpu_route.cmd`) |

**Identity rule (one authoritative package per id@version).** Builds are not byte-reproducible: the backend sources
did not change between `47d910e` and `66bb562` (diff: `dir_view.c` refusal branch, tests, workflow), yet the two runs
produced different `bb3d_gpu_r3d.dll` bytes. Proposed authoritative identities for targeted acceptance:
`bb.director.gpu.r3d` 0.7.0 = run 48598081727 archive `12d4c0a4…e10b` (the bytes F4 measured); `bb.director` 0.7.0 =
run 48602844271 archive `eeda2631…3640` (functional tested SHA; its switch path equals the measured engineering build's).
Any other CI build carrying these versions is an engineering re-run, never a second package of the same identity; the
owner's canonical producer decides before publication.

## 7. Studio integration requirements (remaining, bounded)
1. Owner adoption of `director_view@1` (CONTRACT_DELTA §9) incl. the backend hint (IR-03) and a backend-used result
   (frames carry no backend today); until then the engineering identity is the only way to reach it.
2. GPU per-command stall bound: the Studio session uses 2 s; llvmpipe frames occasionally exceed it (switch_pinned
   it. 284) and the engine then disables GPU for the process. Studio needs a policy (budget per resolution / user setting).
3. Session-scoped residency means the driver stays mapped while a Studio session that used GPU is open; Studio should
   close sessions it does not show. Install-on-demand prompts, catalogue, production signing and OD-7 are owner/UI work.
4. TB-012 physical-GPU acceptance on owner hardware (vendor ICD) — open.
