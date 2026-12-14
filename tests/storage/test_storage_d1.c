/* PH03-W02-INT01 — owner decision D-1 (cached workspace authority ceiling = 7 days, 604800 s) and the mandatory
 * local-first boundary (owner decision record OWNER_DECISION_D1.md, Issue #79).
 *
 *  D1-01  the ceiling is pinned: BB_AUTHORITY_MAX_AGE_MS == 604800000 ms, and the header refuses a compile-time override
 *         (#error guard, no #ifndef); checked here against the source so CI fails if the pin is weakened (O-8)
 *  D1-02  the seven-day boundary on a linked workspace with a cached (not live) authority: inside the ceiling the cached
 *         role works offline; one millisecond past it, 8 days and 29 days (all fresh under the former 30-day ceiling)
 *         fail closed as unknown/read-only ("stale")
 *  D1-03  expiry preserves local work: the head, the revision history and the pending operations (outbox) are unchanged
 *         by the refusal and by reopening; nothing is discarded, rewritten or marked sent
 *  D1-04  live authority restoration: a live server confirmation (/me) restores writes and the earlier pending
 *         operations are still pending; a cached re-set dated past the ceiling does not
 *  D1-05  local-first: a never-linked (independent local) workspace is the device owner with no authority record, no
 *         network and no expiry; a clock far in the future (fault-injection builds) and a forged expired authority record
 *         change nothing; a linked workspace's expiry never affects an independent local workspace
 *  D1-06  D-2 unchanged: a newly linked workspace is unknown/read-only (awaiting_membership) until /me */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BB_REPO_ROOT
#define BB_REPO_ROOT "."
#endif
#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
#define DAY_MS 86400000LL

static char *q1(bbf_store *s, const char *sql, const char *a) { return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a); }
static void head(bbf_store *s, const char *kind, const char *id, bb_rev_ref *r) {
    bb_stg_head h;
    bb_stg_head_load(s, kind, id, &h);
    memset(r, 0, sizeof *r);
    r->rev = h.rev;
    bbf_strlcpy(r->sha256, h.sha256, sizeof r->sha256);
    bb_stg_head_free(&h);
}
static int auth_has(bbf_store *s, const char *needle) {
    bbf_error e;
    char *j = bb_store_authority_json(s, &e);
    int ok = j && stg_contains(j, needle);
    if (!ok) printf("  authority %s lacks %s\n", j ? j : "(null)", needle);
    bbf_free(j);
    return ok;
}
static bbf_store *fresh(stg_env *v, const char *name, char ws[37], char b1[37], bbf_scope *s1) {
    bbf_error e;
    bbf_store *s;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) return NULL;
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) return NULL;
    stg_scope(s, b1, s1);
    return s;
}
static int write_title(bbf_store *s, const bbf_scope *sc, const char *cid, const char *title, bbf_error *e) {
    bb_rev_ref r, o;
    char doc[128];
    head(s, "content_item", cid, &r);
    snprintf(doc, sizeof doc, "{\"title\":\"%s\",\"stage\":\"draft\"}", title);
    return bb_entity_update(s, sc, "content_item", cid, r.rev, r.sha256, doc, &o, NULL, e);
}
/* head data | revision count | pending operations (id:state) — the user's saved local work */
static char *local_work(bbf_store *s, const char *cid) {
    char sql[600];
    (void)cid;
    snprintf(sql, sizeof sql, "SELECT (SELECT data FROM entity_head WHERE id=?1) || '|' || (SELECT count(*) FROM entity_revision)"
                              " || '|' || (SELECT group_concat(op_id || ':' || state, ',') FROM (SELECT op_id, state FROM pending_operation ORDER BY seq))");
    return q1(s, sql, cid);
}
static long long pending_count(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM pending_operation WHERE state='pending'"); }

/* ================================================================ D1-01 pinned constant */
static void test_pinned(void) {
    char path[BB_STG_PATH_MAX], buf[8192];
    FILE *f;
    size_t n;
    CHECK(BB_AUTHORITY_MAX_AGE_MS == 604800000LL);
    CHECK(BB_AUTHORITY_MAX_AGE_MS == 7LL * DAY_MS);
    CHECK(BB_AUTHORITY_MAX_AGE_S == 604800LL);
    snprintf(path, sizeof path, "%s/src/storage/bb_stg_policy.h", BB_REPO_ROOT);
    f = fopen(path, "rb");
    CHECK(f != NULL);
    if (!f) return;
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    CHECK(stg_contains(buf, "#define BB_AUTHORITY_MAX_AGE_S 604800LL"));
    CHECK(stg_contains(buf, "#if defined(BB_AUTHORITY_MAX_AGE_MS) || defined(BB_AUTHORITY_MAX_AGE_S)"));
    CHECK(stg_contains(buf, "#error"));
    CHECK(!stg_contains(buf, "#ifndef BB_AUTHORITY_MAX_AGE"));
    printf("EVIDENCE D1-01 BB_AUTHORITY_MAX_AGE_MS=%lld (7 days), compile-time override refused by #error\n", (long long)BB_AUTHORITY_MAX_AGE_MS);
}

/* ================================================================ D1-02..D1-04 linked: boundary, preservation, restore */
static void test_linked(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], *w0, *w1;
    bbf_scope s1;
    bb_rev_ref r;
    long long p0;
    bbf_store *s = fresh(v, "d1-linked", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"x\",\"stage\":\"draft\"}", cid, &r, NULL, &e) == BBF_OK);
    /* D1-06 D-2: linked alone is unknown/read-only until /me */
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(auth_has(s, "\"reason\":\"awaiting_membership\"") && auth_has(s, "\"actions\":[\"read\"]"));
    CHECK(write_title(s, &s1, cid, "early", &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "awaiting_membership"));
    CHECK(bb_store_set_authority(s, "owner", 1, ACC, 0, &e) == BBF_OK);   /* /me: live owner */
    CHECK(auth_has(s, "\"basis\":\"linked_live\""));
    CHECK(write_title(s, &s1, cid, "online", &e) == BBF_OK);
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);   /* offline session: cached only */
    if (!s) { CHECK(0); return; }
    CHECK(auth_has(s, "\"basis\":\"linked_cached\""));

    /* D1-02 inside the ceiling: the cached role keeps working offline */
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, bbf_unix_ms() - BB_AUTHORITY_MAX_AGE_MS + 60000, &e) == BBF_OK);
    CHECK(auth_has(s, "\"basis\":\"linked_cached\"") && auth_has(s, "\"role\":\"owner\""));
    CHECK(write_title(s, &s1, cid, "offline 7d-1min", &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, bbf_unix_ms() - 6 * DAY_MS, &e) == BBF_OK);
    CHECK(write_title(s, &s1, cid, "offline 6d", &e) == BBF_OK);
    p0 = pending_count(s);
    CHECK(p0 >= 2);   /* the offline edits are queued for the server, which reauthorizes them */

    /* D1-02 past the ceiling: one millisecond, 8 days, 29 days -> unknown/read-only (stale) */
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, bbf_unix_ms() - BB_AUTHORITY_MAX_AGE_MS - 1, &e) == BBF_OK);
    CHECK(auth_has(s, "\"basis\":\"unknown\"") && auth_has(s, "\"reason\":\"stale\"") && auth_has(s, "\"actions\":[\"read\"]"));
    w0 = local_work(s, cid);
    CHECK(write_title(s, &s1, cid, "expired", &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "permission_unknown") && stg_contains(e.message, "stale"));
    printf("EVIDENCE D1-02 7d+1ms: %s\n", e.message);
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, bbf_unix_ms() - 8 * DAY_MS, &e) == BBF_OK);
    CHECK(auth_has(s, "\"reason\":\"stale\""));
    CHECK(write_title(s, &s1, cid, "expired 8d", &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "stale"));
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, bbf_unix_ms() - 29 * DAY_MS, &e) == BBF_OK);
    CHECK(write_title(s, &s1, cid, "expired 29d", &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "stale"));

    /* D1-03 expiry preserves saved local work and pending operations (no discard, no rewrite, not marked sent) */
    w1 = local_work(s, cid);
    CHECK(w0 && w1 && !strcmp(w0, w1));
    CHECK(w1 && stg_contains(w1, "offline 6d"));
    CHECK(pending_count(s) == p0);
    bbf_free(w1);
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); bbf_free(w0); return; }
    CHECK(auth_has(s, "\"reason\":\"stale\""));
    w1 = local_work(s, cid);
    CHECK(w0 && w1 && !strcmp(w0, w1));
    CHECK(pending_count(s) == p0);
    {   /* reads stay available */
        char *t = q1(s, "SELECT json_extract(data,'$.title') FROM entity_head WHERE id=?1", cid);
        CHECK(t && !strcmp(t, "offline 6d"));
        bbf_free(t);
    }
    printf("EVIDENCE D1-03 expired: head/revisions/outbox unchanged (%lld pending)\n", p0);
    bbf_free(w0); bbf_free(w1);

    /* D1-04 a cached re-set dated past the ceiling does not restore; a live /me confirmation does */
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, bbf_unix_ms() - BB_AUTHORITY_MAX_AGE_MS - 1000, &e) == BBF_OK);
    CHECK(write_title(s, &s1, cid, "still expired", &e) == BBF_E_FORBIDDEN);
    CHECK(bb_store_set_authority(s, "owner", 1, ACC, 0, &e) == BBF_OK);
    CHECK(auth_has(s, "\"basis\":\"linked_live\""));
    CHECK(write_title(s, &s1, cid, "restored", &e) == BBF_OK);
    CHECK(pending_count(s) == p0 + 1);   /* the earlier queued edits are still pending, plus the new one */
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);   /* the live confirmation renewed the cached record */
    if (!s) { CHECK(0); return; }
    CHECK(auth_has(s, "\"basis\":\"linked_cached\""));
    CHECK(write_title(s, &s1, cid, "offline again", &e) == BBF_OK);
    printf("EVIDENCE D1-04 live /me restored writes; pending ops kept\n");
    bbf_store_close(s);
}

/* ================================================================ D1-05 local-first boundary */
static void test_local_first(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], cid2[37], lws[37], lb1[37], lcid[37], rec[512];
    bbf_scope s1, ls1;
    bb_rev_ref r;
    int offset_ok;
    bbf_store *s = fresh(v, "d1-local", ws, b1, &s1);
    bbf_store *l;
    if (!s) { CHECK(0); return; }
    CHECK(auth_has(s, "\"basis\":\"local_owner\"") && auth_has(s, "\"role\":\"owner\""));
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"local\",\"stage\":\"draft\"}", cid, &r, NULL, &e) == BBF_OK);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM workspace_setting WHERE substr(k,1,10)='authority/'") == 0);   /* needs no record */

    /* a year and a month offline (fault-injection builds move the device clock) */
    offset_ok = bbf_fault_set(BBF_FAULT_CLOCK_OFFSET, NULL, 400 * DAY_MS) == BBF_OK;
    printf("EVIDENCE D1-05 clock offset +400d: %s\n", offset_ok ? "applied" : "not available in this build (as_of checks only)");
    CHECK(auth_has(s, "\"basis\":\"local_owner\""));
    CHECK(write_title(s, &s1, cid, "a year offline", &e) == BBF_OK);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"new\",\"stage\":\"draft\"}", cid2, &r, NULL, &e) == BBF_OK);
    CHECK(bbf_ws_setting_set(s, "app.default_brand", b1, &e) == BBF_OK);
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); bbf_fault_clear_all(); return; }
    CHECK(auth_has(s, "\"basis\":\"local_owner\""));
    CHECK(write_title(s, &s1, cid, "reopened", &e) == BBF_OK);

    /* an expired (or forged) authority record in an independent local workspace is never consulted */
    snprintf(rec, sizeof rec, "INSERT OR REPLACE INTO workspace_setting VALUES('authority/v1','{\"account_id\":\"%s\",\"tenant_id\":\"%s\","
                              "\"device_id\":\"%s\",\"role\":\"viewer\",\"basis\":\"linked_cached\",\"as_of_ms\":1}',1)", ACC, TEN, DEV);
    CHECK(stg_sql_exec(s, rec) == 0);
    CHECK(auth_has(s, "\"basis\":\"local_owner\"") && auth_has(s, "\"role\":\"owner\""));
    CHECK(write_title(s, &s1, cid, "unaffected", &e) == BBF_OK);
    bbf_fault_clear_all();

    /* a linked workspace past the ceiling never affects an independent local workspace in the same process */
    l = fresh(v, "d1-linked-neighbour", lws, lb1, &ls1);
    if (!l) { CHECK(0); bbf_store_close(s); return; }
    CHECK(bb_entity_create(l, &ls1, "content_item", NULL, "{\"title\":\"l\",\"stage\":\"draft\"}", lcid, &r, NULL, &e) == BBF_OK);
    CHECK(bbf_sync_link(l, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(l, "owner", 0, ACC, bbf_unix_ms() - 8 * DAY_MS, &e) == BBF_OK);
    CHECK(write_title(l, &ls1, lcid, "expired", &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "stale"));
    CHECK(auth_has(s, "\"basis\":\"local_owner\""));
    CHECK(write_title(s, &s1, cid, "neighbour expired, still mine", &e) == BBF_OK);
    printf("EVIDENCE D1-05 independent local workspace: owner, no record, no expiry, no network\n");
    bbf_store_close(l);
    bbf_store_close(s);
}

int main(int argc, char **argv) {
    stg_env v;
    (void)argc; (void)argv;
    bb_stg_test_set_target_schema(0);
    stg_env_init(&v, "d1");
    test_pinned();
    test_linked(&v);
    test_local_first(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_d1");
}
