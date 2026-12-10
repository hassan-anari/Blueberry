/* C-STORAGE private helpers shared by bb_stg_entity.c, bb_stg_sync.c, bb_stg_content.c, bb_stg_outbox.c (Phase 03). */
#ifndef BB_STG_SYNC_INTERNAL_H
#define BB_STG_SYNC_INTERNAL_H
#include "bb_stg_internal.h"
#include "bb_storage_sync.h"
#include "bb_stg_json.h"
#include "bbf/bbf_crypto.h"

#define BB_STG_ENTITY_MAX_BYTES 262144u   /* policy/limits.v1.json entity.snapshot_max_bytes default */

typedef struct bb_stg_head {
    int found;
    char workspace_id[37], brand_id[37];
    int64_t rev, parent_rev;
    char sha256[65];
    char *data;              /* owned; NULL for a tombstone */
    int deleted;
    int64_t synced_rev;      /* 0 = never */
    char synced_sha256[65];
    int64_t created_ms, updated_ms;
    char origin[16];
} bb_stg_head;

typedef struct bb_stg_rev_in {
    const char *kind, *id, *op, *origin;
    int64_t rev;
    const char *sha256, *parent_sha256;
    const char *workspace_id, *brand_id;   /* brand NULL for workspace kind */
    const char *data;                      /* NULL for a tombstone */
    int deleted;
    const char *op_id, *origin_device, *changed_fields;
    int64_t created_ms;
} bb_stg_rev_in;

int bb_stg_kind_valid(const char *k);
/* policy/merge.v1.json immutable_fields of a kind (member names, NULL-terminated) or NULL (PH03-W02-I01 restore) */
const char *const *bb_stg_immutable_fields(const char *kind);
int bb_stg_stage_valid(const char *s);
int bb_stg_validate_data(const char *kind, const char *id, const bbf_scope *sc, const bb_json *d, const char *keep_stage, bbf_error *err);
char *bb_stg_changed_fields(const bb_json *base, const bb_json *next);
int bb_stg_head_load(bbf_store *s, const char *kind, const char *id, bb_stg_head *h);
void bb_stg_head_free(bb_stg_head *h);
int bb_stg_head_scope(const bb_stg_head *h, const char *kind, const bbf_scope *sc, bbf_error *err);
int bb_stg_head_put(bbf_store *s, const bb_stg_rev_in *r, int64_t created_ms, int insert, bbf_error *err);
int bb_stg_revision_insert(bbf_store *s, const bb_stg_rev_in *r, bbf_error *err);
int bb_stg_link_state(bbf_store *s, char out[16]);
int bb_stg_sync_active(bbf_store *s);
/* queues the synced op of revision r (key "<kind>.<op>:<kind>:<id>:<rev>"); r->op_id, when set, is the op id */
int bb_stg_enqueue_rev(bbf_store *s, const bbf_scope *sc, const bb_stg_rev_in *r, int64_t base_rev, const char *base_sha,
                       char out_op_id[37], bbf_error *err);
/* core write inside a write transaction. op: create|update|delete. enqueue: queue the op when the workspace syncs.
 * project_tables: also write the Phase 02 relational row (0 when the Phase 02 path already did). */
int bb_stg_entity_write(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *op,
                        const char *data_json, int64_t base_rev, const char *base_sha, const char *origin, int enqueue,
                        int project_tables, bb_rev_ref *out, char out_op_id[37], bbf_error *err);
/* applies a revision that did not originate here (pull fast-forward, take_remote): revision row origin `origin`, head
 * moved to it (rebasing unacknowledged local revisions), projection written; synced marks it acknowledged */
int bb_stg_entity_adopt(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t rev, int64_t parent_rev,
                        const char *sha256, const char *data_json, int deleted, const char *origin, const char *origin_device,
                        int synced, bbf_error *err);
int bb_stg_mark_synced(bbf_store *s, const char *kind, const char *id, int64_t rev, const char *sha256, bbf_error *err);
/* Phase 02 API bridge */
int bb_stg_bridge_content(bbf_store *s, const bbf_scope *sc, const char *id, const char *op, int enqueue, bb_rev_ref *out,
                          char out_op_id[37], bbf_error *err);
int bb_stg_bridge_brand_create(bbf_store *s, const char *brand_id, const char *name, const char *locale, bbf_error *err);
int bb_stg_bridge_workspace_create(sqlite3 *db, const char *id, const char *name, int64_t now, bbf_error *err);
int bb_stg_m0005_backfill(bbf_store *s, bbf_error *err);
int stg_has_member(const char *json, const char *key);
/* policy/merge.v1.json independent fields of a kind (NULL-terminated) and the storage-side merge proposal check */
const char *const *bb_stg_merge_fields(const char *kind);
int bb_stg_merge_check(const char *kind, const char *base, const char *local, const char *remote, const char *merged, bbf_error *err);
/* registers bb_utc(ms) -> RFC 3339 on a connection (bb_stg_db.c calls it for every storage connection) */
int bb_stg_register_sql_functions(sqlite3 *db);

#endif
