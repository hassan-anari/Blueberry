# PH06-SS-I02 — long transcripts and the Studio project: shared storage decision proposal (D-SS-02)

Status: **PROPOSED, pending formal admission together with D-SS-01** (Content Domain I02 coordinated contract change).
Nothing is admitted here: no schema file, no registry entry, no limit and no migration is added or changed. The
representation below runs only in the engineering configuration `BB_ENG_SUBTITLE_STUDIO=ON` (default OFF) and is
written only to scratch/test workspaces.

Inputs reviewed: Media `TRANSCRIPT_PARTS_PROPOSAL.md` (PR #101, `docs/development/phase06/agents/MA-I01/`),
`PERSISTENCE_DECISION.md` (D-SS-01), `limits.v1.json` `entity.snapshot_max_bytes` (262 144 B default, 1 MiB ceiling),
domain.v1 `document`, transcript.v1, operations.v1 `SubtitleComposeInput`.

## 1. Problem (Subtitle side)
D-SS-01 option A stores the whole `SubtitleComposeInput` (edited transcript + style + overrides) as ONE `subtitle_doc`
document. A transcript beyond ~20 minutes of speech exceeds the 256 KiB entity limit, so a long project could not be
saved, and (before I02) the Studio mirror silently stopped at 2 000 words.

## 2. One shared representation for both producers (Media) and the consumer (Studio)
Both sides use the **same range-part shape Media proposed** — no second, competing representation:

| | Fits in one entity | Larger |
|---|---|---|
| Transcript (Media output, Studio source copy) | one `document` `doc_kind transcript`, schema `blueberry.transcript.v1` (unchanged) | N `document`s, each a complete `blueberry.transcript.v1` body: same `transcript_id`, `content_id`, `source.asset_id/asset_sha256`, `language`, `engine`; whole segments; contiguous `source.range_us`; ids unchanged; size planned before any write; > 64 parts or one oversize segment → refused, nothing stored |
| Studio project | one `document` `doc_kind subtitle_doc`, schema `blueberry.subtitle_compose_request.v1` (D-SS-01 A, unchanged) | the project's **edited transcript as range parts** (exactly the shape above, bound to the project's content item) **+ one `subtitle_doc` "manifest"** with schema `blueberry.subtitle_project.v1` (= D-SS-01 option B's name): the compose input **without** the transcript body, plus `transcript_id`, `transcript_sha256` (JCS of the whole), `transcript_range_us`, `compose_schema`, and `transcript_parts: [{doc_id, rev, body_sha256, start_us, end_us, words, segments}]` |

Why the manifest names each part's **revision and body digest**: the reopen must prove that the parts are exactly the
ones the project saved (another writer, a sync or an edit of one part is detected), and the next save must use exact
bases for every part.

## 3. Behaviour implemented behind the engineering flag (Studio, `src/ui/bb_subtitle.c`)
- **Import**: content item (unless it already exists: Media handoff / transcript naming a live content item),
  asset registration (file imports only), source transcript document(s), project document(s) are written in **one
  storage transaction** (`bbf_tx_begin/commit`); any failure rolls everything back and the Studio reads the rollback
  back (`import_rollback`: 1 verified, -1 not verified).
- **Save**: verified pins first (they commit on their own by design, D11-3), then every part (`bbf_entity_update` against
  its exact `(rev, sha256)`, `bbf_entity_create` for new parts, `bbf_entity_delete` against its exact base for surplus
  parts) and the manifest (exact base) in **one transaction**; a failed save releases the pins it added and reads the
  pin list back (`pins_released_verified`).
- **Reopen**: every part read, its revision and `body_sha256` compared with the manifest, the same `transcript_id`,
  contiguous ranges, start order, then the reassembled transcript's JCS digest compared with `transcript_sha256` →
  any difference **`BBF_E_VERIFY`, nothing opened** (never a partial transcript).
- A project that once needed parts stays in parts form (no silent conversion back).
- The mirror holds every word (grown on demand up to transcript.v1 `maxItems`); undo keeps at most 64 steps or 48 MiB.

Evidence: `ss_studio_ui` U160–U165 (6 000-word transcript, 4 project parts, every stored document ≤ 262 144 bytes,
edit + override saved against exact bases, reopen byte-equal transcript/semantic/digest, one tampered part → VERIFY).

## 4. Decisions requested (finite; owner / Content Domain I02)
| # | Decision | Recommendation |
|---|---|---|
| D-SS-02a | Admit range parts as the durable form of a long transcript (Media proposal item 1) | **Accept** — both workstreams already use the identical shape |
| D-SS-02b | Where the part list lives | Studio: in the project manifest (above). Media: in its job record today; **recommend** Content Domain moves Media's list into a typed reference of the content revision when it defines one, with the same fields |
| D-SS-02c | Admit `blueberry.subtitle_project.v1` as the large-project form of `subtitle_doc` (D-SS-01 option B name) **or** raise `snapshot_max_bytes` for `subtitle_doc` within the 1 MiB ceiling through the Content Domain change process | **Option B schema** (a raised limit still fails at ~80 minutes) |
| D-SS-02d | Presentation of parts in content listings (Media proposal item 3) | group by `transcript_id`, order by `source.range_us.start_us`; the Studio lists only `subtitle_doc` documents |

Until admitted: engineering flag only, labelled; no migration; data written by engineering builds is test data.

## 5. Media handoff (MA-06) — consumer entry
`bb_ss_import_transcript(content_id, transcript_doc_id)`: the Media transcript document is validated by the engine's
own compose (nothing stored first) and becomes a project **of the same content item**: word ids, texts, absolute
`start_us/end_us`, `source` (asset id + SHA-256), `engine` pins and `transcript_id` are kept; nothing is registered
(answer to MA-06 question 3: a transcript JSON **file** import registers the file itself as `transcript_json`; a handoff
by document registers nothing — the source media identity is already in `source`). The Media document itself and every
other project are not changed (U150–U155). A transcript JSON file whose `content_id` names a live content item of the
open brand is also opened on that content item. For a long Media transcript the handoff file is the reassembled whole
(Media `bb_ma_transcript_load`), which the Studio stores as its own parts.
