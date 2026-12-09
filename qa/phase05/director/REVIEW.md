# PH05-M-QA01 — Independent Director acceptance — REVIEW (FINAL-QA-VERDICT)

Reviewed: PR #49 `phase05/director`, final HEAD `b7eb6369248e67eb1f9ae0d2e7c94491a2b5a5dd`, tested executable
`839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2`, authoritative Windows run 48343456856, contract runs 48343457161 / 48343480324
(all success at 839bfb6). Historical comparison: `8912a461f6908a3bbba65981061a00bc718964fb` (run 48338322574).
Authoritative QA run: **48353718987** at QA head `dab10ed` (jobs qa, validate, gpu, pm; windows-2025 + ubuntu-24.04 for schema
validation). Superseded QA run: 48352435979 at `a4fc9cb` (GPU probe did not compile; three test expectations corrected, §8).
Status words: PASS / FAIL / PARTIAL / BLOCKED / NOT RUN / INFO. Nothing here is owner-hardware, production-signing or legal acceptance.

## 1. What was executed, and on what
| Evidence class | What | Where |
|---|---|---|
| Exact artifact execution (MSVC host, independent) | canonical `bb_director.dll` (sha256 `95352c26…f6ea`) from bb.director-0.5.0.zip, installed under a path with spaces, system PATH only | `host/qa_dir_host.c`, job qa |
| Exact artifact execution (MinGW probe) | canonical `bb3d_gpu_r3d.dll` (sha256 `effc7e53…59ea`) on Mesa llvmpipe 26.3.1 (pinned SHA-256) and on the runner's GDI OpenGL 1.1 | `gpu/qa_dir_gpu.c`, job gpu |
| Rebuilt (declared) | `bb3d_core` static library from the unmodified 839bfb6 source — needed because `dir_session_*` / `dir_gpu_*` are engine-internal, not exported; the author's fake backend test double (timeout / render-failure only) | job gpu |
| Real package manager (test-trust build) | `src/packages` built as `bb_packages_testtrust` from the unmodified tree; canonical packages imported with the `test-director-ci` key; engine loaded from the store the way `src/core/bbf_host.c` loads modules | `pm/qa_dir_pm.c`, job pm |
| Static / byte level | archive, manifest, payload, signature (test key) and identity checks; historical negative controls | `tools/qa_pkg_static.py`, `tools/qa_resign.py` |
| Contract | every engine result vs engine.v1 / operations.v1 (hash-pinned contract toolchain, linux); engine verdict vs director.v1 Scene schema verdict for every QA scene | `tools/qa_validate.py`, job validate |
| Image assertions | pure-Python PNG decoder + independent pinhole projection of the frozen conventions | `tools/qa_images.py` |

Not run: physical GPU, owner hardware, Director Studio window (not implemented), host persistence/approval/consent, production trust, live providers.

## 2. QA1 — provenance and native ABI
- `git diff 839bfb6..b7eb636` touches only `docs/development/phase05/agents/M-DIRECTOR/{HANDOFF,TEST_EVIDENCE}.md` (CI-enforced). **PASS**
- Six reviewed artifacts: zip SHA-256 = GitHub digest = QA-recorded digest; producing run 48343456856, head 839bfb6, conclusion success; every file of the three package artifacts matches its SHA256SUMS.txt. **PASS** (`evidence/run-48353718987/artifact_verification.txt`)
- Archive hashes equal the authoritative list (bb.director `ae6cd525…`, gpu.r3d `067a201e…`, materials `efb711e3…`, interior `c0022c87…`); payload inventories exact; manifest signatures verify with the published test key. **PASS** (K01–K02)
- dumpbin: `bb_director.dll` exports exactly `bbf_module_entry`; dependents kernel32 + UCRT api-sets only; no network imports. `bb3d_gpu_r3d.dll` exports only `bb3d_gpu_get_backend`. **PASS**
- MSVC host (independent second compiler, frozen headers): entry(0|2|~0) NULL; descriptor abi 1 / size 96 (= MSVC sizeof) / id bb.director / 0.5.0 / core 1..1 / provides director@1; table abi 1 size 32; near-miss capability ids NULL; describe() valid EngineManifest (differs from the fixture `manifest-director.json` only in features, optional packages, `uses_gpu:false` — honest, IR-03); resources idle zeros; envelope error matrix (D020–D045) correct; err buffers bounded; 16 MiB+ request refused. **PASS** except **D010 FAIL (F5)** and **D037 FAIL (F6)**.
- Cancellation: progress->cancel and cancel_all at 5–1200 ms into a 7.2 s 4096² render return in ≤ 42.6 ms (contract 250 ms), BBF_CANCELLED with result, no output, no `.part`, progress monotonic on the caller thread; cancel_all not sticky. **PASS**. deadline_ms: **FAIL (F7)**.
- Concurrency: 2 (declared) and 4 concurrent renders: all OK, byte-identical; active_work back to 0. Lifecycle: 30 LoadLibrary/create/render/destroy/FreeLibrary cycles: identical output, image unmapped every time, private 1.1→1.6 MB, threads/handles flat. **PASS**

## 3. QA2 — scene and untrusted input (M6)
- Author's 66 M6 cases reviewed (all present in 162/0 dir_tests at 839bfb6). QA added ~60 independent cases (S001–S073, P001–P009, X010–X015).
- X03: for all 49 QA scenes, the engine never accepted a scene the frozen director.v1 schema rejects (40 agree). Engine-stricter semantics (schema-valid, engine-invalid) are listed and judged reasonable: duplicate_id, revision_chain, invalid_scale (scale 0), out_of_bounds (±1000 m), unknown_asset, package_hash_mismatch (F9). **PASS**
- Boundaries verified: room 100/100/50 inclusive, fov exclusive 1/179, colour 1.0000001, order 1000, 500/501 objects (500 renders in 640x360), 33 pins, revision 0 / 2^53 / 2.0, -0, 1e-320, 1e-400, 1e308, 48/49-char ids, escaped NUL, lone surrogate, overlong UTF-8 (refused as BBF_E_FORMAT), Persian title with ZWNJ, units/handedness/forward/certainty/provenance enums, `title {}`. **PASS**
- Exact pins: correct pins → pack assets used; wrong identity → `package_hash_mismatch` and placeholders; pinned 1.0.1 with 1.0.0 installed → never substituted; no pin → never used implicitly (image-verified: magenta 0 vs 748 px). **PASS**
- Non-mutation: a rejected scene leaves an existing output byte-identical with no `.part`; a later valid render replaces it; determinism across repeats, fresh instances, member order and whitespace. Uncertainty (`room.certainty`) is carried; validation output never claims approval/consent/digest (S073). **PASS**
- Scene validation ≠ proposal approval: confirmed; consent, digest-bound approval and persistence remain host requirements (IR-10).

## 4. QA3 — CPU renderer and interaction
- Objective geometry (`qa_images.py`, exact DLL): the green test box's image centroid matches an independent pinhole projection within ≤ 1.1 px in 640x360 for origin, ±X, +Y, +Z, FOV 30, 360x640 and a camera on +X; handedness, Z-up, +Y-forward, vertical-FOV semantics (area ratio 2.99 vs 3.03), aspect-independent vertical FOV (1.77 vs 1.78) and yaw about Z (190 vs 16 px) all **PASS**. Dimensions exact incl. 16x16, 8192x16, 16x8192, 1080x1920. Placeholders visible (1620 magenta px). Byte-identical repeat renders.
- Interactive session (rebuilt core): colour-found centroid picks the object; room corner and out-of-frame → -1; out-of-range move refused without mutation; move → pick follows; commit → revision+1, parent, provenance user, re-opens valid; light edits session-only (IR-02). **PASS**. Viewport 1280x720 CPU ≈ 50 fps (QA), 87 fps (author) on CI.
- No GPU dependency: CPU path runs with opengl32 never mapped (F001). Idle: 0.0 ms CPU over 3 s, threads 1 (MSVC host, L002). **PASS**
- Resource bounds: 600 renders flat at 8.4–8.5 MB from render 200 to 600; 4096² 283 MB peak, 8192² 1.07 GB peak / 34 s (F10).
- Director Studio window: NOT RUN (not implemented).

## 5. QA4 — optional GPU and fallback (exact R3D backend, Mesa llvmpipe)
Real R3D: open 222 ms, truthful renderer string (`Mesa | llvmpipe … GL 4.6`, software 1), GPU and CPU place the box at the same pixel, 9:16 and 16:9 shots exact, close during an in-flight 2048 px frame 1257 ms (bounded, frame completes, thread joined), 12 CPU→GPU→CPU switches clean (live objects 0, threads/handles/GDI flat), no-input 8.3 fps (worst 1324 ms). System GL only: precheck refused in 138 ms (`OpenGL 1.1 < 3.3 (GDI Generic)`) → CPU. Missing file, a real DLL without the symbol (the reviewed bb_director.dll), and a corrupt .dll all refused → CPU. **PASS**
Fake backend only (not real R3D): render failure → FAILED + CPU; stall → HUNG at 1531 ms (1500 ms bound), CPU frame immediately, no reuse in process, abandoned thread cleans up. **PASS (fake)**
30 fps target: **NOT MET** on software GL (8.3 fps). Physical GPU: **NOT RUN**.

## 6. QA5 — GPU memory
Author's gate history reviewed (working-set endpoint → private-bytes slope → bounded + half-envelope). QA rule fixed before the run (windows of 25 iterations; growth if an envelope rises ≥ 8 MB first→last window with slope ≥ 2 MB/100; `tools/qa_gpu_mem.py`). Exact backend, fresh process per experiment:

| Experiment | Iter. | Floor / peak MB | Window maxima (MB) | Window medians | Rule | Author's gate on same series |
|---|---|---|---|---|---|---|
| switch (product path: dir_gpu open → 4 frames → close → CPU frame) | 150 | 49.1 / 106.7 | 95.7, 101.2, 99.3, 103.0, 104.2 | 89.8 → 99.2 | **growth** (max +8.5, +7.5/100; floor recurs, +1.1) | PASS (40 and 150) |
| raw backend create/render/destroy on one thread | 150 | 54.2 / 106.6 | 99.6, 99.1, 97.7, 101.3, 106.6 | 92.1 → 99.6 | no growth by rule (max +6.9) — upward drift | PASS |
| precheck only (WGL context churn, Mesa, no R3D) | 150 | 36.6 / 62.5 | 50.9, 59.9, 61.4, 62.5, 62.5 | 36.9 → 60.1 | growth flagged; maxima saturate at 62.5 | FAIL (first 40) |
| steady (one GPU session, 300 frames) | 300 | 226.3 / 359.1 | 359.1 (warm-up), then 292.6 → 297.5 | 283 → 294 | flagged by warm-up window; minima +8.2 MB over windows 2–11 | FAIL |

Bimodal states reproduced (low ≈ floor, high ≈ +43–49 MB), threads/handles/GDI/USER settle in every experiment, opengl32 unmapped after close. Author's gate sensitivity on the author's own series: the smallest linear leak it detects is 0.25 MB/cycle (9.5 MB over 38 cycles); slower growth passes, and a run whose low state stopped recurring would fail it with no leak. Conclusion: the criteria are not sufficient to detect material accumulation; over 150 product-path cycles the high-state envelope kept rising (~0.07 MB/cycle) with no saturation shown. A Mesa-context-only control accumulates ~25 MB and saturates, so part of the plateau is driver-attributable, but QA cannot establish the cause of the continued switch-path rise. Not root-caused; no Mesa investigation beyond this. **F4.**

## 7. QA6 — canonical package identity
Static: one manifest per id@version across the three dists; GPU package = backend + licences only, depends on bb.director 0.5.0, records the canonical manifest/archive hashes; CPU-only and CPU+GPU layouts share the one archive (no duplicate engine); asset identity = SHA-256(pack.json) (K01–K05, K08 **PASS**). Historical controls: 8912a46 bb.director `0582e6a1` (different bytes, same id@version) and the 8912a46 GPU job's competing `856e9235`; asset archives identical but manifests differ (source_sha).
Real package manager (test trust): untrusted import refused (UNTRUSTED); canonical bb.director imports, native entry re-verified; identical re-import idempotent; gpu.r3d imports and is refused without bb.director (E_DEPENDENCY); superseded 8912a46 bb.director refused over the canonical (E_CONFLICT); one flipped byte → E_VERIFY, nothing active. **PASS**. **Canonical asset packs refused: `manifest: unknown key "pack_identity_sha256" (schema 1)`** (PM04/PM05, K06) — **F2**. With QA-re-signed diagnostic copies (key removed; never canonical) the packs import, but the engine loaded from the store as the Core host loads it still draws placeholders (PM21) — **F3**. GPU package entry exports no `bbf_module_entry` (PM07) — **F8**. Standalone `check_packages.py`/`test_packaging.py` acceptance (author) ≠ bbf_pkg integration (this section).

## 8. QA disclosures (test-side corrections, not engine changes)
- After RUN1: D025 (UTF-8 BOM) expected "no result"; the engine skips the BOM and returns an E_FORMAT result — expectation relaxed (either is acceptable). S041–S043 expected `valid:false`; the engine refuses the whole request as BBF_E_FORMAT (documented) — accepted as refusal. GPU probe compile fix. PM10 condition bug fixed (now INFO: canonical packs did not import).
- RUN2 L001 FAIL is a QA baseline artifact: the "before" snapshot was taken while 4 earlier test threads were exiting (threads 5→1); the memory series itself is flat (8.5→8.4 MB from render 200 to 600). I013 FAIL: 15.6 ms is one GetProcessTimes tick and the 4 threads are OS loader workers in the MinGW process; the exact-DLL MSVC idle check (L002) is 0.0 ms / 1 thread. Neither is counted as an engine finding.

## 9. Findings
| ID | Sev. | Finding | Evidence (QA run 48353718987) | Impact | Remediation (finite) |
|---|---|---|---|---|---|
| F1 | **Medium** | Non-ASCII paths fail on Windows: the engine uses ANSI APIs (`fopen`, `MoveFileExA`, `FindFirstFileA`, `CreateFileA`, `LoadLibraryExA`) although every ABI path is UTF-8 (bbf_contract.h) | U002: same packs + output under `C:\qa_u\پوشه\` → rc BBF_E_IO "could not write output"; ASCII control U001 PASS | Renders and pack discovery fail for any user profile / packages root with Persian (or other non-ANSI) characters — the product's primary audience | UTF-8→UTF-16 wrappers (`_wfopen`, `MoveFileExW`, `FindFirstFileW`, `LoadLibraryExW`) in bb3d_sys, dir_catalog, bb3d_material, dir_gpu, bb3d_proc; keep U001/U002 as regressions |
| F2 | **Medium** | Canonical asset-pack manifests carry `pack_identity_sha256`, an unknown key for package-manifest schema 1 | PM04/PM05 BBF_E_FORMAT in real bbf_pkg; K06 | Both asset packs cannot be imported by the product package manager | Move the value into the free-form `provenance` object (or drop it; it equals SHA-256(pack.json)); re-produce and re-sign; add a real-bbf_pkg import step to the author's CI |
| F3 | **Medium** | Engine pack discovery does not match the real store layout: bbf_pkg installs to `<root>/store/<id>/<ver>/payload/`, the Core passes `package_dir = …/payload`, the engine indexes `package_dir/../..` and `package_dir/packs` | PM21 (diagnostic packs installed by bbf_pkg): placeholder drawn | Pinned asset packs are never found in a product install | IR-05 (host-provided pack roots) or resolve `<store>/<id>/<ver>/payload`; test through bbf_pkg |
| F4 | **Medium** | GPU memory: continued high-envelope growth in the product switch path over 150 cycles (+8.5 MB, ~0.07 MB/cycle); author's gate cannot detect < 0.25 MB/cycle and can false-fail on state mix; not root-caused | §6, `gpu/qa_gpu_mem.txt`, CSVs | Long sessions with repeated GPU toggling may accumulate; unbounded growth not excluded | Replace the gate by a windowed-envelope rule over ≥ 150 (ideally 500) cycles with the precheck-only Mesa control; owner-hardware run; bounded look at per-create R3D/raylib allocations |
| F5 | Low | `active_work()` counts only running calls, not result buffers held by the host (interop Lifecycle: "counts … retained buffers") | D010: 0 with a describe() manifest outstanding | A host following the contract could unload the module while holding a buffer, then call `free_mem` into an unmapped DLL | Count outstanding buffers (module-global atomic, decremented in `free_mem`); regression D010 |
| F6 | Low | Nil UUID accepted as `request_id` and echoed; the result violates EngineResult | D037, X01 | Schema-invalid result reaches the host | Reject the nil UUID like any non-canonical id (BBF_E_FORMAT, no result) |
| F7 | Low | `deadline_ms` not enforced inside rendering: BBF_E_TIMEOUT only after ~6.2 s for deadlines 1/100/400 ms on a 4096² render (file correctly discarded) | C020–C022 | Host deadlines are not honoured during long renders (progress->cancel still works within 43 ms) | Feed the deadline into the rasteriser's cancel poll |
| F8 | Low | `bb.director.gpu.r3d` is class native with `entry` = `bb3d_gpu_r3d.dll`, which has no `bbf_module_entry`; no defined route for the engine/host to obtain the backend path through bbf_pkg | PM06/PM07 | GPU package installs but cannot be loaded by the Core module host; GPU use via the product is undefined | Owner decision with IR-03/IR-07: runtime-library semantics for kind `runtime`, or a module wrapper |
| F9 | Info | Engine stricter than director.v1 (±1000 m, ±3600°, scale (0,100], exact SemVer pins); validate_scene reports `valid:true` when pinned packs are not installed, with no warning | X04, P006/P007 | Contract-valid scenes from other producers may be refused; missing packs visible only at render | IR-01/IR-08 |
| F10 | Info | 8192² render: 34 s, 1.07 GB peak private; 2 concurrent jobs declared | R070/R071 | Memory pressure on low-RAM machines | Host policy or a lower engine cap |
| F11 | Info | `create()` accepts host table abi 2 and a NULL host | D004/D005 | No negotiation of the host table | Check `host->abi/size` |
| F12 | Info | Internal `dir_session_commit` creates a new revision on every call, also without changes | I009 | Studio binding must not commit on no-op | IR-07 |

No Critical or High findings.

## 10. IR-01 … IR-10 classification
| IR | Class | Note |
|---|---|---|
| IR-01 conventions | Required for product integration | Engine interpretation verified geometrically (§4); other producers need it written down |
| IR-02 lights | Optional enhancement | Session-only rig verified |
| IR-03 backend hint/reporting | Deferred owner decision (required if GPU via ABI) | director@1 is CPU-only and says so (`uses_gpu:false`) |
| IR-04 location layer + uncertainty | Deferred owner decision | Only `room.certainty` exists; preserved |
| IR-05 host pack roots | **Required for product integration** | F3 proves the current inference fails with bbf_pkg |
| IR-06 pin identity definition | Required for product integration | SHA-256(pack.json) consistent end to end (K05) |
| IR-07 interactive capability | Required for product integration (Director Studio) | Internal API works; not exported |
| IR-08 warnings[] | Optional enhancement | F9 |
| IR-09 description locale | Optional enhancement | English diagnostic text |
| IR-10 proposal envelope | Required for product integration; shape is an owner decision | Approval/consent/digest are host duties |
Component correctness under the frozen contract holds except F5–F7 (all in the frozen contract's own terms) and F1.

## 11. FINAL-QA-VERDICT
1. **Native Director component acceptance — CONDITIONAL GO.** ABI, director@1 operations, producer-owned memory, cancellation, concurrency, lifecycle and error contracts verified on the exact DLL. Conditions before activation: F1, F5, F6, F7.
2. **CPU rendering and interaction — GO** (headless scope): projection conventions within ~1 px, deterministic bytes, dimensions, placeholders, picking/edits/commit (rebuilt internal API), no GPU dependency, zero idle CPU. Studio window not covered.
3. **Optional GPU functional acceptance — GO on Mesa llvmpipe, functional scope only.** Real R3D activation, switching, truthful reporting, close during render, system-GL refusal; timeout and render failure shown with the fake backend only. 30 fps not met (8.3 fps). No physical-GPU claim.
4. **GPU memory and lifecycle — NO-GO for memory acceptance; lifecycle cleanup GO.** Threads, handles, GDI/USER and module unload settle; memory growth not excluded and not root-caused (F4); the current gate is insufficient.
5. **Canonical packaging — CONDITIONAL GO.** Single-producer identity, dependency, conflict and tamper behaviour verified, also in the real package manager. Condition: F2 (asset manifests).
6. **M6 untrusted-scene validation — GO.** Never laxer than the schema; strict wire handling; exact pins; non-mutation; determinism. (F6 is envelope-level.)
7. **PR #49 engineering integration — CONDITIONAL GO** as engine code on its phase branch; not activation; follow-ups F1–F8. QA does not merge.
8. **Readiness for Director Studio development — CONDITIONAL GO**: start UI work against the engine-internal session behaviour, but binding needs IR-07 adopted and F1 fixed first.
9. **Actual package-manager integration — NO-GO** (F2, F3, F8 demonstrated with the real bbf_pkg).
10. **Physical hardware and owner acceptance — NOT RUN** (TB-012 open; 30 fps and memory on owner GPU open).
11. **Product activation and legal clearance — NOT CLEARED**: N-12, Interop CR-002 / native contract adoption, Director Studio, photo consent and IR-10 approvals, production signing (test key only), and G11/TB-008/TB-023 licence acceptance remain owner/legal gates.
