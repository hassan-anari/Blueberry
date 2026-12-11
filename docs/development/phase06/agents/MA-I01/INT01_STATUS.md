# PH06-MA-INT01: Media final contract and presentation integration (status record)

Branch `ph06-ma-int01-media-final`, based on PR #118 records `b906f16e` (executable `edc26286`). Draft engineering
work; no merge, admission, activation, package issuance or QA-gate edit.

**Status: NOT READY. Blocked on coordinated inputs.**

## Done in this step (I03_DISPOSITIONS §2, owner clarification of 2026-12-11)
- `bb_ma_pins_reconcile` (`src/ui/bb_media_core.c`, declared in `bb_media.h`). It is an idempotent re-pin of the four exact
  package identities (runtime, media, asr, model) of every SUCCEEDED record that has a stored transcript. It is keyed by
  (holder `content`, content_id, package_id, version). Only an unreleased `verified` pin satisfies a key. A missing,
  released, `unverified` or `restored` key gets one `bbf_pin_add_verified`. Superseded `unverified` pins of the key are
  then released. It never touches transcript documents, revisions or the `transcript_ref`. The record `message` is
  cleared only when all four keys are verified. A second pass creates and writes nothing.
- Called at workspace open in `bb_shell_media.c`, after `bb_ma_jobs_recover` / `bb_ma_assets_recover`.
- Test-only hook `bb_ma_test_pin_fault(index, crash)` for the post-commit pin loop.
- `ma_tx_test` TX-07 runs on a real bound package registry: a refused pin at each of the 4 positions; a child killed after
  COMMIT before pin 1 and before pin 4; a child killed by storage's own `storage.pinv.after_commit` crash point, which
  leaves an `unverified` pin; plus the no-fault baseline. Each case checks: the set stays committed and verifiable, the
  re-pin creates exactly the missing pins, the compose digest and `transcript_ref` stay byte-identical, the revision
  count is unchanged, and a second reconcile changes nothing.
- Local evidence (Linux aarch64 gcc 14, Debug, `-Werror`): ma_tx_test 85/0 (`repins=8`; TX-01..TX-06 unchanged: 16/4/2).
  Under ASan+UBSan: ma_core_test 249/0, ma_conformance 178/0, ma_tx_test 85/0, no sanitizer report. CI on this branch
  is the authoritative run.

## Unchanged by instruction
- P1: null confidence stays unknown. The `low_confidence_threshold` wording waits on the final #115 contract.
- P2: timestamps are preserved exactly; no relabel. The 22 words at 1.000 s stay a targeted ASR (H-ASR) obligation.
  Timing-quality metadata waits on the final #115 contract.
- The package identities in `pins.json` and the I03 evidence (`EVIDENCE_I03.md`, run 48755713484) are untouched.

## Pending (blocking READY-FOR-MEDIA-FINAL-COMBINED-ACCEPTANCE)
1. #115 final contract and the owner's recorded admission on #79: B-1, deterministic R11/R12 precedence, and the
   authoritative complete-part-set verification (P3). Media adopts them verbatim, then reruns ma_conformance on the
   regenerated fixtures. The server-ci contract guard and the QA pin test stay failing until then; neither is waived.
2. #117 delivery: its Windows run green, then merge onto this branch with no functional reversion.
3. Forward-integration of the promoted `phase03/integration`, then the combined MA-06 D1 run on #93's compatible
   checkpoint and the real 60-minute run.
