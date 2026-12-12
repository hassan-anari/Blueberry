/* C-STORAGE versioned migration system (one registry, one shared workspace database).
 *
 * Rules
 *  - Schema version = MAX(schema_migration.version), mirrored in PRAGMA user_version; both must agree.
 *  - Each step runs in its own BEGIN IMMEDIATE transaction: up SQL + registry row + user_version, then COMMIT.
 *    A crash or error inside a step leaves the database at the previous version (SQLite atomic commit).
 *  - Before upgrading an existing database a consistent pre-migration backup is written and integrity-checked;
 *    if the backup cannot be written the upgrade does not start.
 *  - Re-running is idempotent: applied steps are skipped after their recorded checksum is verified against this build.
 *    A checksum mismatch (edited migration, divergent fork) or an unknown newer version is refused, never "repaired".
 * Provenance: pre-migration backup + crash point pattern from PR #9 src/core/bbf_project.c migrate() @ e078bf7;
 * generalised from the single hard-coded v1->v2 step to an ordered registry with checksums and reversibility.
 */
#include "bb_stg_internal.h"
#include "bbf/bbf_crypto.h"
#include "bb_stg_sync_internal.h"
#include <stdlib.h>
#include <string.h>

#include "migrations/m0001_identity.h"
#include "migrations/m0002_operations.h"
#include "migrations/m0003_pin_verify.h"
#include "migrations/m0004_pin_installed.h"
#include "migrations/m0005_sync.h"
#include "migrations/m0006_corrections.h"
#include "migrations/m0007_obsolete_failed.h"
#include "migrations/m0008_unknown_exit.h"
#include "migrations/m0009_revision_provenance.h"
#include "migrations/m0010_research.h"

typedef struct bb_migration {
    int version;
    const char *name;
    const char *const *up;                 /* statements (C99 string-length limit), NULL-terminated */
    const char *const *down;               /* NULL = irreversible */
    const char *const *down_requires_empty;
    /* optional data step run inside the same transaction after `up` (before the registry row); its identity is part of
     * `up` (a "-- hook:" comment statement), so the checksum changes whenever the hook does */
    int (*hook)(bbf_store *s, bbf_error *err);
    /* 1 = the step rebuilds tables: foreign keys are switched off around its transaction (marked in `up` by a "-- fk:"
     * statement, so it is part of the checksum) and PRAGMA foreign_key_check must be clean before COMMIT */
    int fk_off;
} bb_migration;

static const bb_migration MIGRATIONS[] = {
    { 1, "0001_identity", M0001_UP, NULL, NULL, NULL, 0 },
    { 2, "0002_operations", M0002_UP, M0002_DOWN, M0002_DOWN_EMPTY, NULL, 0 },
    { 3, "0003_pin_verify", M0003_UP, M0003_DOWN, M0003_DOWN_EMPTY, NULL, 0 },
    { 4, "0004_pin_installed", M0004_UP, M0004_DOWN, M0004_DOWN_EMPTY, NULL, 0 },
    { 5, "0005_sync", M0005_UP, NULL, NULL, bb_stg_m0005_backfill, 0 },
    { 6, "0006_corrections", M0006_UP, NULL, NULL, NULL, 1 },
    { 7, "0007_obsolete_failed", M0007_UP, NULL, NULL, NULL, 0 },   /* PH03-INT02 R3: O-OD2 F-1 amendment */
    { 8, "0008_unknown_exit", M0008_UP, NULL, NULL, NULL, 0 },      /* PH03-C03: QA02-F1 unknown exit guard */
    { 9, "0009_revision_provenance", M0009_UP, NULL, NULL, NULL, 0 },   /* PH03-W02-I01: restore/undo provenance (R-01/R-02) */
    { 10, "0010_research", M0010_UP, M0010_DOWN, M0010_DOWN_EMPTY, NULL, 0 },   /* PH04-DISC-I01: local research records (native 1.7.0, OD-4: fixed) */
};
#define N_MIGRATIONS ((int)(sizeof MIGRATIONS / sizeof MIGRATIONS[0]))

static int g_test_target;   /* tests only: stop migrating at this version (0 = latest) */
#if defined(BB_STG_TEST_HOOKS)
void bb_stg_test_set_target_schema(int version) { g_test_target = version; }
#endif
int bb_stg_latest_schema(void) { return MIGRATIONS[N_MIGRATIONS - 1].version; }
int bb_stg_target_schema(void) {
    return (g_test_target > 0 && g_test_target < bb_stg_latest_schema()) ? g_test_target : bb_stg_latest_schema();
}

/* SHA-256 over the concatenated statements: the recorded identity of a released step */
static void step_sum(const char *const *parts, char out[65]) {
    bbf_sha256_ctx c;
    uint8_t d[32];
    int i;
    bbf_sha256_init(&c);
    for (i = 0; parts[i]; i++) bbf_sha256_update(&c, parts[i], strlen(parts[i]));
    bbf_sha256_final(&c, d);
    bbf_hex_encode(d, 32, out);
    out[64] = 0;
}
static int exec_parts(sqlite3 *db, const char *const *parts) {
    int i, rc = SQLITE_OK;
    for (i = 0; parts[i] && rc == SQLITE_OK; i++) rc = bb_stg_exec(db, parts[i]);
    return rc;
}

static const bb_migration *find(int v) {
    int i;
    for (i = 0; i < N_MIGRATIONS; i++) if (MIGRATIONS[i].version == v) return &MIGRATIONS[i];
    return NULL;
}

/* 0 = empty (no tables), >0 = version, <0 = unreadable / inconsistent (status) */
int bb_stg_read_schema(sqlite3 *db) {
    sqlite3_stmt *st;
    int uv = -1, mv = 0, has = 0;
    st = bb_stg_prep(db, "PRAGMA user_version", "");
    if (st && sqlite3_step(st) == SQLITE_ROW) uv = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (uv < 0) return BBF_E_DB;
    st = bb_stg_prep(db, "SELECT count(*) FROM sqlite_schema WHERE type='table' AND name='schema_migration'", "");
    if (!st || sqlite3_step(st) != SQLITE_ROW) { sqlite3_finalize(st); return BBF_E_FORMAT; }
    has = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (!has) {
        int ntab = -1;
        st = bb_stg_prep(db, "SELECT count(*) FROM sqlite_schema", "");
        if (st && sqlite3_step(st) == SQLITE_ROW) ntab = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
        return (uv == 0 && ntab == 0) ? 0 : BBF_E_FORMAT;   /* foreign / non-Blueberry database */
    }
    st = bb_stg_prep(db, "SELECT COALESCE(MAX(version),0) FROM schema_migration", "");
    if (st && sqlite3_step(st) == SQLITE_ROW) mv = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (mv != uv) return BBF_E_FORMAT;
    return mv;
}

static int verify_applied(sqlite3 *db, int upto, bbf_error *err) {
    int v;
    for (v = 1; v <= upto; v++) {
        const bb_migration *m = find(v);
        sqlite3_stmt *st;
        char sum[65];
        int ok = 0;
        if (!m) return bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "schema step %d is unknown to this build", v);
        step_sum(m->up, sum);
        st = bb_stg_prep(db, "SELECT checksum FROM schema_migration WHERE version=?", "i", v);
        if (st && sqlite3_step(st) == SQLITE_ROW) ok = strcmp(bb_stg_col(st, 0), sum) == 0;
        sqlite3_finalize(st);
        if (!ok) return bbf_err(err, BBF_E_FORMAT, "storage", "schema step %d checksum mismatch (database from a different build)", v);
    }
    return BBF_OK;
}

static int backup_db(sqlite3 *src, const char *dst, bbf_error *err) {
    sqlite3 *d = NULL;
    sqlite3_backup *b;
    int rc;
    if (bb_stg_sqlite_open(dst, &d, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL) != SQLITE_OK) {
        sqlite3_close(d);
        return bbf_err(err, BBF_E_IO, "storage", "cannot create backup %s", dst);
    }
    b = sqlite3_backup_init(d, "main", src, "main");
    if (!b) { rc = bb_stg_map(d, sqlite3_errcode(d), err, "backup init"); sqlite3_close(d); return rc ? rc : BBF_E_DB; }
    do {
        rc = sqlite3_backup_step(b, 256);
        if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED) sqlite3_sleep(5);
    } while (rc == SQLITE_OK || rc == SQLITE_BUSY || rc == SQLITE_LOCKED);
    sqlite3_backup_finish(b);
    if (rc != SQLITE_DONE) { int code = bb_stg_map(d, rc, err, "backup"); sqlite3_close(d); bb_stg_remove(dst); return code ? code : BBF_E_DB; }
    /* the snapshot itself must be sound before anyone relies on it */
    {
        sqlite3_stmt *st = NULL;
        int good = 0;
        if (sqlite3_prepare_v2(d, "PRAGMA integrity_check", -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW)
            good = strcmp(bb_stg_col(st, 0), "ok") == 0;
        sqlite3_finalize(st);
        sqlite3_exec(d, "PRAGMA journal_mode=DELETE", NULL, NULL, NULL);   /* backup is a single self-contained file */
        sqlite3_close(d);
        if (!good) { bb_stg_remove(dst); return bbf_err(err, BBF_E_VERIFY, "storage", "backup failed integrity check"); }
    }
    return BBF_OK;
}

int bb_stg_backup_raw(sqlite3 *src, const char *dst, bbf_error *err) { return backup_db(src, dst, err); }

int bb_stg_pre_migration_backup(bbf_store *s, int from, int to, char *out, size_t cap, bbf_error *err) {
    char name[160];
    int rc;
    if (!s->backups[0]) return bbf_err(err, BBF_E_ARG, "storage", "no backups root configured: refusing to migrate without a backup");
    rc = bb_stg_mkdirs(s->backups);
    if (rc) return bbf_err(err, rc, "storage", "cannot create backup directory");
    snprintf(name, sizeof name, "pre-migration-v%d-to-v%d-%lld.db", from, to, (long long)bbf_unix_ms());
    if (bb_stg_join(out, cap, s->backups, name)) return bbf_err(err, BBF_E_ARG, "storage", "backup path too long");
    return backup_db(s->db, out, err);
}

static int apply_step(bbf_store *s, const bb_migration *m, bbf_error *err) {
    char sum[65], pragma[48], cp[64];
    int rc;
    step_sum(m->up, sum);
    if (m->fk_off && bb_stg_exec(s->db, "PRAGMA foreign_keys=OFF")) return bb_stg_map(s->db, BBF_E_DB, err, "migration foreign keys");
    rc = bb_stg_exec(s->db, "BEGIN IMMEDIATE");
    if (rc) { if (m->fk_off) bb_stg_exec(s->db, "PRAGMA foreign_keys=ON"); return bb_stg_map(s->db, rc, err, "migration begin"); }
    rc = exec_parts(s->db, m->up);
    if (!rc && m->hook) {
        int h = m->hook(s, err);
        if (h) { if (!sqlite3_get_autocommit(s->db)) bb_stg_exec(s->db, "ROLLBACK"); if (m->fk_off) bb_stg_exec(s->db, "PRAGMA foreign_keys=ON"); return h; }
    }
    if (!rc && m->fk_off) {   /* the rebuilt tables must satisfy every foreign key before the step may commit */
        sqlite3_stmt *fk = bb_stg_prep(s->db, "PRAGMA foreign_key_check", "");
        int bad = !fk || sqlite3_step(fk) != SQLITE_DONE;
        sqlite3_finalize(fk);
        if (bad) {
            bb_stg_exec(s->db, "ROLLBACK");
            bb_stg_exec(s->db, "PRAGMA foreign_keys=ON");
            return bbf_err(err, BBF_E_DB, "storage", "migration %d: foreign key check failed; nothing changed", m->version);
        }
    }
    snprintf(cp, sizeof cp, "storage.migrate.v%d.mid", m->version);
    if (!rc) bbf_crash_point(cp);                     /* process dies inside the open transaction */
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO schema_migration VALUES(?,?,?,?,?)", "issIi", m->version,
                                               m->name, sum, bbf_unix_ms(), m->down ? 1 : 0));
    snprintf(pragma, sizeof pragma, "PRAGMA user_version=%d", m->version);
    if (!rc) rc = bb_stg_exec(s->db, pragma);
    if (!rc) {
        snprintf(cp, sizeof cp, "storage.migrate.v%d.before_commit", m->version);
        bbf_crash_point(cp);
        rc = bb_stg_exec(s->db, "COMMIT");
    }
    if (rc) {
        int code = bb_stg_map(s->db, rc, err, "migration");
        if (!sqlite3_get_autocommit(s->db)) bb_stg_exec(s->db, "ROLLBACK");
        if (m->fk_off) bb_stg_exec(s->db, "PRAGMA foreign_keys=ON");
        return code ? code : BBF_E_DB;
    }
    if (m->fk_off && bb_stg_exec(s->db, "PRAGMA foreign_keys=ON")) return bb_stg_map(s->db, BBF_E_DB, err, "migration foreign keys");
    s->schema = m->version;
    return BBF_OK;
}

int bb_stg_migrate(bbf_store *s, int target, bbf_error *err) {
    int cur = bb_stg_read_schema(s->db), v, rc;
    if (cur < 0) return bbf_err(err, cur == BBF_E_FORMAT ? BBF_E_FORMAT : BBF_E_DB, "storage",
                                "database is not a Blueberry workspace or its schema registry is inconsistent");
    if (cur > bb_stg_latest_schema())
        return bbf_err(err, BBF_E_INCOMPATIBLE, "storage", "workspace schema %d is newer than this build (%d): update the app",
                       cur, bb_stg_latest_schema());
    rc = verify_applied(s->db, cur, err);
    if (rc) return rc;
    s->schema = cur;
    if (cur >= target) return BBF_OK;
    if (cur > 0) {
        char bk[BB_STG_PATH_MAX];
        rc = bb_stg_pre_migration_backup(s, cur, target, bk, sizeof bk, err);
        if (rc) return rc;
        bb_stg_report(s, "pre-migration backup written (v%d -> v%d)", cur, target);
    }
    for (v = cur + 1; v <= target; v++) {
        const bb_migration *m = find(v);
        if (!m) return bbf_err(err, BBF_E_INTERNAL, "storage", "missing migration %d", v);
        rc = apply_step(s, m, err);
        if (rc) return rc;
        if (cur > 0) bb_stg_report(s, "migrated schema %d -> %d (%s)", v - 1, v, m->name);
    }
    return BBF_OK;
}

/* ---------------------------------------------------------------- reversibility (used by bb_stg_backup.c) */
int bb_stg_step_reversible(sqlite3 *db, int version, char *why, size_t cap) {
    const bb_migration *m = find(version);
    int i;
    if (!m) { snprintf(why, cap, "unknown step %d", version); return 0; }
    if (!m->down) { snprintf(why, cap, "%s is a base schema step (irreversible)", m->name); return 0; }
    for (i = 0; m->down_requires_empty && m->down_requires_empty[i]; i++) {
        char sql[128];
        sqlite3_stmt *st;
        int n = -1;
        snprintf(sql, sizeof sql, "SELECT count(*) FROM %s", m->down_requires_empty[i]);   /* constant table names */
        st = bb_stg_prep(db, sql, "");
        if (st && sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
        if (n != 0) { snprintf(why, cap, "%s holds data in %s: restore the pre-migration backup instead", m->name, m->down_requires_empty[i]); return 0; }
    }
    snprintf(why, cap, "%s can be reversed without data loss", m->name);
    return 1;
}

int bb_stg_step_down(sqlite3 *db, int version, bbf_error *err) {
    const bb_migration *m = find(version);
    char pragma[48];
    int rc;
    if (!m || !m->down) return bbf_err(err, BBF_E_UNSUPPORTED, "storage", "step %d is irreversible", version);
    rc = bb_stg_exec(db, "BEGIN IMMEDIATE");
    if (!rc) rc = exec_parts(db, m->down);
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(db, "DELETE FROM schema_migration WHERE version=?", "i", version));
    snprintf(pragma, sizeof pragma, "PRAGMA user_version=%d", version - 1);
    if (!rc) rc = bb_stg_exec(db, pragma);
    if (!rc) rc = bb_stg_exec(db, "COMMIT");
    if (rc) {
        int code = bb_stg_map(db, rc, err, "downgrade");
        if (!sqlite3_get_autocommit(db)) bb_stg_exec(db, "ROLLBACK");
        return code ? code : BBF_E_DB;
    }
    return BBF_OK;
}
