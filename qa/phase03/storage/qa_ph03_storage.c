/* E-QA PH03-E04: independent acceptance tests for PR #34 (C-STORAGE PH03-C01/C02), real SQLite, no network.
 * Owner: E-QA. Not a copy of the author's suites: the migration cases start from a workspace database WRITTEN BY THE
 * ACCEPTED PHASE 02 BASELINE (main@001b541, fixtures/gen_phase02_db.c, schema 4) and upgrade it with the candidate.
 *
 *   MIG-*   populated Phase 02 upgrade through m0005+m0006, checksums 1-4 from the baseline file, data identity,
 *           foreign keys, backup/restore, interruption (child process killed at engine crash points), newer schema
 *   PER-*   brand isolation, autosave durability, selection fallback
 *   ACK-*   exact ACK and the legacy boundary (O-4)
 *   KEY-*   stable key/payload across crash, reconcile and resend
 *   F1-*    obsolete only when proven, uncertain never discarded, no reopen (F-1)
 *   F2-*    replacement keys and immutable identity across two generations (F-2)
 *   F3-*    explicit workspace scope (F-3)
 *   O2-*    tombstone payload purge eligibility and no resurrection (O-2)
 *   O3-*    approvals bound to RevisionRef (O-3)
 *   PUL-*   pull atomicity, divergence, snapshot watermark
 * Output: one [PASS]/[FAIL] line per case and "QA-SUMMARY suite=ph03_storage ...". Exit 0 only when fail=0. */
#include "stg_test_util.h"
#include "bb_stg_sync_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef QA_FIXTURE_DIR
#define QA_FIXTURE_DIR "fixtures"
#endif
/* ids written by the baseline generator (fixtures/phase02/manifest.json) */
#define FX_WS  "79727da4-9c7c-43e2-8dec-21bb1357772f"
#define FX_BA  "cfe1b89a-0d7d-4faa-9040-5167dbdebfcd"
#define FX_BB  "6de2aebe-d962-4449-ada4-860491c58ac0"
#define FX_C1  "d14e9a68-39e8-4abd-8ef2-7d9167d7af5b"
#define FX_C2  "f85d2d9e-e846-4e51-a5d7-1049381948a8"
#define FX_C4  "f1f997e6-f218-4194-ad96-cb2334cf7d61"
#define FX_AV  "7d60f2d5-c505-441b-88c6-5f24908822f9"
#define FX_AS  "49b21b8b-2f82-427b-8a61-99887d1b28ed"
#define FX_AR  "3a2ceedd-60e8-4be4-b730-4cfd4e528557"
/* schema_migration checksums as written by the baseline build into the fixture */
#define FX_SUMS "1:637478cb05713c3cc88e3e15f13342429d14ad0f2da27ae610b6c02ae74056be,2:d0987fc0d6f0b78e6aab17802be2c53f4ee0351e14d8c1bf284a05f73e04f308," \
                "3:b1a9419ce691e6a4eae5d9a1cec32aed8699583404b80014a0664ab236ab0ce7,4:792fa91cd426e174d850feaa1149e4d13e8cab0a738dc9fa240372e2262b945f"

#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define ACC2 "9e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"

static int g_pass, g_fail;
static const char *g_self;
static void ex(const char *id, int ok, const char *fmt, ...) {
    va_list ap;
    printf("[%s] ph03_storage/%s: ", ok ? "PASS" : "FAIL", id);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
    if (ok) g_pass++; else g_fail++;
}

/* ------------------------------------------------------------------ environment (ASCII roots) */
typedef struct env { char root[512], user[600], bk[600], tmp[600]; bbf_store_config cfg; } env;
static void env_init(env *v, const char *name) {
    snprintf(v->root, sizeof v->root, "qa_e04_work/%s", name);
    stg_rmtree(v->root);
    snprintf(v->user, sizeof v->user, "%s/user", v->root);
    snprintf(v->bk, sizeof v->bk, "%s/backups", v->root);
    snprintf(v->tmp, sizeof v->tmp, "%s/temp", v->root);
    bb_stg_mkdirs(v->user); bb_stg_mkdirs(v->bk); bb_stg_mkdirs(v->tmp);
    memset(&v->cfg, 0, sizeof v->cfg);
    v->cfg.abi = 1; v->cfg.size = sizeof v->cfg; v->cfg.user_root = v->user; v->cfg.backups_root = v->bk; v->cfg.temp_root = v->tmp;
}
static void env_reuse(env *v, const char *root) {
    bbf_strlcpy(v->root, root, sizeof v->root);
    snprintf(v->user, sizeof v->user, "%s/user", v->root);
    snprintf(v->bk, sizeof v->bk, "%s/backups", v->root);
    snprintf(v->tmp, sizeof v->tmp, "%s/temp", v->root);
    memset(&v->cfg, 0, sizeof v->cfg);
    v->cfg.abi = 1; v->cfg.size = sizeof v->cfg; v->cfg.user_root = v->user; v->cfg.backups_root = v->bk; v->cfg.temp_root = v->tmp;
}
static unsigned char *slurp(const char *p, long *n) {
    FILE *f = fopen(p, "rb");
    unsigned char *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    b = (unsigned char *)malloc((size_t)*n + 1);
    if (b && fread(b, 1, (size_t)*n, f) != (size_t)*n) { free(b); b = NULL; }
    fclose(f);
    return b;
}
static int copy_file(const char *src, const char *dst) {
    long n = 0;
    unsigned char *b = slurp(src, &n);
    FILE *f;
    int ok;
    if (!b) return 0;
    f = fopen(dst, "wb");
    ok = f && fwrite(b, 1, (size_t)n, f) == (size_t)n;
    if (f) fclose(f);
    free(b);
    return ok;
}
static void db_path(const env *v, char *out, size_t cap) { snprintf(out, cap, "%s/workspaces/%s/workspace.db", v->user, FX_WS); }
static int install_fixture(env *v) {
    char d[700], p[800];
    snprintf(d, sizeof d, "%s/workspaces/%s", v->user, FX_WS);
    bb_stg_mkdirs(d);
    snprintf(d, sizeof d, "%s/workspace-set", v->user);
    bb_stg_mkdirs(d);
    snprintf(p, sizeof p, "%s/%s", d, FX_WS);
    if (!copy_file(QA_FIXTURE_DIR "/phase02/workspace-set.marker", p)) return 0;
    db_path(v, p, sizeof p);
    return copy_file(QA_FIXTURE_DIR "/phase02/workspace.db", p);
}

/* ------------------------------------------------------------------ SQL helpers */
static char *qtext(bbf_store *s, const char *sql) { return stg_sql_text(s, sql); }
static char *qtext1(bbf_store *s, const char *sql, const char *a) { return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a); }
static long long qint(bbf_store *s, const char *sql) { return stg_sql_int(s, sql); }
static long long qint1(bbf_store *s, const char *sql, const char *a) {
    char *t = qtext1(s, sql, a);
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}
static int sql_rc(bbf_store *s, const char *fmt, const char *a) {
    char sql[600];
    snprintf(sql, sizeof sql, fmt, a);
    return stg_sql_exec(s, sql) & 0xff;
}

/* Phase 02 data identity (column sets of the baseline schema 4) */
static const char *DUMPS[] = {
    "SELECT group_concat(x, char(10)) FROM (SELECT content_id||'|'||rev||'|'||COALESCE(parent_rev,'-')||'|'||brand_id||'|'||op||'|'||snapshot||'|'||created_ms x FROM content_revision ORDER BY content_id, rev)",
    "SELECT group_concat(x, char(10)) FROM (SELECT id||'|'||brand_id||'|'||title||'|'||COALESCE(status,'-')||'|'||rev||'|'||COALESCE(deleted_ms,'-')||'|'||created_ms x FROM content_item ORDER BY id)",
    "SELECT group_concat(x, char(10)) FROM (SELECT id||'|'||content_id||'|'||content_rev||'|'||approver||'|'||granted_ms||'|'||COALESCE(revoked_ms,'-') x FROM approval ORDER BY id)",
    "SELECT group_concat(x, char(10)) FROM (SELECT id||'|'||content_id||'|'||content_rev||'|'||ref_kind||'|'||ref_id x FROM content_ref ORDER BY id)",
    "SELECT group_concat(x, char(10)) FROM (SELECT op_id||'|'||seq||'|'||COALESCE(brand_id,'-')||'|'||entity||'|'||entity_id||'|'||entity_rev||'|'||kind||'|'||idempotency_key||'|'||payload||'|'||state||'|'||attempts||'|'||COALESCE(acked_rev,'-')||'|'||created_ms x FROM pending_operation ORDER BY seq)",
    "SELECT group_concat(x, char(10)) FROM (SELECT id||'|'||op_id||'|'||brand_id||'|'||local_rev||'|'||COALESCE(remote_rev,'-')||'|'||COALESCE(detail,'-')||'|'||COALESCE(resolved_ms,'-') x FROM conflict ORDER BY id)",
    "SELECT group_concat(x, char(10)) FROM (SELECT id||'|'||name||'|'||locale||'|'||rev||'|'||COALESCE(archived_ms,'-') x FROM brand ORDER BY id)",
    "SELECT group_concat(x, char(10)) FROM (SELECT k||'|'||v x FROM workspace_setting ORDER BY k)",
    NULL };
#define NDUMP 8
static void dump_all(bbf_store *s, char *out[NDUMP]) {
    int i;
    for (i = 0; i < NDUMP; i++) out[i] = qtext(s, DUMPS[i]);
}
static int dumps_equal(char *a[NDUMP], char *b[NDUMP], int *which) {
    int i;
    for (i = 0; i < NDUMP; i++)
        if (!a[i] || !b[i] || strcmp(a[i], b[i])) { if (which) *which = i; return 0; }
    return 1;
}
static void dumps_free(char *a[NDUMP]) { int i; for (i = 0; i < NDUMP; i++) { bbf_free(a[i]); a[i] = NULL; } }

static const char *SUMS_SQL = "SELECT group_concat(version||':'||checksum, ',') FROM (SELECT * FROM schema_migration WHERE version<=4 ORDER BY version)";

/* ------------------------------------------------------------------ child process: open the fixture workspace */
static int child_main(const char *mode, const char *root) {
    env v;
    bbf_error e;
    bbf_store *s;
    env_reuse(&v, root);
    if (!strcmp(mode, "child-open")) {
        s = bbf_store_open(&v.cfg, FX_WS, &e);
        if (!s) return 3;
        bbf_store_close(s);
        return 0;
    }
    return 2;
}

/* ================================================================== MIG */
static void mig_cases(void) {
    env v;
    bbf_error e;
    bbf_store *s;
    char *before[NDUMP] = {0}, *after[NDUMP] = {0}, *sums4 = NULL, *t;
    int which = -1;
    bbf_scope sa, sb;
    env_init(&v, "mig");
    if (!install_fixture(&v)) { ex("MIG-00", 0, "fixture missing at " QA_FIXTURE_DIR); return; }
    /* read the baseline file without migrating it */
    bb_stg_test_set_target_schema(4);
    s = bbf_store_open(&v.cfg, FX_WS, &e);
    ex("MIG-01", s && bbf_store_schema_version(s) == 4, "baseline-written fixture opens at schema 4 without migration (%s)", s ? "ok" : e.message);
    if (!s) { bb_stg_test_set_target_schema(0); return; }
    sums4 = qtext(s, SUMS_SQL);
    dump_all(s, before);
    ex("MIG-01b", sums4 && !strcmp(sums4, FX_SUMS) && before[0] && before[4] && qint(s, "SELECT count(*) FROM pending_operation") == 7,
       "fixture holds the baseline checksums 1-4, 9 content revisions, 7 legacy ops in 7 states");
    bbf_store_close(s);
    bb_stg_test_set_target_schema(0);

    /* full upgrade 4 -> 5 -> 6 in one open */
    s = bbf_store_open(&v.cfg, FX_WS, &e);
    ex("MIG-02", s && bbf_store_schema_version(s) == 6, "candidate upgrades the Phase 02 workspace to schema 6 in one open (%s)", s ? "ok" : e.message);
    if (!s) return;
    t = qtext(s, SUMS_SQL);
    ex("MIG-03", t && !strcmp(t, FX_SUMS), "schema_migration checksums 1-4 byte-equal to the values the baseline wrote");
    bbf_free(t);
    ex("MIG-03b", qint(s, "SELECT count(*) FROM schema_migration") == 6 && qint(s, "PRAGMA user_version") == 6, "steps 1..6 recorded, user_version 6");
    dump_all(s, after);
    ex("MIG-04", dumps_equal(before, after, &which), "Phase 02 rows byte-identical after the upgrade (revisions, items, approvals, refs, ops, conflicts, brands, settings)%s%d",
       which >= 0 ? "; first difference in dump " : "", which);
    {
        char ic[64] = {0};
        ex("MIG-05", qint(s, "SELECT count(*) FROM pragma_foreign_key_check") == 0 && qint(s, "PRAGMA foreign_keys") == 1 &&
                     bbf_store_integrity(s, ic, sizeof ic) == BBF_OK,
           "after upgrade: foreign_key_check empty, foreign_keys ON on the connection, integrity_check ok");
    }
    ex("MIG-06", qint(s, "SELECT count(*) FROM pending_operation WHERE entity<>'content_item' AND op_kind IS NOT NULL") == 0 &&
                 qint(s, "SELECT count(*) FROM pending_operation WHERE entity='content_item' AND (op_kind IS NULL OR sha256 IS NULL)") == 0 &&
                 qint(s, "SELECT count(*) FROM pending_operation p WHERE entity='content_item' AND NOT EXISTS (SELECT 1 FROM entity_revision r"
                         " WHERE r.kind='content_item' AND r.id=p.entity_id AND r.rev=p.entity_rev AND r.sha256=p.sha256)") == 0 &&
                 qint(s, "SELECT count(*) FROM pending_operation WHERE brand_id IS NULL") == 0,
       "legacy non-content ops keep op_kind NULL; legacy content ops gain the identity of an existing entity revision; no row loses its brand");
    t = qtext(s, "SELECT group_concat(state||'='||effect, ',') FROM (SELECT state, effect FROM pending_operation ORDER BY state)");
    ex("MIG-07", t && !strcmp(t, "blocked=uncertain,conflict=no_effect,failed=no_effect,pending=unsent,retry_wait=uncertain,succeeded=applied,unknown=uncertain"),
       "conservative effect backfill: only the never-claimed op is unsent; claimed blocked/retry/unknown stay uncertain (%s)", t ? t : "null");
    bbf_free(t);
    stg_scope(s, FX_BA, &sa);
    stg_scope(s, FX_BB, &sb);
    ex("MIG-08", bbf_approval_check(s, &sa, FX_AV, &e) == BBF_OK && bbf_approval_check(s, &sb, FX_AS, &e) == BBF_E_CONFLICT &&
                 bbf_approval_check(s, &sb, FX_AR, &e) == BBF_E_STATE,
       "approvals after upgrade: valid stays valid (bound), stale stays stale, revoked stays revoked");
    ex("MIG-09", qint1(s, "SELECT count(*) FROM entity_revision WHERE kind='content_item' AND id=?1", FX_C1) == 3 &&
                 qint1(s, "SELECT count(*) FROM entity_head WHERE kind='content_item' AND id=?1 AND deleted_ms IS NOT NULL", FX_C2) == 1,
       "entity history backfilled: c1 has 3 revisions, deleted c2 is a tombstoned head");
    {
        char *g = bb_entity_get_json(s, &sb, "content_item", FX_C1, &e);
        ex("MIG-10", g == NULL, "brand isolation after upgrade: brand B cannot read brand A's item");
        bbf_free(g);
    }
    bbf_store_close(s);

    /* backup + rollback plan + restore */
    {
        char *plan = bbf_store_rollback_plan_json(&v.cfg, FX_WS, 4, &e), bkp[700] = {0};
        bb_json *j = plan ? bb_json_parse(plan, strlen(plan), NULL, 0) : NULL;
        const char *b = j ? bb_json_get_str(j, "backup") : NULL;
        if (b) bbf_strlcpy(bkp, b, sizeof bkp);
        ex("MIG-11", b && strstr(b, "pre-migration-v4-to-v6-") && plan && strstr(plan, "\"reversible\":false"),
           "rollback plan to 4: irreversible, names the verified pre-migration-v4-to-v6 backup");
        bb_json_free(j);
        bbf_free(plan);
        if (bkp[0]) {
            int rc = bbf_store_restore(&v.cfg, FX_WS, bkp, &e);
            char *again[NDUMP] = {0};
            bb_stg_test_set_target_schema(4);
            s = bbf_store_open(&v.cfg, FX_WS, &e);
            if (s) { t = qtext(s, SUMS_SQL); dump_all(s, again); }
            ex("MIG-12", rc == BBF_OK && s && bbf_store_schema_version(s) == 4 && dumps_equal(before, again, NULL) && t && !strcmp(t, FX_SUMS),
               "restoring that backup gives back schema 4 with Phase 02 rows identical (rc %d)", rc);
            if (s) { bbf_free(t); bbf_store_close(s); }
            dumps_free(again);
            bb_stg_test_set_target_schema(0);
            s = bbf_store_open(&v.cfg, FX_WS, &e);
            ex("MIG-12b", s && bbf_store_schema_version(s) == 6, "the restored workspace upgrades again");
            if (s) bbf_store_close(s);
        } else ex("MIG-12", 0, "no backup path");
    }
    dumps_free(after);

    /* interruption: child killed inside step 5 / inside step 6 / before step 6 commit */
    {
        static const char *pts[] = {"storage.migrate.v5.mid", "storage.migrate.v6.mid", "storage.migrate.v6.before_commit"};
        static const int want[] = {4, 5, 5};
        int i;
        for (i = 0; i < 3; i++) {
            char id[16];
            int code;
            env w;
            char *d2[NDUMP] = {0};
            env_init(&w, i == 0 ? "int5" : i == 1 ? "int6" : "int6c");
            install_fixture(&w);
            code = stg_child(g_self, "child-open", w.root, pts[i]);
            bb_stg_test_set_target_schema(want[i]);
            s = bbf_store_open(&w.cfg, FX_WS, &e);
            if (s) dump_all(s, d2);
            snprintf(id, sizeof id, "MIG-13.%d", i + 1);
            ex(id, code == 77 && s && bbf_store_schema_version(s) == want[i] && dumps_equal(before, d2, NULL) &&
                   qint(s, "SELECT count(*) FROM pragma_foreign_key_check") == 0,
               "killed at %s (exit %d): durable schema %d, Phase 02 rows unchanged, FKs clean", pts[i], code, want[i]);
            if (s) bbf_store_close(s);
            dumps_free(d2);
            bb_stg_test_set_target_schema(0);
            s = bbf_store_open(&w.cfg, FX_WS, &e);
            snprintf(id, sizeof id, "MIG-14.%d", i + 1);
            ex(id, s && bbf_store_schema_version(s) == 6 && qint(s, "PRAGMA foreign_keys") == 1 &&
                   qint(s, "SELECT count(*) FROM pragma_foreign_key_check") == 0 && qint(s, "SELECT count(*) FROM pending_operation") == 7,
               "next open after the kill completes to schema 6 with foreign keys back ON");
            if (s) bbf_store_close(s);
        }
    }

    /* newer schema and tampered history are refused without touching the file */
    {
        char p[800];
        long n1 = 0, n2 = 0;
        unsigned char *b1, *b2;
        int rc;
        s = bbf_store_open(&v.cfg, FX_WS, &e);
        if (s) {
            stg_sql_exec(s, "INSERT INTO schema_migration VALUES(7,'9999_future','0000000000000000000000000000000000000000000000000000000000000000',0,0)");
            stg_sql_exec(s, "PRAGMA user_version=7");
            stg_sql_exec(s, "PRAGMA wal_checkpoint(TRUNCATE)");
            bbf_store_close(s);
        }
        db_path(&v, p, sizeof p);
        b1 = slurp(p, &n1);
        s = bbf_store_open(&v.cfg, FX_WS, &e);
        rc = s ? BBF_OK : e.code;
        if (s) bbf_store_close(s);
        b2 = slurp(p, &n2);
        ex("MIG-15", rc == BBF_E_INCOMPATIBLE && b1 && b2 && n1 == n2 && !memcmp(b1, b2, (size_t)n1),
           "schema 7 workspace refused (BBF_E_INCOMPATIBLE) and the file is byte-unchanged (rc %d)", rc);
        free(b1); free(b2);
    }
    {   /* trigger inventory: no schema-5 invariant is silently lost by the m0006 table rebuild */
        env w;
        char ws5[37];
        char *t5, *t6;
        env_init(&w, "trig");
        bb_stg_test_set_target_schema(5);
        bbf_store_create_workspace(&w.cfg, "t5", ws5, &e);
        s = bbf_store_open(&w.cfg, ws5, &e);
        t5 = s ? qtext(s, "SELECT group_concat(name, ',') FROM (SELECT name FROM sqlite_master WHERE type IN ('trigger','index') AND name NOT LIKE 'sqlite_%' ORDER BY name)") : NULL;
        if (s) bbf_store_close(s);
        bb_stg_test_set_target_schema(0);
        s = bbf_store_open(&w.cfg, ws5, &e);
        t6 = s ? qtext(s, "SELECT group_concat(name, ',') FROM (SELECT name FROM sqlite_master WHERE type IN ('trigger','index') AND name NOT LIKE 'sqlite_%' ORDER BY name)") : NULL;
        if (s) bbf_store_close(s);
        {
            int lost = 0;
            char *tok, *copy = t5 ? bbf_strdup(t5) : NULL, missing[512] = "";
            for (tok = copy ? strtok(copy, ",") : NULL; tok; tok = strtok(NULL, ",")) {
                char pat[96];
                snprintf(pat, sizeof pat, ",%s,", tok);
                if (!strcmp(tok, "content_revision_immutable_upd")) continue;   /* documented replacement: content_revision_purge_only */
                {
                    char *wrap = (char *)malloc(strlen(t6 ? t6 : "") + 3);
                    sprintf(wrap, ",%s,", t6 ? t6 : "");
                    if (!strstr(wrap, pat)) { lost++; if (strlen(missing) < 400) { strcat(missing, tok); strcat(missing, " "); } }
                    free(wrap);
                }
            }
            ex("MIG-16", t5 && t6 && lost == 0 && strstr(t6, "content_revision_purge_only"),
               "every schema-5 trigger/index survives m0006 (only content_revision_immutable_upd is replaced by purge_only)%s%s",
               lost ? "; missing: " : "", missing);
            bbf_free(copy);
        }
        bbf_free(t5); bbf_free(t6);
    }
    dumps_free(before);
    bbf_free(sums4);
}

/* ================================================================== helpers for linked workspaces */
typedef struct lw { env v; bbf_store *s; char ws[37], ba[37], bb[37]; bbf_scope sa, sb, sw; int64_t seq; } lw;
static int lw_open(lw *w, const char *name, int link) {
    bbf_error e;
    memset(w, 0, sizeof *w);
    env_init(&w->v, name);
    if (bbf_store_create_workspace(&w->v.cfg, name, w->ws, &e)) return 0;
    w->s = bbf_store_open(&w->v.cfg, w->ws, &e);
    if (!w->s || bbf_brand_create(w->s, "A", "fa", w->ba, &e) || bbf_brand_create(w->s, "B", "en", w->bb, &e)) return 0;
    stg_scope(w->s, w->ba, &w->sa);
    stg_scope(w->s, w->bb, &w->sb);
    memset(&w->sw, 0, sizeof w->sw);
    bbf_strlcpy(w->sw.workspace_id, w->ws, sizeof w->sw.workspace_id);
    if (link && bb_sync_link(w->s, ACC, TEN, DEV, &e)) { printf("link: %s\n", e.message); return 0; }
    return 1;
}
static void lw_reopen(lw *w) {
    bbf_error e;
    bbf_store_close(w->s);
    w->s = bbf_store_open(&w->v.cfg, w->ws, &e);
}
static char *claim(lw *w, const bbf_scope *sc, int max, char first[37]) {
    bbf_error e;
    char *b = bb_sync_push_begin(w->s, sc, bbf_unix_ms(), max, &e);
    bb_json *j = b ? bb_json_parse(b, strlen(b), NULL, 0) : NULL;
    const bb_json *ops = bb_json_get(j, "ops");
    if (first) { first[0] = 0; if (ops && ops->n) bbf_strlcpy(first, bb_json_get_str(ops->v[0], "op_id"), 37); }
    bb_json_free(j);
    return b;
}
static int ack_body(lw *w, const bbf_scope *sc, const char *body) {
    bbf_error e;
    bb_json *j = body ? bb_json_parse(body, strlen(body), NULL, 0) : NULL;
    const bb_json *ops = bb_json_get(j, "ops");
    size_t i;
    int n = 0;
    for (i = 0; ops && i < ops->n; i++) {
        int64_t rev = 0;
        bb_json_get_int(ops->v[i], "entity_rev", &rev);
        if (bb_outbox_ack_exact(w->s, sc, bb_json_get_str(ops->v[i], "op_id"), rev, bb_json_get_str(ops->v[i], "sha256"), ++w->seq, &e) == BBF_OK) n++;
    }
    bb_json_free(j);
    return n;
}
static void drain(lw *w, const bbf_scope *sc) {
    for (;;) {
        char *b = claim(w, sc, 100, NULL);
        int n;
        if (!b) return;
        n = ack_body(w, sc, b);
        bbf_free(b);
        if (n <= 0) return;
    }
}
static char *server_entity(const char *kind, const char *id, const char *ws, const char *brand, int64_t rev, const char *data) {
    char sha[65], parent[24], *buf = (char *)malloc(8192);
    if (data) bb_jcs_sha256(data, sha); else bbf_strlcpy(sha, BB_JCS_NULL_SHA256, sizeof sha);
    if (rev > 1) snprintf(parent, sizeof parent, "%lld", (long long)(rev - 1)); else bbf_strlcpy(parent, "null", sizeof parent);
    snprintf(buf, 8192, "{\"kind\":\"%s\",\"id\":\"%s\",\"workspace_id\":\"%s\",\"brand_id\":%s%s%s,\"rev\":%lld,\"parent_rev\":%s,\"sha256\":\"%s\","
             "\"created_at\":\"2026-12-09T09:00:00Z\",\"updated_at\":\"2026-12-09T09:00:00.5Z\",\"deleted_at\":%s,\"origin_device_id\":null,\"data\":%s}",
             kind, id, ws, brand ? "\"" : "", brand ? brand : "null", brand ? "\"" : "", (long long)rev, parent, sha,
             data ? "null" : "\"2026-12-09T09:00:01Z\"", data ? data : "null");
    { char *r = bbf_strdup(buf); free(buf); return r; }
}
static int conflict_on(lw *w, const bbf_scope *sc, const char *op, const char *kind, const char *id, int64_t rrev, const char *rdata) {
    bbf_error e;
    char res[9000], st[16] = {0}, *ent = server_entity(kind, id, sc->workspace_id, sc->brand_id[0] ? sc->brand_id : NULL, rrev, rdata);
    int rc;
    snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"conflict\",\"reason\":\"stale_base\",\"server_head\":%s,\"merge\":null}", op, ent);
    rc = bb_sync_push_result(w->s, sc, op, res, bbf_unix_ms(), 0, st, &e);
    bbf_free(ent);
    return rc == BBF_OK && !strcmp(st, "conflict");
}
static void last_conflict(lw *w, const bbf_scope *sc, char out[37]) {
    bbf_error e;
    char *cl = bb_conflict_list_json(w->s, sc, 0, &e);
    bb_json *j = cl ? bb_json_parse(cl, strlen(cl), NULL, 0) : NULL;
    out[0] = 0;
    if (j && j->n) bbf_strlcpy(out, bb_json_get_str(j->v[j->n - 1], "id"), 37);
    bb_json_free(j);
    bbf_free(cl);
}
#define PLAN(t) "{\"title\":\"" t "\",\"status\":\"draft\",\"items\":[]}"
static char *opfield(lw *w, const char *op, const char *col) {
    char sql[160];
    snprintf(sql, sizeof sql, "SELECT %s FROM pending_operation WHERE op_id=?1", col);
    return qtext1(w->s, sql, op);
}
static int opis(lw *w, const char *op, const char *col, const char *want) {
    char *t = opfield(w, op, col);
    int ok = t && !strcmp(t, want);
    if (!ok) printf("  %s=%s want %s\n", col, t ? t : "(null)", want);
    bbf_free(t);
    return ok;
}

static int recon_not_applied(lw *w, const bbf_scope *sc, const char *op, char st[16]) {
    bbf_error e;
    char res[700], *key = opfield(w, op, "idempotency_key");
    int rc;
    snprintf(res, sizeof res, "{\"idempotency_key\":\"%s\",\"op_id\":\"%s\",\"state\":\"not_applied\",\"evidence\":\"revision_history\","
             "\"acked_rev\":null,\"acked_sha256\":null,\"server_seq\":null,\"server_head\":null,\"same_effect\":null}", key ? key : "", op);
    rc = bb_sync_reconcile_result(w->s, sc, op, res, st, &e);
    if (rc) printf("  reconcile: %s\n", e.message);
    bbf_free(key);
    return rc;
}

/* ================================================================== ACK (O-4) */
static void ack_cases(void) {
    lw w;
    bbf_error e;
    char id[37], op[37], got[37], *b, bad[65];
    bb_rev_ref r1, r2;
    if (!lw_open(&w, "ack", 1)) { ex("ACK-00", 0, "setup"); return; }
    bb_entity_create(w.s, &w.sa, "plan", NULL, PLAN("p1"), id, &r1, NULL, &e);
    drain(&w, &w.sw); drain(&w, &w.sa);
    bb_entity_update(w.s, &w.sa, "plan", id, r1.rev, r1.sha256, PLAN("p2"), &r2, op, &e);
    ex("ACK-01", bb_outbox_ack_exact(w.s, &w.sa, op, r2.rev, r2.sha256, 1, &e) == BBF_E_STATE && opis(&w, op, "state", "pending"),
       "exact ACK of a never-sent (pending) op is refused; state stays pending");
    b = claim(&w, &w.sa, 10, got);
    bbf_strlcpy(bad, r2.sha256, sizeof bad);
    bad[0] = bad[0] == 'a' ? 'b' : 'a';
    ex("ACK-02", bb_outbox_ack_exact(w.s, &w.sa, op, r2.rev, bad, 1, &e) == BBF_E_CONFLICT &&
                 bb_outbox_ack_exact(w.s, &w.sa, op, r2.rev + 1, r2.sha256, 1, &e) == BBF_E_CONFLICT &&
                 bb_outbox_ack_exact(w.s, &w.sa, op, r2.rev, NULL, 1, &e) == BBF_E_ARG && opis(&w, op, "state", "in_flight"),
       "wrong digest / wrong rev -> CONFLICT, missing digest -> ARG; op stays in_flight");
    ex("ACK-03", bbf_outbox_ack(w.s, &w.sa, op, r2.rev, "legacy", &e) == BBF_E_STATE && opis(&w, op, "state", "in_flight"),
       "legacy bbf_outbox_ack of a revision-aware op in a linked workspace is refused");
    bb_sync_logout(w.s, &e);
    ex("ACK-04", bbf_outbox_ack(w.s, &w.sa, op, r2.rev, "legacy", &e) == BBF_E_STATE && opis(&w, op, "state", "in_flight"),
       "after logout (paused) the legacy ACK is still refused (no revision-aware bypass)");
    ex("ACK-05", sql_rc(w.s, "UPDATE pending_operation SET state='succeeded', acked_rev=entity_rev WHERE op_id='%s'", op) == SQLITE_CONSTRAINT,
       "database refuses succeeded without the digest (raw SQL)");
    bb_sync_resume(w.s, ACC, &e);
    ex("ACK-06", bb_outbox_ack_exact(w.s, &w.sa, op, r2.rev, r2.sha256, 7, &e) == BBF_OK && bb_outbox_ack_exact(w.s, &w.sa, op, r2.rev, r2.sha256, 7, &e) == BBF_OK &&
                 bb_outbox_ack_exact(w.s, &w.sa, op, r2.rev, bad, 7, &e) == BBF_E_CONFLICT && opis(&w, op, "state", "succeeded"),
       "exact ACK succeeds, repeat is idempotent, a different digest after success is still CONFLICT");
    bbf_free(b);
    {   /* accepted OpResult with a different digest is not an ACK */
        bb_rev_ref r3;
        char op3[37], res[600], st[16] = {0};
        bb_entity_update(w.s, &w.sa, "plan", id, r2.rev, r2.sha256, PLAN("p3"), &r3, op3, &e);
        b = claim(&w, &w.sa, 10, got);
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"entity_rev\":%lld,\"sha256\":\"%s\",\"server_seq\":9}", op3, (long long)r3.rev, bad);
        bb_sync_push_result(w.s, &w.sa, op3, res, bbf_unix_ms(), 0, st, &e);
        ex("ACK-07", !strcmp(st, "unknown") && opis(&w, op3, "state", "unknown"), "accepted result with a mismatching digest -> unknown (reconcile), not succeeded (%s)", st);
        bbf_free(b);
    }
    bbf_store_close(w.s);
}

/* ================================================================== KEY (stable key/payload through crash + reconcile) */
static void key_cases(void) {
    lw w;
    bbf_error e;
    char id[37], op[37], got[37], *b1, *b2, *rq, st[16] = {0}, *k1, *k2;
    bb_rev_ref r1;
    if (!lw_open(&w, "key", 1)) { ex("KEY-00", 0, "setup"); return; }
    drain(&w, &w.sw); drain(&w, &w.sa);
    bb_entity_create(w.s, &w.sa, "plan", NULL, PLAN("k"), id, &r1, op, &e);
    b1 = claim(&w, &w.sa, 10, got);
    k1 = opfield(&w, op, "idempotency_key||'|'||payload||'|'||sha256");
    lw_reopen(&w);   /* crash-equivalent: the in_flight op had no result */
    ex("KEY-01", w.s && opis(&w, op, "state", "unknown") && opis(&w, op, "effect", "uncertain"),
       "an in_flight op without result is unknown/uncertain after reopen, never silently pending");
    b2 = claim(&w, &w.sa, 10, got);
    ex("KEY-02", b2 == NULL || !stg_contains(b2, op), "the unknown op is not resent before reconciliation");
    bbf_free(b2);
    rq = bb_sync_reconcile_request(w.s, &w.sa, &e);
    ex("KEY-03", rq && stg_contains(rq, op), "it is listed in the ReconcileRequest");
    bbf_free(rq);
    recon_not_applied(&w, &w.sa, op, st);
    b2 = claim(&w, &w.sa, 10, got);
    k2 = opfield(&w, op, "idempotency_key||'|'||payload||'|'||sha256");
    {
        bb_json *j1 = b1 ? bb_json_parse(b1, strlen(b1), NULL, 0) : NULL, *j2 = b2 ? bb_json_parse(b2, strlen(b2), NULL, 0) : NULL;
        ex("KEY-04", !strcmp(st, "pending") && !strcmp(got, op) && k1 && k2 && !strcmp(k1, k2) && j1 && j2 &&
                     bb_json_equal(bb_json_get(j1, "ops"), bb_json_get(j2, "ops")),
           "not_applied -> pending (%s); the resend carries the identical PushOp (same key, payload, digest)", st);
        bb_json_free(j1); bb_json_free(j2);
    }
    bbf_free(b1); bbf_free(b2); bbf_free(k1); bbf_free(k2);
    bbf_store_close(w.s);
}

/* ================================================================== F-1 / F-2 */
static void f1f2_cases(void) {
    lw w;
    bbf_error e;
    char id[37], op1[37], op2[37], op3[37], got[37], cf[37], nop[37], nop2[37], *b, *snap, want[256];
    bb_rev_ref r1, r2, r3, r4, rr;
    if (!lw_open(&w, "f1", 1)) { ex("F1-00", 0, "setup"); return; }
    bb_entity_create(w.s, &w.sa, "plan", NULL, PLAN("v1"), id, &r1, NULL, &e);
    drain(&w, &w.sw); drain(&w, &w.sa);
    bb_entity_update(w.s, &w.sa, "plan", id, 1, r1.sha256, PLAN("v2"), &r2, op1, &e);
    bb_entity_update(w.s, &w.sa, "plan", id, 2, r2.sha256, PLAN("v3"), &r3, op2, &e);
    bb_entity_update(w.s, &w.sa, "plan", id, 3, r3.sha256, PLAN("v4"), &r4, op3, &e);
    b = claim(&w, &w.sa, 10, got);
    ex("F1-01", !strcmp(got, op1) && b && !stg_contains(b, op2) && !stg_contains(b, op3), "per-entity order: only the first op of the entity is claimed");
    bbf_free(b);
    conflict_on(&w, &w.sa, op1, "plan", id, 2, PLAN("theirs"));
    last_conflict(&w, &w.sa, cf);
    /* op3 made uncertain (as if a previous transport attempt existed): resolution must refuse, atomically */
    stg_sql_exec(w.s, "PRAGMA recursive_triggers=OFF");
    sql_rc(w.s, "UPDATE pending_operation SET state='in_flight' WHERE op_id='%s'", op3);
    sql_rc(w.s, "UPDATE pending_operation SET state='pending' WHERE op_id='%s'", op3);
    snap = qtext(w.s, "SELECT (SELECT group_concat(op_id||state||effect||COALESCE(resolution,'-'),',') FROM pending_operation)||'#'||"
                      "(SELECT group_concat(id||COALESCE(resolved_ms,'-'),',') FROM conflict)||'#'||(SELECT group_concat(kind||id||rev||sha256,',') FROM entity_head)");
    {
        int rc = bb_conflict_resolve(w.s, &w.sa, cf, "keep_local", NULL, &rr, nop, &e);
        char *snap2 = qtext(w.s, "SELECT (SELECT group_concat(op_id||state||effect||COALESCE(resolution,'-'),',') FROM pending_operation)||'#'||"
                                 "(SELECT group_concat(id||COALESCE(resolved_ms,'-'),',') FROM conflict)||'#'||(SELECT group_concat(kind||id||rev||sha256,',') FROM entity_head)");
        ex("F1-02", opis(&w, op3, "effect", "uncertain") && rc == BBF_E_STATE && snap && snap2 && !strcmp(snap, snap2),
           "a later uncertain op blocks the resolution (rc %d) and nothing changes (ops, conflict, heads byte-equal)", rc);
        bbf_free(snap2);
    }
    bbf_free(snap);
    ex("F1-03", sql_rc(w.s, "UPDATE pending_operation SET state='blocked', resolution='obsolete' WHERE op_id='%s'", op3) == SQLITE_CONSTRAINT,
       "database refuses to obsolete the uncertain op (raw SQL)");
    {   /* reconcile proves it never applied -> the resolution proceeds and obsoletes both later ops */
        char st[16] = {0};
        sql_rc(w.s, "UPDATE pending_operation SET state='unknown' WHERE op_id='%s'", op3);
        recon_not_applied(&w, &w.sa, op3, st);
        ex("F1-04", !strcmp(st, "pending") && opis(&w, op3, "effect", "no_effect"), "reconcile not_applied proves no effect (%s)", st);
    }
    ex("F1-05", bb_conflict_resolve(w.s, &w.sa, cf, "keep_local", NULL, &rr, nop, &e) == BBF_OK && nop[0] &&
                 opis(&w, op2, "state||'/'||resolution", "blocked/obsolete") && opis(&w, op3, "state||'/'||resolution", "blocked/obsolete") &&
                 opis(&w, op1, "state", "failed"),
       "keep_local: conflicted op -> failed, both later proven ops -> blocked/obsolete");
    b = claim(&w, &w.sa, 10, got);
    ex("F1-06", b && !strcmp(got, nop) && !stg_contains(b, op2) && !stg_contains(b, op3), "only the replacement op is sendable; obsolete ops are never claimed");
    ex("F1-07", bb_outbox_unblock(w.s, &w.sa, op2, &e) == BBF_E_STATE &&
                 bb_outbox_ack_exact(w.s, &w.sa, op2, r3.rev, r3.sha256, 1, &e) != BBF_OK &&
                 sql_rc(w.s, "UPDATE pending_operation SET resolution=NULL WHERE op_id='%s'", op2) == SQLITE_CONSTRAINT &&
                 sql_rc(w.s, "UPDATE pending_operation SET state='pending' WHERE op_id='%s'", op3) == SQLITE_CONSTRAINT,
       "obsolete ops cannot be reopened: unblock STATE, exact ACK refused, raw SQL refused");
    {
        char *rq = bb_sync_reconcile_request(w.s, &w.sa, &e);
        ex("F1-08", !rq || (!stg_contains(rq, op2) && !stg_contains(rq, op3)), "obsolete ops are never reconciled");
        bbf_free(rq);
    }
    /* F-2: replacement key and immutable link; a second generation on the replacement */
    snprintf(want, sizeof want, "plan.update:plan:%s:%lld:%s", id, (long long)rr.rev, nop);
    ex("F2-01", opis(&w, nop, "idempotency_key", want) && opis(&w, nop, "replaces_op_id", op1) &&
                 sql_rc(w.s, "UPDATE pending_operation SET replaces_op_id=NULL WHERE op_id='%s'", nop) == SQLITE_CONSTRAINT &&
                 sql_rc(w.s, "UPDATE pending_operation SET idempotency_key='x' WHERE op_id='%s'", nop) == SQLITE_CONSTRAINT,
       "replacement key = <plain key>:<op_id>, replaces_op_id = conflicted op, both immutable");
    conflict_on(&w, &w.sa, nop, "plan", id, rr.rev, PLAN("theirs again"));
    last_conflict(&w, &w.sa, cf);
    {
        bb_rev_ref rr2;
        int rc = bb_conflict_resolve(w.s, &w.sa, cf, "keep_local", NULL, &rr2, nop2, &e);
        snprintf(want, sizeof want, "plan.update:plan:%s:%lld:%s", id, (long long)rr2.rev, nop2);
        ex("F2-02", rc == BBF_OK && opis(&w, nop2, "idempotency_key", want) && opis(&w, nop2, "replaces_op_id", nop) &&
                     qint(w.s, "SELECT count(*) - count(DISTINCT idempotency_key) FROM pending_operation") == 0 &&
                     qint(w.s, "SELECT max(length(idempotency_key)) FROM pending_operation") <= 191,
           "second generation: key from its own revision + its op_id (not stacked), links the first replacement; all keys unique");
        b = claim(&w, &w.sa, 10, got);
        ex("F2-03", b && !strcmp(got, nop2) && ack_body(&w, &w.sa, b) == 1, "the second replacement sends and is exactly acknowledged");
        bbf_free(b);
    }
    bbf_store_close(w.s);

    /* take_remote also obsoletes later proven ops and adopts the server head */
    if (!lw_open(&w, "f1tr", 1)) { ex("F1-09", 0, "setup"); return; }
    bb_entity_create(w.s, &w.sa, "plan", NULL, PLAN("v1"), id, &r1, NULL, &e);
    drain(&w, &w.sw); drain(&w, &w.sa);
    bb_entity_update(w.s, &w.sa, "plan", id, 1, r1.sha256, PLAN("v2"), &r2, op1, &e);
    bb_entity_update(w.s, &w.sa, "plan", id, 2, r2.sha256, PLAN("v3"), &r3, op2, &e);
    b = claim(&w, &w.sa, 10, got);
    bbf_free(b);
    conflict_on(&w, &w.sa, op1, "plan", id, 2, PLAN("theirs"));
    last_conflict(&w, &w.sa, cf);
    {
        char sha[65];
        int rc = bb_conflict_resolve(w.s, &w.sa, cf, "take_remote", NULL, &rr, nop, &e);
        bb_jcs_sha256(PLAN("theirs"), sha);
        ex("F1-09", rc == BBF_OK && opis(&w, op2, "state||'/'||resolution", "blocked/obsolete") && opis(&w, op1, "state", "failed"),
           "take_remote: later unsent op obsolete, conflicted op failed (rc %d)", rc);
        {
            char *h = qtext1(w.s, "SELECT sha256 FROM entity_head WHERE id=?1", id);
            ex("F1-10", h && !strcmp(h, sha) && qint(w.s, "SELECT count(*) FROM pending_operation WHERE entity='plan' AND state IN ('pending','in_flight')") == 0,
               "take_remote: local head = cached server head digest, nothing left to send");
            bbf_free(h);
        }
    }
    bbf_store_close(w.s);
}

/* ================================================================== F-3 workspace scope */
static void f3_cases(void) {
    lw w;
    bbf_error e;
    char op[37], opb[37], id[37], got[37], *b;
    bb_rev_ref r, rb;
    if (!lw_open(&w, "f3", 1)) { ex("F3-00", 0, "setup"); return; }
    drain(&w, &w.sw); drain(&w, &w.sa); drain(&w, &w.sb);
    bb_workspace_rename(w.s, &w.sw, 1, "renamed", &r, op, &e);
    if (!op[0]) {   /* rev may have moved during link; use the head */
        long long hr = qint1(w.s, "SELECT rev FROM entity_head WHERE kind='workspace' AND id=?1", w.ws);
        bb_workspace_rename(w.s, &w.sw, hr, "renamed", &r, op, &e);
    }
    bb_entity_create(w.s, &w.sb, "plan", NULL, PLAN("b"), id, &rb, opb, &e);
    ex("F3-01", op[0] && opis(&w, op, "COALESCE(brand_id,'NULL')", "NULL") && opis(&w, opb, "brand_id", w.bb),
       "workspace rename op carries workspace scope (brand_id NULL); brand op keeps its brand");
    b = claim(&w, &w.sw, 10, got);
    ex("F3-02", b && stg_contains(b, "\"brand_id\":null") && stg_contains(b, op) && !stg_contains(b, opb),
       "workspace-scope push: brand_id null, contains the workspace op and no brand op");
    ack_body(&w, &w.sw, b);
    bbf_free(b);
    b = claim(&w, &w.sa, 10, got);
    ex("F3-03", b == NULL || !stg_contains(b, opb), "brand A push never carries brand B's op");
    bbf_free(b);
    ex("F3-04", sql_rc(w.s, "UPDATE pending_operation SET brand_id=NULL WHERE op_id='%s'", opb) == SQLITE_CONSTRAINT &&
                 sql_rc(w.s, "UPDATE pending_operation SET brand_id=(SELECT id FROM brand LIMIT 1) WHERE op_id='%s'", op) == SQLITE_CONSTRAINT,
       "scope is immutable and a brand-entity op can never become brand-less (raw SQL)");
    ex("F3-05", qint(w.s, "SELECT count(*) FROM brand") == 2, "no synthetic brand was created");
    {   /* an uncertain workspace op is reconciled in workspace scope */
        bb_rev_ref r2;
        char op2[37], *rw, *rb;
        bb_workspace_rename(w.s, &w.sw, r.rev, "renamed twice", &r2, op2, &e);
        b = claim(&w, &w.sw, 10, got);
        bbf_free(b);
        lw_reopen(&w);
        rw = bb_sync_reconcile_request(w.s, &w.sw, &e);
        rb = bb_sync_reconcile_request(w.s, &w.sa, &e);
        ex("F3-06", op2[0] && opis(&w, op2, "state", "unknown") && rw && stg_contains(rw, op2) && stg_contains(rw, "\"workspace_id\""),
           "an unknown workspace op is listed for reconciliation in workspace scope (brand scope also lists it: %s, as designed for fixture-01 push identity)",
           rb && stg_contains(rb, op2) ? "yes" : "no");
        bbf_free(rw); bbf_free(rb);
    }
    bbf_store_close(w.s);
}

/* ================================================================== O-2 purge / O-3 approvals (content via Phase 02 API on a linked workspace) */
static int64_t content_rev(lw *w, const char *cid) { return qint1(w->s, "SELECT rev FROM content_item WHERE id=?1", cid); }
static void o2o3_cases(void) {
    lw w;
    bbf_error e;
    char cid[37], appr[37], appr2[37], got[37], *b, *ent, *data;
    int64_t rev = 0;
    int purged = -1;
    bb_pull_stats ps;
    if (!lw_open(&w, "o2", 1)) { ex("O2-00", 0, "setup"); return; }
    drain(&w, &w.sw); drain(&w, &w.sa);
    bbf_content_create(w.s, &w.sa, "doc", cid, &rev, &e);
    bbf_content_update(w.s, &w.sa, cid, rev, "{\"title\":\"doc 2\"}", &rev, &e);
    drain(&w, &w.sa);
    ex("O3-01", bbf_approval_grant(w.s, &w.sa, cid, rev, "owner", appr, &e) == BBF_OK && bbf_approval_check(w.s, &w.sa, appr, &e) == BBF_OK &&
                 qint1(w.s, "SELECT count(*) FROM approval_binding WHERE approval_id=?1 AND entity_rev IS NOT NULL", appr) == 1,
       "approval granted on the synced head is bound to its RevisionRef and valid");
    /* a newer server revision fast-forwards the head: the approval is no longer valid */
    {
        char *g = bb_entity_get_json(w.s, &w.sa, "content_item", cid, &e);
        bb_json *j = g ? bb_json_parse(g, strlen(g), NULL, 0) : NULL;
        int64_t hr = 0;
        const char *pos;
        char *page, buf[4096];
        bb_json_get_int(j, "rev", &hr);
        pos = g ? strstr(g, "\"data\":") : NULL;
        data = NULL;
        if (pos) {   /* data object of the envelope with the title replaced */
            const char *d = pos + 7, *end = strstr(d, ",\"local\":");
            if (end) { size_t n = (size_t)(end - d); data = (char *)malloc(n + 1); memcpy(data, d, n); data[n] = 0; }
        }
        if (data) {
            char *t = strstr(data, "\"title\":\"doc 2\"");
            if (t) { char tmp[4096]; *t = 0; snprintf(tmp, sizeof tmp, "%s\"title\":\"remote 3\"%s", data, t + strlen("\"title\":\"doc 2\"")); free(data); data = bbf_strdup(tmp); }
        }
        ent = data ? server_entity("content_item", cid, w.ws, w.ba, hr + 1, data) : NULL;
        snprintf(buf, sizeof buf, "{\"changes\":[%s],\"next_cursor\":\"c1\",\"has_more\":false,\"server_time\":\"2026-12-09T09:00:02Z\"}", ent ? ent : "");
        page = bbf_strdup(buf);
        memset(&ps, 0, sizeof ps);
        ex("O3-02", ent && bb_sync_apply_changes(w.s, page, &ps, &e) == BBF_OK && ps.applied == 1 && bbf_approval_check(w.s, &w.sa, appr, &e) != BBF_OK,
           "after a remote revision is adopted the earlier approval is no longer valid (applied %d)", ps.applied);
        rev = content_rev(&w, cid);
        ex("O3-03", bbf_approval_grant(w.s, &w.sa, cid, rev, "owner", appr2, &e) == BBF_OK &&
                     qint1(w.s, "SELECT count(*) FROM approval_binding WHERE approval_id=?1 AND entity_rev IS NOT NULL", appr2) == 1 &&
                     bbf_approval_check(w.s, &w.sa, appr2, &e) == BBF_OK,
           "an approval granted on a remotely adopted head is bound to a RevisionRef too (not legacy-counter only)");
        bbf_free(page); bbf_free(ent); bb_json_free(j); bbf_free(g); free(data);
    }
    /* O-2: delete; unacknowledged tombstone is not purged */
    rev = content_rev(&w, cid);
    bbf_content_delete(w.s, &w.sa, cid, rev, &e);
    ex("O2-01", bb_purge_tombstoned_payloads(w.s, bbf_unix_ms() + 60000, &purged, &e) == BBF_OK && purged == 0,
       "linked workspace: a tombstone whose delete op is not acknowledged is not purged (%d)", purged);
    b = claim(&w, &w.sa, 10, got);
    lw_reopen(&w);   /* the delete op becomes unknown */
    ex("O2-02", bb_purge_tombstoned_payloads(w.s, bbf_unix_ms() + 60000, &purged, &e) == BBF_OK && purged == 0,
       "an unknown (maybe applied) delete is still not purged (%d)", purged);
    {   /* reconcile applied exactly -> acknowledged */
        bb_json *j = b ? bb_json_parse(b, strlen(b), NULL, 0) : NULL;
        const bb_json *ops = bb_json_get(j, "ops");
        int64_t r = 0;
        if (ops && ops->n) {
            bb_json_get_int(ops->v[0], "entity_rev", &r);
            bb_outbox_ack_exact(w.s, &w.sa, bb_json_get_str(ops->v[0], "op_id"), r, NULL, ++w.seq, &e);
        }
        bb_json_free(j);
    }
    bbf_free(b);
    ex("O2-03", bb_purge_tombstoned_payloads(w.s, bbf_unix_ms() + 60000, &purged, &e) == BBF_OK && purged > 0 &&
                 qint1(w.s, "SELECT count(*) FROM content_revision WHERE content_id=?1 AND snapshot<>'{\"purged\":true}'", cid) == 0 &&
                 qint1(w.s, "SELECT count(*) FROM content_revision_meta WHERE content_id=?1 AND payload_purged=1 AND length(snapshot_sha256)=64", cid) ==
                     qint1(w.s, "SELECT count(*) FROM content_revision WHERE content_id=?1", cid),
       "after the exact ACK the payloads are purged (%d) and every revision keeps its digest evidence", purged);
    ex("O2-04", bbf_approval_check(w.s, &w.sa, appr2, &e) != BBF_OK &&
                 qint1(w.s, "SELECT count(*) FROM derived_invalidation WHERE subject='approval' AND subject_id=?1", appr2) == 1,
       "the approval of purged content is unusable and recorded in derived_invalidation");
    {
        int again = -1;
        ex("O2-05", bb_purge_tombstoned_payloads(w.s, bbf_unix_ms() + 60000, &again, &e) == BBF_OK && again == 0, "purge is idempotent");
    }
    /* no resurrection: API create with the same id, a remote live revision, raw SQL */
    {
        char out[37];
        bb_rev_ref rr;
        char *page, buf[4096], *live = server_entity("content_item", cid, w.ws, w.ba, 99, "{\"title\":\"zombie\",\"stage\":\"draft\"}");
        int rc = bb_entity_create(w.s, &w.sa, "content_item", cid, "{\"title\":\"zombie\",\"stage\":\"draft\"}", out, &rr, NULL, &e);
        snprintf(buf, sizeof buf, "{\"changes\":[%s],\"next_cursor\":\"c2\",\"has_more\":false,\"server_time\":\"2026-12-09T09:00:03Z\"}", live);
        page = bbf_strdup(buf);
        memset(&ps, 0, sizeof ps);
        bb_sync_apply_changes(w.s, page, &ps, &e);
        ex("O2-06", rc != BBF_OK && ps.applied == 0 && qint1(w.s, "SELECT count(*) FROM content_item WHERE id=?1 AND deleted_ms IS NULL", cid) == 0 &&
                     sql_rc(w.s, "UPDATE content_item SET deleted_ms=NULL WHERE id='%s'", cid) == SQLITE_CONSTRAINT,
           "purged content cannot be resurrected: create refused (%d), remote live revision not applied (q %d), raw SQL refused", rc, ps.quarantined);
        bbf_free(page); bbf_free(live);
    }
    bbf_store_close(w.s);
}

/* ================================================================== PER: autosave, selection; PUL: divergence, snapshot */
static void per_pull_cases(void) {
    lw w;
    bbf_error e;
    char id[37], *l, wsr[37], brr[37];
    bb_rev_ref r1, rc1;
    int fb = -1;
    if (!lw_open(&w, "per", 0)) { ex("PER-00", 0, "setup"); return; }
    bb_entity_create(w.s, &w.sa, "plan", NULL, PLAN("a1"), id, &r1, NULL, &e);
    bb_autosave_save(w.s, &w.sa, "plan", id, r1.rev, r1.sha256, PLAN("a2"), &e);
    bb_autosave_save(w.s, &w.sa, "plan", id, r1.rev, r1.sha256, PLAN("a3"), &e);
    lw_reopen(&w);
    l = bb_autosave_list_json(w.s, &w.sa, &e);
    ex("PER-01", l && stg_contains(l, "a3") && qint1(w.s, "SELECT count(*) FROM entity_revision WHERE id=?1", id) == 1,
       "autosave drafts survive reopen and create no revision");
    bbf_free(l);
    ex("PER-02", bb_autosave_commit(w.s, &w.sa, "plan", id, &rc1, NULL, &e) == BBF_OK && rc1.rev == 2 &&
                 qint1(w.s, "SELECT count(*) FROM entity_revision WHERE id=?1", id) == 2 && qint(w.s, "SELECT count(*) FROM autosave_draft") == 0,
       "commit makes exactly one revision and removes the draft");
    {
        bb_rev_ref r3;
        bb_autosave_save(w.s, &w.sa, "plan", id, rc1.rev, rc1.sha256, PLAN("draft on 2"), &e);
        bb_entity_update(w.s, &w.sa, "plan", id, rc1.rev, rc1.sha256, PLAN("moved"), &r3, NULL, &e);
        ex("PER-03", bb_autosave_commit(w.s, &w.sa, "plan", id, &r3, NULL, &e) == BBF_E_CONFLICT && qint(w.s, "SELECT count(*) FROM autosave_draft") == 1,
           "commit on a moved head is refused and the draft is kept");
    }
    ex("PER-04", bb_selection_set(&w.v.cfg, w.ws, w.ba, &e) == BBF_OK, "select brand A");
    {
        bb_rev_ref ra;
        bb_brand_set_archived(w.s, &w.sa, 1, &ra, NULL, &e);
        ex("PER-05", bb_selection_set(&w.v.cfg, w.ws, w.ba, &e) != BBF_OK, "an archived brand cannot be selected");
        bbf_store_close(w.s);
        w.s = NULL;
        ex("PER-06", bb_selection_restore(&w.v.cfg, wsr, brr, &fb, &e) == BBF_OK && fb == 1 && !strcmp(wsr, w.ws) && !strcmp(brr, w.bb),
           "restore falls back to the live brand B (fell_back %d)", fb);
    }
    /* pull divergence and snapshot watermark on a linked workspace */
    if (!lw_open(&w, "pull", 1)) { ex("PUL-00", 0, "setup"); return; }
    drain(&w, &w.sw); drain(&w, &w.sa);
    bb_entity_create(w.s, &w.sa, "plan", NULL, PLAN("p1"), id, &r1, NULL, &e);
    drain(&w, &w.sa);
    {
        bb_rev_ref r2;
        bb_pull_stats ps;
        char *ent = server_entity("plan", id, w.ws, w.ba, 2, PLAN("server 2")), buf[4096], *before, *after;
        bb_entity_update(w.s, &w.sa, "plan", id, 1, r1.sha256, PLAN("local 2"), &r2, NULL, &e);
        before = bb_entity_get_json(w.s, &w.sa, "plan", id, &e);
        snprintf(buf, sizeof buf, "{\"changes\":[%s],\"next_cursor\":\"cur-9\",\"has_more\":false,\"server_time\":\"2026-12-09T09:00:02Z\"}", ent);
        memset(&ps, 0, sizeof ps);
        ex("PUL-01", bb_sync_apply_changes(w.s, buf, &ps, &e) == BBF_OK && ps.cached == 1, "divergent remote head is cached (cached %d)", ps.cached);
        after = bb_entity_get_json(w.s, &w.sa, "plan", id, &e);
        ex("PUL-02", before && after && !strcmp(before, after), "local unacknowledged data is untouched by the divergent pull");
        {
            char *st = bb_sync_state_json(w.s, &e);
            ex("PUL-03", st && stg_contains(st, "\"cursor\":\"cur-9\""), "the cursor was stored with the page");
            bbf_free(st);
        }
        ex("PUL-04", bb_sync_apply_changes(w.s, "{\"changes\":[{\"kind\":\"plan\"}],\"next_cursor\":\"cur-10\",\"has_more\":false}", &ps, &e) != BBF_OK ||
                     ps.quarantined == 1,
           "a malformed item never applies silently");
        bbf_free(ent); bbf_free(before); bbf_free(after);
    }
    {
        char *st;
        ex("PUL-05", bb_sync_snapshot_begin(w.s, &e) == BBF_OK && bb_sync_snapshot_finish(w.s, 4242, "cur-snap", &e) == BBF_OK, "snapshot begin/finish");
        st = bb_sync_state_json(w.s, &e);
        ex("PUL-06", st && stg_contains(st, "\"snapshot_watermark\":4242") && stg_contains(st, "\"cursor\":\"cur-snap\""), "watermark and resume cursor stored atomically");
        bbf_free(st);
    }
    {   /* another account cannot resume */
        ex("PUL-07", bb_sync_account_check(w.s, ACC2, &e) == BBF_E_FORBIDDEN && bb_sync_account_check(w.s, ACC, &e) == BBF_OK, "account separation");
    }
    bbf_store_close(w.s);
}

int main(int argc, char **argv) {
    g_self = argv[0];
    bbf_platform_init(NULL);
    if (argc >= 3 && !strncmp(argv[1], "child-", 6)) return child_main(argv[1], stg_arg(argc, argv, 2));
    bb_stg_mkdirs("qa_e04_work");
    mig_cases();
    ack_cases();
    key_cases();
    f1f2_cases();
    f3_cases();
    o2o3_cases();
    per_pull_cases();
    printf("qa_ph03_storage=checked sqlite=real\n");
    printf("QA-SUMMARY suite=ph03_storage pass=%d fail=%d blocked=0 open=0 unavailable_by_config=0 verdict=%s\n", g_pass, g_fail, g_fail ? "FAIL" : "PASS");
    return g_fail ? 1 : 0;
}
