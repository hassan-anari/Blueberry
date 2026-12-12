# Proposal to Content Domain I02 — long transcripts as range parts (Media D5)

Status: **proposal for Content Domain decision — still a proposal, NOT an admitted convention.** Implemented
engineering-only behind `BB_ENG_MEDIA_WORKFLOW` (PR #101, PH06-MA-I02; validated further in PH06-MA-I02-CONT B). Nothing
is admitted by Media. No limit, schema, entity kind or migration is changed; no competing migration exists.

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
* Write order (CONT-B): every part body is built and size-checked first; the part document ids are generated, and the
  **part list, a part-set id and a set digest are written to the job record (state `pending`) before the first part
  document is created**; the documents are then created under exactly those ids; the record becomes `complete` after
  the last one. A transcript is read or handed off only from a `complete` set.
* Incomplete writes (CONT-B): a storage error mid-way removes the parts written so far at once (explicit cleanup) and the
  record says `cleaned`; a killed process leaves the record `pending`. On restart, `bb_ma_transcripts_reconcile_all`
  checks every `pending` set: all listed parts present with their recorded digests and the reassembled whole verifies →
  `complete` (the interrupted job is marked succeeded, "recovered"); otherwise the listed parts that exist with their
  recorded digest are deleted (`bbf_entity_delete` at their head) and the set is `cleaned`. A listed id holding another
  body is reported (`BBF_E_VERIFY`) and never deleted. The user retries explicitly (a new job, a new set).

## Linkage (today: local Media record)
The media job record (`media.job.<id>`, workspace setting) carries
`transcript_parts: [{doc_id, sha256, start_us, end_us, words, segments}]`, `transcript_sha256` (SHA-256 of the whole
body as printed by cJSON), `transcript_words`, `transcript_range_us`, and since CONT-B `parts_set_id` (UUID),
`parts_state` (`pending` | `complete` | `cleaned`) and `parts_set_sha256` = SHA-256 of
`"bb.ma.parts.v0\n" + set_id + "\n" + transcript_id + "\n" + N + "\n"` + per part
`"doc_id sha256 start_us end_us words segments\n"` + `transcript_sha256 + "\n"` (the set-level digest: the list itself —
ids, order, per-part digests, ranges and counts — cannot be changed without detection). Records written before I02
have no part list and keep meaning "one document"; I02-CP records without `parts_state` read as `complete` when they
have a whole digest, else `pending`.

Reading (`bb_ma_transcript_load`) reassembles and verifies: every part exists, is a transcript.v1 body, has the recorded
body digest, the job's transcript/asset identity, a contiguous range; total words equal the record; ids unique; start
order kept; the reassembled body's digest equals `transcript_sha256`. Any difference → `BBF_E_VERIFY` (tested by editing
a part). The Subtitle Studio handoff file is the reassembled whole transcript.

Consumers (CONT-B): `bb_ma_transcripts_grouped(content_id)` lists the content item's transcript documents grouped by
`transcript_id`, parts ordered by `source.range_us.start_us` (the presentation proposed in decision 3).

## Decision requested from Content Domain
1. Accept range parts as the durable representation of a long transcript, **or** name the alternative (e.g. an
   admitted part-set member in a future schema version, a typed reference from the content revision listing the parts,
   or a raised effective limit within the 1 MiB ceiling through your own change process).
2. Where the part list should live if not in the Media job record (Media follows your choice; the record fields map 1:1).
3. How consumers listing a content item's documents should present parts (Media proposes: group by `transcript_id`,
   order by `source.range_us.start_us`).

### Precise proposed contract change (for Content Domain I02; Media does not make it)
* `domain.v1` `document` (doc_kind `transcript`), documentation only: "a transcript whose body exceeds
  `entity.snapshot_max_bytes` MAY be stored as range parts: N documents with the same `content_id` and body
  `transcript_id`, each a complete `blueberry.transcript.v1` body over a contiguous `source.range_us`, split at segment
  boundaries, ids unique across parts". No schema keyword change (every part already validates), no limit change.
* Part-set membership, **one** of: (a) Media's job record as today (local; no contract change; other producers would need
  their own); (b) a new optional `document` data member `part_of: {set_id, index, count, set_sha256}` — a domain.v1
  schema change owned by Content Domain (Media would write it at create time and drop the record list); (c) a
  `transcript_set` listing on the content revision. Media recommends **(b)**: self-describing parts, a consumer needs
  no Media record, and the write-ahead `pending` list stays a producer-local recovery aid.
* Until decided: parts stay behind `BB_ENG_MEDIA_WORKFLOW`, are labelled a proposal here and in HANDOFF.md, and no other
  component is asked to read them (the Studio refuses long transcripts explicitly, see HANDOFF.md MA-06).

## Evidence
* `ma_core_test` M09 (Linux + Windows): 24 000-word / 3.2 MB transcript → 13 parts, each ≤ 262 144 bytes, contiguous,
  no word lost; record round-trip; reopen + reassembly byte-identical; handoff identical; one removed word in a part →
  VERIFY; oversize single segment refused with nothing stored; records without parts still load.
* `ma_core_test` M10 (CONT-B): killed after 3 of N part writes → record `pending` with the full list + set id + set
  digest already durable, 3 parts present, load refused (`BBF_E_STATE`); reconcile reports 3/N and changes nothing;
  cleanup deletes exactly those 3, record `cleaned`, job failed with the reason; a storage error mid-way cleans inline;
  every part written but the record still `pending` → restart (`jobs_recover` + `reconcile_all`) completes the set,
  job `succeeded` ("recovered"), reassembly byte-identical; reordered list or moved word counts → set digest
  `BBF_E_VERIFY`; a listed id with another body → `BBF_E_VERIFY`, never deleted; two transcripts on one content item →
  two groups, parts in range order.
* `ma_func` F09 (Windows, real engines): 60-minute recording transcribed, stored as parts, reopened, reassembled,
  exported; the long handoff validates against `transcript.v1.json`.
