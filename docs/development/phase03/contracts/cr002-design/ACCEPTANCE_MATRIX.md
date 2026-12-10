# D5 — Independent acceptance matrix

Status: PROPOSAL. Criteria are fixed **before** implementation; QA may add cases but must not weaken these. Every case
reports PASS / FAIL / PARTIAL / BLOCKED / NOT RUN, with the exact executable SHA, CI run and artifact SHA-256. Platforms:
**W** = Windows x64 release + debug-asserts (authoritative), **L** = Linux x64 ASan/UBSan/leak. "Real pm" = real
`bbf_pkg` with test trust only; production trust stays empty and must refuse every test-signed package.

## ABI — layouts and negotiation
| ID | Case | Platform | Pass criterion |
|---|---|---|---|
| ABI-01 | every existing `*_MIN_SIZE`, struct size and offset of `bbf_interop_v1.h`, `bbf_module.h`, `bbf_host.h` unchanged | W (compile **and run**), L | equal to the 1.4.0 values (media 64, engine 32, asr 40, host_api 56, gate v1 32 / v1.4 56) |
| ABI-02 | new sizes/offsets | W, L | `BBF_MEDIA_V1_1_SIZE` 72, `BBF_HOST_API_V1_1_SIZE` 72, `BBF_HOST_SERVICES_V1_SIZE` 96, `BBF_TRUST_GATE_V1_5_SIZE` 88 (or the recorded corrected values, identical on both) |
| ABI-03 | `BBF_TABLE_HAS` truth table incl. size exactly at member end − 1 | L | reads only covered members |
| ABI-04 | frozen-v1 test module (no services awareness) under the 1.5 host | W | loads, runs, unloads; reads nothing past 56 B |
| ABI-05 | 1.5 test module under a host offering size-56 `bbf_host_api` | W | `services` treated absent; asset-dependent op → `BBF_E_UNAVAILABLE`; no crash |
| ABI-06 | media@1 size 64 vs 72: host calls `cancel` only for 72 + signed `table_min_size` 72 + feature `reader_cancel` | W | a DLL with size 72 but manifest 64 is refused at table verification (`verify_table`) |
| ABI-07 | v1-size, v1.4-size and v1.5-size gates | W | v1/v1.4 accepted with their rules and **no services**; engine packages still need `_ex` + descriptor/table hooks |

## FIX — existing fixtures and suites
| ID | Case | Pass |
|---|---|---|
| FIX-01 | all `contracts/v1/fixtures/native/*` validate unchanged; `validate.py`, contracts-v1 | 0 failures, no fixture edited |
| FIX-02 | phase03-build (124/124/61 baseline), N-12/N-13 suites, E2E 17/17, A04, A03 on the combined head | no regression |
| FIX-03 | Media M01–M25, ASR P/T/A suites, adapter E01–E22, Director dir_tests, Subtitle golden 18/18 on their adopted versions | unchanged results except the cases this CR intentionally changes (listed in each engine PR) |

## VAL — request/result validation and dispatch
| ID | Case | Pass |
|---|---|---|
| VAL-01 | every `op-*-request-invalid.json` sent through the host | refused **before** the engine is called (engine call counter 0) |
| VAL-02 | engine returns each `op-*-result-invalid.json` | host status `BBF_E_FORMAT`, result freed via the module's `free_mem`, nothing persisted |
| VAL-03 | echo mismatch (request_id, capability, operation, transcript sha, template pin, scene revision) | `BBF_E_FORMAT` |
| VAL-04 | `BBF_OK` with null output / non-OK with output | `BBF_E_FORMAT` |
| VAL-05 | operation not in the signed manifest's `operations` | `BBF_E_UNSUPPORTED`, engine not called |
| VAL-06 | feature-gated member sent to an engine without the feature | never sent (host-side check), fuzzed over all features |
| VAL-07 | malformed JSON fuzz (10⁵ cases, truncated UTF-8, depth bombs, 2^53 integers) to host validator | no crash, bounded memory, statuses `BBF_E_FORMAT`/`BBF_E_ARG` |
| VAL-08 | three validation violations in one generation | module unloaded, state FAILED, retry allowed |

## CAN — cancellation, deadlines, threading
| ID | Case | Pass |
|---|---|---|
| CAN-01 | job flag cancel per capability at 4 delays | `BBF_CANCELLED` ≤ 250 ms, no output under final name, `active_work` 0 |
| CAN-02 | `media.cancel(reader)` while `read_audio` inside a 30 s pull; second reader in another job | first returns `BBF_CANCELLED` ≤ 250 ms; second unaffected (byte-identical output) |
| CAN-03 | deadline expiry (engine-observed and host-armed) | `BBF_E_TIMEOUT`, no result |
| CAN-04 | service calls from main thread while pm owner held | `BBF_E_BUSY` without waiting (main-thread timing < 5 ms) |
| CAN-05 | service calls from job threads while pm owner held | wait ≤ min(deadline, 2 s), then `BBF_E_BUSY` |
| CAN-06 | services called after the call/job returned or from an unrelated thread | refused `BBF_E_STATE`, logged |

## ID — identity and pins
| ID | Case | Pass |
|---|---|---|
| ID-01 | exact pin to installed active version | lease OK, info equals manifest identity |
| ID-02 | exact pin to retained non-active version | lease OK (that version) |
| ID-03 | exact pin to absent version while another is active | `BBF_E_NOT_FOUND` (Amendment B), never substituted |
| ID-04 | `manifest_sha256` mismatch | `BBF_E_VERIFY` |
| ID-05 | content pin: `StyleRef.template_sha256` / Director `pack.json` sha differs from inventory | `BBF_E_VERIFY`; path absent → `BBF_E_NOT_FOUND` |
| ID-06 | Subtitle pinned template not installed (QA #57 F3 regression) | `BBF_E_NOT_FOUND` (I02 behaviour, OD-13 not approved), no default style |
| ID-07 | Director scene pinning a missing pack | `BBF_E_NOT_FOUND` (OD-9 + Amendment B); unpinned → placeholder + `warnings[]` |
| ID-08 | ASR `model_pin` exact vs active; transcript provenance | provenance equals the leased identity |
| ID-09 | runtime exact bound version differs (rolled back / reinstalled) | `BBF_E_DEPENDENCY` |
| ID-10 | module_ctx of module A used by module B (forged) | refused; no cross-module lease |

## TAMPER — trust and tamper refusal (real pm)
| ID | Case | Pass |
|---|---|---|
| TMP-01 | asset file bytes changed after install | `BBF_E_VERIFY` at `asset_file_open`, version broken, no byte returned |
| TMP-02 | replace/rename/delete a leased asset or runtime file while leased (Windows) | OS refuses (sharing violation); lease bytes unchanged |
| TMP-03 | swap a runtime DLL between pm verification and host mapping (race harness, 240 iterations as QA #56 F2) | 0 mappings of the swapped file; mapping audit refusals counted |
| TMP-04 | junk `manifest.sig` in store copy (Director Q05-IR1) | not leasable (`BBF_E_VERIFY`/INDETERMINATE by trust state) |
| TMP-05 | store directory present but never committed by pm | invisible to `asset_list`, not leasable |
| TMP-06 | impostor plugin with pinned name (Semantic F4) placed beside module / in app dir / in CWD / on PATH | never mapped (mapping audit + search flags); provider reports unavailable |
| TMP-07 | runtime with unlisted DLL, missing closure import, VC++ import unresolved, System32-shadowing name | refused at install (`BBF_E_DEPENDENCY` / `BBF_E_UNSAFE`) and at lease |
| TMP-08 | two runtimes with same base name, different hashes | second lease `BBF_E_CONFLICT`; first unaffected |
| TMP-09 | engine imports `LoadLibrary*`/`AddDllDirectory`/`SetDllDirectory*` (static PE check in engine CI) | build fails unless an OD exception exists |
| TMP-10 | production build with test-signed packages | every lease refused (empty trust) |
| TMP-11 | `runtime_acquire` of a runtime not in `optional_packages` / of an asset as runtime / of a runtime as asset | `BBF_E_FORBIDDEN` |

## LC — lifecycle
| ID | Case | Pass |
|---|---|---|
| LC-01 | remove / rollback / install-over / import of a leased asset, runtime or module package | `BBF_E_BUSY`, nothing changed, impact text names the user |
| LC-02 | process-pinned runtime: unload all engines, then remove/upgrade | `BBF_E_BUSY` "in use until restart"; after restart, succeeds before any engine loads |
| LC-03 | teardown order with an on-demand runtime (test GPU-like runtime with a thread) | module joins thread before `destroy` returns; host unmaps runtime after module FreeLibrary; no image left mapped (lease policy) |
| LC-04 | leaked lease at destroy | host force-releases, logs contract violation, module marked for QA |
| LC-05 | 100 load/use/unload cycles per engine with leases | memory classification as in QA #58 §5 (no continuing accumulation); handle and GDI counts flat |
| LC-06 | shutdown with jobs in flight using leases | `revoke_all`/cancel order (N-7) then drain; no FreeLibrary from non-main thread |
| LC-07 | host refresh during LOADING (QA-N12-2 class) with leases | package changes refused until lease release |

## REC — interrupted recovery and rollback
| ID | Case | Pass |
|---|---|---|
| REC-01 | process killed while holding leases | next start: no stale lease, no "in use" residue; pm opens normally |
| REC-02 | process killed during runtime install (closure check) | pm journal recovery; partial version never leasable |
| REC-03 | registry restore → INDETERMINATE versions | not leasable (`BBF_E_STATE`) until verified; never marked broken by trust absence |
| REC-04 | set-aside (N-13) while engines loaded | refused `BBF_E_BUSY` (existing) |
| REC-05 | asset version rollback with an exact-pinned document | document keeps resolving its exact version (if retained) or fails truthfully; active-version consumers follow the rollback at next lease |
| REC-06 | rollout rollback: host downgraded to 1.4-size gate | modules load without services; features `BBF_E_UNAVAILABLE`; no crash, no data change |

## DIST — distribution invariants
| ID | Case | Pass |
|---|---|---|
| DIST-01 | Core-only artifact contains no engine, runtime, model, font, template or pack | file inventory diff = 0 |
| DIST-02 | no network call and no download without explicit user action (startup, refresh, lease) | network audit 0 |
| DIST-03 | Director GPU route present only with test trust; GPU feature disabled in product builds | `director@1` manifest has no `gpu` feature; F4/TB-012 still NO-GO / open |
| DIST-04 | Semantic model provider unreachable in product builds | `provider: model` → `BBF_E_UNAVAILABLE` with reason; Rules default |
| DIST-05 | no production signing or redistribution claim in any artifact or doc | review |

## Author notes for E (PH03-CR002-I01 continuation; criteria above are unchanged, nothing here weakens them)
- Author status per case and the CI/artifact identities: TEST_EVIDENCE.md §0 and §3. Nothing is claimed as accepted.
- VAL-03: implemented for every operation (CONTRACT_DELTA §12.8). The request-side transcript digest check returns
  `BBF_E_VERIFY` *before* the engine (Amendment B: digest mismatch); result-side echo mismatches return `BBF_E_FORMAT`
  as this row requires.
- TMP-09: the static check is `tools/ci/check_engine_imports.py` (CTest `test_engine_imports` + self-test). Engine CI
  for real engines must call it with no `--allow` unless an OD grants an exception.
- ABI-06 (matrix) vs `qa_abi.c` ABI-06 (E-QA suite, a different check of the same id): the QA suite's expectation was
  changed by the implementer and awaits E's review (CONTRACT_DELTA §12.11, original criterion preserved there).
- ABI-02 recorded corrected value: `BBF_TRUST_GATE_V1_5_SIZE` = **112** (design 88), identical on W and L.

## Author notes for E — I01 final mechanism completion (criteria above unchanged; nothing here weakens them)
- Evidence: TEST_EVIDENCE.md §F (cases, markers, CI ids, original failures of this session kept). Nothing is claimed as
  accepted; every status below is the author's.
- **CAN-02**: tested with a TEST-ONLY media@1 engine (two readers, two threads, 30 s pull model) through the host
  primitive `bbf_host__media_reader_cancel`. The Media→ASR adapter that calls it in production is not on this branch;
  real Media decoding is an adoption gate (real-engine behaviour only — the shared mechanism is tested here).
- **CAN-06**: interpreted per CONTRACT_DELTA §12.13: call-scoped authority (progress record, asr@1 PCM source) is refused
  after the call or from another thread (`BBF_E_STATE`, logged); instance authority (`module_ctx`) is admitted from
  `create()` to the return of `destroy()` on any module thread and is deliberately **not** refused outside calls
  (Amendment A instance references, owner instruction). E decides whether this reading of the row is accepted.
- **ID-10**: invalid, forged, stale (ended generation) and released handles fail safely without dereference; a genuinely
  possessed live foreign context remains indistinguishable (Amendment C limitation, acknowledged by the owner).
- **VAL-06**: "fuzzed over all features" is met as an exhaustive table over every feature subset and every gated
  member (221 cases) of the exact function the dispatcher uses, plus end-to-end runs with three asr@1/subtitle@1 test
  engines (feature sets all / none / rules-only). Gate precision change: CONTRACT_DELTA §12.16.
- **ABI-06** (this matrix): DLL size 72 + manifest 64 now refused at table verification (CONTRACT_DELTA §12.14).
  `qa_abi.c` ABI-06 (E-QA suite) expectation change remains **pending E review**, not self-approved (§12.11).
- **ABI-02**: `BBF_TRUST_GATE_V1_5_SIZE` = 112 (design 88) executed identically on W and L; old prefixes (v1 32, v1.4 56)
  unchanged — **independent confirmation by E required**.
- **LC-05**: now exactly the 100-cycle criterion (the earlier 50 cycles did not satisfy it); memory classification is the
  author's (TEST_EVIDENCE §F.3), DLL-13's ASan classification is unchanged and still not a pass.
- **TMP-10**: run with the PRODUCTION package library (`test_pkg_production_cr002`), never a test-trust binary.
- **REC-02**: covers the pm's three install crash points of a runtime package (`pkg.install.staged/moved/committed`);
  the closure check runs before `staged`, so a crash during it leaves nothing on disk.

## Author notes for E — final targeted corrections (candidate `097c4b9`; criteria above unchanged)
- Owner decisions D-CR002-QA01-01…07 (issue #71) are recorded in CONTRACT_DELTA §12.17; the author does not re-decide
  them. ABI-06 (this matrix, MX) remains the media-cancellation check; QA-ABI-06 historical prefix criterion preserved;
  ABI-06b is added only with the coordinated 1.5.0 transition (not applied here).
- **CAN-06a / ID-10a** (enforceable): stale-generation `module_ctx` → `BBF_E_STATE`; fabricated or foreign-host context
  → `BBF_E_ARG`; released/expired lease handles refused without dereference (handle registry). **CAN-06b / ID-10b**:
  module contract + documented in-process limitation (Amendment C).
- **Quarantine (D-CR002-QA01-05)**: new acquisitions, list, inventory and further file opens refused `BBF_E_STATE`;
  reads of open files, symbols of held runtimes and every release allowed; no early unmap (§12.18; TEST_EVIDENCE §G.2).
- **DLL-13 / G-4**: criterion unchanged. L ASan run on `097c4b9`: **FAIL**, classified SANITIZER-DIAGNOSTIC
  (inconclusive, not a pass): +4 685 824 B, counts flat, no sanitizer report; strict controls PASS: L native +12 288 B,
  W release/debug/stubs 0 B (§12.19).
- Corrected wording (D-CR002-QA01-07): W stubs 55 PASS + 8 SKIP; L sanitizer 127 PASS + 1 classified FAIL on `3b77cfb`
  and 130 PASS + 1 classified FAIL on `ee172bc` and `097c4b9`. Workflow success is not acceptance.
- Evidence is commit-exact; PR merge-tree evidence does not exist while PR #64 conflicts with its base (§G.3).
