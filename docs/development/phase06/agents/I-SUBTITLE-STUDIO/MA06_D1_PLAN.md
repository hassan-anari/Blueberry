# PH06-SS-I03 D — combined MA-06 D1 run (prepared, consumer side)

Owner of the run: Media (PR #101, `phase06-ma-i01.yml`, job "MA-06 producer -> consumer handoff"). PR #93 does not push to
PR #101 and keeps no consumer patch there. This file is the consumer's preparation: the exact pins, the expected outcome
of every MA-06 check on this candidate, and the one blocker that stops the run today.

## Pins

| Side | Identity |
|---|---|
| Consumer (Studio, PR #93) | `5981aa85a83b4204b25386dc88c6f8d6c37486e5` (`STUDIO_HEAD`) |
| Producer (Media, PR #101) | the final Media checkpoint that is forward-integrated onto the promoted Shared UX foundation `d41a7017` (see Blocker); last Media head `7772735432c46154c7cc86cd4af7558ab508cc21` (candidate `44994093`) is NOT yet compatible |
| Shared contract | PR #115 head `0f2baeff37d6785d6c0613b9a8a89e61d67e0095` (`TRANSCRIPT_REF.md`, fixtures vendored verbatim in `tests/subtitle_studio/fixtures/transcript_pr115`, git blob ids in `GIT_BLOBS`) |
| Studio packages | accepted `bb.subtitle` 1.1.0 / `bb.tpl.core` 1.0.0 / `font.base` 1.0.0 recovered from preservation artifact 16431312166 (inner 16424446582), unchanged |

## Change to make in the producer's workflow (one line, two places)

`.github/workflows/phase06-ma-i01.yml`: `STUDIO_HEAD: <I03 candidate>` in the `ma06-kit` job and in the MA-06 step.
Nothing else: no consumer patch, `tools/ci/ma06_merge.py` unchanged.

## Blocker (producer side, measured 2026-12-11)

`tools/ci/ma06_merge.py` on Media `7772735` + this candidate stops at "unexpected conflict block" in `src/ui/bb_shell.c`
(three blocks where Media's side is empty and the Studio side carries the promoted foundation's Calendar W03-A /
selftest lines) and `tests/ui/test_ui_router.c`. Cause: PR #93 is now forward-integrated onto `d41a7017` (IB-4/IB-5), PR #101
is not. Forward-integrating `d41a7017` into Media `7772735` conflicts in `src/ui/bb_shell.c`, `src/ui/bb_shell_jobs.c`,
`tests/ui/test_ui_router.c` and the i18n catalogs: that is Media's forward integration (the same IB-4/IB-5 step), not
resolved here. Once Media publishes that checkpoint, the run above needs only the `STUDIO_HEAD` pin.

## Expected MA-06 outcome on the I03 candidate (from the Studio's own executed equivalents)

| MA-06 check | Before (44c3b108 / 82f1c41e) | Expected now | Studio evidence in `ss_studio_ui` |
|---|---|---|---|
| H03, H04a–d, H04f, H05, H05a (shared) | PASS | PASS | U150–U155 |
| H04e transcript reuse (CF-1 / IB-1) | FINDING | PASS: the project references the Media document (`transcript_ref.parts[0]`), documents +1 (the project only), `transcript_doc_id` = the Media document | U156, U157 |
| H05b idempotent re-import (CF-2 / IB-2) | FINDING | PASS: the same handoff reopens the same project, nothing written, overrides and edits kept | U158 |
| H05c (shared) | PASS | PASS | U154, U158 |
| H06a long transcript via handoff (CF-3a / IB-3) | FINDING (prefix project 1991 of 4872) | PASS: `BBF_E_UNSUPPORTED` `ss.reason.long_gated`, nothing written, no prefix project | U162 |
| H06b long transcript via file import (CF-3b) | FINDING (D-SS-02 parts) | PASS: refused `long_gated` with nothing written (one transcript document only; the D-SS-02 parts writer is removed) | U160, U161 |
| H06c producer parts intact (shared) | PASS | PASS (the Studio never writes a transcript of Media's) | U153, U159b/d |

Long-transcript completeness (verification only; editing stays GATED until combined acceptance): `bb_ss_ref_from_documents`
+ `bb_ss_verify_ref` over the producer's parts in time order verify every part (R0..R12) and report the reassembled word
count and compose digest; `bb_ss_import_ref` verifies the whole reference and then refuses it (`long_gated`) with nothing
written (U163–U165 on a six-part Media-shaped fixture). Media's current part writer (write-ahead + cleanup,
`parts_set_sha256`) is not yet the TRANSCRIPT_REF.md section 2 single-transaction form; that is a producer obligation of
the contract candidate and does not change the consumer's verification.
