# PH06-SS-I04 — combined MA-06 D1 run on the ADMITTED transcript contract (consumer checkpoint)

Owner of the run: Media (PR #101 / #118, `phase06-ma-i01.yml`, job "MA-06 producer -> consumer handoff"). PR #93 does not
push to the Media branches and keeps no consumer patch there. Not executed here.

## Final compatible Subtitle checkpoint

| Side | Identity |
|---|---|
| Consumer (Studio, PR #93) | **`c711c85f8411a8ba29bded39f216017c6fab715d`** (`STUDIO_HEAD`); forward-integrated onto the promoted `phase03/integration` `d64b27b4` |
| Shared contract | ADMITTED PR #115 executable `e76354bfa2bb93b651224072f1a025902db294aa` (owner decision #79 7618496309); fixtures vendored verbatim, git blobs in `tests/subtitle_studio/fixtures/transcript_pr115/GIT_BLOBS` |
| Producer (Media) | the Media checkpoint that (a) adopts the admitted contract (#118 adoption items 8–10: `commitment` written in the parts' transaction, R0c/R12d/R13/R14, P1–P3, fixtures re-vendored) and (b) is forward-integrated onto `d64b27b4`. Media #118 head `b906f16e` does neither yet |
| Studio packages | unchanged: `bb.subtitle` 1.1.0 / `bb.tpl.core` 1.0.0 / `font.base` 1.0.0 (preservation artifact 16431312166) |

Change in the producer's workflow: `STUDIO_HEAD: c711c85f8411a8ba29bded39f216017c6fab715d` in the `ma06-kit` job and the MA-06 step. Nothing else.

## Consumer entry points (final)

* `bb_ss_import_transcript(content_id, transcript_doc_id)`: a Media **whole-source** single document (`source.range_us`
  null, Media's output for a whole-source transcription that fits one document). Commitment `{whole_source, null, 1}`
  is the truth for that shape; R0a..R14 are verified before anything is written.
* `bb_ss_import_ref(transcript_ref_json)`: Media's own `transcript_ref` **verbatim** (commitment included) — required for
  a requested range and for every multi-part set. One part: the project references it (commitment copied JCS-identical).
  More than one part: verified R0a..R14, then refused `long_gated`, nothing written (editing gated).
* A ranged single document handed off by id is refused `ss.reason.ref_required` (whole source vs requested range is the
  producer's statement, never guessed).

## What the combined run must show (and the Studio's own executed equivalent on `c711c85f8411a8ba29bded39f216017c6fab715d`)

| Combined requirement | MA-06 check | Studio evidence (`ss_studio_ui`, real storage) |
|---|---|---|
| Complete source identity | H04a–d, H04e (project references the Media document, no copy), H04f | U150–U153, U156, U181, U182 |
| No duplicate imports | H05b, H05c | U158, U167, U187, U187b; foreign copy refused R14 (U159a) |
| Exact timing | H04a (absolute start/end equal) | U151, U186 (requested range at 5.0 s, edit +12 345 µs exact, source unchanged) |
| Override preservation | H05, H05a | U154, U155, U157, U186, U187 |
| Refusal of incomplete references | H06a/H06b (gated, nothing written), H06c (Media ref still verifies) **plus** — new for the admitted contract — Media's ref truncated with its commitment kept (expect `incomplete_set` R13a) and re-committed (expect `unreferenced_part` R14), both through `bb_ss_import_ref`, nothing written | U162, U164, U176/U176b, U177/U177b, U178, U179 |

The last row's two new probes belong in Media's `ma_ss_handoff` (Media-owned); the Studio entry is `bb_ss_import_ref`.

## Measured blocker (2026-12-11, `tools/ci/ma06_merge.py` on Media `b906f16e` + Studio `c711c85f`)

`ma06_merge.py` resolves the i18n catalogs, `bb_router.c`, `bb_shell_jobs.c`, `bb_shell_priv.h`, `test_ui_content_bounds.c`
and `test_ui_router.c`, and stops at "unexpected conflict block" in `src/ui/bb_shell.c`: three blocks where Media's
`#ifdef BB_ENG_MEDIA_WORKFLOW` header / header-actions / selftest lines meet the promoted foundation's Calendar W03-A
and selftest lines that PR #93 carries. Cause: Media is not forward-integrated onto the promoted foundation (`d41a7017`,
now `d64b27b4`). Media-owned, as in I03. Until Media adopts the commitment, its references fail R0c in the Studio
(correctly, nothing written).

---

# (historical) PH06-SS-I03 D — combined MA-06 D1 run (prepared, consumer side)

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
