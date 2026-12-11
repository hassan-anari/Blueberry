# PH07-PUB-I01 / I02 — contract proposals (NOT ADMITTED)

These are proposals for the next coordinated contract change. Nothing here changes `contracts/v1/**`, a public header
or a native contract version. The implementation uses only admitted functions and records; where a proposal is not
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
  - A synchronisable write whose data names a local-only id, and a link while any never-synchronised live entity names
    one, are refused (`publication_local_dependency`; the link stays local, nothing queued). Nothing synchronised can
    dangle on another device.
  - Proven by `test_pub_boundary` PB-B1 01-06: link after local drafts and exports, restart before link,
    pause/resume and logout/resume, a held pre-I02 op, dependency refusal (EN/FA reason), and schema immutability. The
    push carries no draft or asset id and no `publication_draft.v1` body. Admitted content, documents and assets are
    still pushed.
- Uniqueness (QA-M1): at most ONE live draft per content item for every new write. The check runs in storage inside the
  write transaction (`BEGIN IMMEDIATE` holds the workspace write lock), so a second handle or process cannot interleave
  between check and insert. The loser gets `publication_draft_exists` (`BBF_E_CONFLICT`, nothing written). Proven with
  two handles and with two processes started together (PB-M1 race).
- Duplicate resolution: drafts that existed before I02 or arrived through a path the write check does not cover
  (remote/adopt revisions) are never merged or removed silently. The composer lists them (`pub.ro.multiple` → `pub.dup.*`,
  at most `BB_PUB_DUP_MAX` = 16) and the user keeps one. `bb_pub_draft_resolve` deletes every other draft at its exact
  `(rev, sha256)` in ONE transaction. If a draft changed or appeared after the list was shown, the whole resolution is
  refused (`BBF_E_CONFLICT`). Deleted drafts keep their revisions in storage history (tombstone, no purge).
- Recovery: a refused or failed write leaves the head unchanged; the autosave recovery and stale-autosave refusal of
  PUB-T10 are unchanged.
- Cross-device: none until admission. A draft exists only in the workspace database of the device that wrote it.
  Linking that workspace does not carry it, and another device of the same account never sees it. Once linked, it
  stays on this device, read-only.
- Admission work: add `schemas/native/publication_draft.v1.json`, reader/writer profile, CI parity, server validation,
  a migration for local-only drafts at link (upload as admitted, or keep local by explicit choice), and decide whether
  a publication draft becomes its own EntityKind or stays a `document`. The storage uniqueness rule then needs a
  server-side equivalent (remote/adopt revisions bypass the local write check).

## PUB-CR-02 — asset entity ↔ local asset registry binding (NOT ADMITTED)

- Need: "select an existing content asset or verified export" requires knowing which local file an `asset` entity
  (fingerprint only, never a path) corresponds to on this device. `bbf_storage_ext.h` v1.1.0 has the registry
  (`bbf_asset_register/check/get_json`, path + SHA-256) but no list and no defined link to `asset` entities.
- Current use: the composer's "Attach export file" registers the file (`bbf_asset_register`) and creates the `asset`
  entity with the SAME id (caller-chosen id of `bbf_entity_create`) and the registry fingerprint. Verification reads
  the registry record with the asset's id and requires registry `sha256` == `AssetData.sha256`, then re-hashes the file
  (`bbf_asset_check deep=1`). An asset without a local record is shown "Not on this device"; a differing fingerprint
  "Different file". No new function, no schema change.
- Ownership (PH07-PUB-I02, QA-B2): `bb_pub_attach_export` alone creates the binding. In ONE storage transaction
  (`bbf_tx_begin`/`bbf_tx_commit`; storage joins it with savepoints) it checks that the content item is live and in
  scope, registers the file (`bbf_asset_register`), and creates the `asset` entity with the registry id. Either both
  rows exist or neither does, also on an injected failure at any write boundary, a process crash at any boundary,
  and disk full through the fault VFS (PB-B2). Storage repeats the binding check on create (`publication_asset_binding`:
  the registry row with that id must have the same workspace, brand, content and `sha256`).
- Refusals before anything is written, at the service AND in storage: content unknown (`NOT_FOUND`), of another brand
  (`FORBIDDEN`), deleted (`STATE`, `publication_content_deleted`; this closes the QA service-API gap), invalid id
  (`ARG`), linked workspace (`FORBIDDEN` write gate / storage `publication_local_only`).
- Uniqueness and duplicates: registration with a content id is idempotent. The same file (workspace, brand, content,
  kind, path as given, SHA-256 just computed) answers the id of its existing record, and attach reports
  `out_existing = 1` and writes nothing new. A changed file (other SHA-256) is a new asset. If the earlier record's
  entity was deleted, a new record is made; ids are never reused. A NULL content id keeps the v1.1.0 behaviour (a new
  record per call).
- Orphan recovery: an attach after I02 never leaves a registry row without its entity. A row that an interrupted
  pre-I02 attach left behind is adopted by the next attach of the same file: its id gets its entity. It is never
  deleted or duplicated. User media files are never written, moved or deleted.
- Sync exclusion: an `asset` whose id has a device-local registry row in the same workspace is local-only, with the
  same link, push, claim, write and dependency rules as PUB-CR-01. Admitted assets never match, because their registry
  ids are storage-generated. Registry rows are never deleted, so the classification is stable.
- Cross-device: none. The registry (path, size, mtime, SHA-256) is device-local by design, and the entity never leaves
  the device until admission. On another device an asset would show "Not on this device". Relink across devices is
  still undefined. `bbf_asset_relink` exists for this device only and the composer does not offer it.
- Limitations: an orphan row of a file that is never re-attached (or changed since) stays invisible, because no
  admitted API lists registry rows by content. The same file reached through a different path string is a separate
  record (paths are not canonicalised). The idempotent answer for a non-NULL content id is a behaviour change of the admitted
  v1.1.0 `bbf_asset_register` (same signature, same records); it goes into the same contract change.
- Admission work: state the identical-id binding (or a typed reference) and its local-only status in the storage
  contract, add a scoped registry list by content (and an explicit remove for an unattached orphan), and define relink
  and verification across devices.

## Not proposed here (Phase 07 gates)

Server publication records, approval requests (W-5), account connection, upload intents, scheduler and first comment
remain behind DD-011 / BE-009 / SOC-01 gates.
