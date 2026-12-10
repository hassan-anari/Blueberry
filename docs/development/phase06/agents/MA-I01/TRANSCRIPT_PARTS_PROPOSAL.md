# Proposal to Content Domain I02 — long transcripts as range parts (Media D5)

Status: **proposal for Content Domain decision**; implemented engineering-only behind `BB_ENG_MEDIA_WORKFLOW` (PR #101,
PH06-MA-I02). Nothing is admitted by Media. No limit, schema, entity kind or migration is changed.

## Problem
`domain.v1` documents are bounded by `entity.snapshot_max_bytes` (default 262 144 bytes, `limits.v1.json`; enforced by
storage on the data JSON). An asr@1 transcript is ~19 KB per 2 minutes of speech (I01 run 48637690362: 146 words →
19 309 bytes), so recordings beyond ≈ 25 minutes produced a transcript storage refused and the job failed (I01 D5).

## Representation (uses only admitted shapes)
* A transcript that fits stays **one** `document` (`doc_kind: transcript`, `schema: blueberry.transcript.v1`) — unchanged.
* A larger one is stored as **N new `document` entities** ("range parts"), each:
  * a complete body that validates against `transcript.v1.json` `$defs/Transcript`;
  * the same `transcript_id`, `content_id`, `source.asset_id`, `source.asset_sha256`, `language`, `engine`;
  * a contiguous `source.range_us` (`start_us` of part k+1 = `end_us` of part k; part 1 starts at the whole transcript's
    range start, or 0 when the whole range is null; the last part ends at the whole range end or the last word/segment end);
  * whole segments only (a split never separates a word from its segment); word and segment ids unchanged and unique
    across parts; words keep start order across part boundaries;
  * `title` = asset name + " (k/N)";
  * exact size planning (each part's printed data is computed before anything is written and must be ≤ the limit).
* Refusals instead of loss: one segment that alone exceeds the limit, more than 64 parts, or words not grouped by
  segment → the transcript is **not stored** and the job fails with the reason. Nothing is truncated.
* Write order: every part body is built and size-checked first; then the documents are created one by one. A storage
  failure mid-way leaves the parts already written listed in the job record with no whole-transcript digest, so the
  transcript is shown as incomplete and is never handed off.

## Linkage (today: local Media record)
The media job record (`media.job.<id>`, workspace setting) carries
`transcript_parts: [{doc_id, sha256, start_us, end_us, words, segments}]`, `transcript_sha256` (SHA-256 of the whole
body as printed by cJSON), `transcript_words`, `transcript_range_us`. Records written before I02 have no part list and
keep meaning "one document".

Reading (`bb_ma_transcript_load`) reassembles and verifies: every part exists, is a transcript.v1 body, has the recorded
body digest, the job's transcript/asset identity, a contiguous range; total words equal the record; ids unique; start
order kept; the reassembled body's digest equals `transcript_sha256`. Any difference → `BBF_E_VERIFY` (tested by editing
a part). The Subtitle Studio handoff file is the reassembled whole transcript.

## Decision requested from Content Domain
1. Accept range parts as the durable representation of a long transcript, **or** name the alternative (e.g. an
   admitted part-set member in a future schema version, a typed reference from the content revision listing the parts,
   or a raised effective limit within the 1 MiB ceiling through your own change process).
2. Where the part list should live if not in the Media job record (Media follows your choice; the record fields map 1:1).
3. How consumers listing a content item's documents should present parts (Media proposes: group by `transcript_id`,
   order by `source.range_us.start_us`).

## Evidence
* `ma_core_test` M09 (Linux + Windows): 24 000-word / 3.2 MB transcript → 13 parts, each ≤ 262 144 bytes, contiguous,
  no word lost; record round-trip; reopen + reassembly byte-identical; handoff identical; one removed word in a part →
  VERIFY; oversize single segment refused with nothing stored; records without parts still load.
* `ma_func` F09 (Windows, real engines): 60-minute recording transcribed, stored as parts, reopened, reassembled,
  exported; the long handoff validates against `transcript.v1.json`.
