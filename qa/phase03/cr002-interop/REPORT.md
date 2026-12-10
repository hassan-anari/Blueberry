# PH03-CR002-QA01 — independent decision review of PR #64 (ABI, 1.5.0 transition, N-12, Amendment C)

**Status: FINAL-CR002-INDEPENDENT-DECISION-REVIEW.** Decision input for the owner and E. This is **not** acceptance of
CR-002 and not a comprehensive audit. Reviewed: docs head `91fee534c18a9245b169666bab021c1a6b483b15`, exact tested code
`3b77cfba37d236c4055ce865f5cb4facef78556a` (91fee53 changes only 4 docs files). No implementation file changed; the 1.5.0
transition was not applied; nothing merged, signed, activated or force-pushed; no provider call.

## Decisions at a glance
| # | Question | QA decision |
|---|---|---|
| Q1a | Trust gate 112 B vs design 88 B | **Justified contract correction** (executed 112 on W gcc and L gcc/clang; v1 32 / v1.4 56 prefixes byte-identical to the baseline). Needs owner acknowledgement that the approved 4-member v1.5 gate became 7 members (`lease_inventory`, `list_assets`, `binding_json`); `lease_release` moved 80 → 104. |
| Q1b | v1 / v1.4 prefixes, host API, services, media, negotiation | **PASS**, 275/0 executed checks, W = L (abi/RESULTS.md). |
| Q1c | QA-ABI-06 change (CONTRACT_DELTA §12.11) | **Justified in substance, incomplete in form, premature in timing.** The 56 → 72 total follows the approved contract; the edit omits the new member offsets and asserts a 1.5.0 layout under contract identity 1.4.0. Do not re-baseline: split into ABI-06 (original v1 criterion) + ABI-06b (1.5.0, tied to minor ≥ 5), landed with the transition (G-1). |
| Q1d | MX-ABI-06 vs QA-ABI-06 | Different checks sharing an id. MX-ABI-06 (media cancel gating) is **PARTIAL**: manifest/verify_table side author-evidenced, host-side `cancel` use NOT RUN. Qualify references; do not renumber. |
| Q2 | 1.5.0 transition patch | **Correct for what it covers, insufficient as the combined change.** The five version assertions are exact; it applies cleanly on `3b77cfb` and `ae1ebf1`. Missing: OD-10 (its history text explicitly excludes it), layout guards in the authoritative contract validator, QA-ABI-06 split, backend guard admission of the 10 CR-002 contract files. Exact requirements: RECONCILIATION_1_5_0.md. |
| Q3a | `3b77cfb` close fix | **Correct and complete for the owner-wait regression**: every pre-existing call site maps to its pre-1.5 meaning (flag 1 → −1 unbounded, 0 → 0); only `pkg_owner_enter_bounded` uses a positive bound. Deterministic probe: fixed 3/3 PASS, pre-fix 3/3 FAIL on both Windows x64 and Linux x64 (probes/RESULTS.md). |
| Q3b | N12-C liveness 6/13 vs 1/9 | **Not distinguishable** (predeclared, 80 runs, all kept). Safety held in 80/80. Liveness: S1 2-vCPU aarch64 C 2/10 vs B 1/10 (p = 0.50); S2/S3/S4 (Linux x64 4 CPUs, Linux x64 pinned to 2 CPUs, Windows x64) 0/10 vs 0/10. Implementer's data p = 0.10. Classified as a harness/environment limitation of the `ok > 0` check on starved machines; failing runs stay FAIL. N-12 re-acceptance by E on the combined head remains mandatory. |
| Q4a | CAN-06 | **Not enforceable as written**; split. Generation-end refusal is enforced; a `module_ctx` kept from an earlier generation is accepted again after reload (finding F-Q4-1); per-call and per-thread binding are not expressible in the 1.5.0 services ABI and conflict with Amendment A instance-owned leases. Proposed CAN-06a/06b (G-6). |
| Q4b | ID-10 | Split: fabricated / foreign-host contexts are refused by the identity check (testable, no test exists yet); a genuine context or lease handle passed between modules is an **inherent in-process limitation** (Amendment C) requiring owner acknowledgement. |
| Q4c | DLL-13 sanitizer exception | **INCONCLUSIVE by the predeclared rule, no defect found.** Baseline under the same ASan grows the same (+4 468 736 B vs candidate +4 648 960 B, ratio 1.04); no growth without sanitizer on Linux (4 096 B both) or on Windows (0 B); removing the ASan quarantine reduces growth only to +2 609 152 B (rule "well below" not clearly met). Keep "classified, not a pass"; tighten the rule (G-4). |
| Q5 | Evidence integrity | Runs 48430554539 / 48430554673 / 48430554554 verified: exact head `3b77cfb`, attempt 1, all five artifact SHA-256 values match. Count wording corrected below (stubs 55 passed + 8 skipped; sanitizer 127 passed + 1 classified failure). |

## Q1 — ABI
Independent executed results: `abi/RESULTS.md`, full 275-row table `abi/results/ABI_RESULTS.md` (QA run 48503920295).

**Trust gate 112 B.** The design's 88 B assumed four v1.5 members. The implementation added three (`lease_inventory`
80, `list_assets` 88, `binding_json` 96), keeping asset inventory, listing and strict dispatch inside the package
manager (CONTRACT_DELTA §12 item 1). The gate is host ↔ package-manager only (not engine-visible), the host requires
all seven members before it offers services (`GATE_V15`), and a v1/v1.4 gate selects only its own members. The matrix
ABI-02 criterion explicitly allows "the recorded corrected values, identical on both" — met. Not weakened. Remaining
item: the owner approved the design with four members; the 4 → 7 amendment is recorded by the implementer but not
yet acknowledged by the owner.

**Prefixes.** Every member of the baseline v1.4 gate (8 members), the PR #9 host API (8 members), `bbf_module_desc`, and
every member of the frozen `bbf_interop_v1.h` media/engine/asr/pcm tables sits at the same offset in the candidate, in
the same order, on all three compilers. Negotiation: for every member of every `{abi,size}` table, the presence macro is
false at member end − 1 and true at member end (W and L).

**QA-ABI-06 (`tests/acceptance/qa_abi.c`).** Original E criterion preserved verbatim in CONTRACT_DELTA §12.11 and in
GUARD_AMENDMENTS G-1. Assessment: the original "sizeof == 56" encoded "nothing appended"; the owner-approved 1.5.0
contract appends `module_ctx` and `services`, so a frozen total of 56 can no longer hold on 1.5.0 headers — changing it
is a contract correction, not a weakening. But (1) the edited check does not assert the two appended offsets (only the
implementer-owned `test_interop_abi.c` does), (2) it was edited by the implementer on an E-owned suite, and (3) on the
reviewed branch it asserts a 1.5.0 layout while the contract identity is 1.4.0. Decision: replace it, in the 1.5.0
transition commit, by ABI-06 (v1 prefix, original intent) + ABI-06b (1.5.0 layout, minor ≥ 5). E applies.

**Matrix ABI-06 vs suite ABI-06.** MX-ABI-06 (host calls `media.cancel` only for size 72 + signed `table_min_size` 72 +
`reader_cancel`; a size-72 DLL with a 64 manifest is refused at `verify_table`) is a different requirement. Author status:
manifest/table rule exercised in the CR-002 mechanism suite; host-side cancel use NOT RUN (no media test engine).
QA status: **PARTIAL / outstanding**.

## Q2 — native 1.5.0 transition
Patch review: changes exactly `bbf_contract.h` (string, MINOR, history), `native_abi_test.c` (CT_ASSERT MAJOR/MINOR),
`validate.py` (string), `test_status.c` (string + build identity), `qa_cr003.c` AB-01 (string + MINOR). Each is the
right value; PATCH stays 0; no unrelated `1.4.0` literal (package/app versions in `qa_version.c`, `test_activation.c`,
`test_upd_update.c`) is touched — correct. Gaps for the combined step: OD-10 excluded by its own history text; the
authoritative contract guard (`native_abi_test.c` / `validate.py`, contracts-v1) asserts **no** 1.5.0 layout and no
OD-10 offset today; QA-ABI-06 split; E-QA backend guard admission of exactly the 10 CR-002 contract files with digests
(QA-computed, equal to #64's re-pinned lines). OD-10 (P03-D-24) executed values: old prefix **72**, new size **120**,
members at **72/80/88/96/104/112**, context **248**. Full requirements and digests: `RECONCILIATION_1_5_0.md`.
QA did not apply the transition (as instructed).

## Q3 — N-12 lifecycle
**Fix review (`src/packages/pkg_owner.c`).** `c714f85` changed `enter_mode(pm, wait)` from a flag to a millisecond bound
(0 never, < 0 unbounded, > 0 bounded) for the 1.5.0 service waits but left the literal `1` in `pkg_owner_close` and the
test hold hook, so close waited ≤ 1 ms (in practice one 50 ms slice) and could retire a manager another thread owned.
`3b77cfb` passes −1 in both. QA checked every call site: `pkg_owner_enter` (main 0 / other −1 = base `!is_main`),
`pkg_owner_enter_wait` (−1 = base 1), `pkg_owner_close` (−1 = base 1), test hook (−1 = base 1),
`pkg_owner_enter_bounded` (main 0, else `PKG_SERVICE_WAIT_MS` 2000 → CAN-04/05). No other caller of `enter_mode`.
So every pre-existing path has exactly its pre-1.5 semantics again.
**Owner-wait / drain / destruction / shutdown.** Supported behaviour confirmed by reading and by the deterministic probe
`probes/qa_owner_close_wait.c`: close from the main thread and from a worker waits for the current owner (300 ms hold →
304 ms close on Linux x64, 304–318 ms on Windows x64), the holder completes its leave, a concurrent waiter gets OK or "closed" and never freed
memory. The same probe against the pre-fix `pkg_owner.c` fails all three cases after 52–66 ms on both platforms — it is sensitive to the
regression. The existing `test_pkg_native` case releases the holder just before closing, which is why the defect was
intermittent (G-3). Host-side drain/destroy order (Amendment A five accounts, `destroy()` → generation end → module
unmap → main-thread reaper) is author-documented; QA read `host_generation_end`/`queue_reap`/`host_reap` and found it
consistent; LC-03/LC-06/LC-07 remain NOT RUN (no QA claim beyond reading).
**N12-C liveness.** `n12/RESULTS.md`: predeclared protocol committed before any run (`0f6a6df`), 4 strata × 20 runs,
ABBA order, every outcome kept, one recorded deviation (S1 is aarch64). Safety 80/80. Liveness failures only in S1,
both arms (B 1/10, C 2/10, p = 0.50); none in S2/S3/S4. On the CI runners both arms achieve ~500 (Linux, also pinned to
2 CPUs) or ~90 (Windows) successful main-thread loads per 4 s; in S1 both achieve 0–4. Distinction:
*safety* — held everywhere; *liveness* — no candidate-specific loss detectable at K=10; *harness* — the `ok > 0` check is
environment-sensitive and cannot separate a small throughput change from scheduler starvation on slow 2-vCPU machines.

## Q4 — Amendment C and the lifecycle contract
What the host enforces (code read: `bbf_host_interop.c` `ctx_mod`, `host_generation_begin/end`, lease services):
- **Authority** for `asset_acquire` / `asset_list` / `runtime_acquire` = a `module_ctx` that is the address of a host
  module slot of this host, carries the magic, belongs to a live generation of a non-builtin package module, with a
  v1.5 gate (else ARG / STATE / UNAVAILABLE). Fabricated pointers (that can be read) are refused.
- **Lifetime** of instance-owned leases (Amendment A, valid): from acquisition until release or generation end; they do
  not block the unload check; leftovers are force-released and logged after `destroy()`.
- **Generation boundary**: `live = 0` before force-release; services refuse with `BBF_E_STATE` after that point.
- **Finding F-Q4-1 (minor, hardening):** the context is embedded in the fixed module slot (`h->mods[mi].ctx`) and its
  `gen` counter is never checked, so a context pointer retained from generation N is accepted again once the module is
  reloaded (generation N+1 live). Inside the supported contract (module code unmapped between generations, module joins
  its threads before `destroy` returns) no old-generation code can call it; another module holding it is ID-10b. Not a
  sandbox claim either way. Proposed (implementation-owned, optional for adoption): bind the context to its generation
  (fresh per-generation context or a generation token) so a stale context gets `BBF_E_STATE`.
- **Observation:** a quarantined module can still acquire leases during its remaining calls (`ctx_mod` does not check
  `quarantined`); Amendment A refuses new *work*. Whether new lease acquisitions count as new work is an E/owner
  clarification, not a defect claim.
- **Not enforceable in-process:** per-call binding (no call token in the services ABI), per-thread binding (module
  threads are legitimate), lease handles used after release or by another module (UB / indistinguishable; the
  lease-object functions carry no caller identity by ABI design). These are Amendment C limitations: the mechanism is
  not a sandbox and QA claims no isolation of arbitrary native code.
- CAN-06 / ID-10 restatement: GUARD_AMENDMENTS G-6. Status: CAN-06 **PARTIAL**, ID-10 **limitation pending owner
  acknowledgement** (ID-10a has no test yet).
**DLL-13 exception** (`dll13/PROTOCOL.md` predeclared; runs D1 baseline ASan, D2 candidate ASan, D3 candidate ASan
without quarantine, D4/D5 no sanitizer):
| Run | Private growth over 150 cycles | Threads/handles/modules | DLL-13 |
|---|---|---|---|
| D1 baseline ASan | +4 468 736 B | flat | FAIL |
| D2 candidate ASan | +4 648 960 B | flat | FAIL |
| D3 candidate ASan, quarantine 0 | +2 609 152 B | flat | FAIL |
| D4 baseline, no sanitizer | +4 096 B | flat | PASS |
| D5 candidate, no sanitizer | +4 096 B | flat | PASS |
| implementer W release / debug (48430554539) | 0 B | flat | PASS |
Verdict per the predeclared rule: not a genuine defect (D5 passes; D2/D1 = 1.04); not fully "justified" because the
quarantine explains only ~44 % of the growth (the rest is plausibly per-`dlopen` sanitizer metadata, not shown) →
**INCONCLUSIVE, no CR-002 defect indicated**. The exception remains a classified FAIL, never a pass. One D1–D3 harness
deviation (D2/D3 initially not executed) is recorded in `dll13/DEVIATIONS.md`; D1 was not repeated.

## Q5 — evidence integrity (verified through the Actions API and by downloading every artifact)
| Run / job | Head SHA, attempt | QA-verified result | Artifact SHA-256 |
|---|---|---|---|
| 48430554539 W release 148755699014 | `3b77cfb`, 1 | 130 passed, 0 skipped, 0 failed; N12-C ok=80 bad=0; qa_e03_n12 89/0; n13 126/0; `interop_abi … trust_gate_v1_5=112` | 16347384785 `cdd57396…1fa6b` ✓ |
| 48430554539 W debug-asserts 148755698530 | `3b77cfb`, 1 | 130 passed, 0 skipped; N12-C ok=117 bad=0 | 16348160066 `5a3c1934…a7ab730` ✓ |
| 48430554539 W stubs 148755699033 | `3b77cfb`, 1 | **55 passed + 8 skipped** (qa_crypto, storage, settings, packages, ui, storage_mp, registry_real, g3 — UNAVAILABLE-BY-CONFIG / BLOCKED), CTest prints "100% … out of 63"; "63/63" must not be read as 63 passes | 16347059046 `49a441b5…a8991930` ✓ |
| 48430554673 L gcc ASan+UBSan 148755699356 | `3b77cfb`, 1 | **127 passed + 1 failed (qa_dll DLL-13) classified SANITIZER-ENVIRONMENT**; job conclusion success is not a pass of qa_dll; N12-C ok=1 (marginal) bad=0 | 16346813353 `a6a3f4c4…bb3cb0` ✓ |
| 48430554554 contracts-v1 148755698806 | `3b77cfb`, 1 | 3942 assertions passed, 0 failed, 13 checks | 16347038693 (report) |

### Outstanding acceptance-matrix cases (exact; nothing here is accepted by QA)
- **NOT RUN:** CAN-02, TMP-03, TMP-06, LC-03, LC-06, LC-07, REC-02, REC-03, REC-05.
- **PARTIAL:** MX-ABI-06 (host-side cancel), CAN-06 (generation-bound only; restatement G-6), VAL-06 (asr/subtitle gates
  not driven end to end), REC-01 (reopen, not a process kill), TMP-10 (not re-tested for leases), TMP-02 (W only by
  design; author evidence).
- **Limitation pending owner acknowledgement:** ID-10 (ID-10b), F-Q4-1 hardening decision.
- **Adoption tasks / combined head:** ID-06, ID-07, ID-08 (engine-specific); FIX-02, FIX-03 (combined head); DIST-01…05
  (not re-checked for CR-002); N-12/N-13 re-acceptance by E.
- **Author evidence only, independent E acceptance pending:** ABI-04/05/07, VAL-01…05/07/08, CAN-01/03/04/05,
  ID-01…05/09, TMP-01/04/05/07/08/09/11, LC-01/02/04/05, REC-04/06. QA independently established only ABI-01/02/03
  (executed, W and L) and the close-wait behaviour.

## Preserved obligations
Final mechanism acceptance must review the **completed** #64 candidate (after the NOT RUN/PARTIAL cases) independently;
combined-head 1.5.0 acceptance (#71) and N-12/N-13 re-acceptance by E stay mandatory; no engine activation before them.
This review does not mark CR-002, #64 or the 1.5.0 transition accepted.
