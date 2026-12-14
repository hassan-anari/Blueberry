# PH07-PUB-I01 / I02 / INT01 / INT02 — contract proposals (NOT ADMITTED)

These are proposals for the next coordinated contract change. Nothing here changes `contracts/v1/**`, a public header
or a native contract version. PH07-PUB-INT01 keeps both proposals NOT ADMITTED; its changes are recorded inline
("INT01") and in "Exact remaining admission requirements" at the end of each proposal. The implementation uses only admitted functions and records; where a proposal is not
admitted the product behaves conservatively, as stated.

## PUB-CR-01 — `blueberry.publication_draft.v1` document body (NOT ADMITTED)

- Need: a local Instagram publication draft (format, caption, hashtags, exact media references) persisted with the
  Content Domain's revision, authority and stage mechanisms, without a second database.
- Current use (admitted carriers only): one `document` entity (`domain.v1 DocumentData`) per content item with
  `doc_kind: "caption"` (existing enum value) and `schema: "blueberry.publication_draft.v1"` (matches the existing
  `schema` pattern; the body schema itself is NOT registered in `schemas/native`).
- Body (as written by `bb_pub_draft_build`, `src/ui/bb_publish.c`):
  `{"platform":"instagram","format":"reel|image|carousel|story","caption":<string <= 2200 code points>,
  "hashtags":[<string, 1..100 code points, no whitespace / '#' / ','>, <= 30],
  "media":[{"asset_id":<uuid>,"asset_rev":<int >= 1>,"asset_sha256":<entity revision digest>,
  "file_sha256":<AssetData.sha256>}, <= 10]}`. Unknown members are preserved on update.
- Ownership (PH07-PUB-I02): the publishing service (`src/ui/bb_publish.c`) is the only writer of the draft body.
  Storage owns the boundary below; it is enforced in `bb_stg_policy.c` / `bb_stg_sync.c` / `bb_stg_outbox.c` for
  every local write, so it holds for any caller, not only the composer. Server-side `PublicationRef` (`domain.v1`,
  Phase 07 behaviour) is not created or simulated.
- Local-only classification (`bb_stg_policy.h`, `BB_STG_LOCAL_ONLY_SQL`): a `document` is a local publication draft when
  ANY of its revisions carries `data.schema == "blueberry.publication_draft.v1"`. The classification is stable: an
  update that would change a document into or out of that schema is refused (`publication_schema_immutable`).
- Sync exclusion (QA-B1): until admission no draft body, op or reference leaves the device.
  - `bb_sync_link` never queues a local-only entity (it queues every other never-acknowledged live entity as before).
  - Push (`bb_sync_push_begin`) and the Phase 02 claim (`bbf_outbox_claim`) never select an op of a local-only entity.
    An op that a pre-I02 build already queued is held: not sent, not discarded, counted in `held_ops`
    (`bb_stg_local_only_json`).
  - While the workspace is linked or paused, every local write of a local-only entity is refused
    (`publication_local_only`, `BBF_E_UNSUPPORTED`, nothing written). The composer shows drafts read-only
    (`pub.ro.linked` / `pub.ro.unknown`, fail closed).
  - A synchronisable write whose data REFERENCES a local-only id, and a link while any never-synchronised live entity
    references one, are refused (`publication_local_dependency`; the link stays local, nothing queued). Nothing
    synchronised can dangle on another device. INT01: "references" is STRUCTURAL, no longer a substring search: the
    string atoms of the reference fields of `domain.v1` and the native schemas (`asset_id`, `document_id`,
    `transcript_id`, `content_id` members at any depth, `depends_on` items, and the `id` of a RevisionRef-shaped object
    with `kind` + `rev`), compared by exact equality with a local-only id (`BB_STG_REF_TREE` / `BB_STG_REF_COND`,
    `bb_stg_policy.h`). The same UUID in free text, inside an escaped JSON string, in a non-reference member or as part
    of a longer atom is not a reference and is accepted and synchronised. A reference check that cannot run refuses
    (fail closed).
  - Proven by `test_pub_boundary` PB-B1 01-06: link after local drafts and exports, restart before link,
    pause/resume and logout/resume, a held pre-I02 op, dependency refusal (EN/FA reason), and schema immutability. The
    push carries no draft or asset id and no `publication_draft.v1` body. Admitted content, documents and assets are
    still pushed.
- Uniqueness (QA-M1): at most ONE live draft per content item for every new write. The check runs in storage inside the
  write transaction (`BEGIN IMMEDIATE` holds the workspace write lock), so a second handle or process cannot interleave
  between check and insert. The loser gets `publication_draft_exists` (`BBF_E_CONFLICT`, nothing written). Proven with
  two handles and with two processes started together (PB-M1 race).
- Duplicate resolution: drafts that existed before I02 or arrived through a path the write check does not cover
  (remote/adopt revisions) are never merged or removed silently. The composer lists them (`pub.ro.multiple` → `pub.dup.*`;
  INT01: every live draft, no cap — 40 duplicates are 40 rows, each with its own Keep control) and the user keeps one. `bb_pub_draft_resolve` deletes every other draft at its exact
  `(rev, sha256)` in ONE transaction. If a draft changed or appeared after the list was shown, the whole resolution is
  refused (`BBF_E_CONFLICT`). Deleted drafts keep their revisions in storage history (tombstone, no purge).
- Recovery: a refused or failed write leaves the head unchanged; the autosave recovery and stale-autosave refusal of
  PUB-T10 are unchanged.
- Cross-device: none until admission. A draft exists only in the workspace database of the device that wrote it.
  Linking that workspace does not carry it, and another device of the same account never sees it. Once linked, it
  stays on this device, read-only.
- Exact remaining admission requirements (PUB-CR-01 stays NOT ADMITTED; none of these is done by INT01):
  1. Register `schemas/native/publication_draft.v1.json` (the body above, including the 2,200 code-point caption,
     30 hashtags, 10 media refs and the preserve-unknown-members rule) with a reader/writer profile and contract-CI
     parity, under a coordinated native-contract minor version decided by the contract owner.
  2. Decide the carrier: stay a `document` (`doc_kind: caption`, schema-tagged) or become its own `EntityKind`; state the
     schema-immutability rule (`publication_schema_immutable`) in the storage contract either way.
  3. State the one-live-draft-per-content rule as a contract invariant AND give it a server-side equivalent, because
     remote / adopt revisions bypass the local write check; define the conflict a second device's draft produces.
  4. Define the link migration: when a workspace with local drafts is linked, upload them as admitted records or keep
     them local by an explicit user choice; until then the link refuses only on a structural reference.
  5. Admit the structural reference rule (which fields of which schemas are references) as part of the sync contract,
     so server validation and every client agree on what "a synchronised record references a local-only one" means.
  6. Owner GUI acceptance (G-OWNER) of SOC-02 / SOC-03, including the duplicate-resolution screen and mixed-direction
     hashtag rendering; independent acceptance of this branch.

## PUB-CR-02 — publication asset ownership and the local registry binding (NOT ADMITTED)

- Need: "select an existing content asset or verified export" requires knowing which local file an `asset` entity
  (fingerprint only, never a path) corresponds to on this device. `bbf_storage_ext.h` v1.1.0 has the registry
  (`bbf_asset_register/check/get_json`, path + SHA-256) but no list and no defined link to `asset` entities.
- INT01 — admitted contract restored: `bbf_asset_register` has exactly its admitted v1.1.0 semantics again: a NEW
  registry record per call, with or without a content id, duplicates included (the I02 change that answered the
  existing record for a content id is reverted). A registry row alone never makes anything publication-local, and an
  `asset` entity a caller creates with a registry id is an ordinary admitted entity (queued on link, pushed, writable
  while linked) — exactly as on the baseline. Proven by `test_pub_boundary` INT01-A and PB-B1 03.
- INT01 — explicit ownership class: an asset is PUBLICATION-OWNED only when storage recorded the marker
  `workspace_setting` `pubown/asset/<id>` = `{"owner":"publication","v":1,"content_id","sha256"}`
  (`src/storage/bb_storage_pub.h`, private). Only the dedicated publication attach (`bb_stg_pub_attach`) writes it, for
  the NEW registry row it creates, in the same transaction as that row and the entity. An UNMARKED row is never adopted,
  neither by the attach nor by the recovery scan: an admitted caller may have created it (`bbf_asset_register` with a
  content id, possibly with its own `asset` entity on that id), and adopting it would attach a local-only entity to that
  caller's id, a silent change of admitted semantics. The `pubown/` namespace is
  reserved like `authority/`: `bbf_ws_setting_set` refuses it (`FORBIDDEN`), so no caller can forge or clear a marker.
  Markers are never removed, so the classification is stable. `BB_STG_LOCAL_ONLY_SQL` / `bb_stg_local_only` read the
  marker, never the registry row.
- INT01 — the dedicated attach (`bb_stg_pub_attach`, PRIVATE storage helper, not a public API; called only by
  `bb_pub_attach_export`): the content item is checked (unknown `NOT_FOUND`, other brand `FORBIDDEN`, deleted
  `STATE`) before any file is read; the file is stat'ed, SHA-256 hashed and stat'ed again OUTSIDE the workspace write
  lock; then ONE short write transaction re-checks the content item and re-verifies the file identity (size and mtime
  equal to the hashed snapshot, which was stable across the hash) and writes, all or nothing:
  (a) the SAME file of this content already publication-owned (MARKED row; scope, content, kind, path, SHA-256; entity
  live): its id, `out_existing = 1`, nothing new; several matching marked rows answer the oldest (`created_ms`, id), so
  duplicate attach is deterministic; (b) otherwise a NEW registry row + marker + `asset` entity with the same id
  (AssetData, fingerprint only), also when an unmarked row of the same file exists: that row, its events and its sync
  state are left exactly as they are (proven by `test_pub_boundary` INT01-A2 and PB-B2 orphan disposition). A file that changed between hash and transaction is re-hashed (at most 3 attempts), then refused
  `STATE` `asset_changed` with nothing written. Injected failure at every boundary, a crash at every boundary in a
  child process and disk full leave neither row nor entity (PB-B2). Storage repeats the binding check on the entity
  create (`publication_asset_binding`).
- INT01 — recovery of pre-I02 rows (`bb_stg_pub_recovery_scan`, bounded: at most 1..256 rows per call; the composer runs
  it once per opened local workspace/brand with 32): every registry row with a content id, kind video|image, no
  marker and no record yet gets ONE private disposition (`pubown/recovery/<id>`, listed by
  `bb_stg_pub_recovery_json`) and NOTHING else: no marker, no entity, no deletion. `unowned` (an entity with its id
  bound to the same content and SHA-256 by its history, never synchronised: left exactly as it is, an ordinary admitted
  asset), `synchronised` (already acknowledged: left as is), `foreign` (an entity bound to another content/file: left as
  is), `recoverable` (no entity; file present with the recorded size/mtime: re-attaching that file mints a FRESH marked
  record, this row stays), `changed` (no entity; file differs), `unavailable` (no entity; file gone or no longer
  local). Files are only stat'ed, outside the lock; dispositions are written in one short transaction. No row, entity
  or user file is ever deleted.
- INT01 — recovery rule (why nothing is adopted): adoption would be allowed only when the scan can POSITIVELY prove
  publication origin. No stored fact does: the pre-INT01 composer attach wrote exactly a `bbf_asset_register` row and a
  `bbf_entity_create` entity with the caller-chosen registry id, byte-for-byte what an admitted caller can write, with
  no provenance (no marker, no distinct event, op origin or data member). A local publication draft referencing the
  asset is not proof either (a local-only draft may reference an admitted asset). So the proof never holds and the
  scan adopts nothing; the safe disposition is "recorded, untouched". Consequence (INT01): an asset entity a pre-INT01
  build (unadmitted I02 draft branch only) created stays an admitted asset. INT02 narrows this for the case that can
  leak private publication data: see the next item.
- INT02 — legacy ownership boundary (explicit resolution, nothing adopted or sent silently). An `asset` entity with no
  marker and no resolution record, never acknowledged by a server, that ANY revision of a local publication draft of the
  same workspace references through a reference field (`media[].asset_id`; `BB_STG_PUB_UNRESOLVED_SQL`,
  `bb_stg_policy.h`) is UNRESOLVED: typically an I02-era attach used by an I02-era draft, but storage cannot tell it from
  an admitted caller's asset. For it:
  - `bb_sync_link` is refused as a whole (`publication_asset_unresolved: asset <id> ...`, `BBF_E_STATE`; EN/FA reason
    `sync.link_refused_publication_unresolved`); nothing is linked or queued. A deleted draft still counts (its history
    references the export).
  - The emission predicate holds its ops (push and Phase 02 claim): a workspace linked before the upgrade never sends the
    op a pre-INT01 build queued, and never discards it.
  - Nothing is adopted, deleted or changed: no marker, no entity, registry row, event, draft or file write.
  - Only the user resolves it (`bb_stg_pub_resolve_asset`, private; composer panel `pub.unres.*`): **Keep on this
    device** writes the ownership marker with `"by":"user_resolution"` (from then on local-only under every PUB-CR-01
    rule); refused `publication_asset_possibly_sent` when an op of it is `in_flight`/`unknown`/`succeeded`, and
    `publication_local_dependency` when synchronisable data references it. **Allow it to sync** records the choice and
    the asset synchronises exactly as on baseline. Both write `pubown/resolution/<id>` = `{"choice","resolved_ms"}` in
    one transaction; a second resolution, or one for an asset that is not unresolved (marked, resolved, acknowledged, or
    only mentioned in free text), is refused `publication_asset_resolved` and changes nothing.
  - Every other unmarked asset (no draft references it) keeps the admitted behaviour exactly (queued on link, pushed).
  Proven by `test_pub_boundary` INT02-L (three workspaces + composer) and negative controls NC-L1..L10.
- Sync exclusion: a publication-owned asset follows the PUB-CR-01 link / push / claim / write / dependency rules.
- Cross-device: none. The registry (path, size, mtime, SHA-256) and the marker are device-local, and a publication-owned
  entity never leaves the device until admission. On another device an asset would show "Not on this device".
- Limitations: an unmarked pre-I02 / pre-INT01 row is never adopted, so a re-attach leaves the old row beside the new
  marked one (one extra registry row per such file; no API lists or removes it yet). An entity a pre-INT01 build
  created on such a row is NOT local-only any more (see the recovery rule); when a local draft uses it, it is held until the user resolves it (INT02). The same file through a different path
  string is a separate record (paths are not canonicalised). The marker and recovery
  records live in the device-local `workspace_setting` table (no schema migration); a backup restore keeps them.
- Exact remaining admission requirements (PUB-CR-02 stays NOT ADMITTED; none of these is done by INT01):
  1. State the publication ownership class in the storage contract (who may set it, that it is permanent, that it is
     device-local) or replace the `pubown/` marker by an admitted typed field / table with a migration; reserve the
     namespace in the contract text, not only in the implementation.
  2. Admit (or replace) the identical-id binding of an `asset` entity to a registry row and the idempotency rule of the
     publication attach (marked rows only; scope, content, kind, path, SHA-256; oldest wins), and state that unmarked
     rows are never adopted (or admit a provenance record that would make adoption provable).
  3. Add a scoped registry list by content and an explicit, user-confirmed removal of an unattached orphan record
     (never of the file); define what the `recoverable` / `changed` / `unavailable` dispositions show to the user.
  4. Define relink and verification across devices, and path canonicalisation for "the same file".
  5. Decide whether publication assets synchronise (with consented upload, `object_id`) once PUB-CR-01 is admitted.
  6. The same G-OWNER and independent acceptance gates as PUB-CR-01.
  7. (INT02) Admit or replace the legacy resolution record (`pubown/resolution/<id>`), the unresolved hold and the link
     refusal; state whether the canonical emission filter reports the hold under `local_only` (EMISSION_ADOPTION.md §3).

## Not proposed here (Phase 07 gates)

Server publication records, approval requests (W-5), account connection, upload intents, scheduler and first comment
remain behind DD-011 / BE-009 / SOC-01 gates.
