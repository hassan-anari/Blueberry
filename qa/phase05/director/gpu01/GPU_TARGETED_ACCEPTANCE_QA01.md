# PH05-M-GPU-QA01 — Final targeted Director GPU acceptance (independent QA record)

Status: **FINAL-DIRECTOR-GPU-TARGETED-VERDICT delivered (§9)**. QA-only Draft branch `phase05/qa-director-gpu`
(based on the PR #85 records head); never merged. No implementation change, no change to PR #85 or PR #86, no new
public contract, no merge, no production signing / activation / deployment. Scope is targeted: the accepted CPU
implementation (QA03, 9ee3102) is not re-audited.

## 1. Inputs (all verified by QA, not taken from the author record)

| Input | Identity | QA check |
|---|---|---|
| Implementation PR | #85 `phase05/director-gpu` → `phase05/director`, Draft, open, not merged | API |
| Functional SHA | `66bb562e5a1748dd6a782c2cd98c5c24988a25bd` | run 48602844271 head, conclusion **success** |
| F4 acceptance SHA | `47d910e807108f313be77ea92caca2e8b6aa79cb` | run 48598081727 head, `workflow_dispatch`, conclusion **failure** (stays failure, §2.6) |
| Records head | `64afe0854dc99f1f29da23d853c0a2c90077bb1a` | `66bb562..64afe08` changes only `docs/` (QA run provenance step) |
| F4 verdict artifact | 16432675294 `sha256:7711ae21…4ae5` | downloaded, digest = GitHub digest |
| F4 switch evidence | 16430818068 `sha256:828247a0…9cad` | idem |
| F4 package artifact | 16429669848 `sha256:b10bb81f…0456` | idem + every SHA256SUMS |
| Functional packages | 16433806619 `sha256:da56e32c…35a4` | idem + every SHA256SUMS |
| Functional engineering kit | 16433357505 `sha256:ee41f5a5…f048` | idem; `dir_host.exe` `f4e576e5…2222`, `dir_host_gpu.exe` `b394d222…1633` = functional run host binaries |
| Promoted baseline | `8fbe9f6da1a6635c669bf7589eaf3d89b60f6f83` (`phase03/integration`) | contains both PR bases (`af8f555`, `1b9270d`); no Director / foundation path changed after them |
| Active Studio PR | #86 `phase05/director-studio` head `ced6f25cbeeba01e7c5ae10fec67fed0214c359e` | read only |

QA run: **48610480950** @ `29281f5b` (job 149381180955, success), evidence artifact 16437050035
`sha256:b57915210c88bab7863b2a8e88b9e690f33cb0e45a9a32535c2f6adefed99a2b`, copied to `evidence/run-48610480950/`.

## 2. A — F4 acceptance (frozen criterion `GPU_MEMORY_ACCEPTANCE_M02.md`, unchanged)

### 2.1 Criterion and rule integrity
`GPU_MEMORY_ACCEPTANCE_M02.md` (last change `cdc3b19`) and `tools/director/gpu_mem_rule.py` (last change `757e2da`) are
not touched by any PR #85 commit (`af8f555..64afe08`). `REMEDIATION_M02.md` (M02 NO-GO, run 48372999699) is unchanged.

### 2.2 Raw evidence integrity
All 26 raw files in the seven memory artifacts are byte-identical to the copies committed under
`docs/.../evidence/gpu01/run-48598081727/` (`evidence/f4/raw_series_sha256.txt`).

### 2.3 Independent recomputation
`tools/f4_independent.py` was written from the criterion text (not from `gpu_mem_rule.py`). The frozen rule was also
re-applied to the downloaded series; its per-series results and verdict equal the verdict artifact (order of lines only
differs). Results (`evidence/f4/f4_independent_recomputation.jsonl`):

| Series (role) | n | Private min env. first→last | Private max env. first→last | WS max env. | First 150 (private max) | Settled ≤ limit | OS (cycle 2 → 499) | After close | QA result |
|---|---|---|---|---|---|---|---|---|---|
| **switch (acceptance)** | 500, 500 ok, 0 failures, exit 0 | 68.96→71.05 (+2.09, 0.472/100) | 127.98→127.42 (−0.56, −0.046/100) | 146.0→115.31 (−30.69) | 127.98→132.19 (+4.21 < 8; 4.264/100) — no continued growth | 20.11 ≤ 135.98 | threads −4, handles −4 (range 289–294), GDI 0, USER −2, modules 0 (49 flat) | opengl32 0, backend 0 | **PASS** |
| precheck (neg. control) | 500 | +1.09 | +11.29 (1.636/100) | +20.83 (4.554/100) **grows** | max +8.13 (6.612/100) **grows** | 65.70 > 62.73 **fail** | 0 | unmapped | FAIL (as reported) |
| raw (control) | 500 | −0.59 | +15.93 (3.157/100) **grows** | −16.29 | +4.84 | 112.31 > 110.41 **fail** | ok | unmapped | FAIL (as reported) |
| cpu (neg. control) | 500 | −0.10 | −0.10 | −20.86 | flat | 3.69 ≤ 64.16 | handles 0 | never mapped | PASS |
| switch_pinned (diag.) | 300 rec., 284 ok | — | — | — | — | — | — | — | **INVALID** (exit 1, 16 failures from it. 284); arithmetic alone would pass |
| raw_threads (diag.) | 300 | +1.49 | +5.46 | −24.6 | +3.55 | 103.13 ≤ 115.29 | ok | unmapped | PASS |

- **All 500 switches completed successfully** (validity record: requested = recorded = ok = 500, failures 0, exit 0,
  renderer `Mesa | llvmpipe (LLVM 23.1.5, 256 bits) | GL 4.6`, `gl_dll_matches_mesa=1`, ICD `ee6a83b1…735b`).
- **First / last window and first-150** reproduce exactly (19 windows of 25 after 2 warm-up; 5 windows for first 150).
- **Complete renderer teardown on every switch**: the harness fails an iteration unless the GPU renderer is closed (GPU
  worker threads 0) and the runtime is session-held; 0 failures in 500. Per-cycle threads 13–17, GDI 7 constant,
  modules 49 constant.
- **Lease release and unmapping on session close**: after_close row `opengl32_mapped=0 backend_mapped=0`, modules 49→44.
- **Settled memory and OS limits** hold (table).
- **M02 NO-GO and negative controls preserved**: M02 record untouched; precheck and raw still FAIL with this rule; the
  controls explain, they do not excuse.

QA verdict on A: **F4 GO reproduced, Windows software GL only.**

### 2.4 Measurement-basis note (accepted, not a relaxation)
Correction (a) moved the opengl32/ICD load-unload from every toggle to session end, so rule 6's "after the last close …
not mapped" is read after the Studio session closes. Thresholds, windows, warm-up and the ≥ 500 requirement are unchanged,
and the context, GL thread and every GPU resource are still created and destroyed per switch. QA accepts this as the
criterion applied to the corrected product path. Consequence recorded as residual R-3 (§6): the per-unload
handle cost the diagnosis found (+1 per opengl32/ICD unload) is now incurred per session, and only one session reload
was exercised.

### 2.5 Heap-compaction correction (b): scope and safety
`heap_return()` = `HeapCompact(GetProcessHeap(), 0)`, called only in `dir_gpu_close` after the GL thread is joined and
shared state is freed; never inside a frame, never on the abandoned/hung path. It is a documented, serialized Win32 call
(no `HEAP_NO_SERIALIZE`), safe for concurrent heap users. Its cost is a brief process-wide heap lock held on the closing
thread, once per GPU→CPU switch.
**Observed vs guaranteed.** Observed: the private-bytes envelopes are flat over 500 switches, WS envelopes fall, and the
settled value after session close is 20.11 MB. Not guaranteed: HeapCompact coalesces and decommits free process-heap
ranges at the heap manager's discretion. It does not return LFH-held blocks, memory in other heaps, or driver-allocated
virtual memory. The within-session residual still alternates between ~70 and ~130 MB. No claim of OS memory reclamation
is accepted beyond the measured series, and the effect on a vendor ICD is unknown (TB-012).

### 2.6 Reconciling the failed F4 workflow (the workflow stays **failure**)
| Failed job | Cause (from the job log) | Disposition |
|---|---|---|
| windows-host (149339005426), gate | `t_sysgl` only: `G012.ten_gpu_cpu_switch_cycles_clean FAIL cycles 1, lease 1, handles 156 -> 165 (+9)`. At 47d910e a refused GPU request was forgotten on every "cpu" toggle and re-probed, loading and unloading opengl32 + the system driver each time, and the test asserted lease release synchronously. Mesa ASCII/Unicode, test-double and hang were all green. | Corrected in **66bb562** (`dir_view.c`: a refusal holds for the session; test waits for the asynchronous host release). Functional run 48602844271 sysgl 17/0, G012 +0. **QA run 48610480950 sysgl 17/0, G012 +0 with the F4 runtime bytes.** |
| GPU memory – switch_pinned (149339006844) | Diagnostic only. Exit 1 at iteration 284: `renderer not closed (threads 0) or runtime not session-held (lease 0)`. Iteration 284 took 2753 ms and every iteration after it ~455 ms (CPU only): a llvmpipe GPU command exceeded the 2 s per-command bound, the engine abandoned the backend and disabled GPU for the process. | Not a memory finding and not a required series (the verdict job marks it INVALID). It is a functional stall-policy issue → consolidation item C4 (§7). It is not "fixed" by 66bb562 and is not claimed fixed. |

**Does 66bb562 invalidate the memory evidence?** No. `47d910e..66bb562` changes only the refusal branch in
`dir_view.c` (+3/−1) and one test line. In the switch series no refusal occurred (500/500 GPU, 0 failures), so
`gpu_refused` stayed 0 and the executed path is identical. The cpu control now probes once per session instead of once
per toggle, which is fewer acquisitions; it is a control only. The measured runtime DLL is the proposed authoritative
runtime (§4).

## 3. B — Verified runtime and lifecycle

| Requirement | Evidence | Result |
|---|---|---|
| Native 1.5.0 host route | `dir_gpu_rt.c`: `runtime_acquire` → engine checks `info.version == "0.7.0"` and `interface_abi == "bb3d_gpu@2"` → `runtime_symbol(lease, "bb3d_gpu_r3d.dll", "bb3d_gpu_get_backend")` → `api_version == 2`; real pm + trust gate + host (G001–G020) | PASS (QA run) |
| Runtime identity / ABI v2 | runtime manifest: interface `bb3d_gpu@2`, `unload_policy lease`, `shadows_system []`, system imports gdi32 kernel32 opengl32 shell32 user32 winmm | PASS |
| Lease ownership | refcount: session 1 + each open renderer 1; abandoned renderer keeps its reference until its call returns (K003, K006) | PASS |
| Refusals → truthful CPU | not installed (G019), other version 0.7.1-test.1 → DEPENDENCY (G017), tampered → VERIFY, nothing mapped (G018), system GL < 3.3 → precheck refusal (sysgl G007), hang → bounded fallback in 2171 ms, frame = CPU (K002); fallback frames byte-identical to CPU | PASS |
| No unrestricted engine-side DLL loading | PE imports (QA, pefile) of both product `bb_director.dll` builds and the engineering build: no `LoadLibrary*`. `GetModuleHandleA` + `GetProcAddress` come from statically linked winpthreads and resolve already-loaded modules only. Exports: `bbf_module_entry` only. `bb3d_dl_open` is removed from engine sources; path loading survives only in `tests/dir_testdl.c`. The runtime DLL itself imports `LoadLibraryA` (raylib/GL loader inside the leased runtime), which is mapped by the host with System32-only search. | PASS |
| No Mesa in product packages | runtime zips contain `bb3d_gpu_r3d.dll`, `runtime.manifest.json`, 3 licences; no opengl32 / libgallium / mesadrv / libglapi / dxil (QA unzip + QA run check) | PASS |
| Premature unload prevented | leased runtime `remove` → BUSY (G010); engine unload refused while backend held (K004 `module work 2`) | PASS |
| Bounded cleanup | session close → lease 0, backend 0, opengl32 0 (G013); new generation acquires its own lease (G015/G016); teardown after hang (K007) | PASS |
| CPU golden | product `bb.director` 0.7.0 `eeda2631`: `dir_host` 52/0 ASCII + 52/0 Persian/mixed-Unicode; `host_wide.png` `fdb66729…6941` = accepted 0.6.0 render (QA run) | PASS |

Observations (no blocker):
- **O-1** sysgl `G007` prints `lease 1, backend mapped 1 … nothing held`. The assertion waits for lease 0 / backend 0
  (`wait_until`), but the printf arguments are evaluated before the wait (C leaves argument evaluation order
  unspecified). The evidence text is stale; the check is correct.
- **O-2** `v_render` sets `s->gpu = NULL` after `dir_gpu_close(..)`, even when close returns −2 (frame in flight on
  another thread). The `dir_gpu` object would then be leaked, although the comment says "caller retries". QA did not
  reproduce this, and Studio host jobs serialize a session's calls. Keep it in the consolidation review (C3).

## 4. C — Immutable package identities

### 4.1 Same-version builds found (QA hashes)
| id@version | Producer | Archive | Payload DLL | Disposition |
|---|---|---|---|---|
| `bb.director.gpu.r3d` 0.7.0 | **F4 run 48598081727 @ 47d910e** | **`12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b`** | `5547f840f310a82b72272bda95eb252e0390e7de27078f27e88bab1745e21722` | **AUTHORITATIVE (engineering, TEST-signed)**: the bytes F4 measured and QA ran |
| `bb.director.gpu.r3d` 0.7.0 | functional run 48602844271 @ 66bb562 | `fe7073ff618ff24c9884590725636ed4d5fd1fe2ec719e6d44f874ec11338f78` | `4945438a…b815` | **NOT FOR USE** (engineering re-run) |
| `bb.director` 0.7.0 (GPU, product build) | **functional run 48602844271 @ 66bb562** | **`eeda26316059e2221f733b2230d15cc7cf562bdced68d2bb0605fae5cebe3640`** | `b7e190b092ca68c00ec07db9561f6c85b9e677f9947d9594e9bb654e16401abf` | **ENGINEERING-ONLY, accepted as the GPU-track engine evidence. Must never be published as `bb.director` 0.7.0** (§4.3) |
| `bb.director` 0.7.0 (GPU) | F4 run @ 47d910e | `1b692848…634f` | `32e412ef…ded2` | **NOT FOR USE** |
| `bb.director` 0.7.0 (Studio, `director_view@1` advertised, runtime row unbound) | PR #86 run 48607030589 @ 5b5bdbc | `7db530c5aab4808b22fd775aacf2f2175dee7553e9506b82beb5ce6bbd4b5c90` | `80be037e…3944` | **CONFLICTS**: engineering-only for the Studio track; never published as 0.7.0 |
| `bb.director` 0.7.0-gpueng.1 | functional run | `0510c181…85d8` | `05fdfac7…818a` | engineering test identity (used by QA run); never a product package |
| `bb.director` 0.7.0-gpueng.1 | F4 run | `bf8cd0d3…e57f` | `e17e66d0…3d1b` | engineering; the identity the memory series drove; NOT FOR USE otherwise |
| `bb.director.gpu.r3d` 0.7.1-test.1 | F4 `6d227552…3b84` / functional `d9d4ea6c…e5ee` | — | — | test-only refusal identities; NOT FOR USE |
| test-double runtime 0.7.0 (fake/) | F4 `d1afecf7…b210` / functional `69e2c78a…7bbf` | — | — | test-only; NOT FOR USE |
| packs 1.0.1 | all runs | `8f97d808…3e4f` / `37ef1d9c…f12c` | — | unchanged canonical |

### 4.2 Exact pair exercised through the real Windows host (QA run 48610480950)
The pair was assembled from the two runs with nothing rebuilt: engine side `eeda2631` / `0510c181`, runtime side
`12d4c0a4`, and the functional host binaries. CPU regression 52/0 ×2 with the golden identical. sysgl 17/0. Mesa ICD
ASCII 20/0 and Unicode 20/0. Test-double 20/0, hang 7/0. **GPU frames are byte-identical to the functional run's
frames** (orbit `e820db05…b8ca`, 16:9 `0ffbc5bf…e5f8`, 9:16 `b9245b03…2f1c`) although the runtime came from the other run.
Static cause: the two runtime DLLs differ in exactly 6 bytes: the PE `TimeDateStamp`, the PE checksum and the export
directory timestamp. Their code and data are identical. Builds are therefore reproducible except for link timestamps.
**The functional correction does not invalidate the memory evidence** (§2.6), and the proposed pair is verified.

### 4.3 Identity rule going forward
- Three different byte sets now carry `bb.director` 0.7.0 (GPU F4, GPU functional, Studio). Under one-package-per-
  id@version, **none of them may be published as `bb.director` 0.7.0**. Every 0.7.0 engine artifact listed above is
  engineering-only.
- The combined Director Studio + GPU implementation needs **a new, never-used `bb.director` version** (≥ 0.8.0
  recommended; 0.7.x is too easily confused). It must be produced once by one designated canonical run and verified by
  digest afterwards, never re-emitted.
- `bb.director.gpu.r3d` 0.7.0 = `12d4c0a4` can stay the runtime identity for the combined engine, because the binding
  stays `=0.7.0` and the backend sources are unchanged. Any rebuild carrying 0.7.0 is NOT FOR USE. A new runtime source
  needs a new runtime version.
- The engine manifest binds the runtime **by version only**, so any validly signed 0.7.0 runtime satisfies it, `fe7073ff`
  included. The authoritative identity must therefore be pinned by archive SHA-256 in the catalogue / install lock
  (condition C5).

## 5. D — Integration compatibility

- Baseline `8fbe9f6` contains both PR bases, and no Director / foundation path changed after them. Each PR merges
  cleanly into the baseline alone (QA `git merge-tree`: GPU `d027b6fe`, Studio `154b287d`).
- **PR #85 + PR #86 conflict** in `engines/director/CMakeLists.txt` and `engines/director/src/engine/dir_engine.c`
  (`tools/director/package.py` auto-merges). The two PRs implement the same seam differently:
  - GPU: `DIR_ENGINEERING_VIEW` returns `director_view@1` from `query()` but does not advertise it (engineering
    identity only); the manifest binds the runtime `=0.7.0`; there is no backend-used result.
  - Studio: `DIR_ADVERTISE_VIEW` declares `director_view@1` in the descriptor, `query()` and the signed manifest;
    `pkg_engine.c` gets an `ENG_CANDIDATES` row under `BBF_ENG_DIRECTOR_VIEW` (foundation file, engineering config
    only); the manifest's runtime row is unbound (no version); Studio does not contain the GPU route.
- Neither PR admits `director_view@1`. QA does not admit it either.

## 6. Residuals (QA-classified; not blockers of this verdict)
- **R-1** Software GL only. TB-012 NOT RUN (§8).
- **R-2** Stall bound: a 2 s per-command bound with llvmpipe can trip on a healthy but slow driver (switch_pinned
  it. 284). It then disables GPU for the process. That is a truthful fallback, not a crash.
- **R-3** Session churn: the opengl32/ICD unload cost now happens once per session. Only one session reload is tested.
- **R-4** HeapCompact: improvement observed, no reclamation guarantee (§2.5).
- **R-5** Manifest truthfulness cosmetics on the GPU 0.7.0 engine: `title "Director 3D engine (CPU)"`, `threading.uses_gpu
  false`, `provenance.task "PH05-M01/M02"`. Fix them in the new combined identity.
- **R-6** Non-deterministic link timestamps. Recommend `-Wl,--no-insert-timestamp` (or a fixed `SOURCE_DATE_EPOCH`)
  for the combined producer so rebuilds are byte-identical.

## 7. Finite GPU / Studio consolidation plan (one combined candidate, then one targeted QA)
Owner sequencing: Studio branch first as the base (it carries the admission candidate). The GPU commits `83c2712`,
`47d910e` and `66bb562` are re-applied on top as one consolidation change; there is no third parallel identity.

| # | Item | Exit criterion |
|---|---|---|
| C1 | **`director_view@1` admission** | Owner decision (CONTRACT_DELTA §9). One switch replaces `DIR_ENGINEERING_VIEW` + `DIR_ADVERTISE_VIEW`. Until admission it is reachable only in the engineering configuration (`BB_ENG_DIRECTOR_STUDIO` / `BBF_ENG_DIRECTOR_VIEW`), and the production `APPROVED` table stays the admitted 1.5.0 set. A baseline-option-OFF test refuses `director_view@1`. |
| C2 | **Actual backend-used reporting** | Every Studio frame result carries the backend actually used (`cpu`/`gpu`) and the refusal or fallback status code. Studio shows "CPU" whenever the engine fell back. Tests: sysgl refusal, not installed, tampered, version mismatch, hang → frame reports `cpu` with its status, and GPU frames report `gpu`. |
| C3 | **Session residency and hidden-view cleanup** | Studio closes the engine session of any view it does not show, so the runtime and driver unmap when nothing is visible (G013 equivalent from the Studio UI path). Bounded session churn: 50 open→GPU→close cycles on the Mesa ICD with handles ≤ +8 and modules +0 at the end. Review the O-2 close-retry path. |
| C4 | **Bounded stall + truthful fallback** | A documented per-command budget policy (per resolution, or user-adjustable, with a floor no lower than 2 s). Hang path K001–K007 unchanged. A stall disables GPU for the session and the process as now, and the UI says so. The switch_pinned-type stall is reproduced deliberately with the test-double runtime, not by retrying llvmpipe. |
| C5 | **Optional installation + verified package pins** | `bb.director.gpu.r3d` stays an optional runtime package with no reverse dependency. Absent → CPU without a prompt loop. The combined engine binds `=0.7.0`. The catalogue / install lock pins archive `12d4c0a4…e10b` and manifest SHA-256. Install-on-demand UI, catalogue entry, production signing and OD-7 remain owner gates. |
| C6 | **Identity** | Combined engine = new `bb.director` version (≥ 0.8.0), produced once, digest-verified thereafter. Manifest fixes per R-5. Deterministic link per R-6. All 0.7.0 engine builds stay engineering-only. |
| C7 | **Regression carry** | CPU golden `fdb66729…6941`. GPU route G001–G020 and K001–K007 on the combined engine with runtime `12d4c0a4`. Studio suites (ds_lifecycle, ds_studio_ui) green. F4 is **not** re-run unless the GPU teardown path or the runtime bytes change. If they change, one dispatch of the unchanged frozen matrix decides, once. |

## 8. E — Physical hardware boundary (TB-012: NOT RUN)
Software GL cannot satisfy TB-012. Owner-side procedure for the eventual physical test:
1. **Hardware**: at least one Windows 11 x64 machine per vendor targeted (NVIDIA, AMD, Intel iGPU), with the vendor driver
   (not Mesa) and no `MSOGL` Mesa registration. Record GPU model, driver version and `opengl32` ICD path / SHA-256.
2. **Artifacts (runnable engineering kit)**: the combined-candidate kit with `dir_host.exe`, `dir_host_gpu.exe` (`suite`,
   `hang`, `mem` modes), the combined engine and its engineering identity, runtime `12d4c0a4` (pinned), canonical packs
   1.0.1, TEST signatures only, a `SHA256SUMS.txt` over every file, a `run_tb012.cmd` that writes all outputs plus
   `provenance.txt` (machine, driver, ICD hash, kit digest), and `gpu_mem_rule.py` + the frozen criterion. No Mesa in the
   kit.
3. **Functional**: `suite` with GL = vendor driver, 20/0. GPU frames ≠ CPU frame. Session close unmaps backend +
   opengl32 + vendor ICD. Refusals and hang as in CI.
4. **Memory**: the frozen matrix on the vendor ICD, `switch` ≥ 500 + `cpu` control, judged by the unchanged rule with
   `--expect-renderer` set to the vendor renderer string. Add session churn (C3) as a reported series.
5. **Stall**: record the per-command time distribution at 1920×1080 and the 9:16 shot. Feed it into the C4 budget.
6. **Verdict**: per machine, GO / NO-GO by the frozen rule, decided by owner + QA from the uploaded outputs. Any NO-GO
   keeps GPU disabled on that vendor class. CPU remains the accepted renderer.
Production signing, licensing (G11, TB-008, TB-023), catalogue and activation gates remain open and are not touched here.

## 9. FINAL-DIRECTOR-GPU-TARGETED-VERDICT

**ACCEPT WITH CONDITIONS (engineering acceptance, Windows software GL).** The GPU route through the verified native
1.5.0 runtime lease (F8/IR-11 engine-side) and the bounded F4 remediation are accepted. F4 is **GO** by the unchanged
frozen criterion, independently recomputed from the raw 500-cycle evidence. The F4 workflow run 48598081727 stays a
**failed** run; its two failed jobs are reconciled in §2.6. The proposed authoritative pair (runtime `12d4c0a4`, engine
`eeda2631`) was verified through the real Windows host in QA run 48610480950.

Not accepted / not claimed: physical GPU (TB-012), product activation, publication of any `bb.director` 0.7.0,
production signing, licensing, catalogue.

**Genuine blockers (for publication and combined product integration, not for this engineering acceptance):**
1. `bb.director` 0.7.0 identity collision (three byte sets). Resolved only by a new combined identity (C6).
2. `director_view@1` not admitted. Studio cannot reach the GPU route in a product build (C1).
3. TB-012 physical GPU acceptance not run (§8).

Everything else is a condition (C1–C7) or residual (R-1–R-6) of the finite consolidation path.
