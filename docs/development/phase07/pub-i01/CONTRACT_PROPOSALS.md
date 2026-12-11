# PH07-PUB-I01 — contract proposals (NOT ADMITTED)

These are proposals for the next coordinated contract change. Nothing here changes `contracts/v1/**`, a public header
or a native contract version. The implementation uses only admitted functions and records; where a proposal is not
admitted the product behaves conservatively, as stated.

## PUB-CR-01 — `blueberry.publication_draft.v1` document body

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
- Boundary until admission: drafts are written only in never-linked local workspaces (`bb_pub_write_block`); linked
  workspaces show drafts read-only, so no unadmitted body is pushed through sync. Server-side `PublicationRef`
  (`domain.v1`, Phase 07 behaviour) is not created or simulated.
- Admission work: add `schemas/native/publication_draft.v1.json`, reader/writer profile, CI parity, server validation,
  and decide whether a publication draft becomes its own EntityKind or stays a `document`.

## PUB-CR-02 — asset entity ↔ local asset registry binding

- Need: "select an existing content asset or verified export" requires knowing which local file an `asset` entity
  (fingerprint only, never a path) corresponds to on this device. `bbf_storage_ext.h` v1.1.0 has the registry
  (`bbf_asset_register/check/get_json`, path + SHA-256) but no list and no defined link to `asset` entities.
- Current use: the composer's "Attach export file" registers the file (`bbf_asset_register`) and creates the `asset`
  entity with the SAME id (caller-chosen id of `bbf_entity_create`) and the registry fingerprint. Verification reads
  the registry record with the asset's id and requires registry `sha256` == `AssetData.sha256`, then re-hashes the file
  (`bbf_asset_check deep=1`). An asset without a local record is shown "Not on this device"; a differing fingerprint
  "Different file". No new function, no schema change.
- Admission work: state the identical-id binding (or a typed reference) in the storage contract, add a scoped
  registry list by content, and define relink across devices.

## Not proposed here (Phase 07 gates)

Server publication records, approval requests (W-5), account connection, upload intents, scheduler and first comment
remain behind DD-011 / BE-009 / SOC-01 gates.
