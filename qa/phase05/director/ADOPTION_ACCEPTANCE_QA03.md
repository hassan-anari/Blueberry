# PH05-M-QA03 — Final targeted Director CPU adoption acceptance — FINAL-DIRECTOR-CPU-ADOPTION-VERDICT

Separate acceptance record. REVIEW.md (PH05-M-QA01), DELTA_REVIEW.md (PH05-M-QA02) and HANDOFF.md are preserved; their
accepted evidence is reused, not re-audited. Scope: the PH05-M-ADOPT01 adoption of the CPU Director onto the native
contract 1.5.0 host. Targeted only — no comprehensive re-audit, no GPU, no production activation, no shared-baseline merge,
no signing, no deployment. No implementation file was changed; the GPU remediation branch was neither read nor used.

## 0. Exact identities

| Item | Identity | Check |
|---|---|---|
| Implementation PR | #49 `phase05/director` → `phase03/integration`, open, draft, not merged; head `af8f555d5f159dfce52b3540d9d3e296a4045b22` | head re-checked inside CI (provenance.txt) |
| Candidate executable | `9ee3102bff6e389f37aa240519d51ba1d9009756` | ancestor of af8f555; `9ee3102..af8f555` = 34 files, all under `docs/development/phase05/agents/M-DIRECTOR/` |
| Documentation head | `af8f555d5f159dfce52b3540d9d3e296a4045b22` | docs + evidence only |
| Foundation in the candidate | `c2572623458c30697067e02d8f22e0acbda2e91a` (merged forward by `5eeebb6`) | `include/ contracts/ src/ cmake/ CMakeLists.txt tools/ci` identical between c2572623 and 9ee3102 |
| Previous independent QA | PR #54 `phase05/qa-director`, head before QA03 `68b214d7ff97b23548d7ac80d9b5e495d1e0fd5e` (base `phase05/director`) | QA03 commits continue it |
| Author adoption run | 48560765718 (`phase05-director-adopt.yml`, push, head 9ee3102, success, attempt 1): jobs 149202164671 engine, 149204273606 product host, 149204273484 contract validation — all success | API |
| Author artifacts (zip SHA-256 = GitHub digest) | director-adopt-packages 16411857682 `8175e1812b98c5ddb01ab955ce1ae45014aaede9087738c3391bebb8320a1e7d`; engineering-kit 16412003280 `c8f32707503c34627770ae0e691f01cd62af58250ed33e5b02cbc3da49372101`; evidence-engine 16412047466 `c7f401e1957a8ba85c1a87de89fb4e9ddc3325047fee28131caadfe0e7f4e44e`; evidence-host 16413248696 `d193a8d7d3b3e4c8ef2839f2bbc00412777919f5bddee2c21f5507dfad353385`; evidence-contract-outputs 16413158138 `bd530455e4ff58dd5b7a36077422fa593a9c6c9d85b12da4753eaef8010de3f1` | downloaded by QA, local SHA-256 = digest |
| bb.director 0.6.0 | archive `1dde7de82d338cf3ed073a1b1af94b2f2047c06702a234027a5005b58ce30d9a`; signed manifest `060b8ea62ff79d522fc4c897c2bfaa7cec27213390c540a4d43a4d4126e08d27` (+ .sig `11b1bafe…6cea`, TEST key `test-director-ci`); `bb_director.dll` `0ba9d9e37cbb1965fca8cd5348e78f8b68da76254ed473286df3483ae5b5233f`; `engine.manifest.json` `05a1d232e3f9be856f715c411a367f9289a7de96ac456893001d0154f45c67b9`; provenance.source_sha 9ee3102 | = PR #49 brief |
| Asset packs 1.0.1 (unchanged) | bb.materials.core `8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f` (pack.json pin `7ff54f91…c100c`); bb.assets.interior `37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c` (pin `1728aa42…4159`) | = QA02 accepted identities; installed pack.json = pins (A05) |
| Accepted predecessor | bb.director 0.5.2 archive `8b0d47e2…9ce6`, DLL `3bb1853f…f96d` (run 48372999699, artifact 16316469747 `b1da8d14e6c57ac917a82f7cf546458e190b18e42c9360a0e1738835dc05a98f`) | QA02 identities |
| Superseded 0.6.0 build | run 48558976976 @ `3a30ac8` artifact 16410509781 (`b401a2db…8c88`): archive `ab3ec3c8f85f828c62d244c43a988d1e4b662e5ee0402b8629ce02e237642ae7`, manifest `e4e3f02f…1979`, DLL `021f42b53b8f6475e6a04c06bf86b5bcb17ec83dafb308191c32a331579cd372` | see Q3-01 |
| Shared baseline | `21c995f507a5d31a1eed7c4160638daf6d445de3` (W01-inclusive; = `phase03/integration` head) | not merged into |
| **QA03 authoritative run** | **48581801588** (`qa-phase05-director-adopt03.yml`, push @ `8630362cb3cfdd5f42009059cee5bdca3fa08be3`, success, attempt 1): job **149277270782** candidate (success), job **149277270214** baseline-merge (success) | |
| QA03 artifacts | qa03-adopt-candidate **16423540996** `f82e1f49e591d897704fad7e97e4fdaa5bc9fd081f81d4c0651c7db86b189f77`; qa03-adopt-baseline-merge **16421268471** `774b6d68d58ad3950223f5ef89d704530ec22c75ce041a7f4004b1b34692b4eb` | local SHA-256 = digest; inner SHA256SUMS OK |
| QA03 probe binaries | `qa03_probe.exe` candidate `c14f12ce6a84c29e60cf0100e0f96a1349d0c11f59b7928788c850135cc5c90c`, baseline-merge `f33d4f50954dbad0d930ae0b96592fbb4c5a629f735058a39b7f99f5e23cd1a1` (locked MSYS2 UCRT64, lock `bf0b0b5e…ff5f2`, gcc 16.2.0) | toolchain.txt |

QA03 harness commits on `phase05/qa-director`: `4beca11` (checkpoint 1), `738493d` (2), `d6966bc` (3), `8630362` (4, tested
harness), then this record. Earlier QA03 runs (harness problems only, preserved and disclosed): 48578534577 @ 4beca11 —
probe built, step then failed with exit 127 (`git` not on the MSYS2 PATH); 48579148193 @ 738493d — cancelled by QA: the host
was created before the imports and cached bb.director as not installed (no engine call happened); 48580837159 @ d6966bc —
main 33 PASS / 5 FAIL and tamper 3 PASS / 4 FAIL, all caused by a **QA test-design error**: QA required "no result" on NOT_FOUND /
VERIFY refusals, but the 1.5 host contract returns the engine's validated error result (status = code, `output:null`); only
cancel/timeout carry no result. Fixed in `8630362` (criterion `refusal_ok`, no relaxation of status/no-output/no-lease/no-
quarantine); the failing logs are kept in `evidence/adopt03/run-48580837159-preserved/`. No probe failed for an engine reason.

## 1. Method
`adopt03/qa03_probe.c` is QA-owned and independent of the author's `dir_host`: it compiles **no engine source**. It links only
the unmodified foundation of the tree under test — the REAL package manager (`bb_packages_testtrust`, src/packages), the REAL
native host (`bbf_core`) and the REAL v1.5 trust-gate adapter (`src/app/bbf_pkg_gate.c`) — injected with
`CMAKE_PROJECT_INCLUDE` (`adopt03/qa03_inject.cmake`, `qa03_targets.cmake`). The engine is only the canonical packaged
`bb_director.dll`, fetched by `adopt03/fetch_qa03.ps1` (digest = GitHub digest = pinned value, run head + conclusion,
SHA256SUMS, archive/manifest/DLL identities, manifest has no `director_view@1`). Modes: `main` (ASCII root and a mixed
Unicode root `C:/qa03 مسیرِ‌نصب 東京 ü 😀/ریشه` — Persian + ZWNJ, CJK, Latin-1, astral emoji — with outputs in `خروجی 出力`),
`tamper` (fresh package roots below the Unicode root), `legacy` (accepted 0.5.2 DLL vs candidate 0.6.0 DLL loaded with
`bbf_dl_open`, no package manager). The workflow runs everything on two trees: the exact candidate `9ee3102`, and a
runner-local, never-committed merge of 9ee3102 into baseline 21c995f5. Results (both trees identical): **main 38/0 (ASCII)
+ 38/0 (Unicode), tamper 7/0, legacy 12/0, ASCII-vs-Unicode 6/6 byte-identical.**

## 2. Per-scope results

| # | Scope | Result | Evidence (run 48581801588, both trees) |
|---|---|---|---|
| 1 | Exact candidate / package / artifact identities; 0.6.0 new immutable identity | **PASS** (finding Q3-01 Low, Q3-02 Info) | fetch_qa03.ps1 (artifact_verification.txt); A01–A06: the pm imports 0.6.0 with its signed manifest `060b8ea6`, store payload DLL = `0ba9d9e3`; the superseded run-48558976976 "0.6.0" (different bytes) is refused `BBF_E_CONFLICT` "versions are immutable" and the installed DLL stays `0ba9d9e3`. 0.6.0 ≠ 0.5.2 (archive, DLL, version). |
| 2 | Real native host + package-manager adoption (not mocks) | **PASS** | A07 real `bbf_host_load` through the v1.5 gate: `bb_director.dll` mapped from the store (`bbf_dl_is_loaded`=1); host diag `gate_verifies_descriptor/tables: true`, state READY, version 0.6.0; A10 pm provider(director@1) = bb.director; every engine call through `bbf_host_engine_call` (host schema validation); T05 one flipped bit in the store DLL → load refused `BBF_E_VERIFY` "entry binary does not match the signed inventory", not mapped. Probe links no engine code. |
| 3a | Pinned asset acquisition | **PASS** | B01 pinned render through host leases; A05 installed pack.json = accepted pins; C01 both packs leased only inside the call |
| 3b | NOT_FOUND vs VERIFY | **PASS** | NOT_FOUND: B05 absent version (7.7.7), B06 absent package, C16 pack really uninstalled by `bbf_pkg_remove` ("never substituted"). VERIFY: B07 real but wrong-pack digest, B08 dependency identity swapped, B09 zero digest. Each: no output file, error result `output:null`, no lease, no quarantine. |
| 3c | Unicode installation paths | **PASS** | main 38/0 under the mixed Unicode root (store, packages root, engine, outputs); tamper suite under the same root; compare.txt: qa_host_wide, unpinned, busy, deadline_ok, conc_0, after_reload — 6/6 byte-identical to ASCII |
| 3d | Tamper refusal | **PASS** | T01 texture bit flip, T02 GLB bit flip, T03 GLB substituted by the pack's own valid chair model, T04 materials.json bit flip → `BBF_E_VERIFY` "verified read failed … does not match the signed inventory (version marked broken)", no output; T05 store DLL; T06 tampered archive at import ("archive does not match the signed hash/size"); T07 unsigned manifest edit ("signature … does not verify"). Closes QA02 D-03 (silent procedural stand-in for a failing pack file in 0.5.2). |
| 4a | Cancellation | **PASS** | C07 pre-cancelled → `BBF_CANCELLED`, no result, no file; C08 job-level `bbf_job_cancel` mid-render (held at the render stage) → CANCELLED, no result, no file, no `.part/.tmp`, no lease, no quarantine |
| 4b | Deadline handling | **PASS** | C09 4096² with deadline 1 / 150 / 600 ms → `BBF_E_TIMEOUT`, no result, no file, no lease, no quarantine; C10 600 000 ms deadline → OK and byte-identical (not sticky) |
| 4c | Lease ownership | **PASS** | C11 three concurrent calls held at render: peak 3 interior leases (one per request), all OK, 0 after; C12 outputs identical; B10 a scene naming `bb.director` as an asset pack → `BBF_E_FORBIDDEN` "not a data, model or asset package: it cannot be leased as an asset"; C06/C13/C15 0 leases after every path |
| 4d | BUSY behaviour | **PASS** | while a call is in flight: `bbf_host_unload_check` → BUSY (jobs 2, work 1), `unload_if_idle` → `BBF_E_BUSY`, module stays loaded; re-import of the leased pack → `BBF_E_BUSY` "nothing changed"; remove of the leased dependency → `BBF_E_BUSY`, still active |
| 4e | Safe unloading | **PASS** | C13 `bbf_host_unload` with a render in flight → OK, call CANCELLED without result, DLL unmapped, 0 leases, no quarantine; C14 reload → identical render; C15 idle unload unmaps the DLL, nothing leased. Author H023 (10 unload/reload cycles, open_handles 0) reused. |
| 5 | Preservation of accepted CPU output and interaction | **PASS** | L10–L13: accepted 0.5.2 and candidate 0.6.0, same process, same scenes: wide `fdb66729…6941`, vertical 1080×1920 `5a1a1909…27f7`, unpinned-placeholder `71b7c47e…b1c1`, close `8d3c27b8…b4a0` — all byte-identical; L21/L22 validate_scene and export_shot_list results identical; B02/L20/C10/C12/C14 host render = accepted golden `fdb66729…6941` (author host = legacy = Studio shot in run 48560765718); B11 unpinned through the 1.5 host: same image `71b7c47e` + IR-08 `placeholder_drawn /objects/2/asset`. Reused (not re-run): author dir_tests 194/0, dir_interact 25/0, contract outputs 98/0, test_packaging 20/0 at 9ee3102. |
| 6 | IR-05 / IR-06 / IR-08 / IR-10 dispositions | **PASS with one wording condition (Q3-03)** | §3 |
| 7 | director_view@1 not advertised before admission | **PASS** | §4 |
| 8 | Studio adapter limitation | **CONFIRMED as reported, with one precision (Q3-04)** | §5 |
| 9 | Integration compatibility with baseline 21c995f5 | **PASS (no merge made)** | §6 |

## 3. Interface dispositions (review of ADOPTION_M_ADOPT01.md §4 against CR-002 INTERFACE_RECONCILIATION / OWNER_DECISIONS)
- **IR-05 (AMD → CLOSED engine-side): agreed.** Packs come only from host asset leases; the F3 store scan is gone (QA02 D-04
  resolved: no store path, a removed pack is NOT_FOUND by package-manager fact — C16); every read is a verified lease read
  (T01–T04). Product side remains the host's (N-12 activation, production trust).
- **IR-06 (AMD → CLOSED): agreed.** `sha256` = SHA-256 of `pack.json` as listed in the signed inventory, enforced by the
  host content pin: A05, B07–B09.
- **IR-08 (AMD → CLOSED): agreed.** `warnings[]` emitted only with the signed feature `preview_warnings`, validated by the
  1.5 host (B11); legacy hosts keep the frozen shape (L12/L21/L22 identical to 0.5.2).
- **IR-10 (DEF, Phase 04 / TB-014): disposition stays DEF.** The engine-side revision-checked commit (S014/S015) exists only
  in `director_view@1`, which is not admitted, and its evidence is the adapter path (§5). "CPU obligation closed" is
  acceptable only as "engine prerequisite implemented"; IR-10 itself (proposal envelope, consent, approval digest) is open
  host/Phase-04 work (Q3-03, wording only).
- IR-07 implemented-not-advertised (OD-12 (a)), IR-02/03/04/09 DEF, IR-11/F8 → GPU task 4.5: recorded, not in scope.

## 4. director_view@1 status — NOT advertised (PASS)
Signed manifest `capabilities: ["director@1"]` and `engine.manifest.json` provides only `director@1` (fetch_qa03.ps1
asserts it); real host `bbf_host_require("director_view@1")` → NULL "no installed provider"; pm provider(director_view@1) →
none (A09); `query("director_view@1")` on the canonical DLL → NULL (L05); `query()` in 9ee3102 returns only director@1;
the DLL exports only `bbf_module_entry`; `director_view` appears nowhere in `contracts/`, `include/` or `src/` (OD-12 (a)
approved: adopt with Director Studio). The view code is compiled into the DLL but unreachable.

## 5. Studio adapter limitation — confirmed
As reported (ADOPTION §8): the S001–S022 Studio evidence does not run through the product host's service implementation;
it uses an adapter (`dir_host.c` `AD_SVC`) over the same real package manager's `bbf_pkg_lease_*` (its content pin is a
string search in the inventory JSON, not the host's code). **Precision (Q3-04, Info):** the S-series also does not run the
canonical DLL — it runs `dir_host_engine`, a static library compiled from the engine sources inside dir_host
(`dir_host_targets.cmake`). Mitigation present: X002 (Studio shot render = host DLL render, `fdb66729`). Consequence: Studio
behaviour (open/render/pick/edit/commit/close, session leases, frames) is author-verified engineering evidence only and is
**UNVERIFIED by QA03 on the product path**; it cannot be verified there until §9 is admitted. Not a CPU-integration blocker
(director@1 is the product surface).

## 6. Integration compatibility with baseline 21c995f5 — PASS (no merge performed)
- Merge base of 21c995f5 and af8f555 = `c2572623` (the candidate's foundation); `c2572623..21c995f5` changes only W01 files
  (src/ui, tests/ui, assets/i18n, W01 docs/workflow); zero files in common with `c2572623..af8f555`.
- `git merge-tree --write-tree 21c995f5 9ee3102` = clean, tree `e4eca8fe1ca1b0afe1e1a746ff7b307d616ca5b2` (af8f555: clean,
  `93b9acf4…2540`); the runner reproduced the identical tree and found no difference in include/, contracts/, src/packages,
  src/core, src/app, src/platform, engines/, tools/ci between the merged tree and the candidate.
- The whole QA03 suite passes on the merged tree (job 149277270214), with the same images. GitHub reports PR #49
  mergeable/clean (its recorded base SHA is still c2572623; `phase03/integration` head is 21c995f5).
- Nothing was merged, committed or pushed outside `phase05/qa-director`.

## 7. Carried forward unchanged (restated, not re-run, not weakened)
- **F4 — GPU memory acceptance: NO-GO** (frozen criterion GPU_MEMORY_ACCEPTANCE_M02.md, valid six-series verdict on run
  48372999699, reproduced byte-for-byte and independently in QA02 DELTA_REVIEW §4). Optional GPU (`bb.director.gpu.r3d`)
  stays disabled; `director@1` stays CPU-only.
- **TB-012 — physical-GPU / owner-hardware acceptance: OPEN.**
- Also still open from QA02 and not cleared here: F8/IR-11 (GPU task 4.5), N-12 production activation, production signing
  (TEST key only), legal/licence gates G11 / TB-008 / TB-023, photo consent.

## 8. Findings (QA03)
| ID | Sev. | Finding | Evidence | Action |
|---|---|---|---|---|
| Q3-01 | Low | Two different test-signed archives both claim bb.director 0.6.0: run 48558976976 @3a30ac8 (`ab3ec3c8…`, DLL `021f42b5…`, build info differs) and the candidate 48560765718 @9ee3102 (`1dde7de8…`). The pm enforces immutability (A06, CONFLICT), so whichever is imported first wins on a given store. Neither is production-signed. | fetch_qa03.ps1, A06 | Bind integration to archive `1dde7de8…` / manifest `060b8ea6…` only; record the 3a30ac8 artifact as superseded, never import or publish it; future CI builds of a released version must not re-emit the same version. |
| Q3-02 | Info | Signed manifest `provenance.task` still reads "PH05-M01/M02" (source_sha is correct). | artifact_verification.txt | Next version only; no re-sign of 0.6.0. |
| Q3-03 | Info | IR-10 described as "CPU obligation closed"; the disposition remains DEF and its evidence is on the non-admitted Studio path. | §3 | Wording in ADOPTION §4: "engine prerequisite implemented; IR-10 DEF". |
| Q3-04 | Info | Studio S-series runs a statically compiled engine on an adapter, not the canonical DLL on host services. | §5 | Re-verify on the product path after §9 admission (handoff item 2). |
No Critical, High or Medium finding. No engine defect. No implementation change requested for CPU integration.

## 9. FINAL-DIRECTOR-CPU-ADOPTION-VERDICT
**ACCEPT WITH CONDITIONS — CPU product integration of bb.director 0.6.0 (+ packs 1.0.1) on Native 1.5.0.** No blocker.
Conditions (bookkeeping, no engine change): (1) integrate exactly archive `1dde7de8…` / manifest `060b8ea6…` / DLL
`0ba9d9e3…` and treat the 3a30ac8 "0.6.0" build as superseded (Q3-01); (2) IR-10 stays DEF (Q3-03); (3) Studio evidence is not
product-path evidence until §9 is admitted (Q3-04). Engineering acceptance with TEST signatures; not production activation,
signing or deployment. F4 NO-GO and TB-012 carried forward unchanged.

### Director Studio handoff (finite)
1. Owner admission of `director_view@1` (CONTRACT_DELTA §9): pm approved capability, manifest declaration in a NEW bb.director
   version (0.6.0 stays immutable), `query()` returning the table.
2. Re-run S001–S022 through the real host's asset services on the canonical DLL (not the adapter, not the static library),
   under ASCII and Unicode roots; include X002.
3. Host binding of the session lifecycle: session leases count as active work, BUSY on remove while a session is open,
   `destroy()` closing sessions — verified through the host's unload paths.
4. Viewport hosting in B-UI: BGRA8 premultiplied `bbf_video_frame` release-once ownership, pick on the last orbit frame,
   explicit install prompts for missing pinned packs (NOT_FOUND vs VERIFY shown distinctly).
5. Persistence through C-STORAGE: commit → revision+1 with base-revision conflict (`BBF_E_CONFLICT`), scene pins recorded with
   `bbf_pkg_pin`.
6. IR-10 proposal envelope / consent / approval digest binding (Phase 04 / TB-014) before any agent-proposed edit is
   committed.
7. IR-02 lights in the contract (today session-only `set_light`, not persisted) — decide or document as session-only.
8. GPU backend selection in Studio only after F4, TB-012 and F8/IR-11 (GPU task 4.5) clear; until then CPU only.

Stop: FINAL-DIRECTOR-CPU-ADOPTION-VERDICT.
