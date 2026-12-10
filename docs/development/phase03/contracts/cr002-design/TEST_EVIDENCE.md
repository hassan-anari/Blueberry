# PH03-CR002-I01 — test evidence (author evidence only; NOT independent acceptance)

## G. CR-002 final targeted corrections (2026-12-10 13:19–, R1–R4) — author evidence, NOT independent acceptance

Start: remote head `3654750853bc3b51a34ee921e705e3df86dccf9a`, tested executable `ee172bc` (§F). Binding: issue #71
D-CR002-QA01-01…07 and independent QA PR #75 at `27d2693a41ab2c9339327758d1e9369439ae672b` (recorded in CONTRACT_DELTA
§12.17). Commits (fast-forward REST pushes): `d1992bf` (R1 quarantine + `t_quarantine`), `097c4b9` (R2 classifier,
linux-native control, Windows DLL-13 control, artifact separation), then the docs commit (`[skip ci]`).
**New exact candidate (tested executable): `097c4b96602b9e19f7b7f5933e2eeec6fc26bdaa`.** §F and everything below it are preserved unchanged except
correction notes marked "[corrected 2026-12-10, D-CR002-QA01-07]".

### G.0 Evidence wording corrections (R3, D-CR002-QA01-07) — workflow success is not test acceptance
| Checkpoint | Job | Workflow | Tests (correct wording) |
|---|---|---|---|
| `3b77cfb` | W stubs 148755699033 | success | **55 PASS + 8 SKIP** (63 registered; the 8 E suites UNAVAILABLE-BY-CONFIG) — previously written "63/63" |
| `3b77cfb` | L gcc ASan+UBSan 148755699356 | success | **127 PASS + 1 classified FAIL** (`qa_dll` DLL-13) — previously "127/128 + 1 classified" |
| `ee172bc` | W stubs 149040566920 | success | **55 PASS + 8 SKIP** — previously "63/63, 8 skipped" |
| `ee172bc` | L gcc ASan+UBSan 149040568860 | success | **130 PASS + 1 classified FAIL** (`qa_dll` DLL-13, +4 698 112 B) — previously "130/131 + 1 classified" |
A green workflow means the job's own gate accepted the run; it is not acceptance of any matrix criterion. A classified
DLL-13 is a FAIL (inconclusive) in every count. No retroactive pass.

### G.1 CI on the new candidate `097c4b9` (commit-exact)
| Run | Job | Workflow | Tests | Key evidence |
|---|---|---|---|---|
| 48520500851 phase03-build | W release 149061864417 | success | **133 PASS** of 133, 0 skipped | DLL-13 **PASS** 0 B (threads 6→6, handles 58→58, modules 9→9) — strict W control; `trust_gate_v1_5=112` (v1 32, v1.4 56); `jcs_parity=120/120 echo_parity=44/44`; `schema_parity=532/532`; `val_fuzz=100000`; `qa_e03_n12` 89/0 (N12-C ok=91 bad=0), `qa_e03_n13` 126/0; QA abi 49/0, cr002 126/0; R1 `cr002_r1_quarantine refusals=6` (both backends); TMP-03 `os_refused=240 impostor_mapped=0`; CAN-02 15.7–15.9 ms; TMP-10 4/4; LC-05 100 cycles |
| 48520500851 | W debug-asserts 149061865066 | success | **133 PASS** of 133 | DLL-13 PASS 0 B; N12-C ok=104 bad=0; `qa_e03_n13` 126/0; R1 refusals=6; CAN-02 6.4–9.1 ms; same markers |
| 48520500851 | W stubs 149061864890 | success | **55 PASS + 8 SKIP** (63) | DLL-13 PASS 0 B; the 8 E suites UNAVAILABLE-BY-CONFIG |
| 48520501096 phase03-cr002-linux | **L gcc native (new strict control)** 149061847396 | success | **131 PASS** of 131 | DLL-13 **PASS** +12 288 B (threads 3→3, handles 7→7, modules 10→10) — strict L control; `qa_e03_n12` 89/0 (N12-C ok=511 bad=0), `qa_e03_n13` 102/0; R1 refusals=6; TMP-03 `swapped=240 impostor_mapped=0`; CAN-02 0.7 ms |
| 48520501096 | L gcc ASan+UBSan 149061847817 | success | **130 PASS + 1 classified FAIL** | `qa_dll` DLL-13 **FAIL**: +4 685 824 B, threads 3→3, handles 7→7, modules 35→35; `dll13_classification=SANITIZER-DIAGNOSTIC` (inconclusive, NOT A PASS; 8 MiB diagnostic cap, not a threshold); classifier self-test 13/13; 0 ASan/LSan/UBSan reports; `validate.py --native-abi` 3942/0 (13 checks); `qa_e03_n12` 89/0 (N12-C ok=177), `qa_e03_n13` 102/0; R1 refusals=6 |
| 48520500831 contracts-v1 149061671668 | contracts | success | all checks PASS (native 168/0, qa-regression 47/0, …) | `contract_delta.py 001b5419…` OK (20 pinned files; no contract or public header changed) |

### G.2 R1 quarantine regression (`t_quarantine`, both registry backends; CONTRACT_DELTA §12.18)
Before quarantine: list and inventory allowed. After an invalid result (`mode badhandle` → `BBF_E_FORMAT`, quarantined):
`asset_acquire`, `asset_acquire` from a module-owned thread, `runtime_acquire`, `asset_list`, `asset_inventory_json`,
`asset_file_open` on a held lease → `BBF_E_STATE` (6 counted refusals); new engine call → `BBF_E_STATE`; pm lease count
unchanged (1). Held resources: `read_file` OK, `runtime_symbol` OK, runtime call returns 42; the runtime image stays
mapped while leased and after release until the main-thread reaper; releases succeed and log no violation; lease count
0. Refresh: reaper unmaps, quarantine idle unload. Reload: not quarantined, acquisition and list allowed again; live
handles 0 at the end. Result: PASS on W release, W debug-asserts, L native, L ASan/UBSan (markers above); local 324/0.

### G.3 Checkout identity — commit-exact vs PR merge-tree
- Every run of G.1 is a `push` run with `actions/checkout` `ref: github.sha` (commit-exact). Recorded in the
  evidence: W `source_sha=097c4b96602b9e19f7b7f5933e2eeec6fc26bdaa config=…` (release, debug-asserts, stubs), L `source_sha=097c4b96602b9e19f7b7f5933e2eeec6fc26bdaa` (native and sanitizer).
- **No PR merge-tree evidence exists for this candidate.** PR #64 is `mergeable=false`, `mergeable_state=dirty`
  against base `phase03/integration-candidate` at `8e6a590533409f6104556621b94eed0efb217832` (merge base `d9d12f0`,
  branch 27 ahead / 18 behind), so GitHub creates no merge ref and runs no `pull_request` workflow. The last
  `pull_request` runs were on `a9e8696` (contracts-v1 48418088187 success; server-ci 48418088127 failure — outside
  CR-002 scope, recorded only). Resolving the conflict is the combined-head reconciliation (not done here: no merge of
  the integration branch, PR #55 not imported). Merge-tree validation remains a combined-head gate.

### G.4 Artifacts (separate deliverable and evidence; never in one ZIP)
| Kind | Artifact | Id | Artifact ZIP SHA-256 | Inner file SHA-256 |
|---|---|---|---|---|
| **Runnable Windows deliverable** (engineering build, NOT A RELEASE, unsigned) | `blueberry-ph03-win64-097c4b96602b` | 16392618561 | `4aca3ac649c592401d90a263250ff1083d57709b96f9a07d8a3037417f9a9cb4` | `blueberry-ph03-win64-097c4b96602b.zip` `295c0f37ad82ac5ed928018f0eb78eadab9ccb9b575139e506629820d23e3400`; `blueberry.exe` `90c40317660eb0dd16fd3c609bc25a597291b10857d07ec7e5b9bfcc76a08c41` |
| Evidence W release | `blueberry-ph03-evidence-release-1` | 16392083796 | `8df891d9dcc665a78099b8050c1ed8bdfe69d686495a2cbceb6884c4bb863fee` | contains no `.zip`/`.exe` (checked) |
| Evidence W debug-asserts | `blueberry-ph03-evidence-debug-asserts-1` | 16393251377 | `9e4450b579841f7be7fffcf4c46ca8824be177c25357f380edeca68c38e32148` | |
| Evidence W stubs | `blueberry-ph03-evidence-stubs-1` | 16392830360 | `de3e7f28e52186a60650d48c889a729d6cd489b3c5476ef5f28b56b9ece51999` | |
| Evidence L native | `cr002-linux-native-1` | 16393115399 | `a69b9a9bf18c9860a5719a99edce456f55dd67b89e5ff44680815391d8f426a6` | |
| Evidence L ASan+UBSan | `cr002-linux-sanitizers-1` | 16392577042 | `e6ef3b22d261bc8e77825ba97593e52cd4b7087e1f4eb587409140da86a1434b` | |
| Evidence contracts | `contracts-v1-report` | 16391885601 | `d4781775cba44ba967dab534a13e753a05ef589713048fb15ca14bd929c77fd2` | |
The deliverable artifact was downloaded and listed: exactly one file, the engineering ZIP (exe, BUILD_CONFIG,
ENGINEERING_BUILD.txt, licenses/); its inner SHA-256 matches `SHA256SUMS.txt` in the release evidence.

### G.5 Failures in this pass
None on `097c4b9`. `d1992bf` CI runs (48519490766 / 48519490812) were cancelled by the next push (concurrency), not
failed; contracts-v1 48519490752 success. Local sandbox only: `test_file:140` (pre-existing on base, §F.2).

## F. I01 final mechanism completion (2026-12-10 11:35–, this session) — author evidence, NOT independent acceptance

Start: remote head `91fee534c18a9245b169666bab021c1a6b483b15` (verified), tested executable `3b77cfba37d2…` (§0). Nothing
of §0–§3 is rewritten: the original failures (W `test_pkg_native_pkgreg_fx` 0xC0000005 from the close regression of
`c714f85`, its correction in `3b77cfb`, every earlier failed run) stay recorded below as they were. Commits of this
session (each pushed fast-forward through the REST API, local tree compared with the remote tree after every push):
`2678d53` (host handle registry, call records, media cancel gate, semantic gate, ABI-06 verify_table — `[skip ci]`
checkpoint), `c6944ee` (mechanism suite + fixtures, close hardening — `[skip ci]` checkpoint), `931799e` (LC-05 100
cycles), `b8cc3ed` (MinGW/gcc warning fixes, CONTRACT_DELTA §12.13–12.16), `ee172bc` (TMP-03 check, atomic fixture
counters), then the docs commit (`[skip ci]`). **Final tested executable: `ee172bcbcbd9500a855675a9c343b27d6c023b83` (every configuration green, F.1).**

### F.1 CI on this session's commits (failures kept)
| Commit | Run | Job | Result | Finding / disposition |
|---|---|---|---|---|
| `931799e` | 48508859797 | W release / debug-asserts / stubs | **failure (build)** | MinGW `-Werror=missing-prototypes`: fixture `DllMain` without prototype — fixed in `b8cc3ed` |
| `931799e` | 48508859747 | L gcc ASan+UBSan | **failure (build)** | gcc `-Werror=format-truncation` (TMP-06 PATH buffer) — fixed in `b8cc3ed` |
| `931799e` | 48508859755 | contracts-v1 | success | |
| `b8cc3ed` | 48510197568 | W stubs | success | |
| `b8cc3ed` | 48510197568 | W release, W debug-asserts | **failure 130/133** | `test_pkg_cr002_mech(_pkgreg_fx)` TMP-03 `impostor_mapped=240`: on Windows every swap is refused (held file, `os_refused=240`), so the verified path still names the verified image and the check counted the legitimate mapping — a **test defect** (the impostor's own identity must be used); `test_pkg_production_cr002` Not Run (its fixture setup failed). Every other check of both suites passed on W. Fixed in `ee172bc` |
| `b8cc3ed` | 48510197516 | L gcc ASan+UBSan | **failure** | `test_pkg_cr002_mech` UBSan null `g_ctl` in TMP-03 after `bb.test.media` stayed mapped: the test media engine's `pulls` counter was a plain `int` updated by two reader threads (lost update → `active_work` > 0 → unload timed out). **Fixture defect**, fixed (atomic counters in all three test engines) in `ee172bc`; `qa_dll` DLL-13 as before (§0.2). `qa_e03_n12` 89/0 (N12-C ok=44), `qa_e03_n13` 102/0, `test_pkg_cr002_interop(_pkgreg_fx)` passed |
| `b8cc3ed` | 48510197460 | contracts-v1 | success | |
| **`ee172bc`** | 48514400882 | contracts-v1 149040580849 | **success** | local: `validate.py --native-abi` 3942/0 (13 checks), `gen_schema_parity --check` current, `gen_jcs_vectors --check` 120/44 current, `contract_delta.py 001b5419…` OK (20 pinned files; no contract or public header changed in this session) |
| **`ee172bc`** | 48514397400 | W release 149040565856 | **success 133/133** | artifact `blueberry-ph03-win64-ee172bcbcbd9` id 16387739450, `sha256:b20c9e337146c53dd3911080d668da00de51f9ddf60997877dea5a9664159fbb`; `trust_gate_v1_5=112` (v1 32, v1.4 56); `jcs_parity=120/120 echo_parity=44/44`, `schema_parity=532/532`, `val_fuzz=100000`; `qa_e03_n12` 89/0 (N12-C ok=89 busy=231 bad=0), `qa_e03_n13` 126/0; DLL-13 PASS (0 B); TMP-03 `os_refused=240 leased_ok=240 impostor_mapped=0`; CAN-02 15.1–15.9 ms; TMP-10 4/4; LC-05 100 cycles |
| **`ee172bc`** | 48514397400 | W debug-asserts 149040565308 | **success 133/133** | evidence artifact id 16389250217, `sha256:5715515ac842fdaa1a433cd7ffb5e1e97aebf3ee58d6047765926b17b9d45391`; N12-C ok=68 busy=255 bad=0; `qa_e03_n13` 126/0; same markers |
| **`ee172bc`** | 48514397400 | W stubs 149040566920 | **success 63/63, 8 skipped** [corrected 2026-12-10, D-CR002-QA01-07: 55 PASS + 8 SKIP] | the 8 E suites UNAVAILABLE-BY-CONFIG in a stub build (as §0.2); the new suites are not built without real packages; artifact id 16388071950, `sha256:6e694d1210dcc3eddffc064e0405b7759b29d2217e254800260fe48788978cb3` |
| **`ee172bc`** | 48514398110 | L gcc ASan+UBSan 149040568860 | **success (130/131 + 1 classified)** [corrected 2026-12-10, D-CR002-QA01-07: 130 PASS + 1 classified FAIL] | `qa_dll` DLL-13 (+4 698 112 B private bytes under ASan, handles/threads/modules flat) is the sole failing check and is classified SANITIZER-ENVIRONMENT by the workflow rule of CONTRACT_DELTA §12.9 — **explicitly not a pass**; 0 ASan/UBSan/LSan findings otherwise; `qa_e03_n12` 89/0 (N12-C ok=206), `qa_e03_n13` 102/0; TMP-03 `swapped=240 leased_ok=240 impostor_mapped=0`; CAN-02 5.5 ms; artifact `cr002-linux-sanitizers-1` id 16389026430, `sha256:be8c620da934b22ab51b042c8a8cb62eabaceba93bc556b5d09e248f90c29e81` |

### F.2 Local evidence (sandbox, zig cc 0.17.1 = clang 22, Debug, `BB_WERROR=ON` with the project warning policy; not CI)
`test_pkg_cr002_mech` 286/0 and `_pkgreg_fx` passed, `test_pkg_cr002_interop(_pkgreg_fx)` 991/0, `test_pkg_production_cr002`
12/0, `test_pkg_native(_pkgreg_fx)`, `test_pkg_host_cr(_pkgreg_fx)`, `test_interop_abi`, `test_interop_validate`,
`test_engine_imports(+selftest)`, `test_pkg_production` passed. Full CTest `-j2` (UI and heavy excluded, run while a
rebuild was in progress — informative only): 100/102; `qa_e03_n12_validation` N12-C liveness (F.4) and `test_file:140`
(hard-link count on the sandbox file system — **fails identically on the unmodified base `53c92ec`**, not related).

### F.3 Mechanism cases completed in this session (markers of `test_pkg_cr002_mech` unless noted)
| Case | Test | What is shown | Author status |
|---|---|---|---|
| CAN-02 | `t_can02` + test media@1 engine (size 72, signed `table_min_size` 72 + `reader_cancel`) | reader 1 inside a 30 s pull, reader 2 in another thread; `bbf_host__media_reader_cancel(reader 1)` → `BBF_CANCELLED` in 2.5–15 ms (≤ 250 ms), later calls also CANCELLED; reader 2 byte-identical to its solo run (FNV hash, 48 000 frames) | PASS W/L (mechanism); production Media→ASR adapter wiring = adoption gate |
| ABI-06 (host side) | `t_can02` | size-64 provider: per-reader cancel `BBF_E_UNSUPPORTED` (flag only); DLL with size 72 + manifest 64 refused `BBF_E_INCOMPATIBLE` at table verification (new check, CONTRACT_DELTA §12.14). `qa_abi.c` ABI-06 expectation change still **not self-approved** (§12.11) | host side PASS W/L; qa_abi expectation PENDING E |
| CAN-06 | `t_authority`, `t_call_scope` | instance authority admitted outside calls and from a module-owned thread (nothing logged); forged/garbage/stack/host-address contexts `BBF_E_ARG`; released lease/file/runtime handles `BBF_E_STATE`, double release harmless; context of an ended generation `BBF_E_STATE`, new generation's context differs and works; registry empty afterwards; call scope: PCM read from another thread and after return `BBF_E_STATE`, report after return not delivered; 12 + 3 violations logged | PASS W/L (interpretation for E, CONTRACT_DELTA §12.13) |
| ID-10 | `t_authority` | stale / forged / unadmitted contexts fail safely; a genuinely possessed live foreign context stays indistinguishable (Amendment C) | limitation acknowledged; safe-failure part PASS W/L |
| VAL-06 | `t_val06` + test engines `bb.test.eng.{all,none,rules}` | exhaustive gate table 221/221 (16 feature subsets × 13 member cases + no binding); end to end: pinned transcribe / semantic compose refused before the engine (call counter unchanged) without the feature, delivered with it; semantic `model` refused with `semantic_rules` only; result-side `warnings` without `preview_warnings` → `BBF_E_FORMAT` + quarantine | PASS W/L |
| TMP-03 | `t_tmp03` (premap hook between pm verification and host mapping) | 240 iterations, impostor (value 99) renamed over the verified path every time: Linux swapped 240, W refused 240 by the OS; leased 240/240 with the verified image (`OK 42`), 0 impostor mappings, 0 wrong values | PASS W/L |
| TMP-06 | `t_tmp06` | impostor `bbtestrt_a` beside the module, in the app dir, in CWD and on PATH (+LD_LIBRARY_PATH): verified A mapped, 0 impostor mappings; pinned runtime not installed → `BBF_E_UNAVAILABLE`, nothing mapped | PASS W/L |
| TMP-10 | `test_pkg_production_cr002` (PRODUCTION library via bbf_app) over a test-signed store written by `test_pkg_cr002_mech` | asset active/exact, runtime on-demand, load-time: 4/4 refused `BBF_E_UNTRUSTED`; module load refused; no lease held; nothing marked broken | PASS W/L |
| LC-03 | `t_lc03` + threaded runtime `bbtestrt_t` | order log: `rt_started` < `rt_joined` (module joins in destroy) < `module_unmapped` (main thread id) < `runtime_unmapped live_threads=0`; image gone afterwards | PASS W/L |
| LC-05 | `test_pkg_cr002_interop` t_extra | **100** cycles (was 50); handles/threads flat, mapped modules flat after the first cycle, private bytes: W oscillates ±0.5 MB with no trend, L (zig) +24/+40 KB per 45 cycles; ASan job reports only (quarantine) | PASS W/L (author classification) |
| LC-06 | `t_lc06` | two jobs in flight (one holding an asset lease) during `bbf_host_free`: both `BBF_CANCELLED`, drained in 8–32 ms, leases 0, `module_unmapped` on the main thread | PASS W/L |
| LC-07 | `t_lc07` (gate hook inside LOADING, after load-time runtime leases) | re-entrant refresh during LOADING; remove runtime / remove module / import-over → `BBF_E_BUSY`; after unload all allowed | PASS W/L |
| REC-01 | `t_rec01` (child process killed with exit 9 while holding an asset and a runtime lease) | reopened manager: 0 leases, no broken/in-use residue, leased package removable | PASS W/L |
| REC-02 | `t_rec02` (child killed at `pkg.install.staged/moved/committed` of a runtime package) | staged/moved: not listed, `BBF_E_UNAVAILABLE`; committed: complete version leasable and verifies | PASS W/L |
| REC-03 | `t_rec03` (registry backup → restore → open without trust) | asset and runtime leases `BBF_E_STATE`, list `verification_pending`, never `broken`; after trust: leasable | PASS W/L |
| REC-05 | `t_rec05` | after rollback active consumers get 1.0.0 at the next lease; exact pin 1.1.0 keeps resolving while retained, `BBF_E_BUSY` remove while leased, `BBF_E_NOT_FOUND` after removal, never substituted | PASS W/L |
| N-12 close | `t_close` | close waits while a thread owns the manager (≥ 200 ms, nothing freed), main-thread service returns at once, waiter gets `BBF_E_ARG` or its result, holder finishes; re-entrant close from progress and loaded-query callbacks refused, manager stays usable | PASS W/L |

### F.4 N12-C liveness investigation (criterion unchanged; no re-run-until-green)
Instrumented locally (not committed) on this branch and on the unmodified base `53c92ec`, same sandbox, same zig Debug:
- main-thread package-manager owner acquisitions per refresh+load: **1 + 6 on both** (no extra round trip on the branch);
  uncontended load 697–736 ms on both, of which ~350 ms is the pm hashing the 4.1 MB Debug test module under the owner
  and ~330 ms the host re-hash (A03 R1) — identical code on both;
- worker owner-held fraction during the 4 s stress: branch 0.478 / 0.247, base 0.290 / 0.483 (bimodal per run on both);
  N12-C ok: branch 2, 2; base 3, 2.
Conclusion: the liveness margin on a 2-vCPU sandbox is structurally thin on base and branch alike — a load needs six
non-waiting main-thread acquisitions spread over ~0.7 s, so its success probability falls roughly with the free fraction
to the fifth power; on CI (fast hashing) the acquisitions cluster and ok is large (W release 80–117, L gcc 44). The
earlier "branch makes it more likely" reading (§0.4) is not supported by these measurements; samples are small and are
recorded, not repeated. The N12-C criterion is E's and is unchanged; N-12 re-acceptance on the combined head stays a
mandatory later gate.

Status: see §0 (I01 continuation). Earlier checkpoint stop (2026-12-10 01:58 +0330) recorded in §1–§3. No case below is claimed as accepted. Platforms: W = Windows x64 MinGW UCRT64
(phase03-build.yml), L = Linux x64.

## 0. I01 continuation (2026-12-10 02:03–, previous session) — author evidence, NOT independent acceptance

Remote head at start `ac643844eecad4f9e1be651ae2116718e6558f01` (verified). Code commits of this session (each pushed as
a fast-forward, remote tree compared with the local tree after every push): `4bfa0334220e728e0a98f474bcc339b3dbebcbec`,
`d7cfd438ee37f474c301dd285fd3487ec6a6ec0d` (plus `[skip ci]` part-commits `85097aa`, `3b74760` of the first, needed
only because one push request is size-limited). Final docs head: see the PR #64 body.

### 0.1 Recovery of the in-progress CI (runs on `b632563`, inspected before anything was dispatched; kept, not re-run)
| Run / job | Result | Finding | Disposition |
|---|---|---|---|
| 48420377283 / W stubs | success | — | — |
| 48420377283 / W release | **success** | first W release result for I01 | — |
| 48420377283 / W debug-asserts (job 148719878799) | **failure** 127/128 | `test_pkg_native_pkgreg_fx` ***Exception: SegFault 0.31 s; no output (stdout buffered) | OPEN — see 0.3 |
| 48420377153 / L gcc ASan+UBSan (job 148719888305) | **failure** 120/126 | 0 ASan memory errors, 0 UBSan errors; LeakSanitizer in test code of `test_storage_sync` and `test_pkg_native(_pkgreg_fx)` (cJSON root never freed, `t_contract`); `test_pkg_cr002_interop(_pkgreg_fx)` 125 failures because the instrumented runtime fixtures import `libasan.so.8`, correctly refused as an undeclared system import; `qa_dll` DLL-13 private bytes +4.4 MB over 150 cycles (handles/threads/modules flat) | fixed in `4bfa033` (CONTRACT_DELTA §12.9) |
Logs of both jobs were retrieved through the Actions API (job logs) and are summarised here; the runs stay in GitHub.

### 0.2 CI on this session's commits
| Commit | Run | Job | Result | Evidence |
|---|---|---|---|---|
| `4bfa033` | 48425317794 | contracts-v1 | success | |
| `4bfa033` | 48425317742 | W stubs 148737234472 | success | |
| `4bfa033` | 48425317742 | W release 148737234571 | **success, 128/128, skipped=0** | artifact `blueberry-ph03-win64-4bfa0334220e` id 16342754477, zip SHA-256 `bea5800798c44270088d719e7f039ad25624ef23eafe6d889dc9306dd0655e33`; `interop_abi=checked platform=windows … trust_gate_v1_5=112`; `jcs_parity=120/120 echo_parity=44/44`; `cr002_tmp02=checked platform=windows`; N12-C `ok=95 busy=217 bad=0` → `qa_e03_n12` 89/0 PASS; `qa_e03_n13` 126/0 PASS |
| `4bfa033` | 48425317742 | W debug-asserts 148737234115 | **failure 127/128** | same `test_pkg_native_pkgreg_fx` SegFault (0.31 s); evidence artifact id 16345248359 (zip SHA-256 `61fea533863f7c692af1370055e7d5914839199b3e19f0405f1c7424cd4f5ae7`); the first crash-trace attempt under cdb did not fault |
| `4bfa033` | 48425317599 | L gcc ASan+UBSan 148737234073 | **success** | sanitizers fatal, leak detection on; markers incl. jcs/echo parity and `val_fuzz=100000` |
| `d7cfd43` | 48428259244 | contracts-v1 | success | |
| `d7cfd43` | 48428259199 | W stubs 148747621370 | success | |
| `d7cfd43` | 48428259199 | W release 148747621390 | **failure 129/130** | `test_pkg_native_pkgreg_fx` 0xC0000005 (0.23 s); every other suite passed incl. `cr002_echo_e2e=checked`, `engine_imports=clean` (both test engines) / `flagged … LoadLibraryExW` (self-test), N12-C `ok=82 bad=0` |
| `d7cfd43` | 48428259199 | W debug-asserts 148747621013 | **failure 129/130** | same test (0.25 s); N12-C `ok=77 bad=0` |
| `d7cfd43` | 48428259206 | L gcc ASan+UBSan 148747621103 | **success** | |
| **`3b77cfb`** | 48430554554 | contracts-v1 148755698806 | **success** | |
| **`3b77cfb`** | 48430554539 | W release 148755699014 | **success 130/130, skipped=0** | artifact `blueberry-ph03-win64-3b77cfba37d2` id 16347384785, zip SHA-256 `cdd5739664417473e633be538f039ddb215e270fec1fd83cfea76c436dc1fa6b`; `test_pkg_native_pkgreg_fx` Passed; N12-C `ok=80 busy=230 bad=0`; `qa_e03_n13` 126/0; ABI/JCS/echo/VAL-07/TMP-09 markers present |
| **`3b77cfb`** | 48430554539 | W debug-asserts 148755698530 | **success 130/130, skipped=0** | evidence artifact id 16348160066, zip SHA-256 `5a3c1934f78e90bd759641b9f051f1638a948b49af965cd1ccff5579ca7ab730`; N12-C `ok=117 busy=206 bad=0`; `qa_e03_n13` 126/0 |
| **`3b77cfb`** | 48430554539 | W stubs 148755699033 | **success 63/63, skipped=8** [corrected 2026-12-10, D-CR002-QA01-07: 55 PASS + 8 SKIP] | skips are the E suites UNAVAILABLE-BY-CONFIG in a stub build (qa_crypto, qa_storage, qa_settings, qa_packages, qa_ui, qa_storage_mp, qa_registry_real, qa_g3), as gated by the workflow; artifact id 16347059046, SHA-256 `49a441b5e8e56a6e9abafe0e2d542c9a350dccdaf869f67e231a7af0a8991930` |
| **`3b77cfb`** | 48430554673 | L gcc ASan+UBSan 148755699356 | **success** (127/128 + 1 classified) [corrected 2026-12-10, D-CR002-QA01-07: 127 PASS + 1 classified FAIL] | `qa_dll` DLL-13 SANITIZER-ENVIRONMENT (sole failing check, classified by the workflow rule of CONTRACT_DELTA §12.9 — **not a pass**); 0 ASan/UBSan/LSan findings otherwise; N12-C `ok=1 busy=125 refused=538 bad=0` (passed, marginal); `qa_e03_n13` 102/0; artifact `cr002-linux-sanitizers-1` id 16346813353, SHA-256 `a6a3f4c41df342d5b52cbe3a310c7e91274a72ed93e20b80f5b56f029bac3cb0` |

**Final tested executable SHA: `3b77cfba37d236c4055ce865f5cb4facef78556a`** — every configuration green (W release /
debug-asserts / stubs, L gcc ASan+UBSan with the one classified DLL-13, contracts-v1). Local guards on the same content:
`validate.py --native-abi` 3942 passed / 0 failed (13 checks), `gen_schema_parity.py --check` current,
`gen_jcs_vectors.py --check` current, `server/scripts/contract_delta.py 001b5419…` OK (20 pinned files, no contract file
changed in this session). server-ci was not triggered by these pushes (no server/ or contracts/ path changed); its
last run is `f8abf9a` 48419558141 success.

### 0.3 Resolved: Windows `test_pkg_native_pkgreg_fx` 0xC0000005 (green on `3b77cfb` in all W configurations)
Deterministic in both debug-asserts runs (0.31 s, the same duration as the passing non-fixture variant, i.e. at or near
the end of the suite); release and stubs pass the same source; Linux (zig/clang Debug with asserts + fault injection, and
gcc ASan/UBSan) passes it repeatedly with no sanitizer finding. The suite is the N-12 owner/loader suite with the
TEST-ONLY fixture registry. `d7cfd43` adds plain re-runs and a cdb run without the debug heap (`-hd`) with event
commands on access violation / heap corruption / stack overflow to the failure branch of the Tests step (diagnostics
only; the verdict is unchanged). Root cause: **found and fixed after `d7cfd43`.** The diagnostics showed the crash is intermittent, not configuration-specific
(release: plain re-runs exit 0, 0, then 0xC0000005 with no stdout; it passed in release on `4bfa033`). Reading the owner
code: `c714f85` changed `enter_mode()`'s second argument from a wait *flag* to a wait *bound in ms* (0 never, −1 unbounded,
>0 at most that long) for the 1.5.0 bounded service waits, but left the literal `1` in `pkg_owner_close()` and in the test
hook `bbf_pkg__test_hold_owner()`. `bbf_pkg_close()` therefore waited **at most 1 ms** for the current owner and could
retire and free a manager that another thread still owned — exactly `test_pkg_native`'s "close while a job waits" case
(N-12 single-owner), a real use-after-free window in product code, not only in the test. Fix: both call sites pass −1
(unbounded, the pre-1.5 meaning). This is an I01 regression of an N-12 guarantee and is recorded for E's N-12
re-acceptance. Linux could not show it because the window needs the closing thread to be descheduled for > 1 ms between
taking its deadline and its first owner check (Windows 15.6 ms quantum).

### 0.4 N-12 / registry under parallel load (investigated, not accepted from isolated success)
- `qa_e03_n12` N12-C asserts safety (`bad == 0`: only 1.0.0's descriptor ever loads, echo always correct) **and** a
  liveness condition `ok > 0` (the main thread, which never waits for the package-manager owner, wins at least one
  load in 4 s against a worker that holds the owner almost continuously).
- Windows release (authoritative): `ok=95 busy=217 refused=1 bad=0` — PASS.
- Linux 2-vCPU sandbox, same binary sequence alternated with the unmodified base `53c92ec` (zig/clang Debug), 5 + 3/4
  runs each: **safety held in every run (bad=0, ready_while_other_active=0)**; the liveness check failed (ok=0) in 4 of
  8 branch runs and 1 of 9 base runs (branch ok 0–3, base ok 0–4); after the close fix (`3b77cfb` content) 2 of 5
  (ok 0,1,0,2,1) — 6 of 13 branch runs overall. So the failure mode exists on the base, and the
  branch makes it more likely on a starved 2-core machine — consistent with a longer main-thread load path between
  owner acquisitions (mapping audit snapshots, 1.5.0 gate). Not a correctness defect; the criterion is E's, and it is
  not changed here. Recorded for E's N-12 re-acceptance (mandatory later gate).
- Full local CTest `-j2` on `4bfa033` content: 125/126, the one failure `test_ui_overlay` Timeout (sandbox UI, also on
  the base); `qa_e03_n12_validation` and `qa_registry_real` passed in that run. Sandbox UI timeouts are never counted
  as Windows evidence.

### 0.5 New coverage added in this session
| Case | Where | Result |
|---|---|---|
| VAL-03 (transcript digest, template pin, scene revision, output handle, job_id, model-pin provenance) | `bbf_host_echo.c`; `test_interop_validate` echo parity 44/44 (30 rejections) vs Python reference; end to end through the host: `render_preview` handle mismatch → `BBF_E_FORMAT` + quarantine → idle unload → reload (`cr002_echo_e2e=checked`) | PASS on W (release) and L (ASan, local) for `4bfa033`; e2e from `d7cfd43` |
| JCS digest (host) | `test_interop_validate` jcs_parity 120/120 | PASS W/L |
| VAL-07 | 10^5 malformed inputs (byte flips, truncation, invalid/truncated UTF-8, duplicated bytes) + depth bomb + 2^53 | PASS W/L (`val_fuzz=100000`) |
| TMP-09 | `tools/ci/check_engine_imports.py` (PE import directory / ELF undefined dynsyms, no external tool); `test_engine_imports` (test engines clean) + `test_engine_imports_selftest` (suite exe flagged) | PASS L local; PE parser checked on cross-built DLLs (clean / `LoadLibraryExW` flagged); W from `d7cfd43` |

## 1. Local Linux evidence (sandbox, zig cc 0.17.1 = clang, `-DBB_FETCH_DEPS=ON`, Debug, `BB_WERROR=OFF`)
Not CI, not gcc, no sanitizers. Source = working tree of the commits listed (final local run on `b632563` content).

| Suite | Result | Covers |
|---|---|---|
| `test_interop_abi` | **PASS 43/43**, executed: media_v1 64, media_v1_1 72, host_api_v1 56, host_api 72, services_v1 96, trust_gate v1/v1.4/v1.5 32/56/112, asset_ref 56, asset_info 48, asset_view 96, runtime_info 40, engine_call 56; frozen prefix equal to `contracts/v1/native/bbf_interop_v1.h` | ABI-01/02/03 (L only) |
| `test_interop_validate` | **PASS**: `schema_parity=532/532 regex_parity=59/59 val_fuzz=4004` (+ depth bomb, 2^53 integer, unknown schema) | VAL parity with the reference model (jsonschema 4.23.0 + Python re); VAL-07 (reduced: 4 004 cases, not 10^5) |
| `tools/contracts/validate.py --native-abi` | **3942 passed, 0 failed, 13 checks** (unpinned venv of the same versions; the hash-pinned lock has no wheel for the sandbox) | FIX-01 + new fixtures |
| `gen_schema_parity.py` | vectors generated from the current contract (CI runs `--check`) | — |
| `test_pkg_cr002_interop` / `_pkgreg_fx` | **PASS 579/0** (interop backend, final run); `_pkgreg_fx` PASS 166/0 on the previous revision (not re-run after the last additions) | install, assets, runtime, dispatch, lifecycle, recovery, ABI-06 manifest rule, CAN-04/05, TMP-05, LC-05 (50 cycles) — markers `cr002_*=checked` |
| full CTest (`-j8`, heavy excluded), revision `a9e8696` content | 118/126 passed; failures: 6 UI tests **Timeout** (sandbox: also time out on the unmodified base `53c92ec`), `qa_e03_n12_validation` and `qa_registry_real` failed under `-j8` load and **PASS when re-run alone** (N12-C stress is timing-marginal on the base too: ok=1 of ~880 attempts) | FIX-02 (local only) |

## 2. CI runs (latest known state at stop; no run was waited for after the stop instruction)
| Commit | Run | Workflow | State | Note |
|---|---|---|---|---|
| `a9e8696` | 48418078035 | phase03-build (W release / debug-asserts / stubs) | **failure** | build: ninja "multiple rules generate test-runtimes/lib/libbbtestrt_a.dll.a" (conflict fixture import library) — fixed in `ce3b005` |
| `a9e8696` | 48418078414 | phase03-cr002-linux (gcc ASan+UBSan) | **failure** | gcc `-Werror=format-truncation` in the test engine; build failure was masked by `tee` (no pipefail) so CTest ran on a partial tree (0/126) — both fixed in `ce3b005` |
| `a9e8696` | 48418088127 | server-ci (PR) | **failure** | contract pin guard: I01 contract files not pinned — re-pinned in `ce3b005` (OD-1) |
| `a9e8696` | 48418078053 / 48418088187 | contracts-v1 (push / PR) | success | |
| `ce3b005` | 48418729337 | phase03-build | cancelled (superseded) | **stubs job: success** (full CTest incl. new interop markers); debug-asserts had passed Build before cancellation |
| `ce3b005` | 48418729532 | phase03-cr002-linux | **failure** | link: `floor` needs libm in `bbf_jschema.c` — fixed in `f8abf9a` |
| `ce3b005` | 48418729655 | contracts-v1 | success | |
| `f8abf9a` | 48419558141 | server-ci (workflow_dispatch) | **success** | contract pin guard + server suites |
| `f8abf9a` | 48419536540 / 48419536352 | phase03-build / phase03-cr002-linux | cancelled (superseded by `b632563`) | |
| `f8abf9a` | 48419536391 | contracts-v1 | success | |
| `b632563` | **48420377283** | phase03-build | **in_progress at stop** | the authoritative Windows result for the final code |
| `b632563` | **48420377153** | phase03-cr002-linux | **in_progress at stop** | the authoritative sanitizer result for the final code |
| `b632563` | 48420377072 | contracts-v1 | success | |

Failed-run evidence is kept: the runs above are not re-run or deleted; their logs stay in GitHub Actions.

## 3. Acceptance-matrix mapping (author view; E decides)
| Group | Author status |
|---|---|
| ABI-01/02/03 | PASS on L (executed) and **on W** (release run 48425317742, `4bfa033`: identical sizes, trust gate v1.5 = 112) |
| ABI-04 (frozen v1 module under 1.5 host) | existing test_pkg_host_cr / N-12 suites pass on L |
| ABI-05 / ABI-07 / REC-06 (old gate → no services) | PASS on L (`cr002_recovery`) |
| ABI-06 | manifest side PASS on L; host-side `cancel` use NOT RUN (no media engine; adoption task) |
| VAL-01/02/04/05 | PASS on L and W (director@1 via the test engine) |
| VAL-03 | **implemented** (CONTRACT_DELTA §12.8): echo/identity rules for every operation, parity 44/44 with the reference rules on all 13 fixture pairs + mutations (W + L); end to end through the host for render_preview (`d7cfd43`). Compose/transcribe/export_shot_list are exercised at rule level only (no subtitle/asr test engine in I01) |
| VAL-06 | gates implemented for asr model_pin, subtitle semantic, preview warnings (all CONTRACT_DELTA §8.3 gated members); exercised for the director preview gate only — **PARTIAL**: no subtitle/asr test engine, so the asr/subtitle gates are not driven end to end (adoption tasks or a later test engine) |
| VAL-07 | **PASS** W/L: 10^5 malformed cases + depth bomb + 2^53 integers |
| VAL-08 | amended by Amendment A: first violation quarantines; PASS on L (5 invalid-result modes) |
| CAN-01/03 | PASS on L (caller cancel; host-armed deadline → TIMEOUT) |
| CAN-02 | NOT RUN (media adoption) |
| CAN-04/05 | PASS on L (main thread 0.0 ms BUSY; job thread 2.00 s then BUSY) |
| CAN-06 | **PARTIAL**: services refuse after the generation ended (STATE) and without a v1.5 gate; per-call/per-thread binding not enforced |
| ID-01..05, ID-09 (mechanism) | PASS on L; ID-06/07/08 engine-specific → adoption tasks |
| ID-10 | **limitation**: a module holding another module's real `module_ctx` pointer is not distinguishable in-process (Amendment C: not a sandbox) |
| TMP-01, 05, 07, 08, 11 | PASS on L |
| TMP-02 | Windows-only check written, **W pending**; L not applicable |
| TMP-09 | **implemented** (`check_engine_imports.py` + CTest pair); L PASS, W from `d7cfd43` |
| TMP-03 (swap race harness), TMP-06 (impostor search paths) | NOT RUN (mechanism present: held handles + mapping audit + System32-only search; no harness written in I01) |
| TMP-10 (production trust) | not re-tested for leases (existing production/F-04 tests extended with the new test capability string) |
| LC-01, 02, 04, 05 (mechanism) | PASS on L; LC-03 (threaded runtime), LC-06, LC-07 NOT RUN |
| REC-01 | PARTIAL (reopen, not a process kill); REC-02/03/05 NOT RUN; REC-04 existing suites |
| DIST | unchanged Core-only distribution not re-checked beyond the existing CI import/artifact steps (pending W) |
