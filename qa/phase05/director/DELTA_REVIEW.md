# PH05-M-QA02 — Targeted delta review of PH05-M02 — DELTA_REVIEW (FINAL-TARGETED-DELTA-VERDICT)

The original PH05-M-QA01 report (REVIEW.md, FINAL-QA-VERDICT at QA head `4d30a96`) is preserved unchanged. This file
covers only the delta: the PH05-M02 remediation of F1–F8/F11 on PR #49. It is not a new component audit.

| Field | Value |
|---|---|
| Candidate | PR #49 `phase05/director`, final HEAD `54901bdd2dae4954507ad2091da4299629e9fe1f` (open, draft, not merged) |
| Tested executable | `757e2da0a37efa19cf375346f1fcf5704809a813`; author Windows run 48372999699 (success) |
| Exact artifacts | engine-cpu 16316469747, asset-packs 16318254435, gpu-r3d 16320115770, evidence cpu 16318930192, pm 16319280403, gpu-mem verdict 16323301599; six GPU memory series 16323191404 / 16322995685 / 16318013237 / 16318439127 / 16321316350 / 16318674749 |
| Exact DLLs | `bb_director.dll` `3bb1853fafc9bb81300d478c01698812496afa9914163e0c3392f7c25d82f96d`; `bb3d_gpu_r3d.dll` `b4e80240a81852f2edb1d4cb9e1951074329ae54ccf351a773e4d27170b856c5` |
| Author QA validation-copy runs | 48385157539 @ 445a31f, 48386223379 @ 5e54fff (both end failure on L001 / L002 / I013 gates) |
| QA delta runs (workflow `qa-phase05-director-delta.yml`) | 48392500709 @ b70c930 (superseded for pm by run 2; Q03-06 test-design error, preserved); **48394934046 @ 687c5a5 (authoritative)** |
| QA delta evidence | `evidence/delta-m02/` (static/, gpu-mem/, run-48392500709/, run-48394934046/) |

Status words: PASS / FAIL / INFO / NOT RUN. Rebuilt pieces are declared and diagnostic only: `bb3d_core` (for the
engine-internal `dir_gpu_open` / `dir_session_*` APIs) and the real package manager in its test-trust build, both from the
unmodified tested revision. The reviewed engine was not rebuilt for acceptance. No GPU memory experiment was re-run.
Nothing here is owner-hardware, production-signing, legal or product-activation acceptance.

## 1. Scope 1 — evidence and validation-copy integrity

### 1.1 Provenance — PASS
- All six artifacts downloaded by QA through the GitHub API: zip SHA-256 = GitHub digest; producing run 48372999699,
  conclusion success, head `757e2da`; every package file matches its SHA256SUMS.txt; DLL hashes equal the brief
  (`static/artifact_provenance.txt`; re-verified inside CI by `delta/tools/fetch_delta.ps1` in every delta job).
- `757e2da..54901bd`: 107 files, every one under `docs/development/phase05/agents/M-DIRECTOR/`,
  `tests/qa-validation/phase05/director/` or `.github/workflows/phase05-director-qa-validation.yml`; nothing under
  `engines/ src/ include/ contracts/ packaging/ tools/ cmake/`, the root CMakeLists or the author's build workflow. Enforced
  by the delta workflow's provenance step (it also checks that PR #49's head is still `54901bd`): **PASS**.
- `include/`, `src/` and `contracts/` are identical between QA01's `839bfb6` and `757e2da`; the frozen headers the QA hosts
  compile against are unchanged.

### 1.2 The QA validation copy — PASS (criteria preserved), with two documentation findings
Baseline: the copy added at `9f90e46` is byte-identical to `qa/phase05/director` at `4d30a96` (only REVIEW/HANDOFF not
copied, README and `upstream/` added), and `upstream/qa-phase05-director.yml` is byte-identical to the QA workflow
(`static/validation_copy_baseline.txt`). Every later change is in `static/validation_copy_diff_9f90e46_54901bd.patch`.

| Entry | What changed | QA judgement |
|---|---|---|
| C-01 | artifact ids / digests / run / SHA retargeted to run 48372999699 | Same verification logic; QA's own downloads give the same digests. Preserved. |
| C-02 | host literals 0.5.0→0.5.2, pins 1.0.0→1.0.1 identities; P006/P007 now pin the *not installed* 1.0.0 | Semantics of P006/P007 ("another version is never substituted") preserved; identities checked against the archived pack.json. Preserved. |
| C-03 | PM harness retargeted; PM10 skip → FAIL; PM08 control = QA-style diagnostic 0.5.2 with different bytes | PM10 stricter. PM08 keeps its assertion (same id@version, different bytes, refused) but the control is synthetic rather than a real superseded build — acceptable, weaker realism, disclosed. PM20/PM21 legitimately not needed. |
| C-04 | resign tool: no asset variant needed; HIST variant for PM08 | Diagnostic input only. |
| C-05 | AUTH = four canonical archives; K05 reads `provenance.pack_identity_sha256` and fails on a top-level key | Stricter. (Cosmetic: the file header still describes the old K05 key location.) |
| C-06 | provenance step re-scoped to the implementation branch | Original guarantee ("no executable source after the tested SHA") kept; QA re-checked it independently with a narrower filter (§1.1). |
| C-07 | Mesa beside a copy of the exact backend; `cygpath -w` | Makes F011 meaningful (renderer must be llvmpipe). Also demonstrates that the backend's `opengl32.dll` import resolves from the backend's own directory first — relevant to §5. |
| C-08 | QA memory experiments removed from the GPU job and gate | Owner instruction; the copy therefore provides no F4 evidence, correctly. F4 comes only from the frozen series (§4). |
| C-09 | artifact names; PM gate added | Stricter. |
| C-10 | L003/L004 thread-origin diagnostics after L002 (INFO) | No criterion added or relaxed. |

- **D-01 (Info, documentation):** `tools/qa_validate.py` X00 was retargeted (`"0.5.0"` → `"0.5.2"`) but is listed in neither
  C-01..C-10 nor the "unchanged files" list of CORRECTIONS.md. The criterion is unchanged; the register is incomplete.
- **D-02 (Low, evidence accuracy):** TEST_EVIDENCE.md classifies L001 in both validation runs as the QA baseline artifact
  ("threads 4→1; memory flat … 3.8 / 10.1 flat in 48385157539"). In 48385157539 the threads were 3→3 and L001 failed on its
  **memory** clause (3.8 MB at render 200 → 10.1 MB at 600, bound < 4 MB). The classification is inaccurate for that run and
  incomplete overall; §3 replaces it with measured attribution.

## 2. Scope 2 — targeted remediation checks (authoritative QA run 48394934046)
Exact `bb_director.dll` from the canonical package, MSVC host (`delta/qa_delta_host.c`), system PATH only, unless stated.

| Finding | Independent QA checks | Result | Disposition |
|---|---|---|---|
| F1 Unicode Windows paths | Q01-01..05: package root, output directory and output file name in Persian+ZWNJ, astral-plane emoji (surrogate pairs), CJK, combining marks — pinned packs used and every PNG byte-identical to the ASCII reference; Q01-06 store layout under a Unicode packages root via `host->path`; Q01-PM whole chain (bbf_pkg store + engine) under a Unicode work root; Q01-07 malformed UTF-8 refused | PASS | **Resolved.** Q01-08: a > MAX_PATH output path is refused (-2), INFO — long paths were never claimed. |
| F2 schema-1 manifests, immutable identities | Q02-01 real bbf_pkg imports both 1.0.1 packs; Q02-02 SHA-256 of the installed pack.json = pin identity `1728aa42…`; Q02-03 bbf_pkg_verify; Q03-03/Q03-04 the superseded 1.0.0 identity / version is never used or substituted; author validation K05/K06 (identity in `provenance`, no top-level key) | PASS | **Resolved.** New immutable versions; 1.0.0 not reused. |
| F3 installed-layout resolution, exact pins | Q03-01 engine from the store with the Core host's `package_dir`; Q03-02 via `host->path(BBF_ROOT_PACKAGES)` alone; Q03-05 unpinned pack never used; Q03-08/Q03-09 store copies without `manifest.sig` or with a manifest naming another version are not indexed; Q03-06 a pinned file replaced by another valid model of the same pack is **not** used (frames compared byte-for-byte), Q03-07 restore | see §2.1 | **Resolved for the engine.** IR-05 remains open (§5). |
| F5 retained buffers | Q05-01..09: describe/result/error buffers counted (3, 5); module-wide across instances; a buffer outliving its instance still counted; `free_mem(NULL)` neutral; 64 buffers released from 4 threads concurrently → 0; `open_handles` mirrors the count | PASS | **Resolved.** |
| F6 nil UUID | Q06-01 nil `request_id` → BBF_E_FORMAT, no result; Q06-02 nil output handle → BBF_E_FORMAT, nothing written, error result carries the request's id; Q06-05 near-nil non-hex refused; Q06-03 control echoes a v4 id | PASS | **Resolved.** Q06-04 (INFO): the RFC 9562 max UUID is accepted as a request id — contract question, not F6. |
| F7 deadline + cleanup | Q07-01..06 deadlines 1/50/100/400/1500/3000 ms on a 7.2 s 4096² render → BBF_E_TIMEOUT after 3/86/118/425/1524/3035 ms (bound deadline + 250 ms), previous output byte-identical, no `.part`, result status BBF_E_TIMEOUT; Q07-10 not sticky; Q07-11 per-request under concurrency (217 ms timeout beside a 1833 ms free render); Q07-13 active_work 0 | PASS | **Resolved.** |
| F11 host ABI / size | Q11-01..06 abi 0 / 2 / ~0, size 0 / 8 / one byte short of `path` → BBF_E_INCOMPATIBLE, no instance, message; Q11-07 size exactly through `path` with the fields beyond poisoned → accepted, never touched; Q11-08 larger table accepted; Q11-09/10 NULL host and NULL services accepted (documented); Q11-11 NULL out → BBF_E_ARG | PASS | **Resolved.** |
| CPU handle ownership (R2) | rebuilt core 757e2da, exact DLLs (`delta/qa_delta_core.c`): Q12-01..04 300 refused opens each (no backend, missing file, exact bb_director.dll without the symbol, corrupt image) — handles +0, threads +0, GDI/USER +0, private +0.00/+0.01 MB, no GPU thread; Q12-05 60 opens of the exact backend refused by its precheck on system OpenGL 1.1 (GPU thread started and joined) — handles +0, threads +0, GDI/USER +0, opengl32 unmapped (private +1.36 MB reported, not bounded) | PASS | **Resolved.** |

### 2.1 F3 detail and the run-1 test-design error
Run 1 (48392500709) flipped one byte in every installed `.glb` and expected a "placeholder" notice; the engine excluded the
files and drew its built-in procedural stand-in without a notice, so that check could not separate "tampered bytes used"
from "tampered bytes refused". It is preserved as a FAIL with its explanation (`run-48392500709/README.md`) — a QA
test-design error, not an engine finding. Run 2 replaced it by a decisive check: the installed `sofa_two_seat.glb` is
overwritten with the pack's own valid `chair_arm_modern.glb`. bbf_pkg_verify reports BBF_E_VERIFY (-5); the engine's frame
differs from a pristine render of the chair in the same place and from the pristine sofa (substituted bytes not used); after
restoring the original bytes the frame is byte-identical to the pristine sofa — **PASS**. pm: 14 PASS / 0 FAIL.
Observation D-03: the exclusion is silent in the result (`message` empty) — reporting belongs to IR-08 and host-side
bbf_pkg_verify, not to F3.

## 3. Scope 3 — remaining QA failures (one bounded experiment each, clean baseline, thread attribution)
The original thresholds are unchanged and the failed evidence of 48353718987, 48385157539 and 48386223379 stays as
recorded. Experiments: `res` (exact DLL, MSVC, 3 fresh processes × 1200 renders 640×360, baseline only after the thread
count settles to 1, per-50 samples of private bytes, process-heap commit, threads and handles, per-thread start module and
CPU) and `idle` (rebuilt core, MinGW, 3 fresh processes). Run 48392500709 and run 48394934046 agree.

- **L002 (intermittent, 48385157539: 3 threads) — classification SUPPORTED.** In 6/6 processes the only non-main thread
  after work starts in `ntdll.dll+0x845d0` (thread-pool worker start routine), uses 0.0 ms CPU, and exits on its own within
  ~30–60 s with no engine call; the engine reports `worker_threads 0`. With threads settled, L002 PASS 6/6 (≤ 15.6 ms CPU,
  1 thread). L002 fails only when its 3 s window falls inside that worker's idle timeout. Process-level, not engine.
- **I013 — classification SUPPORTED and refined.** The MinGW process carries three `ntdll+0x845d0` workers from process
  start, **before any engine call** (T000), 0.0 ms CPU, gone after ~27 s; engine-owned GPU threads 0. The 15.6–31.2 ms
  "idle CPU" is on the main thread inside the measurement window (the harness's own toolhelp/GetGuiResources snapshots
  and timer granularity), not on any other thread. The unchanged I013 criterion on a clean baseline: PASS 6/6.
- **L001 — existing classification NOT supported; re-attributed, still not an engine defect.** With a clean baseline
  (threads 1→1, handles 57→57) the unchanged L001 criterion **fails reproducibly** (6/6): private bytes 2.45 MB at render
  200 → 8.50 MB at 600. So L001 is not a thread-baseline artifact (QA01's reading fits only run 48353718987, where the
  memory clause passed). Measured cause: private bytes switch between two bounded states (≈2.4 MB and ≈8.5 MB) in an
  identical sequence in every process (deterministic, not time-driven); the high state reached 8.82 MB by render 950 and
  stayed flat to 1200; process-heap commit 7.77→8.08 MB; threads, handles and engine resources flat; the 30-cycle
  load/unload test (author copy, run 48386223379) is unchanged PASS. A point-sample criterion (render 200 vs render 600)
  cannot tell a bounded state switch from growth. **Classification: harness-criterion limitation on a bounded, non-
  accumulating memory state** — not a reproducible material defect, so no engine remediation cycle is opened. The FAIL
  stays recorded with its threshold. (Limitation: `HeapSummary.cbAllocated` stayed at 0.14 MB throughout and was not
  informative; the attribution rests on the commit series, determinism and the bounded maximum.)

## 4. Scope 4 — optional GPU
- **Series validity — PASS.** Six series from run 48372999699 (artifacts above; `gpu-mem/series_SHA256SUMS.txt`): exit 0,
  0 operation failures, recorded = requested (switch/raw/precheck/cpu 500, switch_pinned/raw_threads 300), renderer
  `Mesa | llvmpipe (LLVM 23.1.5, 256 bits) | GL 4.6`, mapped `OPENGL32.dll` SHA-256 `82899c97…b12a` = pinned Mesa 26.3.1,
  backend `b4e80240…56c5` from archive `2d352829…c8f3`, source 757e2da. Committed copies under PR #49 evidence equal the
  artifacts.
- **Frozen criterion unchanged** (`GPU_MEMORY_ACCEPTANCE_M02.md` only in cdc3b19; constants `25, 2, 8.0, 2.0` unchanged
  since 0f17e0b; 757e2da added only the validity layer).
- **Verdict reproduced from existing data — NO-GO.** The 757e2da rule re-applied to the downloaded series gives a report
  byte-identical to `gpu_mem_verdict.json` (`gpu-mem/frozen_rule_reapplied.txt`). An independent QA recomputation that
  shares no code with the rule (`gpu-mem/qa_independent_recompute.json`) agrees: switch first 150 window maxima +8.59 MB,
  +8.28 MB/100 (continued growth); settled 110.35 MB > 109.21 MB limit; cpu control flat 32.01 MB. Over all 500 the switch
  maxima slope (1.62/100) alone would not trigger; the NO-GO rests on the first-150 and settled rules, both part of the
  frozen criterion. No experiment re-run, no Mesa research, no backend change.
- **Optional GPU functional evidence:** author validation copy (run 48386223379) — exact backend on Mesa 13/0, system-GL
  refusal 1/0, fake render-failure 1/0, fake hang 5/0; QA Q12-05 — 60/60 precheck refusals on system GL with clean
  teardown. Functional, llvmpipe only; 30 fps and physical GPU not covered. The optional GPU path stays disabled; TB-012 open.

## 5. Scope 5 — host integration obligations (review only; no contract adoption)
**IR-05 — engine-side resolution is not active, verified selection.** Measured on the real store:
- Q05-IR1 (INFO): a store copy never committed by bbf_pkg, with `manifest.sig` replaced by 4 junk bytes, is indexed and
  used by the engine when pinned. The engine checks the presence of a committed manifest, not its signature.
- Q05-IR2 (INFO): after `bbf_pkg_remove(bb.assets.interior 1.0.1)` the package manager deletes the committed store
  directory and the engine no longer finds the pack (placeholder). Removal is therefore safe today because the directory
  disappears, not because the engine knows the active state; a retained, deactivated or rolled-back version that keeps its
  directory would still be indexed. (The Q05-IR2 output line prints its id and status swapped — cosmetic harness slip.)
- What does hold engine-side: a pack is used only for an exact pin (version + SHA-256 of pack.json), and every file is
  re-hashed against pack.json at load (Q03-03..06). That is content integrity anchored in the scene pin — defence in depth,
  not a trust decision.
- Obligation (unchanged, required for product integration): the host supplies active, trust-gate-verified pack roots (or a
  `require`-based lookup) and the engine stops inferring the store; activation, removal and rollback state are package-
  manager facts. The F3 store scan is an interim engineering behaviour and must not be read as satisfying IR-05.

**F8 / IR-11 runtime-library proposal — architectural proposal only.** Option A (kind `runtime`, never module-loaded, one
host service returning a verified path) is a reasonable direction. QA's conditions before any adoption — a verified path
alone is not a native-loading trust boundary:
1. Verification and mapping must be one act: the host must hold the verified file against replacement (no write/delete
   sharing) from hash check to `LoadLibrary`, or verify the mapped image; a path handed to a module invites check-then-use races.
2. Dependency resolution: the engine loads the backend with `LoadLibraryExW(…, LOAD_WITH_ALTERED_SEARCH_PATH)`, so its
   `opengl32.dll` (and any other import) resolves from the backend's directory before System32 — C-07 relies on exactly
   this to place Mesa. Any native file beside the entry is mapped without being an entry. A route must restrict the search
   (System32 only, or the package directory only when every native file there is in the signed inventory) and must say
   whether a driver such as Mesa is ever a packaged, signed runtime or is forbidden.
3. N-12: one package-manager owner/serialiser for every trust-gate call; identity = exact id@version + manifest hash, bound
   to the consuming package's exact dependency (bb.director 0.5.2 ↔ bb.director.gpu.r3d 0.5.2).
4. Lifecycle: no remove / upgrade / rollback of a runtime package while it is mapped (the loaded-query that protects modules
   must cover runtime libraries); the module closes its GPU session and unmaps the runtime before its own `destroy` returns.
5. Capability: `director@1` stays CPU-only; GPU stays disabled while F4 is NO-GO and TB-012 is open.

## 6. Delta findings
| ID | Sev. | Finding | Evidence | Action |
|---|---|---|---|---|
| D-01 | Info | CORRECTIONS.md omits the `qa_validate.py` X00 retarget | §1.2, patch | Add to the register; no criterion change |
| D-02 | Low | TEST_EVIDENCE L001 classification inaccurate for 48385157539 / incomplete | §1.2, §3 | Replace with §3 attribution; no engine change |
| D-03 | Info | A pinned pack file failing its hash is excluded and replaced by the engine's built-in procedural stand-in with no notice in the result | Q03-06b | IR-08 (`warnings[]`); host runs bbf_pkg_verify |
| D-04 | Info | Engine store index accepts any non-empty `manifest.sig` and does not know the active version (a removed pack is ignored only because bbf_pkg deletes its directory) | Q05-IR1/IR2 | IR-05 (host-selected roots) |
| D-05 | Info | RFC 9562 max UUID accepted as request_id | Q06-04 | Contract review only |
| D-06 | Info | Output paths > MAX_PATH refused | Q01-08 | Host policy / future long-path support |
No Critical, High or Medium delta finding. No reproducible material engine defect; no new remediation cycle.

## 7. FINAL-TARGETED-DELTA-VERDICT
1. **CPU-only Director component acceptance — GO** (engineering acceptance, headless, test trust). The QA01 conditions
   F1, F5, F6, F7 are closed on the exact DLL; ABI, contract, cancellation, concurrency and lifecycle results of QA01 carry
   over (no executable change). Not product activation.
2. **F1 Resolved · F2 Resolved · F3 Resolved for the engine (IR-05 open) · F5 Resolved · F6 Resolved · F7 Resolved ·
   F11 Resolved.**
3. **CPU resource ownership — GO.** Refused GPU opens release handles, threads, GDI/USER and memory on every refusal path,
   including the real backend's precheck refusal.
4. **QA validation-copy integrity — PASS.** Provenance exact, no implementation change after 757e2da, every C-01..C-10
   adaptation preserves or tightens the original criteria; documentation findings D-01, D-02.
5. **Remaining harness failures — not engine findings.** L002 and I013: process-level thread-pool workers and harness
   measurement (attributed, PASS on a clean baseline). L001: reproducible FAIL of a point-sample criterion on a bounded,
   deterministic two-state memory footprint (max 8.82 MB over 1200 renders); re-classified as a harness-criterion
   limitation. Thresholds unchanged; failed evidence preserved.
6. **Real package-manager engineering acceptance — GO (test trust, CPU packages).** Import, signature/trust, schema-1
   manifests, identity, verify, tamper, store resolution from `package_dir` and `host->path`, Unicode roots. Product
   package integration — **not cleared**: IR-05 and N-12 (§5).
7. **Optional GPU functional evidence — holds, functional scope only** (Mesa llvmpipe and refusal paths; no physical GPU,
   30 fps not met). Optional GPU stays disabled; F8 is an open owner decision.
8. **GPU memory acceptance — NO-GO** (frozen verdict reproduced byte-for-byte and independently).
9. **Director Studio integration readiness — CONDITIONAL GO:** UI development may proceed against the CPU engine and the
   engine-internal session behaviour; binding needs IR-07 adopted, and anything persisted or shared needs IR-10 (approval,
   consent, digest) and IR-05.
10. **Outstanding gates — open:** IR-05 (host-selected verified pack roots), IR-07, IR-10 and IR-01..IR-11 through Interop
    CR-002 / native contract 1.4.0 (no adoption here); N-12 single trust-gate owner with identity, verification and lifecycle;
    F8 / IR-11 decision (proposal only; §5 conditions); F4 GPU memory NO-GO; TB-012 physical-GPU / owner-hardware
    acceptance; production signing (test key only); legal and licence gates G11 / TB-008 / TB-023; photo consent.

QA does not merge, activate, sign or change contracts. Stop: FINAL-TARGETED-DELTA-VERDICT.
