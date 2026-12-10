# PH03-CR002-I01 — implementation handoff

**Status: READY-FOR-INDEPENDENT-INTEROP-REVIEW — final targeted corrections R1–R4 (2026-12-10).**
New exact candidate (tested executable): **`097c4b96602b9e19f7b7f5933e2eeec6fc26bdaa`**; head = the docs commit after it (`[skip ci]`, SHA in the PR #64
body). Binding decisions: issue #71 D-CR002-QA01-01…07, independent QA PR #75 at `27d2693a41ab…` (CONTRACT_DELTA §12.17).
Contract constant still **1.4.0**; the native 1.5.0 transition is **not applied** (OD-10 / combined head). Nothing
merged, signed, activated, deployed, downloaded or force-pushed; no real engine; PR #55 / integration branch not merged
or imported. Amendment C: not a sandbox.

## Final targeted corrections (start `3654750`, executable before `ee172bc`)
| Commit | Content |
|---|---|
| `d1992bf` | **R1** quarantine refuses new service authority (asset/runtime acquire, asset list, inventory, further file opens; re-checked under `h->mu` at publication); held resources usable/releasable; no early unmap; `t_quarantine` (CONTRACT_DELTA §12.18) |
| `097c4b9` | **R2** G-4 classifier `tools/ci/dll13_classify.py` + 13-case self-test; new strict `linux-native` job; explicit W DLL-13 PASS control; **artifact separation** (deliverable ZIP and evidence as separate artifacts) (§12.19, §12.20) |
| docs | **R3/R4** wording corrections, approved decisions, results, checkout identity, artifacts (TEST_EVIDENCE §G) |

## Results on `097c4b9` (author evidence; E decides acceptance) — TEST_EVIDENCE §G.1
- **W release**: 133 PASS / 133. **W debug-asserts**: 133 PASS / 133. **W stubs**: 55 PASS + 8 SKIP.
- **L gcc native (strict control)**: 131 PASS / 131, DLL-13 PASS (+12 288 B).
- **L gcc ASan+UBSan**: 130 PASS + **1 classified FAIL** (`qa_dll` DLL-13 +4 685 824 B, counts flat; SANITIZER-DIAGNOSTIC,
  inconclusive, **not a pass**); 0 sanitizer reports.
- **Contracts**: contracts-v1 success; `validate.py --native-abi` 3942/0; `contract_delta.py` OK.
- Workflow success ≠ test acceptance (all three workflows green; DLL-13 under ASan remains FAIL/inconclusive).
- **PASS (author)**: R1 quarantine (W release, W debug, L native, L ASan); all previous mechanism coverage preserved
  (CAN-02, CAN-06a, ID-10a, VAL-06, TMP-03/06/10, LC-03/05/06/07, REC-01/02/03/05, JCS 120/120, echo 44/44, schema
  532/532, VAL-07 100 000, `qa_e03_n12` 89/0, `qa_e03_n13` 126/0 W / 102/0 L).
- **FAIL**: none except the classified L DLL-13 above. **BLOCKED / LATER GATES**: 1.5.0 + ABI-06b with OD-10 on the
  combined head; PR #64 merge-tree (PR conflicts with base `8e6a590`, no `pull_request` runs — §G.3); N-12/N-13
  re-acceptance on the combined head; Media/adapter adoption items. **NOT RUN**: heavy suites, DIST beyond CI steps.
- **Artifacts** (separate): deliverable `blueberry-ph03-win64-097c4b96602b` id 16392618561
  `sha256:4aca3ac6…a9cb4` (inner ZIP `295c0f37…3400`); evidence artifacts listed in TEST_EVIDENCE §G.4.

## Approved decisions now in force (no longer pending)
112 B trust gate with seven appended members and preserved 32/56 prefixes; ABI-06 / ABI-06b separation with the
coordinated 1.5.0 transition; CAN-06a/06b; ID-10a enforceable refusal vs ID-10b inherent limitation; generation-context
hardening (stale context `BBF_E_STATE`, fabricated/foreign `BBF_E_ARG`); quarantine policy; G-4 diagnostic
classification with strict controls.

---

**Previous status (superseded by the section above): READY-FOR-INDEPENDENT-INTEROP-REVIEW (I01 final mechanism completion, 2026-12-10).**
Tested executable **`ee172bcbcbd9500a855675a9c343b27d6c023b83`**; final head = the docs commit after it (`[skip ci]`, SHA
in the PR #64 body). Nothing merged, signed, activated, downloaded or force-pushed; no real engine added or adopted;
production trust empty; contract constant still **1.4.0** (the 1.5.0 transition stays prepared, to be applied once,
together with OD-10, on the combined head). OD-1…OD-12 with Amendments A–C and OD-13 *not approved* unchanged. **Not a
sandbox (Amendment C):** verified native code runs in-process with the process's rights; no isolation from malicious
native code is claimed. PR #55 (P03-D-24…31, issue #71) was **not** merged or imported into this branch.

## I01 final — what this session did (start `91fee53`, executable before: `3b77cfb`)
| Commit | Content |
|---|---|
| `2678d53` | host handle registry (generation-unique `module_ctx`; asset/file/runtime lease handles, pinned lookups, deferred free), call-scoped progress/PCM records, media@1 reader-cancel primitive, semantic gate precision, ABI-06 refusal at `check_cap_table` |
| `c6944ee` | `test_pkg_cr002_mech` (both registry backends) + `test_pkg_production_cr002` (production library); test-only media@1, asr@1/subtitle@1 engines and threaded runtime; pm close refuses re-entrant and concurrent double close |
| `931799e` | LC-05 at the original 100 cycles with resource classification |
| `b8cc3ed` | MinGW / gcc warning fixes; CONTRACT_DELTA §12.13–12.16 |
| `ee172bc` | TMP-03 check uses the impostor's own identity (W refuses the swap); atomic fixture counters |
| docs | HANDOFF, TEST_EVIDENCE §F, ACCEPTANCE_MATRIX notes, IMPLEMENTATION_PLAN status, PR #64 body |
Every failure of this session (two build failures, a W test-check defect, a fixture data race under gcc) is kept in
TEST_EVIDENCE §F.1 with its disposition; the earlier failures (`c714f85` close regression → W 0xC0000005, corrected in
`3b77cfb`) stay recorded in §0.

## Results by status (author evidence; E decides acceptance)
- **PASS (W release + debug-asserts + L gcc ASan/UBSan on `ee172bc`)**: CAN-02 (mechanism, test media engine), CAN-06
  (call scope enforced; instance authority admitted — interpretation for E), ID-10 safe failure of invalid/stale/
  released/unadmitted handles, VAL-06 (221/221 table + engines), ABI-06 host side, TMP-03 (240 iterations), TMP-06,
  TMP-10 (production library, 4/4 refused), LC-03, LC-05 (100 cycles), LC-06, LC-07, REC-01, REC-02 (3 crash
  points), REC-03, REC-05, N-12 close lifetime; preserved: W 133/133 ×2 (was 130/130), W stubs 63/63 (8 skipped by
  config) [corrected 2026-12-10: 55 PASS + 8 SKIP], contracts 3942/0, JCS 120/120, echo 44/44, schema parity 532/532, VAL-07 100 000, `qa_e03_n12` 89/0,
  `qa_e03_n13` 126/0 (W) / 102/0 (L), TMP-09 import check.
- **FAIL**: none on the final executable. (Session failures kept, TEST_EVIDENCE §F.1.)
- **CLASSIFIED, NOT A PASS**: L `qa_dll` DLL-13 (+4.7 MB private bytes under ASan quarantine; handles/threads/modules
  flat) — SANITIZER-ENVIRONMENT by the workflow rule (§12.9); DLL-13 PASSES on W (0 B growth).
- **PARTIAL / PENDING INDEPENDENT DECISION (not self-approved)**: `qa_abi.c` ABI-06 expectation change (§12.11);
  trust gate v1.5 size **112** vs design 88 (old prefixes 32/56 preserved; executed identically W/L) — independent
  confirmation required; CAN-06 interpretation (§12.13); ID-10 genuinely possessed foreign context = inherent
  limitation (Amendment C, owner-acknowledged).
- **BLOCKED / LATER GATES (not mechanism scope)**: 1.5.0 version step coordinated with OD-10 (ODR-INT02-01) on
  `phase03/integration-candidate`; combined-head conflict resolution with PR #55; N-12/N-13 re-acceptance by E on the
  combined head; real-engine behaviour of Media per-reader cancel and the Media→ASR adapter wiring (Media/adapter
  adoption — the shared mechanism is tested here); ID-06/07 engine-specific pins; FIX-02/03 on adopted engines.
- **NOT RUN**: heavy suites (workflow dispatch only, as before); DIST-01…05 beyond the existing CI import/artifact steps.

## Lifetime review (owner §3)
- `3b77cfb` restored the unbounded owner wait in `bbf_pkg_close`; it cannot free a manager in use because the closer
  must become owner first, retires the handle under the owner lock and waiters re-check liveness by registry (no
  dereference). `t_close` shows the close blocking ≥ 200 ms while another thread owns the manager, the main thread
  returning at once meanwhile, the waiter getting `BBF_E_ARG` or its result. Two defects found and fixed in this review
  (§12.15): a re-entrant close from the owner's own callback freed the manager under its frames; two concurrent closes
  could both free. No self-deadlock: the closer holds no lock while waiting; the owner never waits for the closer. No
  indefinite hang in supported use: owners are bounded package operations and the composition root cancels and joins
  jobs before closing (N-7); a main-thread close waiting > 5 s logs it.
- Main-thread services never wait (CAN-04, 0.0 ms); job-thread service waits ≤ 2 s (CAN-05, 2.00–2.06 s) — unchanged.
- Authority (§12.13): instance / load-generation (`module_ctx`, admitted create→destroy, any module thread) vs
  call-scoped (progress record, PCM source; refused after the call / off its thread). Legitimate instance-lifetime
  operations are not prohibited.
- N12-C liveness investigation: TEST_EVIDENCE §F.4 (same 1+6 main-thread acquisitions on base and branch; the sandbox
  margin is thin on both; criterion unchanged).

## Next action
Independent interop review by E against ACCEPTANCE_MATRIX (author notes at its end), including the pending decisions
above; then the combined-head step (1.5.0 with OD-10, PR #55 decisions) and N-12/N-13 re-acceptance there.

---

# PH03-CR002-I01 — continuation handoff (historical, 2026-12-10, superseded by the section above; kept as written)

**Status: EXPLICIT PARTIAL HANDOFF (I01 continuation, 2026-12-10). Not READY-FOR-INDEPENDENT-INTEROP-REVIEW.**
Nothing merged, signed, activated or force-pushed; no engine adopted; production trust empty; contract constant still
1.4.0 (1.5.0 transition prepared, not applied). Owner decisions OD-1…OD-12 with Amendments A–C and OD-13 *not approved*
are unchanged (NOT_FOUND / VERIFY / UNAVAILABLE / BUSY semantics preserved). The mechanism is **not a sandbox**
(Amendment C): verified native code runs with the full rights of the process; no isolation from malicious native code is
claimed.

## I01 continuation — what this session did
| Commit | Content |
|---|---|
| `4bfa033` | operation-specific identity/echo validation (CONTRACT_DELTA §12.8) + host JCS; VAL-03 parity, VAL-07 10^5; ASan-job fixes (§12.9); W crash diagnostics |
| `d7cfd43` | VAL-03 end to end through the host; TMP-09 engine import check; prepared 1.5.0 transition patch; better crash traces |
| `3b77cfb` | **fix**: `bbf_pkg_close` waits for the current owner without a bound again (N-12 regression from `c714f85`, the W `test_pkg_native_pkgreg_fx` 0xC0000005) |
| this docs commit | HANDOFF / TEST_EVIDENCE / CONTRACT_DELTA / ACCEPTANCE_MATRIX / IMPLEMENTATION_PLAN, PR #64 body |
CI ids, artifacts and results: TEST_EVIDENCE.md §0. Remote tree compared with the local tree after every push.

### Review of the lifecycle obligations (Amendment A), code read for this handoff
- Five accounts are separate: (1) `m->calls` + jobs (unload check), (2) result buffers — released by the producer's
  `free_mem` before the call is accounted done, (3) instance references `inst_assets/inst_runtimes` — not counted by the
  unload check, released by `destroy()`, leftovers force-released and logged after it, (4) load-generation map set
  `rt_load`, (5) process-pinned sets (`h->pinned`, released only at `bbf_host_free`).
- Order in `do_unload`: `destroy()` → generation end (services refuse, leftovers released) → module `FreeLibrary` →
  generation maps queued → main-thread reaper unmaps. Runtime images are unmapped **after** the module.
- A release on any thread only **queues** the set (`queue_reap`); `host_reap` returns immediately off the main thread;
  `map_set` failures on a worker are also queued. No worker path calls `bbf_dl_close` on a runtime image.
- Quarantine refuses new work at once and unloads only through `bbf_host_refresh`'s idle path (calls 0, jobs 0, module
  work 0, no dependents) → FAILED → reload allowed.
- Known in-process limitation (Amendment C, recorded, not fixed): a module that releases a lease *after* its own
  `destroy()` returned passes a pointer the host has already freed; the magic check cannot make that safe. A module
  holding another module's `module_ctx` is indistinguishable (ID-10).

### Remaining before READY-FOR-INDEPENDENT-INTEROP-REVIEW (author view)
1. Final CI on `3b77cfb`: **all green** — W release 130/130, W debug-asserts 130/130, W stubs 63/63 [corrected 2026-12-10: 55 PASS + 8 SKIP] (8 E suites
   UNAVAILABLE-BY-CONFIG), L gcc ASan+UBSan 127/128 [corrected 2026-12-10: 127 PASS + 1 classified FAIL] with `qa_dll` DLL-13 classified SANITIZER-ENVIRONMENT (not a pass),
   contracts-v1 success (TEST_EVIDENCE §0.2). Green CI does not close item 2.
2. NOT RUN / PARTIAL mechanism cases: CAN-02 (needs a media test engine or the Media adoption), CAN-06 per-call/thread
   binding (PARTIAL: generation-bound only; "unrelated thread" needs an E/owner definition under Amendment C),
   VAL-06 asr/subtitle gates end to end (no such test engine), TMP-03 swap-race harness, TMP-06 impostor search paths,
   TMP-10 lease refusal in a production build (existing F-04 artifact test only), LC-03 threaded on-demand runtime,
   LC-06 shutdown with leases in flight, LC-07 refresh during LOADING with leases, REC-01 (process kill with leases;
   needs a child-process harness), REC-02 (kill during runtime install), REC-03 (INDETERMINATE not leasable — code path
   present, not driven by a test), REC-05 (asset rollback with an exact pin).
3. Decisions/reviews (not self-approved): ABI-06 expectation change (CONTRACT_DELTA §12.11); applying the 1.5.0
   transition (§12.10) together with the combined-head version reconciliation with PR #55 OD-10 (ODR-INT02-01);
   ID-10 acknowledgement (Amendment C).
4. N-12: the close fix above and the N12-C liveness observation (TEST_EVIDENCE §0.4) go to E's N-12 re-acceptance.
5. Subtitle follow-up issue #68 stays with the Subtitle adoption task.

## Mandatory later gates (unchanged)
Combined-head integration on `phase03/integration-candidate`; N-12 (and N-13) re-acceptance by E on the combined head;
independent interop acceptance (ACCEPTANCE_MATRIX) by E; each engine adoption (IMPLEMENTATION_PLAN §4) separately.

---

# PH03-CR002-I01 — checkpoint stop (historical, 2026-12-10 01:58 +0330)

Status at that stop: IN PROGRESS, unverified on Windows and sanitizer CI (superseded by the section above; kept as written).

| Item | Value |
|---|---|
| Branch | `phase03/cr002-implementation` (from PR #62 design head `53c92ece608eb7f738f68d88b36776b9f46b3aa9`) |
| Draft PR | **#64** → `phase03/integration-candidate` (Draft, not for merge); PR #62 stays the design record |
| Last code commit | `b632563c858f4fa03f1fa056415c5bf7587cf18d` (CI in progress at stop) |
| Final head | this docs commit (`[skip ci]`); its SHA is recorded in the PR #64 body |

## Checkpoint log (remote SHA verified by tree comparison after each push)
| Commit | Content |
|---|---|
| `41a4602` | owner decisions + Amendments A–C recorded in the design docs |
| `c714f85` | WIP: 1.5.0 headers, pm leases, host services/loader/engine-call validator, schema embed, fixtures |
| `bb1bdc0` | contract fixtures, ABI execution test, validator parity, bj_parse depth-leak fix |
| **`a9e8696`** | mechanism suite `test_pkg_cr002_interop`; CI wiring (phase03-build on this branch; new `phase03-cr002-linux.yml`) |
| `ce3b005` | MinGW duplicate import-lib rule, GCC format-truncation, pipefail, server-ci contract re-pin, CONTRACT_DELTA §12 |
| `f8abf9a` | host validator without libm |
| `b632563` | ABI-06 manifest rule, CAN-05, TMP-02 (W), TMP-05, LC-05 cycles |

## Implemented (code present; see TEST_EVIDENCE.md for what is verified)
- **Contract 1.5.0 surface** (headers only; `BBF_CONTRACT_VERSION` deliberately still **1.4.0**, see obligations):
  `bbf_interop.h` (`media@1` v1.1 `cancel`, `bbf_host_services_v1`, asset/runtime structs, `bbf_pcm_source_v1`,
  `asr@1` transcribe), `bbf_module.h` (`module_ctx`, `services`, size 72), `bbf_host.h` (trust gate v1.5 = 112 B with
  seven lease members; `bbf_host_engine_call`, `bbf_host_is_quarantined`), `bbf_pkg.h` lease API, platform/file
  additions. Executed sizes and implementation amendments: CONTRACT_DELTA §12.
- **Contracts**: `runtime.v1.json`, engine/operations 1.1.0 (gated members, `consumes`, PackagePin), new valid/invalid
  fixtures, `gen_schema_parity.py` + 532 parity cases; server-ci contract pin re-pinned (additions only).
- **Package manager** (`pkg_runtime.c`, `pkg_lease.c`): runtime packages (entry = runtime.manifest.json, closure and
  import check, VC++ never "system", System32 shadowing refusal, unlisted code refusal, never a module), in-memory
  leases (asset/runtime/file/inventory/list/binding), BUSY for remove/rollback/install-over while leased, broken-version
  marking on tamper, bounded owner wait (main thread never waits; job threads ≤ 2 s).
- **Host** (`bbf_host_interop.c`): services table per load generation, asset views and streaming reads (re-hashed),
  runtime mapping with closure preload + System32-only search + mapping audit + CONFLICT on ambiguous base names,
  main-thread reaper (worker release never unmaps), load-time runtimes before the module, process-pinned policy,
  `bbf_host_engine_call` strict request/result validation against the embedded schemas (`bbf_jschema.c`), signed
  operation dispatch, quarantine (refuse at once → idle unload → FAILED → reload allowed), cancel/deadline, five
  Amendment-A accounts.
- **Test-only fixtures**: runtimes A/B/conflict (`tests/fixtures/interop`), test engines `bb_test_interop(2)`; suites
  `tests/interop/*`, `tests/packages/test_pkg_cr002_interop.c`.

## Incomplete or unverified (must be resolved before READY-FOR-INDEPENDENT-INTEROP-REVIEW)
1. **Windows CI for the final code** (run 48420377283) and **Linux gcc ASan/UBSan** (run 48420377153) were in progress
   at stop; no Windows release/debug-asserts result exists yet for any I01 revision (stubs passed on `ce3b005`).
2. `qa_e03_n12_validation` N12-C: failed under `-j8` locally, passes alone; must be confirmed on W CI (N-12 re-acceptance
   remains a mandatory later gate regardless).
3. `qa_abi.c` ABI-06 expectation (`sizeof(bbf_host_api)==72`, `BBF_HOST_API_V1_SIZE==56`) changed by the implementer —
   **E review required**.
4. Operation-specific echo checks (transcript sha, template pin, scene revision) not implemented; VAL-06 feature fuzz,
   VAL-07 at 10^5, CAN-02, CAN-06 (per-call binding), TMP-03/06/09/10, LC-03/06/07, REC-02/03/05 NOT RUN.
5. ID-10 forged `module_ctx` is an accepted in-process limitation (Amendment C) — needs E/owner acknowledgement.
6. `SubtitleDocument.semantic_provenance` deferred to Subtitle adoption.
7. Contract version bump to **1.5.0** (header `BBF_CONTRACT_VERSION`/`_MINOR`, `native_abi_test.c` CT_ASSERT,
   `validate.py` line 478, `test_status.c:53`, `qa_cr003.c:154`) **not done**: only after W/L CI are green, as one
   coordinated commit (never by silently editing the validator).
8. Stub configuration: new pm functions return `BBF_E_NOT_IMPLEMENTED`; `bbf_pkg_active_ex` stub behaviour changed —
   stubs CI passed on `ce3b005`, re-confirm on the final run.
9. Any later edit of a pinned contract file requires `python3 server/scripts/contract_delta.py 001b5419ecad1b202c7d56b09a9263e18f31ed44 --write` (owner-approved scope only).

## Mandatory later gates (not part of I01, recorded)
- Combined-head integration on `phase03/integration-candidate` with every other Phase 03 branch, full suites.
- **N-12 re-acceptance** (and N-13) on the combined head by E.
- Independent interop acceptance (ACCEPTANCE_MATRIX) by E; engine adoption tasks (IMPLEMENTATION_PLAN §4) each separate.

## Continuation commands
```
# state
curl -s -H "Authorization: Bearer $PAT" https://api.github.com/repos/hassan-anari/Blueberry/actions/runs/48420377283/jobs | jq '.jobs[]|{name,conclusion}'
curl -s -H "Authorization: Bearer $PAT" https://api.github.com/repos/hassan-anari/Blueberry/actions/runs/48420377153/jobs | jq '.jobs[]|{name,conclusion}'
# local build (sandbox)
export PATH=~/bin:~/.local/bin:$PATH
cd /workspace/work/bb && git fetch origin phase03/cr002-implementation && git checkout -B phase03/cr002-implementation origin/phase03/cr002-implementation
cmake -S /workspace/work/bb -B /tmp/bld -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DCMAKE_C_COMPILER=zcc
ninja -C /tmp/bld && ctest --test-dir /tmp/bld -L interop --output-on-failure
ctest --test-dir /tmp/bld -R qa_e03_n12_validation --output-on-failure        # alone, then under -j8
# contracts
python3 tools/contracts/gen_schema_parity.py --check
python3 tools/contracts/validate.py --native-abi <(cc -std=c99 -Iinclude tools/contracts/native_abi_test.c -o /tmp/nat && /tmp/nat)
python3 server/scripts/contract_delta.py 001b5419ecad1b202c7d56b09a9263e18f31ed44
# checkpoint push (REST tree commit, verifies remote SHA); docs-only commits carry [skip ci]
python3 /workspace/work/tools/ghpush.py phase03/cr002-implementation "message"
```
Next action order: read the two in-progress runs → fix only what they show → confirm N-12 on W → E review of qa_abi
ABI-06 → coordinated 1.5.0 bump → remaining NOT RUN cases → stop at READY-FOR-INDEPENDENT-INTEROP-REVIEW.

---

# PH03-CR002-D01 — design handoff (historical)

**Status: READY-FOR-OWNER-CONTRACT-REVIEW** (design only; nothing implemented, adopted, activated, signed or merged).

Task: design the coordinated native engine interop, executable runtime trust and verified asset-resolution contract.
Extends and reconciles [`PH03-CR-002.md`](../PH03-CR-002.md); **that file and its status (DRAFT / PREPARATION ONLY) are
unchanged** by this task.

| Item | Value |
|---|---|
| Branch | `phase03/cr002-interop-design` |
| Exact starting point | `d9d12f0e58016af39d41163994aaa6e20c5571d1` (`phase03/integration-candidate`, contract 1.4.0) |
| Draft PR | #62 → `phase03/integration-candidate` (not for merge) |
| Files | only `docs/development/phase03/contracts/cr002-design/*.md` (9 files) |
| Scope limits honoured | no implementation, public-header, schema, fixture, workflow or package change; no activation, provider call, signing, deployment or merge; no force-push |

## Checkpoint log (remote SHAs verified on GitHub after each push)
| # | Content | Remote SHA |
|---|---|---|
| 1 | branch + handoff skeleton | `ed1a6208fae695ee8684711f0e6447b30b6da204` |
| 2 | DESIGN, RUNTIME_TRUST | `54a27219b6000935a6f680d7f498c8e50d70ea13` |
| 3 | CONTRACT_DELTA, ASSET_RESOLUTION | `82152b95ed31f5317d59e8a0d07f27d20c0f8207` |
| 4 | INTERFACE_RECONCILIATION, IMPLEMENTATION_PLAN, ACCEPTANCE_MATRIX, OWNER_DECISIONS | `626dcdf32dbba67ede2b3e0b7c2e1ab0b94e75c2` |
| 5 | this final handoff (status READY-FOR-OWNER-CONTRACT-REVIEW) | see PR #62 head (a commit cannot contain its own SHA) |

All commits are docs-only and carry `[skip ci]`; no executable source changed, so no CI is required for this design.

## Frozen inputs read (branch heads at review time)
Base tree: `bbf_interop_v1.h`, `bbf_module.h`, `bbf_host.h`, `bbf_pkg.h`, `bbf_caps.h`, SPEC §9, `engine.v1.json`,
`operations.v1.json`, `subtitle.v1.json`, `director.v1.json`, `src/core/bbf_host.c`, `src/platform/bbf_proc.c`,
`src/packages/pkg_engine.c`, `pkg_ops.c`, `pkg_internal.h`, CR-001, CR-002, CR-D123, CONTRACT_1_4_ADOPTION.
PR heads: #34 `aa6727f`, #35 `02a57d4`, #36 `a8984d8`, #38 `0b2b314`, #41 `12b4062`, #55 `d9d12f0`, #61 `650bc2e`,
#39 `56f7a92`, #44 `000e614`, #46 `d623737`, #56 `285adb8`, #53 `a377b96`, #49 `54901bd`, #54 `68b214d`, #51 `6b7654e`,
#57 `f8400ac`, #52 `4a94e25`, #58 `0bdc47f`.
Accepted vs implementation vs proposal is classified in DESIGN.md §1. Subtitle I02 (`5919ce0`) and Semantic J02
remediation are treated as **unaccepted implementation**.

## Verification performed / not performed
- PERFORMED: source and document review of every input above; cross-check of current loader flags, lease lifetime and
  trust-gate sequence against the design.
- NOT RUN: ABI size assertions (no C compiler in the design sandbox). All x64 sizes in CONTRACT_DELTA are **computed**
  (media 72, host_api 72, services 96, gate 88) and must be asserted by ACCEPTANCE_MATRIX ABI-01/02 (IMPLEMENTATION_PLAN 1.2).
- NOT RUN: any Windows/Linux build, test, package import or engine execution (out of scope).

## Known limitations of the design
- Linux runtime loading relies on soname binding to preloaded objects (documented, CI-only platform).
- A library that pins itself in memory cannot be unmapped; the host then marks the process tainted (RUNTIME_TRUST §8).
- Host-side JSON Schema validation strategy is a private A-CORE choice (INTERFACE_RECONCILIATION §4.5).

## Exact next action
Owner reviews DESIGN.md → OWNER_DECISIONS.md (OD-1…OD-13) and records decisions. On acceptance: F starts
IMPLEMENTATION_PLAN step 1.1 on a new branch; A/D steps 2.x only after G0.2 (N-12 final combined-head re-acceptance).
Until then: no engine activation; CR-002 remains a separate gate; Director GPU disabled (F4 NO-GO, TB-012 open);
Semantic model activation blocked; no production signing or redistribution clearance claimed.
