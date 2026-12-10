# PH03-INT-QA03 — Final combined Native 1.5.0 acceptance

**Status: FINAL-COMBINED-NATIVE-1.5.0-VERDICT — GO** (Foundation acceptance of PR #55 at
`c2572623458c30697067e02d8f22e0acbda2e91a`; no technical blocker). Promotion still needs the two procedural approvals in §8;
this record grants neither. Release-only gates stay open (§9).

Finite, targeted acceptance; not a new audit. Previous verdicts are preserved unchanged: CR-002 QA01 decision review
(`27d2693`), CR-002 QA02 mechanism verdict CONDITIONAL GO (`9817c34`, condition C-1), PR #61 combined QA-INT01/INT02
(`8b99c51`). No implementation file was modified, nothing merged, no force-push, no engine activation, signing or deployment.
Evidence: `evidence/` beside this file. Local runs are QA-independent but non-authoritative (aarch64 sandbox, gcc 16.2.0,
`BB_WERROR=OFF`); authoritative results are the exact-head CI runs.

## 1. Identities (verified)
| Item | Value | How verified |
|---|---|---|
| Candidate | `c2572623458c30697067e02d8f22e0acbda2e91a`, tree `47f479d86ec4cb8e90d62c6e2a380fe2cf745418` | `git`; = branch tip and PR #55 head (API) |
| Lineage | fast-forward from `7e316fb`; 8 first-parent commits `8dd65e2` … `c257262` | `git log --first-parent`, `merge-base --is-ancestor` |
| PR #74 incorporation | `8dd65e2` = merge(`7e316fb`, `d61c44c`); tree `5a9dffd2…` **identical** to an independent `git merge-tree` of the same parents; `44ceb89` and `d61c44c` are ancestors | `git merge-tree --write-tree` |
| PR #64 incorporation | `172c282` = merge(`8dd65e2`, `1a3c8bf`, executable `097c4b9`); differs from the automatic merge only in the conflicted `CONTRACT_DELTA_P1_P2.sha256`, which is the **exact set union** (12 ∪ 20 → 22 lines) and unchanged to the head | sorted-line union compare |
| PR #64/#74 state | both closed, merged into `phase03/integration-candidate` | API |
| Merge-tree identity | PR #55 merge commit `9fc6d65` (parents `823c40a` + `c257262`); `phase03/integration` `823c40a` is an ancestor of the candidate, so the merge tree **equals** the candidate tree (empty diff) | `git diff` |
| Executable | `blueberry.exe` sha256 `5d34239889ffbdcb98ee95032800465945fadaf1d24d039917ac115667088b5e`; inner product ZIP `e8c12e8b…b462` (= release evidence `SHA256SUMS.txt`); `--version` prints `contract=1.5.0 … source=c2572623…` | unzip + sha256 |
| Product/evidence separation | product artifact = one inner ZIP with 17 entries (exe, BUILD_CONFIG, ENGINEERING_BUILD, 14 licence files); 0 exe/dll/zip in every evidence artifact | `evidence/ci/product_evidence_separation.txt` |

### 1.1 CI runs (API: event, head_sha, attempt 1, completed/success)
| Kind | Runs |
|---|---|
| **Exact head (push)** | phase03-build 48535877649 · phase03-cr002-linux 48535877814 · phase03-e2e 48535877704 · phase03-win-e2e 48535877602 · contracts-v1 48535877738 · server-ci 48535877590 |
| **PR #55 merge-tree** (`9fc6d65`, content-identical to the head) | phase03-build 48535886565 · phase03-e2e 48535886667 · phase03-win-e2e 48535886886 · contracts-v1 48535886718 · server-ci 48535886508 · qa-phase03-backend-validation 48535886798 |
`phase03-cr002-linux` has no merge-tree run (push/dispatch only) and `qa-phase03-backend-validation` has no head-exact run;
for the latter the merge-tree tree equals the candidate tree, so its 50/50 applies to the candidate content (recorded as
merge-tree evidence, not relabelled).

### 1.2 Artifacts — 11/11 ZIPs downloaded, SHA-256 recomputed = API digest = handoff table
debug-asserts `ff4c7b6e…16e2` · release `f08b6c9d…8691` · win64 product `03b6c367…7db` · stubs `66259c32…bd59` ·
L sanitizers `d9139390…4eb5` · L native `56465bf7…eadf44` · e2e `3cfc3c35…9844` · win-e2e `fae288d0…3856` · contracts
`4ee143ee…30ab` · server-ci `69b82a4c…2d94` · compose-log `009f27ce…dc74` (`evidence/ci/`).

### 1.3 Evidence accounting (QA counts from the job logs)
| Job | Result | Note |
|---|---|---|
| W release | **140 PASS**, 0 SKIP | DLL-13 PASS 0 B growth (threads 6→6, handles 58→58, modules 9→9) |
| W debug-asserts (+fault injection) | **140 PASS**, 0 SKIP | DLL-13 PASS |
| W stubs | **56 PASS + 8 SKIP** (64 registered) | 8 E suites UNAVAILABLE-BY-CONFIG (qa_crypto, qa_storage, qa_settings, qa_packages, qa_ui, qa_storage_mp, qa_registry_real, qa_g3). Handoff wording "64/64" corrected. |
| L gcc native strict | **138 PASS** of 138 | DLL-13 PASS (+12 288 B, flat) under the original criterion |
| L gcc ASan+UBSan | **137 PASS + 1 classified FAIL** (`qa_dll` DLL-13, +4 677 632 B, flat; `QA-SUMMARY suite=dll pass=14 fail=1 blocked=0 open=0`) | 0 ASan/LSan/UBSan reports; classifier SANITIZER-DIAGNOSTIC = **FAIL / inconclusive, not a pass**; workflow success ≠ pass |
| contracts-v1 | 3 994 / 0, 13 checks, `native_abi: true` | layout_1_5 recorded (§2) |
| server-ci | 172 tests, 171 PASS + 1 SKIP | skip = `reset-no-loop` fixture (no Phase 03 trigger; pre-existing, covered by `test_terminal_reset_frames`) |
| backend validation (merge-tree) | 50 / 50 | |
| Linux real-backend E2E | backend steps=17, 112/0; UI steps=11, 74/0; 8 storage/lifetime suites PASS; app_recovery 62/0 | |
| Windows TLS E2E | backend steps=17, 112/0; UI steps=12, 81/0 (incl. TLS negative control) | runner windows-2025 |

## 2. Native 1.5.0 and combined guards — **PASS**
| Check | Result |
|---|---|
| Single coordinated transition (R-1) | one commit `feb8e69`: `BBF_CONTRACT_VERSION "1.5.0"`, MINOR 5, PATCH 0; history entry covers CR-002 interop **and** OD-10; no 1.4.1; module ABI 1, core API 1, gate abi 1, pkg_config abi 1 unchanged; package/app "1.4.0" literals untouched |
| Five exact version guards (R-2) | `bbf_contract.h`, `native_abi_test.c` `CT_ASSERT minor == 5`, `validate.py` "1.5.0", `test_status.c` "1.5.0", `qa_cr003.c` AB-01 "1.5.0"/5 — all present; W/L `test_status`, `qa_cr003` (17/0 W, 16/0 L) PASS |
| G-1 ABI-06 / ABI-06b | ABI-06 keeps the PR #9 56 B prefix criterion (size no longer asserted); ABI-06b asserts 72 B, module_ctx 56, services 64, `BBF_HOST_API_V1_1_SIZE` 72 **and** `MINOR >= 5` (cannot pass under 1.4.0). `qa_abi` 50/0 on W release/debug/stubs and L native/ASan |
| G-2 authoritative layout guard | `tools/contracts/native_abi_1_5.c` compile-time asserts on x64 + printed `layout_1_5` re-checked by validate.py. CI x64 values: host_api 56/56/64/72; media 64/64/72; services 96 (8…88); **trust gate 32/56/112, offsets 56,64,72,80,88,96,104** (D-01); **account_ops prefix 72, 72/80/88/96/104/112, size 120; ui_context 224/224/232/240/248** (OD-10, ODR-01). All equal QA01's independent `abi_expected.json` |
| Independent ABI cross-check (reuse) | QA01 probe (`gen_abi_probe.py`, unchanged) on the candidate headers, local aarch64 LP64: 86 checks PASS; the only 3 differences vs QA01 expectations are the intended 1.5.0 transition (minor 4→5 on both trees, account_ops 72→120 on the CR-002 tree). x64 authority remains QA01 run 48503920295 (275/0) for unchanged mechanisms + the CI guard above |
| OD-10 compatibility | per-member size-gated binding; 1.4.0 root (72) accepted, OD-8 bound, OD-10 actions unavailable and never called (`test_ui_live_services` truth table end−1/end, 0 calls) — in the W/L CTest PASS set |
| QA02-F2 / O3 docs | `bbf_ui.h` OD-10 block now "native contract 1.5.0 … adopted by P03-D-24"; rejection wording superseded by adoption |
| Ten CR-002 backend pins (R-4) | `test_delta_is_exactly_the_pinned_files` admits exactly PINNED ∪ O-OD2 (2) ∪ CR002_NATIVE (10) by name **and** SHA-256, plus `contract_delta.py`; QA re-hashed the 10 files at the head: **10/10 equal** the QA-computed R-4 digests (`sha256sum -c`); O-OD2 and earlier pins unchanged; 50/50 (merge-tree, content-identical) |

QA-owned files edited by the implementer in this transition (`qa_abi.c`, `qa_cr003.c`, `test_qa_contract_compat.py`,
`qa_e03_n12.c` print-only G-5 lines, byte copies `tools/ci/g4/g4_controls.py` and `test_pkg_owner_close_wait.c`): reviewed by
QA; each change is exactly the approved G-1 / R-2 / R-4 / G-5 / C-1 / G-3 text; criteria unchanged. Byte copies verified
(`g4_controls.py` sha256 `8382628b…63e9`, close-wait probe `5fda733c…02e9` = PR #75 originals). **Accepted.**

## 3. CR-002 final conditions — **C-1 CLOSED; O-2/O-3 FIXED**
| Item | Result |
|---|---|
| C-1 classifier | `tools/ci/dll13_classify.py` implements the QA02 proposed fix (FAIL/BLOCKED/OPEN on any `dll/` id; QA-SUMMARY required, every copy exactly `fail=1 blocked=0 open=0`). Independent QA suite (PR #75 `g4_controls.py`, unmodified) against the candidate classifier: **17/17** on the original QA02 logs (run 48520501096, files byte-equal to the QA-downloaded artifacts) and **17/17** on the combined-head logs (run 48535877814). Self-test 23/23. Workflow gate: classifier used only when self-test passes, the pinned logs verify and controls are exactly 17/17; otherwise the job fails (no `tee` masking). |
| DLL-13 under ASan | remains **FAIL / INCONCLUSIVE** (+4 677 632 B, flat; 8 MiB cap is diagnostic only). Not re-run. Strict controls PASS: W release/debug 0 B; L native +12 288 B. Not a blocker per D-CR002-QA01-06. |
| O-2 / O-3 | `a315667`: publication compares the admitting `module_ctx` handle (no dereference) under `h->mu`; `info` filled only after publication. Regression `t_o2_o3` (`cr002_o2_o3=checked flips=2`) in all four executed configs. QA mutation (generation check removed): `test_pkg_cr002_mech` **339/12 FAIL**; restored 351/0. |
| Accepted semantics preserved | quarantine refusals, generation-scoped handles, stale-context refusal (F-Q4-1), held-resource drain, deferred unload, owner close (G-3 close-wait CW-1..3 PASS ~300–330 ms on W release/debug, L native/ASan): unchanged code paths besides O-2/O-3; mechanism suite 351/0 and markers present in all four configs |

## 4. Storage closure — **independent verdict: ACCEPTED (QA02-F1 closed, F-INT-03 closed)**
| STORAGE_CLOSURE §5 / #71 obligation | Evidence | Result |
|---|---|---|
| m0008 identity | header sha256 `4821406286489ba41e0d87306a1b36f8c7cc9d9b6cd6a51e873a40c2842d8ea9`; registry `{8,"0008_unknown_exit",M0008_UP,…,0}`; step checksum **independently recomputed** `c23fa21bc26322697e853f7685995bc32ae6b07ee5055729365f79e5c0952bca` | PASS |
| m0001–m0007 bytes / checksums | headers byte-identical to `ae1ebf1` and to QA02-reviewed `5382803`; step checksums 1–7 recomputed from both trees = the values pinned in `test_storage_m0008` (`637478cb…`, `d0987fc0…`, `b1a9419c…`, `792fa91c…`, `8e3ff48a…`, `b3fc5c60…`, `1bfab813…`); `bb_stg_migrate.c` delta = include + registry row only | PASS |
| No row rewrite | m0008 is one `CREATE TRIGGER`; identity/evidence byte-equal across 7→8, 6→8, 5→8 upgrades (suite) | PASS |
| Policy | trigger allows exactly `unknown → succeeded | pending | conflict` (or staying unknown) = `state-machines.v1.json` outbox_op transitions 9–11 | PASS |
| Legitimate reconcile / ACK | suite controls (applied exact → succeeded/applied; not_applied + revision → pending/no_effect; indeterminate → conflict; exact ACK after unknown, wrong rev/digest refused; legacy paths; in_flight → failed still no_effect; obsoleted_by_resolution unchanged); E2E step 11 cancelled push stays `unknown` and settles via /sync/reconcile on L and W | PASS |
| P-04 / P-04b (PR #61 probe, unmodified, sha256 `c0ca2ca7…e579`) | candidate: **9/1** — P-04 PASS, P-04b PASS; only P-00 "store is schema 7" FAIL by design (schema 8) | PASS |
| Mutation M1 (independent) | guard neutralised (`WHEN 0 AND …`): `test_storage_m0008` **253/26**, probe P-04/P-04b FAIL (7/3); M2 (`pending` exit removed): **268/11**; restored 279/0 and 9/1; tree clean | PASS (detects) |
| Migration / backup / interruption / restore | `test_storage_m0008` 279/0 on W release, W debug-asserts, L native, L ASan (CTest) and L E2E; also m0007 118/0, m0006 243/0, sync 150/0, migrate 92/0, outbox 130/0, m0005 182/0, boundary copy PASS; local ASan aarch64 279/0 | PASS |
| P-06 trust-boundary observation | unchanged and accepted (two-step legitimate-evidence shape; API is the guarantee; no SQL-writer authentication claimed) | accepted limitation |
| C-STORAGE acknowledgement (F-INT-03) | recorded in STORAGE_CLOSURE §1 / HANDOFF (RevisionRef `da03137`, R1 `980b528`, m0007 `8e6a590`: accepted, no objection) and in #71; QA confirms the technical claims it rests on (above) | CLOSED |
| CI on exact head incl. m0008 in Linux E2E target list | §1.1/§1.3 | PASS |

## 5. N-12 / N-13 and E2E — **PASS**
- N-12: `qa_e03_n12` **89/0** on W release, W debug-asserts, L native, L ASan; N12-C-safety bad=0 PASS and N12-C-liveness PASS
  reported separately in all four (criteria unchanged; G-5 is print-only). N-13: **126/0** W release and debug-asserts, **102/0**
  L native and L ASan. The stubs build does not run N-12/N-13 (handoff wording "102/0 stubs" corrected to Linux).
- E2E: exact counts enforced and met — Linux backend 17, UI 11; Windows backend 17, UI 12. Windows TLS: throw-away CA,
  localhost SAN, untrusted certificate refused by the real transport (UI step 3) and by curl (SEC_E_UNTRUSTED_ROOT).
- Link-body UAF (`1876d22`): the defect reported from PR #67 (`bbf_app_online.c:687` on `f63696f`: entity list freed right
  after `bj_parse`, then `dv->raw` copied into the PUT body) is the same code path as on the pre-fix candidate. Fix builds the
  body while parse and input are alive, scrubs/frees on every path. Other early-free `bj_parse` callers read only `bj_str`
  values, which are arena copies (checked in `bbf_json.c`), so they are safe. Regression 15/0 on all CI configs and L E2E. QA
  mutation (pre-fix order) → **SIGSEGV rc 139**; fixed 15/0; local ASan 15/0. **Resolved on Foundation.** Note: PR #67
  head `f63696f` still carries the unfixed copy; M1 must drop/rebase onto `1876d22` before joining.

## 6. Finite open items
| Item | Disposition |
|---|---|
| Local `qa_packages` Bus errors (2, author sandbox) | Bounded QA investigation: 30 runs on JuiceFS FUSE + 30 on overlay (Debug/asserts/fault injection) = **60/60 PASS**; 10 runs ASan+UBSan (aarch64) **10/10 PASS, 0 reports**; CI x64 PASS in W release/debug, L native and **L ASan+UBSan**. The suite uses no mmap/dlopen; temp dirs are PID-unique. No memory-safety evidence; classified **NOT REPRODUCED / environmental (sandbox FUSE), recorded, not dismissed**: reopen on any CI recurrence. Not a blocker. |
| `phase03-e2e.yml` (`8045f0a`) | Scope: adds head-exact push on `phase03/integration-candidate`, m0008 + 6 storage suites + link-lifetime targets, exact UI count 11. Checkout: `ref: inputs.ref || github.sha`, `source_sha.txt` = candidate (verified in artifact). Failure propagation: backend/UI steps grep exact count + PASS line; storage step greps `^PASS <suite>:` for all 8 (default `bash -e` without pipefail is compensated). Observation O-QA03-1 (pre-existing, non-blocking): `test_app_recovery` output in that step is not grep-enforced (it is enforced in phase03-build CTest). **No defect.** |
| CI-owner approval | Required and **not given**: A-CORE (CI owner) acknowledgement of the A-owned workflow edits in `8045f0a` (`phase03-e2e.yml`, `phase03-win-e2e.yml`, `phase03-build.yml`, `server-ci.yml` triggers) and `00b3970` (`phase03-cr002-linux.yml` G-4 gate). QA's technical review finds no defect; QA does not grant owner approval. |
| PR #67 coordination | posted by Foundation (#67 comment 7584912708); M1 out of scope here. |

## 7. Final combined acceptance matrix (candidate `c2572623`)
| Area | Status |
|---|---|
| A. Provenance, identities, artifact hashes, executable, separation, head vs merge-tree | **PASS** |
| B. Native 1.5.0 transition, five guards, ABI-06/06b, OD-10, trust gate 112, compatibility | **PASS** |
| B. Ten CR-002 backend pins + existing guards (50/50) | **PASS** (merge-tree, content-identical) |
| C. C-1 classifier (17/17 independent, both log sets) | **PASS — C-1 closed** |
| C. O-2/O-3 (regression + QA mutation) | **PASS** |
| C. Quarantine / generation / authority / lifecycle / close-wait | **PASS** (unchanged accepted semantics) |
| C. DLL-13 strict W + L native | **PASS** |
| C. DLL-13 ASan | **FAIL / INCONCLUSIVE** (classified, not a pass, not blocking per D-06) |
| D. Storage closure (§4) | **PASS — QA02-F1 and F-INT-03 closed** |
| E. N-12 / N-13 | **PASS** |
| E. Linux + Windows real-backend E2E, exact counts, TLS control, storage coverage | **PASS** |
| E. Link-body UAF fix + regression | **PASS** |
| Stubs: 8 E suites | **SKIP** (UNAVAILABLE-BY-CONFIG; 56 PASS) |
| server-ci reset-no-loop fixture | **SKIP** (pre-existing, by design) |
| F. qa_packages Bus error | NOT REPRODUCED (recorded) |
| F. Workflow review | PASS (owner acknowledgement pending, §6) |

## 8. Issue #71 dispositions, blockers, readiness
| #71 item | Disposition |
|---|---|
| ODR-01 / QA02-O2 OD-10 in combined 1.5.0 (offsets, 72/120/248, old-size unavailable, exact versions; QA02-F2 doc) | **DONE — accepted** |
| ODR-06 / F-INT-03 C-STORAGE acknowledgement | **CLOSED** (recorded acknowledgement, no objections; technical basis confirmed) |
| QA02-F1 DB-level unknown-effect invariant (forward migration, checksums preserved, P-04/P-04b, controls, mutations, upgrade/interruption/rollback) | **CLOSED** |
| ODR-07 E-QA guard patch | already done; preserved |
| CR-002 contract additions by exact allowlist/digests | **DONE** (10/10 digests) |
| QA02-O3 shorter-context fail-closed docs | **DONE** |
| QA02-O6/O7 evidence identity, merge-tree vs head, exact E2E counts | **DONE** (L 11 / W 12 UI, 17 backend; head-exact push runs added) |
| Combined exact-head acceptance (1.5.0, N-12/N-13, storage, parity, guards, W TLS, L backend, deltas) | **DONE — this report** |
| Storage checklist (incorporate #74, m0008 identity, policy, P-04/M1, CI incl. m0008, CI trigger gap) | **DONE**; trigger gap resolved by head-exact push triggers (owner acknowledgement of the workflow edits pending, §6) |
| CR-002 remaining gates (#64 mechanism completion, G-1/G-2/R-1…R-5, G-3…G-6, N12/N13) | **DONE** |
| Engine-specific adoption and distribution gates | separate; not part of Foundation acceptance |

**Genuine blockers: none.**

**Readiness:** PR #55 at `c2572623458c30697067e02d8f22e0acbda2e91a` is **ready for scoped promotion** to the common
development baseline once (1) the owner gives scoped merge approval and (2) A-CORE acknowledges the workflow edits listed in
§6. Promote this exact SHA (or a fast-forward of it); any later product change needs a targeted delta check. #71 may then be
closed with the release gates below moved to their tracking record.

## 9. Release-only gates (outside Foundation acceptance; unchanged, still open)
1. Signing and trust: production trust roots empty; package/executable signing not done.
2. Staging/production origin: engineering default empty; no hostname authorized (ODR-02).
3. QA02-O4 clear TLS failure messaging; QA02-O5 revoked/unreachable CRL negative controls (crl.log empty in this run).
4. Physical Windows staging smoke; owner-profile read-only diagnosis; production Redis deployment.
5. Phase 04 approval UI (ODR-03 / #60); OD-5 deletion deferral unchanged.
6. Product version label: binaries print `0.2.0-ph02.dev` (contract 1.5.0) — set the release version string before release.
7. DLL-13 under ASan: remains diagnostic-only FAIL/inconclusive; any release claim needs the original criterion or an owner decision.

## 10. Handoff for engine and product integration
- Baseline: `c2572623458c30697067e02d8f22e0acbda2e91a`, native contract **1.5.0** (interop v1 minor 1, host API 72, services 96,
  trust gate 112, account_ops 120). Build engines against `include/bbf` at this SHA; the authoritative layout guard is
  `tools/contracts/native_abi_1_5.c`.
- Approved order (#71): Media runtime + reader cancel → ASR pins → Subtitle/Rules → Director CPU. GPU and semantic-model paths
  stay disabled. No engine or production activation without its own gate.
- Engines must: use only size-gated members; treat `module_ctx` as generation-scoped (stale ctx → `BBF_E_STATE`); never use
  `bbf_asset_info`/`bbf_runtime_info` on error; join their threads before `destroy` returns; expect quarantine to refuse new
  leases/lists while held resources drain.
- Any new contract file needs an exact-digest allowlist entry reviewed by QA (no patterns); storage changes need a new forward
  step (never edit m0001–m0008).
- M1 (#67/#76) must rebase onto `1876d22` and drop its duplicate link-body fix; W01 #73 and Content Domain #78 join later per #71.
- Keep the G-4 gate (17/17) and exact E2E counts in CI; record merge-tree vs head SHA for every acceptance run.
