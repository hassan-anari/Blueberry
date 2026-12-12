# PH06-MA-I03: producer findings P1–P3, post-commit pin recovery, pending contract gates

| | |
|---|---|
| Final status | **MEDIA-I03-IMPLEMENTATION-COMPLETE-PENDING-FINAL-CONTRACT** |
| Tested executable | `edc2628657a751de2946b13839c526cb28440215` (PR #118, Draft, DO NOT MERGE). This record changes docs only, is marked `[skip ci]`, and reruns no CI |
| Owner decision | Issue #79 comment 7616874958, item 3: the shared transcript-reference direction is approved. Formal transcript admission stays conditional on four items: closing B-1, deterministic rule precedence, complete-part-set verification, and updated independent conformance evidence. Contract changes go through PR #115 only. The five candidate files are **not** pinned here |
| Source of P1–P3 | Independent FINAL-MEDIA-WORKFLOW-FUNCTIONAL-AND-DESIGN-VERDICT for candidate `44994093`, run `48684191228`. It was delivered in the independent QA report and is not in the repository; the finding text below is as quoted by the owner. The same review confirmed the following as correct: unique sequential ids, monotonic non-overlapping words, segment containment, joined segment text, absolute timestamps, schema validity |

Legend: **CLOSED (verified)** means proven by a test or CI run named in the row. **PENDING** means work or a decision is still owed; the row names whose.

## 1. Producer findings

### P1 — unknown confidence
> `confidence` is null on 100% of words and segments, yet `low_confidence_threshold: 0.5` is emitted. Null must mean unknown, never low.

| Part | Disposition | Evidence |
|---|---|---|
| The producer never synthesises a confidence | **CLOSED (verified)**. `engines/asr/src/transcript.rs` writes `"confidence": null` for every word and segment, because tinyasr computes none. Media's transcript check (`bb_media_core.c` ~l.499) accepts only `null` or a number in 0..1, and passes values through unchanged | ma_func F03 (146/146 `confidence: null` kept), F09a (60-minute recording), run 48755713484 |
| No Media code reads a null confidence as low | **CLOSED (verified, producer scope)**. No Media source compares `confidence` with `low_confidence_threshold`; the only Media use of the threshold is the R8 shared-header equality in `bb_media_tref.c` | source audit of `src/ui/bb_media*.c` at `edc26286` |
| `low_confidence_threshold: 0.5` emitted on a transcript whose confidences are all null | **PENDING (contract, PR #115)**. `transcript.v1.json` (identical on #115 `ae315eb9`) requires the member and allows only a number. The engine therefore cannot omit it or null it without a schema change. I03 makes no contract change, as instructed. Proposed for #115: state normatively that `confidence: null` = unknown, never below any threshold; and either make the threshold nullable, or say it applies only to non-null confidences | — |
| Consumers treat null as unknown | **PENDING (consumers)**. This is Subtitle/Studio's obligation (PR #93) once the #115 wording is final. Not patched here | — |

### P2 — timing quality and clamps
> `word_timing: "native"`, but about half the words are exactly 40 ms (71/146, 2427/4872), and 22 are clamped at exactly 1.000 s. Declare the timing quality and the clamps.

The instruction requires the actual timing provenance to be verified, not just the label changed. I03 changes **no label and no timing**. Here is what the pinned source shows.

| Part | Disposition | Evidence |
|---|---|---|
| Where the times come from | **VERIFIED in source** (tinyasr pinned at `70dc7786290e6481693242ab9f296b6e446576e1`, `src/text.rs` `spans()`). Word times are **not acoustic word alignments**. They are derived from the transducer's emission frames, moved back by a fixed lag `LAG = 0.32 s` (measured on FLEURS) and quantised to a **40 ms frame grid**. A word's start is clamped to no earlier than the previous word's end (`from`), and its end is its last emission + 40 ms − lag, with `b ≥ a + 1` frame. Unvoiced frames at both ends are then trimmed by VAD, down to a one-frame minimum. Gaps of ≤ 3 frames (120 ms) are closed, so the previous word's end is extended to the next start. Blueberry's engine (`engines/asr/src/engine.rs`) adds the window offset in exact µs and rounds to whole ms. `transcript.rs` raises a start to the previous start at window seams (`clamped_start`) and an end to its start (`clamped_end`), and logs both counts | source at the pins above |
| The ~50% words of exactly 40 ms | **EXPLAINED (verified mechanism)**. Exactly 40 ms is the one-frame minimum span: the result for a single emission frame, or after VAD trimming reaches the floor. It is a quantisation floor, not a measured duration | `text.rs` `b = b.max(a + 1)` and the trim loops |
| The 22 words at exactly 1.000 s | **PENDING (not verified)**. No explicit 1.000 s cap exists in the pinned tinyasr `text.rs`/`session.rs`/`file.rs` or in Blueberry's engine/Media code; the Blueberry engine states it never clamps times (PH06-H02 F1). The cause has not been located. Candidate mechanisms are a decoder piece/window limit or the lag/start-at-previous-end rule spanning a pause. An instrumented run must reproduce the 22 on the real recording with the per-word emission frames before any declaration is made | owner: ASR (H-ASR) |
| Declaring timing quality | **PENDING (contract, PR #115, then ASR engine)**. The `engine.word_timing` enum is `none | native | ctc_aggregated | token`. None of these says "emission-derived, 40 ms quantised, start = previous end". The clamp counts the engine already logs are not carried in the transcript. A truthful declaration needs a #115 schema change (for example an additive timing-quality/resolution member and clamp counts), followed by an engine change. Relabelling to an existing enum value would not be truthful, so I03 does not do it | — |
| Media preserves the times exactly | **CLOSED (verified)**. Media copies word/segment times unchanged into parts and reassembly; `transcript_sha256` is recomputed equal | ma_conformance 178/0, ma_func F09b, run 48755713484 |

### P3 — part-set provenance of the reassembled long handoff
> The reassembled long handoff has `range_us: null` and no part-set id or digest. Part-set provenance has to be expressible.

| Part | Disposition | Evidence |
|---|---|---|
| Part-set provenance is expressible | **CLOSED (verified)**. The job record and the handoff carry the exact contract `transcript_ref`: `transcript_id`, `content_id`, `digest_basis "sha256-jcs-rfc8785"`, and ordered parts `{document_id, rev 1, revision_sha256, body_sha256, range_us}`. Under #115 this ordered ref **is** the set identity; a separate set id or `parts_set_sha256` is not part of the contract (TRANSCRIPT_REF §2) and is no longer written | ma_core_test M09/M10, ma_func F09b/F09c, MA-06 H06c, run 48755713484 |
| Reassembled `range_us` | **CLOSED (verified)**. A multi-part reassembly sets `range_us = {parts[0].start_us, parts[last].end_us}` (§4). It is null only for a single part whose range is null. Real 60-minute recording: 3 parts [0, 1 478 360 000], [1 478 360 000, 2 928 464 000], [2 928 464 000, 3 593 920 000] µs | `handoff_long.transcript_ref.json`, F09b |
| Parts verified against the ref before use | **CLOSED (verified)**. `bb_media_tref.c` applies R0..R12 in contract order before any open, compose or export | cases 25/25 (fixtures) + 25/25 (real store) |
| Completeness of the set (a dropped last part is undetectable from a contiguous prefix: `missing_last_part_is_undetectable_without_end`) | **PENDING (contract, PR #115)**. This is the owner's "complete-part-set verification" condition. The producer writes the parts and the ref in one transaction, so Media never produces a prefix. A reader cannot prove completeness until #115 adds it (for example a part count or end bound in the ref). Media will adopt the final form | — |
| Deterministic rule precedence and B-1 | **PENDING (contract, PR #115)**. Media implements the current R0..R12 order exactly. Any reordering in #115 requires re-running `ma_conformance` on the regenerated fixtures | — |

## 2. Recovery when post-commit resource pinning fails or the process dies before pins exist

**Background.** Storage refuses a package pin inside an open transaction (D11-3) and commits each pin on its own. Media therefore pins the four packages a transcript was made with (runtime, media, asr, model) **after** the one transaction that commits every part plus the job record (`bb_media_core.c` ~l.787–803, `bbf_pin_add_verified`, holder `content` / `content_id`).

| Case | Behaviour at `edc26286` |
|---|---|
| A pin call fails after commit | The transcript stays committed, complete, immutable and verifiable (R0..R12 do not depend on pins). The job stays `SUCCEEDED`. The failure text `pin <package>@<version>: <reason>` is written to the job record's `message` by a separate record write. There is no rollback, because the set is already durable and correct. There is no automatic retry |
| The process dies between COMMIT and the first or a later pin | The parts, record and `transcript_ref` are durable. Zero to three of the four pins exist and nothing records the gap. A pin interrupted after its own commit but before its post-commit check lists as `"unverified"` (`bbf_storage_ext.h`). On restart Media runs **no** pin reconcile: the CONT-B pending/cleanup pass was retired for new sets, and no replacement re-pin pass was added |
| Process death **inside** the transaction | Nothing of the set exists after reopen, and the record is unchanged (ma_tx_test TX-06, 2 children) |
| Consequence of a missing pin | The record's `pins` still name the exact package identities (provenance is not lost), but those versions are not protected from removal by the package manager's GC guard. A missing package affects re-transcription or provenance re-verification, not the stored transcript or its handoff |

What is verified and what is pending:
- **CLOSED (verified):** the transaction boundary itself (no pin, document or revision on any refusal: ma_tx_test 44/0, snapshot includes `package_pin`), and pins being created on the success path (ma_func F03 "verified content pins").
- **PENDING (Media, follow-up, not in I03 scope by instruction):**
  1. An idempotent re-pin pass for `SUCCEEDED` records whose four pins are missing, or listed as `unverified`/`released`. It should run at workspace open and before any re-verification. It must be keyed by (holder `content_id`, package, version), must never touch transcript documents, and must clear the record message only when all four pins are verified.
  2. Fault tests for a failed pin and for death after commit before each pin. Neither has a test today.

## 3. Shared gates pending coordinated admission (not reruns)

| Gate | Run on `edc26286` | Status | Clears when |
|---|---|---|---|
| server-ci contract guard | 48755720950 | **FAIL, pending coordinated admission.** It refuses the 5 imported #115 candidate files, whose checksums are identical to those #115 records | #115 is formally admitted and its file identities are recorded; no independent pin on this branch (owner, #79) |
| qa-phase03-backend-validation `test_delta_is_exactly_the_pinned_files` | 48755814642 | **FAIL, pending coordinated admission.** Fails the same way as #115 run 48692187306 (49/50 pass) | QA's narrowly scoped pin update for the admitted contract (owner decision item 4). The independent QA gate is not modified here |

Unchanged CI is not rerun. The successful candidate `edc26286` and its evidence (`EVIDENCE_I03.md`; run 48755713484 and the shared runs listed there) are preserved as is.

## 4. Unchanged
No implementation change in this record, no merge, admission, activation, package re-issue, Subtitle patch, independent pin, or QA gate edit. Studio long-transcript editing stays gated until actual combined conformance (MA-06 D1 on the admission head) passes.
