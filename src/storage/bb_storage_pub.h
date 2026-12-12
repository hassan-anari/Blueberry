/* C-STORAGE PRIVATE publication helpers (PH07-PUB-INT01; proposals PUB-CR-01/02, NOT admitted).
 *
 * Not a public header: not under include/bbf, no BBF_API, no contract version. The only consumer is the Publishing
 * composer's dedicated attach operation (src/ui/bb_publish.c, bb_pub_attach_export) and its tests. The stub storage
 * configuration answers BBF_E_NOT_IMPLEMENTED (bb_stg_pub_stub.c).
 *
 * OWNERSHIP CLASS. A device-local asset registry row (table asset) is PUBLICATION-OWNED only when storage recorded the
 * stored marker workspace_setting k = "pubown/asset/<asset id>" (BB_STG_PUB_OWNER_NS). The marker is written ONLY by
 * bb_stg_pub_attach, in the same transaction as the NEW registry row it creates and the asset entity with the same id;
 * the "pubown/" namespace is reserved (bbf_ws_setting_set refuses it, like "authority/"). A marker is never written for
 * a row storage did not create in that transaction: an UNMARKED registry row is never adopted (an admitted caller may
 * have created it, and adopting it would attach a local-only entity to that caller's id). Everything else, including
 * every admitted bbf_asset_register row with or without a content id, and an asset entity a caller creates with a
 * registry id, keeps exactly its baseline (v1.1.0 / sync 1.5.0) behaviour.
 *
 * bb_stg_pub_attach: the dedicated, idempotent publication attach.
 *   - the file is stat'ed and hashed OUTSIDE the workspace write lock (a multi-GB export never blocks other writers);
 *   - then ONE short write transaction: the content item is re-checked (live, this brand), the file identity is
 *     re-verified (size and mtime equal to the hashed snapshot, which was itself stable across the hash), and either
 *       (a) the SAME file of this content already attached (MARKED publication-owned row: scope, content, kind, path,
 *           SHA-256; entity not deleted) answers its id with *out_existing = 1 and writes nothing new (status
 *           re-baselined); when several marked rows match, the oldest (created_ms, id) is answered, so a duplicate
 *           attach is deterministic, or
 *       (b) otherwise a NEW registry row + marker + asset entity with the same id are written, also when an UNMARKED row
 *           of the same file exists (admitted registration or pre-I02 orphan): that row, its events and its sync state
 *           are left exactly as they are;
 *     all or nothing (a failure or crash before COMMIT leaves none of them).
 *   - a file that changed between the hash and the transaction is retried (re-hashed outside the lock) at most
 *     BB_STG_PUB_ATTACH_TRIES times, then refused BBF_E_STATE "asset_changed" with nothing written.
 *   - user media files are only stat'ed and read; never written, moved or deleted.
 * display_name (SafeFileName) and mime (NULL allowed) are the AssetData members the caller derives from the file name. */
#ifndef BB_STORAGE_PUB_H
#define BB_STORAGE_PUB_H
#include "bbf/bbf_storage.h"

#define BB_STG_PUB_OWNER_NS "pubown/"
#define BB_STG_PUB_ATTACH_TRIES 3

int bb_stg_pub_attach(bbf_store *s, const bbf_scope *sc, const char *content_id, const char *kind, const char *path,
                      const char *display_name, const char *mime, char out_id[37], int *out_existing, bbf_error *err);

/* 1 when asset_id carries the publication ownership marker in this workspace, 0 otherwise (also on any error) */
int bb_stg_pub_owned(bbf_store *s, const char *asset_id);

/* RECOVERY of pre-I02 registry rows (bounded, on demand; the composer runs it once per open of a workspace).
 * Examines at most max_rows (1..256) registry rows of the scope that have a content id, kind video|image, no ownership
 * marker and no recovery record yet, oldest first, and records ONE private disposition per row (workspace_setting
 * "pubown/recovery/<asset id>"). The scan ADOPTS NOTHING: it writes no ownership marker, creates no entity and deletes
 * nothing. Adoption would need positive proof of publication origin, and no stored fact gives it: a pre-INT01 composer
 * attach wrote exactly the registry row (bbf_asset_register) and entity (bbf_entity_create, caller-chosen id) an
 * admitted caller can write, with no provenance of its own. So an unmarked row keeps its admitted classification.
 *   "unowned"      an asset entity with its id exists, never synchronised, bound by its history to the same content and
 *                  SHA-256 (it may be a pre-INT01 composer attach OR an admitted caller's entity: indistinguishable):
 *                  left exactly as it is, an ordinary admitted asset (it synchronises on link like any other)
 *   "synchronised" an asset entity with its id was already acknowledged by a server: left exactly as it is
 *   "foreign"      an asset entity with its id exists but is bound to another content or file: left as it is
 *   "recoverable"  no entity (e.g. an attach interrupted before I02): the file is present with the recorded size and
 *                  mtime; attaching that file again makes a FRESH marked record (case (b) above), this row stays
 *   "changed"      no entity; the file is present but its size or mtime differ from the record
 *   "unavailable"  no entity; the file no longer exists (or is not a local path any more)
 * Files are only stat'ed (outside the write lock); dispositions are written in one short transaction. No row, entity
 * or file is ever deleted. *out_examined receives the number of rows examined (0 when nothing is left). */
int bb_stg_pub_recovery_scan(bbf_store *s, const bbf_scope *sc, int max_rows, int *out_examined, bbf_error *err);
/* [{"asset_id","content_id","kind","state","checked_ms"}, ...] recovery dispositions of the scope, oldest row first */
char *bb_stg_pub_recovery_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);

/* PH07-PUB-INT02 LEGACY OWNERSHIP. An asset entity without the ownership marker that a local publication draft
 * references (media[].asset_id) and that no server acknowledged is UNRESOLVED (BB_STG_PUB_UNRESOLVED_SQL,
 * bb_stg_policy.h): typically a pre-INT01 composer attach, indistinguishable from an admitted caller's asset. Storage
 * neither adopts it nor transmits it: bb_sync_link refuses ("publication_asset_unresolved"), its ops are held. Only
 * the user's explicit choice resolves it, in one short transaction; nothing is deleted, no entity or registry row or
 * draft is changed:
 *   BB_STG_PUB_RESOLVE_LOCAL   it belongs to Publishing: the ownership marker (by "user_resolution") is written, so it
 *                              is local-only from now on (refused when an op of it may already have reached a server,
 *                              "publication_asset_possibly_sent", or synchronisable data references it,
 *                              "publication_local_dependency")
 *   BB_STG_PUB_RESOLVE_SHARED  it is an ordinary admitted asset: it synchronises exactly as on baseline from now on
 * Both record "pubown/resolution/<id>" ({"choice","resolved_ms"}). BBF_E_STATE "publication_asset_resolved" when the
 * asset is not unresolved (marked, resolved, acknowledged or not used by a draft): nothing is re-classified. */
#define BB_STG_PUB_RESOLVE_LOCAL 1
#define BB_STG_PUB_RESOLVE_SHARED 2
int bb_stg_pub_resolve_asset(bbf_store *s, const bbf_scope *sc, const char *asset_id, int choice, bbf_error *err);
/* [{"asset_id","content_id","display_name","kind","deleted"}, ...] unresolved assets of the scope, oldest first */
char *bb_stg_pub_unresolved_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);

/* BBF_FAULT_INJECTION builds only (no-ops otherwise): the next attach fails at `point` ("after_register",
 * "after_entity", "before_commit") inside its transaction; after_hash (may be NULL) runs once per hash, between the
 * hash and the transaction (tests change the file there) */
void bb_stg_pub_test_fail_at(const char *point);
void bb_stg_pub_test_after_hash(void (*fn)(const char *path, void *user), void *user);
#endif
