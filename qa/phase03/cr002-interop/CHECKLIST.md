# CR-002 QA checklist — reconciled at FINAL-CR002-MECHANISM-VERDICT (PH03-CR002-QA02)

Candidate `097c4b96602b9e19f7b7f5933e2eeec6fc26bdaa` (docs head `1a3c8bf`). QA01 items (at `27d2693`) with final
disposition. **M** = mechanism acceptance (decided here); **D** = deferred to combined Native 1.5.0 integration (#71).

## Owner decisions / acknowledgements (issue #71, D-CR002-QA01-01…07)
- [x] M — Trust gate 112 B, seven members, approved (D-01).
- [x] M — ID-10a tested (forged / foreign / stale refused, `t_authority`); ID-10b accepted limitation (D-04).
- [x] M — CAN-06a enforced and tested; CAN-06b restated as module obligation + limitation (D-04).
- [x] M — F-Q4-1 hardened (generation-unique opaque `module_ctx`; stale → `BBF_E_STATE`), not waived (D-04).
- [x] M — Quarantine refuses new acquisitions/list/inventory/file opens; held resources drain and release (D-05).

## Coordinated 1.5.0 step — all **D**
- [ ] D — One 1.5.0 step with CR-002 + OD-10; rewritten history (R-1).
- [ ] D — Five version assertions (R-2).
- [ ] D — QA-ABI-06 split + ABI-06b (G-1, D-02).
- [ ] D — Authoritative layout CT_ASSERTs incl. gate offsets 56…104 and OD-10 72→120 / 248 (G-2, D-01/D-02).
- [ ] D — OD-10 old-size semantics and negotiation table.
- [ ] D — Backend guard exact allowlist + digests (re-verify at combined head), pin union, #55/#74 reconciliation.
- [ ] D — contracts-v1, phase03-build, Linux jobs green on the exact combined head; merge-tree identity recorded.

## N-12 / lifecycle
- [x] M — Deterministic close-wait check: QA probe PASS on `097c4b9` W+L (author `t_close` also covers re-entrant /
      concurrent close). Adoption of the probe into the product suite (G-3): **D** (recommended, not a mechanism gate).
- [ ] D — N-12 / N-13 re-acceptance on the combined head; N12-C safety and liveness reported separately (G-5, D-03).
- [x] M — LC-03, LC-06, LC-07 executed (W release, W debug, L native, L ASan).

## Sanitizer exception (D-06)
- [x] M — Strict non-sanitized Linux DLL-13 control: PASS +12 288 B (job-enforced).
- [x] M — Strict Windows DLL-13 control: PASS 0 B (job-enforced).
- [x] M — ASan DLL-13 kept FAIL / INCONCLUSIVE, classified diagnostic, never a pass; 8 MiB cap diagnostic only.
- [ ] **M — BLOCKER C-1:** G-4 classifier must not classify a qa_dll STRICT / BLOCKED / OPEN result away
      (QA controls 15/17; minimal fix + self-test cases in `g4/proposed_classifier_fix.diff`).

## Previously outstanding matrix cases
- [x] M — NOT RUN at QA01, now executed on W+L: CAN-02, TMP-03, TMP-06, LC-03, LC-06, LC-07, REC-02, REC-03, REC-05.
- [x] M — PARTIAL at QA01, now complete: MX-ABI-06 host side, CAN-06 (06a), VAL-06 (asr/subtitle end to end),
      REC-01 (child process killed), TMP-10 (production library, lease paths).
- [x] M — Author-evidenced cases unchanged since QA01: executed on `097c4b9` W+L, markers verified (not re-derived).
- [ ] D — ID-06/07/08 (real-engine adoption); FIX-02/03, DIST-01…05 (combined head).

## Evidence
- [x] M — Identities, docs-only head delta, artifact digests, deliverable/evidence separation verified.
- [x] M — Wording: `3b77cfb` stubs 55 PASS + 8 SKIP, sanitizer 127 PASS + 1 classified FAIL; `097c4b9` stubs 55 + 8 SKIP,
      sanitizer 130 PASS + 1 classified FAIL.

## Non-blocking hardening (recommended, no condition)
- [ ] O-2 compare the admitting generation (not `live`) at lease publication.
- [ ] O-3 fill `bbf_asset_info` / `bbf_runtime_info` only after successful publication.
