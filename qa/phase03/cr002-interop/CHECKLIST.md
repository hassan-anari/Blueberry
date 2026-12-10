# Final review checklist — CR-002 decisions (PH03-CR002-QA01)

Tick only with evidence on the exact head named. Nothing here is ticked by QA as accepted.

## Owner decisions / acknowledgements
- [ ] Trust gate v1.5 = 112 B with seven members (design 88 B / four) acknowledged (REPORT Q1a).
- [ ] ID-10b in-process limitation acknowledged under Amendment C; ID-10a test added (G-6).
- [ ] CAN-06 restated as CAN-06a (enforced) / CAN-06b (module obligation + limitation) (G-6).
- [ ] F-Q4-1: stale `module_ctx` after reload — harden (generation-bound context) or waive explicitly.
- [ ] Quarantined module and new lease acquisitions: clarify whether this is "new work" (REPORT Q4 observation).

## Coordinated 1.5.0 step (combined head, one commit; RECONCILIATION_1_5_0.md)
- [ ] One version step 1.5.0 containing CR-002 + the six OD-10 members; history text rewritten (no "OD-10 not included").
- [ ] Five version assertions at 1.5.0 / minor 5 (header, native_abi_test, validate.py, test_status, qa_cr003 AB-01).
- [ ] QA-ABI-06 split into ABI-06 + ABI-06b in the same commit (G-1); original criterion text kept.
- [ ] Layout CT_ASSERTs for CR-002 and OD-10 in `native_abi_test.c` (G-2): gate 32/56/112, host_api 56/72 (56, 64),
      services 96, media 64/72, account_ops 72 → 120 (72…112), context 248.
- [ ] OD-10 old-size (72) context: actions unavailable, never called; negotiation truth table per member.
- [ ] Backend guard admits exactly the 10 CR-002 contract files with the listed SHA-256 (no patterns); pin file union.
- [ ] contracts-v1, phase03-build W release/debug/stubs, Linux sanitizer job green on the exact combined head.

## N-12 / lifecycle
- [ ] G-3 deterministic close-wait check adopted (fails on the pre-fix owner code).
- [ ] N-12 and N-13 re-acceptance by E on the combined head; N12-C reported as safety + liveness (G-5).
- [ ] LC-03, LC-06, LC-07 run (threaded runtime teardown, shutdown with leases, refresh during LOADING).

## Sanitizer exception
- [ ] DLL-13 classification rule tightened (retention flat + growth bound) and a strict non-sanitizer Linux DLL-13 run
      added (G-4); exception still reported as a classified FAIL.

## Outstanding matrix cases before mechanism acceptance
- [ ] NOT RUN: CAN-02, TMP-03, TMP-06, LC-03, LC-06, LC-07, REC-02, REC-03, REC-05.
- [ ] PARTIAL: MX-ABI-06 host side, CAN-06, VAL-06, REC-01, TMP-10.
- [ ] Independent E acceptance of the author-evidenced cases (REPORT Q5 list) on the **completed** candidate.
- [ ] Engine-specific ID-06/07/08 in their adoption tasks; FIX-02/03 and DIST-01…05 on the combined head.
