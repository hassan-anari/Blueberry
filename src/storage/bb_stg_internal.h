/* C-STORAGE private implementation header. Not part of the shared contract (include/bbf/ is A-owned).
 * Provenance: structure adapted from PR #9 spikes/unified_foundation/src/core/bbf_project.c + bbf_sync.c
 * @ e078bf748b17ebceca0beee26d27562adede5b88 (statement helper, integrity-first open, pre-migration backup,
 * recovery of in-flight operations). Rewritten for the Phase 02 contract: opaque bbf_store, validated scope,
 * composite foreign keys instead of brand triggers, versioned migration registry, no cJSON (SQLite JSON1). */
#ifndef BB_STG_INTERNAL_H
#define BB_STG_INTERNAL_H
#include "bbf/bbf_storage.h"
#include "bbf/bbf_platform.h"
#include "bb_storage_ext.h"
#include "sqlite3.h"
#include <stdint.h>
#include <stdio.h>

#define BB_STG_PATH_MAX 1100
#define BB_STG_DB_NAME "workspace.db"
#define BB_STG_DEFAULT_BUSY_MS 5000

typedef struct bb_stg_lock { intptr_t h; int held; } bb_stg_lock;   /* OS workspace lock (bb_stg_fs.c) */

struct bbf_store {
    sqlite3 *db;
    bb_stg_lock lock;                /* shared workspace lock held for the life of the handle (F-18.3) */
    char id[37];
    char dir[BB_STG_PATH_MAX];       /* <user_root>/workspaces/<id> */
    char dbpath[BB_STG_PATH_MAX];
    char backups[BB_STG_PATH_MAX];   /* <backups_root>/<id> */
    char temp[BB_STG_PATH_MAX];      /* temp_root ("" when none) */
    int schema;
    int tx_depth;                    /* 0 = no explicit tx; 1 = BEGIN IMMEDIATE; >1 = savepoints */
    int tx_failed;                   /* an inner savepoint rolled back; outer commit still allowed */
    int busy_ms;
    volatile int *cancel;            /* cooperative cancel flag (progress handler) */
    char report[2048];
    char rebase_of[37];              /* Phase 03: op id a replacement op being enqueued supersedes ("" = none) */
    /* PH03-W02-I02 (bb_stg_policy.c) */
    const char *stage_via;           /* transition path of the write in progress (NULL = a plain writer: /stage is fixed) */
    int authz_checked;               /* the entry point already checked the authority of this operation */
    int64_t auth_live_ms;            /* role confirmed by the server in this session (0 = cached only) */
    char auth_live_account[37];
    char resolve_sides[2][24];
    /* BB-SYNC-I01 (bb_stg_emit.c): this handle's capability session evidence (0 = none: unknown, fail closed) */
    int emit_session;
    char emit_origin[256];
    char emit_version[24];
    int64_t emit_read_ms;
    int test_linked_approval_primitives; /* BB_STG_TEST_HOOKS only: characterise the approval binding layer on linked fixtures */       /* PH03-W02-I02-R01 B-1: stages of the local revisions a resolution may keep ("" = none) */
};

/* ---------------------------------------------------------------- fs + OS (bb_stg_fs.c) */
int bb_stg_mkdirs(const char *path);
int bb_stg_exists(const char *path);               /* 1 file, 2 dir, 0 none */
int bb_stg_remove(const char *path);
int bb_stg_rename(const char *src, const char *dst);   /* replaces dst */
int bb_stg_read_file(const char *path, char **data, size_t *len, size_t max_bytes);
int bb_stg_write_file_atomic(const char *path, const void *data, size_t len);
int bb_stg_copy_file(const char *src, const char *dst);
int bb_stg_join(char *out, size_t cap, const char *a, const char *b);
int bb_stg_stat(const char *path, uint64_t *size, int64_t *mtime_ms);   /* BBF_E_NOT_FOUND when absent */
int bb_stg_sha256_file(const char *path, char out[65], uint64_t *bytes);
int bb_stg_random(void *buf, size_t n);
int bb_stg_uuid(char out[37]);
typedef void (*bb_stg_dir_cb)(const char *name, int is_dir, void *user);
int bb_stg_list_dir(const char *dir, bb_stg_dir_cb cb, void *user);
int bb_stg_valid_id(const char *s);                /* canonical lowercase UUID */

/* ---------------------------------------------------------------- db helpers (bb_stg_db.c) */
int bb_stg_sqlite_open(const char *path, sqlite3 **db, int flags, const char *vfs);   /* long-path aware */
int bb_stg_db_open(const char *path, int create, int busy_ms, sqlite3 **out, bbf_error *err);
void bb_stg_db_close(sqlite3 *db);
/* fmt letters: s = const char* (NULL binds NULL), i = int, I = int64_t */
sqlite3_stmt *bb_stg_prep(sqlite3 *db, const char *sql, const char *fmt, ...);
int bb_stg_exec(sqlite3 *db, const char *sql);
int bb_stg_step_done(sqlite3_stmt *st);            /* steps once, finalizes; SQLite rc */
const char *bb_stg_col(sqlite3_stmt *st, int i);
int bb_stg_map(sqlite3 *db, int rc, bbf_error *err, const char *what);   /* SQLite rc -> bbf_status */
void bb_stg_report(bbf_store *s, const char *fmt, ...) BBF_PRINTF(2, 3);
int bb_stg_check_scope(bbf_store *s, const bbf_scope *sc, bbf_error *err);
/* brand scope as above, or (schema >= 6) the WORKSPACE scope: brand_id "" (outbox/conflicts of the workspace entity) */
int bb_stg_check_scope_ws(bbf_store *s, const bbf_scope *sc, bbf_error *err);
#define BB_STG_SCOPE_BRAND(sc) ((sc)->brand_id[0] ? (sc)->brand_id : NULL)
/* internal write transaction: joins an explicit tx through a SAVEPOINT, otherwise BEGIN IMMEDIATE */
int bb_stg_wbegin(bbf_store *s, bbf_error *err);
int bb_stg_wend(bbf_store *s, int rc, bbf_error *err);   /* commit when rc==0 else rollback; returns final rc */
char *bb_stg_query_json(sqlite3 *db, const char *sql, const char *fmt, ...);   /* first column of first row, owned */

/* ---------------------------------------------------------------- migrations (bb_stg_migrate.c) */
int bb_stg_migrate(bbf_store *s, int target, bbf_error *err);
int bb_stg_read_schema(sqlite3 *db);              /* 0 = empty database, <0 unreadable */
int bb_stg_target_schema(void);

int bb_stg_backup_raw(sqlite3 *src, const char *dst, bbf_error *err);   /* consistent snapshot + integrity check */
int bb_stg_pre_migration_backup(bbf_store *s, int from, int to, char *out, size_t cap, bbf_error *err);
int bb_stg_step_reversible(sqlite3 *db, int version, char *why, size_t cap);
int bb_stg_step_down(sqlite3 *db, int version, bbf_error *err);

/* ---------------------------------------------------------------- workspace (bb_stg_workspace.c) */
void bb_stg_recover(bbf_store *s);
int bb_stg_ws_dir(const bbf_store_config *cfg, const char *id, char *out, size_t cap);
int bb_stg_cfg_ok(const bbf_store_config *cfg, bbf_error *err);
int bb_stg_open_count(const char *workspace_id);   /* handles open in this process */

/* ---------------------------------------------------------------- small growable string (bb_stg_db.c) */
typedef struct bb_stg_buf { char *p; size_t n, cap; int oom; } bb_stg_buf;
void bb_stg_buf_add(bb_stg_buf *b, const char *s);
void bb_stg_buf_json_str(bb_stg_buf *b, const char *s);   /* quoted + escaped JSON string */
void bb_stg_buf_fmt(bb_stg_buf *b, const char *fmt, ...) BBF_PRINTF(2, 3);
char *bb_stg_buf_take(bb_stg_buf *b);                       /* owned (bbf_free); NULL on OOM */
int bb_stg_rmdir(const char *path);
/* cross-process workspace lock: never waits; BBF_E_BUSY when the other mode is held by anyone (any process/handle) */
int bb_stg_lock_acquire(const char *ws_dir, int exclusive, bb_stg_lock *out);
int bb_stg_lock_named(const char *dir, const char *lock_name, int exclusive, bb_stg_lock *out);   /* same rules */
void bb_stg_lock_release(bb_stg_lock *l);
/* F-34 temp orphans (bb_stg_fs.c): 1 atomic-writer temp "<t>.<pid>-<n>.tmp", 2 legacy "<t>.tmp"/"<t>.bbtmp", 0 other */
int bb_stg_tmp_parse(const char *name, size_t *target_len, unsigned long *pid);
/* 1 when dir/name is a temp file whose writer is certainly gone (see bb_stg_fs.c); only_target (may be NULL) limits
 * the match to temps of that file name */
int bb_stg_tmp_orphan(const char *dir, const char *name, const char *only_target);
unsigned long bb_stg_self_pid(void);

/* ---------------------------------------------------------------- package registry (bb_stg_pkgreg.c, DEC-011) */
#define BB_STG_PKGREG_DB "packages.db"
#define BB_STG_PKGREG_LOCK "packages.lock"
/* the packages root given to bbf_pkgreg_bind_storage, or BBF_E_UNAVAILABLE when unbound */
int bb_stg_pkgreg_bound(char *out, size_t cap);
/* fresh read (new connection, new read transaction, shared packages lock without waiting) of one version's fence:
 * *fenced 1/0, epoch = "<incarnation>:<last fence event seq>" for that (id, version). Any failure is a negative status
 * (callers treat it as fenced). */
int bb_stg_fence_probe(const char *package_id, const char *version, int *fenced, char epoch[80], bbf_error *err);
/* v1.3.0 (CR-003): fresh read (new connection, new read transaction, shared packages lock without waiting) of the
 * installed-version membership for bbf_pin_add_verified V0/V2: validity, membership and fence of (id, version), and the
 * registry epoch "<incarnation>:<max fence event seq>:<max membership event seq>" over ALL versions. A registry not yet
 * migrated to schema 3 reads as INVALID. Any failure is a negative status (callers refuse the pin). */
typedef struct bb_stg_member_state { int valid, member, fenced; char incarnation[40]; char epoch[80]; } bb_stg_member_state;
int bb_stg_member_probe(const char *package_id, const char *version, bb_stg_member_state *out, bbf_error *err);
/* known-workspace set (D11-1): <user_root>/workspace-set/<id> markers */
int bb_stg_ws_mark_known(const bbf_store_config *cfg, const char *id);
#define BB_STG_PIN_RECONCILE "pins.reconcile"   /* D11-6 marker in a restored workspace directory */

#endif
