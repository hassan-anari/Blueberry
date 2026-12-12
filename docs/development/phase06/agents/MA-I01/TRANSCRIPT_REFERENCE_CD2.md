# CD-2 preparation — the Studio project references its transcript (PH06-MA-I02-FINAL)

Status: **prepared for the CD-2 decision; NOT admitted.** Media decides neither CD-1, CD-2 nor D-SS-01. Nothing here is
implemented in PR #101 or pushed to PR #93; no limit, schema, entity kind or migration is changed. Long-transcript Studio
editing stays **gated** until the shared representation is formally admitted.

## Why a reference, not split projects
D-SS-01 option A stores a Studio project as ONE `document` (`doc_kind subtitle_doc`) that embeds the whole transcript,
so a project is bounded by `entity.snapshot_max_bytes` (262 144 bytes ≈ 2 000 words). Two ways past the cap were on the
table: one project per range part, or (PR #93 cp2, D-SS-02 proposed) one project stored as several part documents plus a
manifest that again copies the transcript. Both make the user's ONE piece of content look like several things to keep
in sync, and both write a second copy of a transcript Media already stored (CF-1). The reference approach keeps one
project per user project and one transcript per `transcript_id`:

## Proposed shape (for CD-2; owner: PR #93 with Content Domain)
The project body keeps everything D-SS-01 has (style ref, rules, semantic options, overrides keyed by word id) but
replaces the embedded `transcript` with a reference:

```json
"transcript_ref": {
  "transcript_id": "<uuid, as in the Media transcript>",
  "content_id": "<the content item; must equal the project's content_id>",
  "documents": [ { "id": "<document id>", "rev": 1, "sha256": "<JCS sha256 of that document's body>" } ],
  "set_sha256": "<the producer's set digest when documents[] has more than one entry, else null>",
  "transcript_sha256": "<sha256 of the reassembled whole body>"
},
"edits": { "<word_id>": { "text": "…", "start_us": 0, "end_us": 0 } }
```

* `documents[]` lists the stored transcript document(s) in order: one entry for a transcript that fits; the range parts
  of CD-1 when it is admitted. The Studio resolves them on open, verifies every `sha256` and the whole
  `transcript_sha256` (`BBF_E_VERIFY`, nothing opened, on any mismatch) and reassembles the body in memory.
* User edits are stored as word-level `edits` keyed by the stable word id, beside the existing overrides; word ids,
  segment ids and absolute times of the source never change. The project document stays small whatever the length.
* Re-import is idempotent by construction: the project for (`content_id`, `transcript_id`) is found and reopened (CF-2).
  A transcript with a different body under the same `transcript_id` → `BBF_E_CONFLICT`, nothing created.
* Reuse is by construction: the Studio never writes a copy of the transcript (CF-1); the Media document stays unchanged.
* Export (SRT/ASS/VTT) and compose apply `edits` on the reassembled body, so the engine request is unchanged.

## What each owner would decide
| Decision | Owner | Question |
|---|---|---|
| CD-1 | Content Domain I02 (PR #103 / Issue #79) | may a transcript be stored as range parts, and where does the part list live (proposal: `TRANSCRIPT_PARTS_PROPOSAL.md`) |
| CD-2 | PR #93 owner with Content Domain | replace D-SS-01's embedded transcript by `transcript_ref` + word-level `edits` (this note) instead of D-SS-02 part projects |
| D-SS-01 | PR #93 owner | admitted only together with CD-2 |

## Until decided (current behaviour of the combined candidate)
* Short transcripts: the Media → Studio handoff works on PR #93 `44c3b108` with content identity, timing, provenance and
  overrides kept (`ma_ss_handoff` H03–H05a); transcript reuse (CF-1) and idempotent re-import (CF-2) are consumer findings.
* Long transcripts: Media stores and reassembles them (range parts, engineering-only); Studio editing of them is gated
  (CF-3 asks PR #93 to refuse them explicitly before anything is created).
