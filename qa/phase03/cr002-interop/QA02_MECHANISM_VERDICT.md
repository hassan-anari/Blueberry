# PH03-CR002-QA02 — final targeted mechanism acceptance of CR-002 (#64)

**Status: FINAL-CR002-MECHANISM-VERDICT — CONDITIONAL GO** (one condition, C-1; see §6).
This is a finite delta review against the QA01 baseline (`27d2693a41ab2c9339327758d1e9369439ae672b`) and the binding
owner decisions D-CR002-QA01-01…07 (issue #71). No implementation file was modified; no merge, force-push, contract
version transition, engine activation or deployment.

## 1. Identities (verified)
| Item | Value | How verified |
|---|---|---|
| Executable candidate | `097c4b96602b9e19f7b7f5933e2eeec6fc26bdaa` | Actions API `head_sha` of all three runs; `source_sha=` in every evidence artifact |
| PR #64 head (docs) | `1a3c8bf2fc2345b2756c7698cb47687545ac9c11` = branch tip | `git`; `097c4b9` is its parent |
| Candidate → head difference | docs only: 5 files under `docs/development/phase03/contracts/cr002-design/` (ACCEPTANCE_MATRIX, CONTRACT_DELTA, HANDOFF, IMPLEMENTATION_PLAN, TEST_EVIDENCE) | `git diff --name-only 097c4b9 1a3c8bf` |
| Delta under review | `3b77cfb..097c4b9`: 24 files, +2 950/−134 (host handle registry, quarantine, owner close, cap-table check, mechanism suite, fixtures, G-4 classifier, workflows) | `git diff --stat` |
| Windows run | [48520500851](https://github.com/hassan-anari/Blueberry/actions/runs/48520500851) phase03-build, push, attempt 1, success | API |
| Linux run | [48520501096](https://github.com/hassan-anari/Blueberry/actions/runs/48520501096) phase03-cr002-linux, push, attempt 1, success | API |
| Contracts run | [48520500831](https://github.com/hassan-anari/Blueberry/actions/runs/48520500831) contracts-v1, push, attempt 1, success | API |
| Merge-tree | none exists (PR #64 conflicts with its base); commit-exact evidence only — combined-head gate | API / author G.3 |

Artifacts (downloaded; ZIP SHA-256 recomputed = API digest = author's G.4 table):
| Artifact | Id | SHA-256 | Content check |
|---|---|---|---|
| Runnable W deliverable `blueberry-ph03-win64-097c4b96602b` | 16392618561 | `4aca3ac6…9cb4` | exactly one file, the inner ZIP `295c0f37…3400` (= evidence `SHA256SUMS.txt`); inner ZIP: 17 entries = `blueberry.exe`, `BUILD_CONFIG.txt`, `ENGINEERING_BUILD.txt`, 14 licence files; no test, log or evidence file |
| Evidence W release | 16392083796 | `8df891d9…fee` | 0 `.exe`/`.zip`/`.dll` |
| Evidence W debug-asserts | 16393251377 | `9e4450b5…2148` | 0 |
| Evidence W stubs | 16392830360 | `de3e7f28…1999` | 0 |
| Evidence L native | 16393115399 | `a69b9a9b…26a6` | 0 |
| Evidence L ASan+UBSan | 16392577042 | `e6ef3b22…434b` | 0 |
| Contracts report | 16391885601 | `d4781775…7fd2` | 3 942 passed, 0 failed, 13 checks |
**Deliverable/evidence separation: PASS.**

## 2. Evidence accounting (QA counts from the job logs; correct wording)
| Job | Result | Note |
|---|---|---|
| W release 149061864417 | **133 PASS**, 0 SKIP, 0 FAIL | DLL-13 PASS 0 B |
| W debug-asserts 149061865066 | **133 PASS**, 0 SKIP | DLL-13 PASS 0 B; N12-C ok=104 bad=0 |
| W stubs 149061864890 | **55 PASS + 8 SKIP** (63 registered) | the 8 E suites UNAVAILABLE-BY-CONFIG |
| L gcc native 149061847396 (strict) | **131 PASS** of 131 | DLL-13 PASS +12 288 B; N12-C ok=511 bad=0 |
| L gcc ASan+UBSan 149061847817 | **130 PASS + 1 classified FAIL** (`qa_dll` DLL-13 +4 685 824 B, flat) | 0 ASan/LSan/UBSan reports; workflow success ≠ pass |
| contracts-v1 149061671668 | 3 942 / 0, 13 checks | |
Corrected historical wording (D-CR002-QA01-07): `3b77cfb` W stubs 55 PASS + 8 SKIP; L sanitizer 127 PASS + 1 classified
FAIL — matches QA01 and is now recorded by the author (TEST_EVIDENCE G.0). **PASS.** (The task text's "130 PASS + 1
classified FAIL" is the `097c4b9`/`ee172bc` count; for `3b77cfb` it is 127 + 1.)

## 3. Mechanism corrections against #71 criteria
Method: code review of the delta + the author's mechanism suite assertions + marker presence in all four executed
configurations (W release, W debug-asserts, L native, L ASan) + targeted QA checks (§4). Every listed marker is present
in all four `ctest.log` files.

| Criterion (#71) | Implementation (097c4b9) | Evidence | QA verdict |
|---|---|---|---|
| **Generation-scoped authority; stale-context refusal (D-04, F-Q4-1 mandatory hardening)** | Opaque handles `(sequence << 16 | slot)`, sequences never reused; `module_ctx` is a new handle per generation (`host_generation_begin`), killed at generation end; lookup compares the full token under `tokmu` and never dereferences the module's value; services withheld when no handle | `t_authority`: old ctx after reload → `BBF_E_STATE`; new ctx differs and works; forged (`1`, `deadbeef0001`), real host address and stack address → `BBF_E_ARG`; released lease/file/runtime → `BBF_E_STATE`/NULL, no UAF; live handles 0 at end (`cr002_can06_instance`) | **PASS** — F-Q4-1 closed |
| **Quarantine refuses new resources (D-05)** | `is_quarantined` on asset/runtime acquire, asset list, inventory, further file opens; engine calls refused (unchanged) | `t_quarantine`: 6 refusals incl. module-owned thread; lease count unchanged (`cr002_r1_quarantine refusals=6`) | **PASS** |
| **Held resources keep working and are cleaned up** | reads, `runtime_symbol`, all releases/closes not gated; no violation logged | held file read OK, runtime call returns 42, releases OK, lease count 0, violations unchanged | **PASS** |
| **Quarantine / acquisition race** | quarantine flag written under `h->mu`; asset/runtime acquisition re-checks `live` and `quarantined` under `h->mu` in the same critical section as publication → either published before (held resource) or refused and undone (`hkill`); file open re-checks after verification and before publication (linearizable at the check) | code review (no dedicated race test) | **PASS (by construction)**; see O-2/O-3 |
| **Lifecycle and deferred runtime unloading** | released runtime sets queued for the main-thread reaper; no early unmap while leased; quarantine unload through idle path; close-from-owner refused, concurrent second close returns | `t_quarantine` (`bbf_dl_is_loaded` stays true until `bbf_host_refresh`), `t_lc03`, `t_lc06`, `t_lc07`, `t_close`; QA close-wait probe on 097c4b9 PASS W+L (§4.2) | **PASS** |
| **Previously outstanding testable cases** | `test_pkg_cr002_mech` + `prod_cr002_leases` | markers in all four configs: CAN-02 + MX-ABI-06 host side, CAN-06 (call scope + instance), VAL-06, TMP-03 (240 swaps, impostor_mapped=0), TMP-06, TMP-10 (production 4/4 refused + 1 module), LC-03, LC-06, LC-07, REC-01, REC-02, REC-03, REC-05, close lifetime | **PASS** (author tests, independently reviewed; executed W+L) |

Non-blocking observations (no requirement violated; recommended hardening, not conditions):
- **O-2** `svc_asset_acquire`/`svc_runtime_acquire` re-check `m->ctx.live` at publication, not the generation that
  admitted the call. A call admitted in generation N that is still running after `destroy()` + reload (already a
  contract violation, LC-03/Amendment C) could publish its lease into generation N+1. Fix: capture the ctx handle/`gen`
  at entry and compare at publication.
- **O-3** On a refusal at publication (generation ended / quarantined), the caller's `bbf_asset_info`/`bbf_runtime_info`
  was already filled with pointers into the lease object that `hkill` frees. Callers must not use `info` on error, but
  the struct then holds dangling pointers. Fix: fill `info` after successful publication (or clear it on refusal).

## 4. Targeted QA checks
### 4.1 G-4 classifier (D-06) — **DEFECT (minor, CI guard), condition C-1**
Predeclared controls (`g4/g4_controls.py`, committed at `477668a` before execution) mutate the real L ASan and native
logs of run 48520501096 and run the unmodified classifier (`097c4b9`, SHA-256 `30589b5a…7e38`). Result **15/17**
(`g4/results/G4_CONTROLS.md`):
- Positive controls: real ASan log → SANITIZER-DIAGNOSTIC (still FAIL); real native log → none. ✓
- Refused as required: ASan, LSan and UBSan reports; unrelated test failed / crashed / timed out; second qa_dll check
  (DLL-12); growth > 8 MiB; thread, handle and module growth; zero growth; retention line missing. ✓
- **Classified away (defect):** N8 `[FAIL] dll/STRICT: …` (a BLOCKED check in the implemented qa_dll suite turned into
  a FAIL by QA_STRICT) and N9 `[BLOCKED] dll/DLL-05` hidden behind DLL-13. Cause: the check regex
  `\[FAIL\] (dll/DLL-\d+)` only sees ids of the form `DLL-<n>`, and the classifier never reads qa_dll's
  `QA-SUMMARY … fail= blocked= open=`. Affected requirement: D-CR002-QA01-06 / this task item 3 ("unrelated failures …
  never classified away").
- Impact on the reviewed evidence: **none** — the real run has `QA-SUMMARY suite=dll pass=14 fail=1 blocked=0 open=0`,
  i.e. DLL-13 is genuinely the only non-pass. The defect is latent.
- Minimum correction (`g4/proposed_classifier_fix.diff`, not applied): match `\[(?:FAIL|BLOCKED|OPEN)\] (dll/[^:\s]+)`
  and require exactly one qa_dll summary with `fail=1 blocked=0 open=0`; add the summary line to the self-test's
  synthetic DLL-13 case and self-test cases for STRICT / BLOCKED / summary. QA-local validation of the patched
  classifier: controls 17/17.
### 4.2 Owner close-wait on the final candidate
`pkg_owner_close` changed after `3b77cfb`; the unchanged QA01 probe was executed once per platform on `097c4b9`
(predeclared `probes/PROTOCOL_QA02.md`, QA run [48524817410](https://github.com/hassan-anari/Blueberry/actions/runs/48524817410)): **PASS 3/3 on Windows x64 (312–325 ms) and Linux x64 (301–303 ms)**; the concurrent waiter received "closed" (`BBF_E_ARG`). Details: `probes/RESULTS_QA02.md`.
### 4.3 DLL-13 (D-06)
- Strict Windows control: **PASS** 0 B (release and debug-asserts; threads 6→6, handles 58→58, modules 9→9), job-enforced.
- Strict non-sanitized Linux control: **PASS** +12 288 B (< 1 MiB; threads/handles/modules flat), job-enforced.
- ASan: **FAIL / INCONCLUSIVE** (+4 685 824 B, flat), classified SANITIZER-DIAGNOSTIC; the 8 MiB cap is diagnostic
  only. The original < 1 MiB criterion is not met under ASan and is not claimed. QA01 D1–D5 unchanged (baseline under
  ASan grows the same). Not a mechanism blocker per D-06 because both strict controls PASS the original criterion.

## 5. Final acceptance matrix (CR-002 mechanism, candidate `097c4b9`)
Basis: cases changed or newly executed since `3b77cfb` were reviewed by QA (code + assertions, §3/§4); cases unchanged
since QA01 rest on the author's suites executed on `097c4b9` on W and L (markers verified by QA) and were not re-derived —
no regression evidence exists (execution policy). ABI-01/02/03 are QA-executed (QA01).
Legend: PASS = criterion met with executed evidence; FAIL; SKIP = not executed by configuration; INCONCLUSIVE;
DEFERRED = combined-head obligation (#71), not part of the mechanism verdict.
| Group | Cases | Status |
|---|---|---|
| ABI | ABI-01, ABI-02 (112 B approved D-01), ABI-03 (QA01 275/0 executed W+L); ABI-04, ABI-05, ABI-07; MX-ABI-06 host side (`cr002_abi06_host`) | PASS |
| ABI (QA suite) | QA-ABI-06b and authoritative 1.5.0 layout guards (G-1/G-2) | DEFERRED |
| Validation | VAL-01…05, VAL-06 (asr/subtitle end to end now executed), VAL-07 (10^5 fuzz), VAL-08 | PASS |
| Cancellation | CAN-01, CAN-02 (now executed), CAN-03, CAN-04, CAN-05; CAN-06a (enforced) | PASS |
| Cancellation | CAN-06b (module obligation + Amendment C limitation, D-04) | PASS as restated (limitation acknowledged) |
| Identity | ID-01…05, ID-09, ID-10a (forged / foreign / stale refused) | PASS |
| Identity | ID-10b (genuine cross-module possession indistinguishable) | accepted limitation (D-04), no claim |
| Identity | ID-06, ID-07, ID-08 (engine-specific) | DEFERRED (real-engine adoption) |
| Trust / TMP | TMP-01, TMP-02 (W), TMP-03 (now executed), TMP-04, TMP-05, TMP-06 (now executed), TMP-07…09, TMP-10 (production library: 4/4 lease paths refused for test keys), TMP-11 | PASS |
| Lifecycle | LC-01, LC-02, LC-04, LC-05 (100 cycles), LC-03, LC-06, LC-07 (now executed); N-12 close lifetime; R1 quarantine | PASS |
| Recovery | REC-01 (child process killed), REC-02, REC-03, REC-05 (now executed), REC-04, REC-06 | PASS |
| DLL-13 | Windows strict, Linux native strict | PASS |
| DLL-13 | ASan run | FAIL / INCONCLUSIVE (classified, not a pass; not blocking per D-06) |
| G-4 classifier | positive + 13 of 15 negative controls | PASS |
| G-4 classifier | STRICT / BLOCKED qa_dll results classified away (N8, N9) | **FAIL — condition C-1** |
| Stubs | 8 E suites in the stub build | SKIP (UNAVAILABLE-BY-CONFIG; 55 PASS) |
| Distribution / fixtures | FIX-02, FIX-03, DIST-01…05 | DEFERRED (combined head) |
| N-12 / N-13 | re-acceptance on the combined head (single-head on `097c4b9`: qa_e03_n12 89/0 W release + L native + L ASan; qa_e03_n13 126/0 W release, 102/0 L) | DEFERRED |

## 6. Verdict
**CONDITIONAL GO** for CR-002 as a mechanism, i.e. for carrying `097c4b9` into the combined Native 1.5.0 integration.
- All #71 mechanism corrections are present and pass: generation-scoped authority with stale-context refusal (F-Q4-1
  closed), quarantine refuses new resources while held resources work and are released, race handling by construction,
  lifecycle and deferred unloading, and every previously NOT RUN / PARTIAL independently testable case executed on
  Windows and Linux.
- Evidence identities, artifact separation and evidence accounting are correct.
- **C-1 (the only blocker, CI guard, not mechanism code):** fix the G-4 classifier so a qa_dll STRICT/BLOCKED/OPEN
  result cannot be classified away (§4.1, minimal diff supplied), with self-test cases; land it before the classifier
  gates any combined-head CI run. Until then, a sanitizer-job success must be read with the qa_dll `QA-SUMMARY` line
  (current run: `fail=1 blocked=0 open=0`).
- Not conditions: O-2, O-3 (hardening, recommended in the combined change or a later patch).
- This verdict does not cover the DEFERRED items; it is not a release, merge or activation authorization.

## 7. Remaining blockers (finite)
1. C-1 G-4 classifier correction (+ self-test cases). Owner: author/A (workflow tooling). Verification: rerun
   `g4/g4_controls.py` against the corrected classifier → 17/17; no product rerun required.
(Everything else is DEFERRED to the combined integration below.)

## 8. Handoff for combined Native 1.5.0 integration
Take `097c4b9` (docs head `1a3c8bf`) plus C-1, and in one coordinated change on the combined candidate:
1. Resolve the #64 merge conflict against `phase03/integration-candidate`; record merge-tree vs head SHA (QA02-O6/O7).
2. Native 1.5.0 transition with OD-10 (six members, 72 → 120, context 248), five exact version guards, rewritten history
   (RECONCILIATION_1_5_0.md R-1…R-3); QA-ABI-06 split + ABI-06b (G-1); authoritative layout CT_ASSERTs incl. trust gate
   offsets 56…104 (G-2, D-01).
3. Backend guard: exact allowlist + digests of the 10 CR-002 contract files (R-4) — re-verify digests at the combined
   head; preserve O-OD2 and prior pins. Reconcile #55 and #74 (storage m0008, unchanged m0001–m0007).
4. Keep: strict W and L-native DLL-13 controls; ASan DLL-13 reported FAIL/inconclusive; deterministic close-wait check
   (G-3); N12-C safety and liveness reported separately (G-5).
5. Combined acceptance (#71): N-12/N-13 re-acceptance, storage, contract parity, backend guards, Windows TLS, Linux real
   backend, delta suites — on the exact combined head. Real-engine adoption (ID-06/07/08, distribution) and any
   activation remain separate gates.
