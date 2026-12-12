/* BB-SYNC-I02 — QA01-C1 regression: the held-pending ownership class (bb_emit_class.hold_cond) of the canonical emission
 * boundary, proven on a REAL asset (bbf_asset_register + the asset entity of the same id, as an attach creates it) with
 * the exact three-row shape PH07-PUB INT02 registers (CONSUMER_ADOPTION.md section 2; the unresolved predicate below is
 * BB_STG_PUB_UNRESOLVED_SQL of 688ee431 byte for byte, with BB_STG_EMIT_REF_COND for the byte-identical BB_STG_REF_COND).
 *
 *  HO-1 unresolved, unlinked: local writes of the asset are accepted; link is refused publication_asset_unresolved
 *       (ownership_unresolved), nothing updated or queued; a DELETED unresolved asset never blocks link
 *  HO-2 unresolved, linked by an older build: writes are enqueued (never refused); every op of the asset is held
 *       ownership_unresolved, a dependant held dependency, the draft held local_only; ordinary content is sent; held
 *       rows are byte-identical after push / claim and after a re-open (durable)
 *  HO-3 Keep on this device (ownership marker): the same ops are now held local_only, never ownership_unresolved, also
 *       with another hold class matching the asset (explicit local ownership wins); a further write is refused
 *  HO-4 Allow it to sync (resolution record): the held ops are released unchanged and sent in their original order,
 *       the dependant after the asset op it follows (rev 2); the draft stays held
 *  HO-5 the resolutions before link: Allow -> link succeeds and queues the asset; Keep -> link succeeds, asset not queued
 * Negative control NC-X1 (seed 1b removed from bb_stg_emit_prepare): HO-2 detects the unresolved asset being sent. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bb_stg_emit.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_ext.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
#define DRAFT_SCHEMA "blueberry.publication_draft.v1"

/* PH07-PUB-INT02 BB_STG_PUB_UNRESOLVED_SQL (src/storage/bb_stg_policy.h @ 688ee431), verbatim */
#define PUB_UNRESOLVED_SQL(K, I, W) \
    "(" K "='asset' AND NOT EXISTS (SELECT 1 FROM workspace_setting un_m WHERE un_m.k IN ('pubown/asset/'||" I ",'pubown/resolution/'||" I "))" \
    " AND NOT EXISTS (SELECT 1 FROM entity_head un_h WHERE un_h.kind='asset' AND un_h.id=" I " AND un_h.synced_rev IS NOT NULL)" \
    " AND EXISTS (SELECT 1 FROM entity_revision un_r JOIN json_tree(un_r.data) un_t WHERE un_r.workspace_id=" W " AND un_r.kind='document'" \
    " AND un_r.data IS NOT NULL AND json_extract(un_r.data,'$.schema')='" DRAFT_SCHEMA "' AND un_t.atom=" I \
    " AND " BB_STG_EMIT_REF_COND("un_r.data", "un_t") "))"

/* the three Publishing rows (CONSUMER_ADOPTION.md section 2), registered through the test hook */
static const bb_emit_class PUB_DRAFT = { "publication_draft", "PH07-PUB", "document", DRAFT_SCHEMA, NULL, "publication_local_dependency", NULL };
static const bb_emit_class PUB_ASSET = { "publication_asset", "PH07-PUB", "asset", NULL, "pubown/asset/", "publication_local_dependency", NULL };
static const bb_emit_class PUB_UNRES = { "publication_asset_unresolved", "PH07-PUB", "asset", NULL, NULL, "publication_asset_unresolved",
                                         PUB_UNRESOLVED_SQL("h.kind", "h.id", "h.workspace_id") };
/* a second hold class matching every asset: proves the precedence is the mechanism's, not the predicate's */
static const bb_emit_class HOLD_ALL = { "test_hold_every_asset", "BB-SYNC-I02-TEST", "asset", NULL, NULL, NULL, "h.kind='asset'" };

typedef struct w_t { bbf_store *s; char ws[37], brand[37]; bbf_scope sc; } w_t;
static stg_env V;
static int g_n;

static void classes(int with_hold_all) {
    const bb_emit_class *rows[4];
    rows[0] = &PUB_DRAFT; rows[1] = &PUB_ASSET; rows[2] = &PUB_UNRES; rows[3] = &HOLD_ALL;
    bb_stg_test_emit_classes(rows, with_hold_all ? 4 : 3);
}

static int open_local(w_t *w, const char *name) {
    bbf_error e;
    memset(w, 0, sizeof *w);
    memset(&e, 0, sizeof e);
    if (bbf_store_create_workspace(&V.cfg, name, w->ws, &e)) return 0;
    w->s = bbf_store_open(&V.cfg, w->ws, &e);
    if (!w->s || bbf_brand_create(w->s, "A", "en", w->brand, &e)) return 0;
    stg_scope(w->s, w->brand, &w->sc);
    return 1;
}
static void reopen(w_t *w) {
    bbf_error e;
    bbf_store_close(w->s);
    w->s = bbf_store_open(&V.cfg, w->ws, &e);
    if (w->s) stg_scope(w->s, w->brand, &w->sc);
}
static long long qi(bbf_store *s, const char *sql, const char *a) {
    char *t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a ? a : "");
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}
static char *qs(bbf_store *s, const char *sql, const char *a) { return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a ? a : ""); }
static void mk(w_t *w, const char *kind, const char *id, const char *data, char out[37], bbf_rev_ref *r) {
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(*r, bbf_rev_ref, 1);
    memset(&e, 0, sizeof e);
    if (bbf_entity_create(w->s, &w->sc, kind, id, data, out, r, NULL, &e) != BBF_OK) { printf("  create %s: %s\n", kind, e.message); out[0] = 0; }
}
/* a REAL asset: a file on disk, registered (bbf_asset_register: the registry row and fingerprint) and the asset entity
 * of the same id carrying that fingerprint, exactly as an attach creates it */
static void mk_asset(w_t *w, const char *content_id, char aid[37], bbf_rev_ref *r) {
    char path[BB_STG_PATH_MAX + 32], data[700], *sha;
    long long size;
    bbf_error e;
    memset(&e, 0, sizeof e);
    snprintf(path, sizeof path, "%s/export-%d.mp4", V.root, ++g_n);
    aid[0] = 0;
    if (stg_write_text(path, "rendered export bytes") != BBF_OK) { printf("  write %s failed\n", path); return; }
    if (bbf_asset_register(w->s, &w->sc, content_id, "video", path, aid, &e) != BBF_OK) { printf("  register: %s\n", e.message); aid[0] = 0; return; }
    sha = qs(w->s, "SELECT sha256 FROM asset WHERE id=?1", aid);
    size = qi(w->s, "SELECT size FROM asset WHERE id=?1", aid);
    if (sha && sha[0] == '"') { memmove(sha, sha + 1, strlen(sha)); if (strchr(sha, '"')) *strchr(sha, '"') = 0; }
    snprintf(data, sizeof data, "{\"content_id\":\"%s\",\"kind\":\"video\",\"display_name\":\"export-%d.mp4\",\"sha256\":\"%s\",\"size\":%lld}",
             content_id, g_n, sha ? sha : "", size);
    bbf_free(sha);
    {
        char out[37];
        mk(w, "asset", aid, data, out, r);
        if (!out[0]) aid[0] = 0;
    }
}
/* an ordinary (local) write of the asset: a new display name; immutable members unchanged */
static int rename_asset(w_t *w, const char *aid, bbf_rev_ref *r, const char *name) {
    char data[900];
    bbf_rev_ref n;
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    {
        char *sha = qs(w->s, "SELECT json_extract(data,'$.sha256') FROM entity_head WHERE kind='asset' AND id=?1", aid);
        char *cid = qs(w->s, "SELECT json_extract(data,'$.content_id') FROM entity_head WHERE kind='asset' AND id=?1", aid);
        long long size = qi(w->s, "SELECT json_extract(data,'$.size') FROM entity_head WHERE kind='asset' AND id=?1", aid);
        if (sha && sha[0] == '"') { memmove(sha, sha + 1, strlen(sha)); if (strchr(sha, '"')) *strchr(sha, '"') = 0; }
        if (cid && cid[0] == '"') { memmove(cid, cid + 1, strlen(cid)); if (strchr(cid, '"')) *strchr(cid, '"') = 0; }
        snprintf(data, sizeof data, "{\"content_id\":\"%s\",\"kind\":\"video\",\"display_name\":\"%s\",\"sha256\":\"%s\",\"size\":%lld}",
                 cid ? cid : "", name, sha ? sha : "", size);
        bbf_free(sha);
        bbf_free(cid);
    }
    BBF_STRUCT_INIT_HEADER(n, bbf_rev_ref, 1);
    rc = bbf_entity_update(w->s, &w->sc, "asset", aid, r->rev, r->sha256, data, &n, NULL, &e);
    if (rc) printf("  rename asset: %s\n", e.message);
    else *r = n;
    return rc;
}
static int ack_push(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t rev, const char *sha, int64_t *seq) {
    char res[400], st[16];
    bbf_error e;
    memset(&e, 0, sizeof e);
    snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%lld,\"duplicate\":false}",
             op_id, (long long)rev, sha ? "\"" : "", sha ? sha : "null", sha ? "\"" : "", (long long)++*seq);
    return bbf_sync_push_result(s, sc, op_id, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "succeeded");
}
/* drains every scope through the push path; the emitted "entity_id@rev" in order */
static int drain(w_t *w, char *out, size_t cap) {
    static int64_t seq = 2000000;
    bbf_scope scs[2];
    int n = 0, g, k;
    memset(&scs[0], 0, sizeof scs[0]);
    bbf_strlcpy(scs[0].workspace_id, w->ws, sizeof scs[0].workspace_id);
    scs[1] = w->sc;
    if (out) out[0] = 0;
    for (g = 0; g < 400; g++) {
        int any = 0;
        for (k = 0; k < 2; k++) {
            bbf_error e;
            char *body;
            bb_json *j;
            const bb_json *ops;
            size_t i;
            memset(&e, 0, sizeof e);
            body = bbf_sync_push_begin(w->s, &scs[k], bbf_unix_ms(), 50, &e);
            if (!body) continue;
            j = bb_json_parse(body, strlen(body), NULL, 0);
            ops = bb_json_get(j, "ops");
            for (i = 0; ops && i < ops->n; i++) {
                int64_t rev = 0;
                char one[60];
                bb_json_get_int(ops->v[i], "entity_rev", &rev);
                snprintf(one, sizeof one, "%s@%lld", bb_json_get_str(ops->v[i], "entity_id"), (long long)rev);
                if (out && strlen(out) + strlen(one) + 2 < cap) { if (out[0]) strcat(out, ","); strcat(out, one); }
                if (ack_push(w->s, &scs[k], bb_json_get_str(ops->v[i], "op_id"), rev, bb_json_get_str(ops->v[i], "sha256"), &seq)) n++;
                any = 1;
            }
            bb_json_free(j);
            bbf_free(body);
        }
        if (!any) break;
    }
    return n;
}
/* one Phase 02 claim attempt (bbf_outbox_claim) on the brand scope: 1 when something was claimed (it is NOT acknowledged:
 * a claim of a held op is a violation by itself) */
static int claim_once(w_t *w, char op_entity[37]) {
    bbf_outbox_op op;
    bbf_error e;
    memset(&op, 0, sizeof op);
    memset(&e, 0, sizeof e);
    op.abi = 1; op.size = sizeof op;
    op_entity[0] = 0;
    if (bbf_outbox_claim(w->s, &w->sc, bbf_unix_ms(), &op, &e) != BBF_OK) return 0;
    bbf_strlcpy(op_entity, op.entity_id, 37);
    return 1;
}
#define ROWSQL "SELECT json_array(op_id,seq,entity,entity_id,entity_rev,op_kind,sha256,idempotency_key,payload,base_rev,base_sha256,state,attempts,changed_fields)" \
               " AS j FROM pending_operation WHERE entity_id=?1 ORDER BY seq"
static char *rows_of(bbf_store *s, const char *id) { return qs(s, "SELECT COALESCE(group_concat(j, '|'), '') FROM (" ROWSQL ")", id); }
static long long ops_of(bbf_store *s, const char *id) { return qi(s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1", id); }
static int held_reason(bbf_store *s, const bbf_scope *sc, const char *id, const char *reason, int *count) {
    bbf_error e;
    char *h = bb_stg_emit_held_json(s, sc, &e);
    int n = 0;
    const char *p = h;
    char want[120];
    snprintf(want, sizeof want, "\"entity_id\":\"%s\"", id);
    while (p && (p = strstr(p, want)) != NULL) {
        const char *end = strchr(p, '}');
        const char *r = strstr(p, "\"reason\":\"");
        if (r && end && r < end && !strncmp(r + 10, reason, strlen(reason)) && r[10 + strlen(reason)] == '"') n++;
        p += strlen(want);
    }
    bbf_free(h);
    if (count) *count = n;
    return n;
}
static int rank(const char *sent, const char *id, long long rev) {
    char one[60];
    const char *p;
    snprintf(one, sizeof one, "%s@%lld", id, rev);
    p = strstr(sent, one);
    return p ? (int)(p - sent) : -1;
}

/* a workspace with content C, a REAL asset A, a local publication draft D using A (media[].asset_id) */
typedef struct fx { w_t w; char c[37], a[37], d[37], x[37]; bbf_rev_ref rc, ra, rd, rx; } fx;
static int setup(fx *f, const char *name) {
    char buf[700];
    memset(f, 0, sizeof *f);
    if (!open_local(&f->w, name)) return 0;
    mk(&f->w, "content_item", NULL, "{\"title\":\"Saffron\",\"format\":\"reel\",\"stage\":\"draft\"}", f->c, &f->rc);
    mk_asset(&f->w, f->c, f->a, &f->ra);
    snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"" DRAFT_SCHEMA "\",\"media\":[{\"asset_id\":\"%s\"}],\"body\":{}}", f->c, f->a);
    mk(&f->w, "document", NULL, buf, f->d, &f->rd);
    return f->c[0] && f->a[0] && f->d[0];
}
static int link_refused_unresolved(fx *f) {
    bbf_error e;
    int lr;
    memset(&e, 0, sizeof e);
    lr = bbf_sync_link(f->w.s, ACC, TEN, DEV, &e);
    printf("EVIDENCE link while unresolved: rc %d \"%s\"\n", lr, e.message);
    return lr == BBF_E_STATE && stg_contains(e.message, "publication_asset_unresolved: asset ") && stg_contains(e.message, f->a)
        && stg_contains(e.message, "(ownership_unresolved, class publication_asset_unresolved)")
        && stg_sql_int(f->w.s, "SELECT count(*) FROM pending_operation") == 0
        && stg_sql_int(f->w.s, "SELECT count(*) FROM sync_state WHERE link_state='local'") == 1;
}
/* the workspace an OLDER build linked (before this boundary held the asset): linked identity, nothing re-queued */
static void linked_by_older_build(fx *f) {
    bbf_error e;
    CHECK(stg_sql_exec(f->w.s, "UPDATE sync_state SET link_state='linked', account_id='" ACC "', tenant_id='" TEN "', device_id='" DEV "'") == 0);
    CHECK(bb_store_set_authority(f->w.s, "admin", 1, ACC, 0, &e) == BBF_OK);
}

/* ---------------------------------------------------------------- HO-1 */
static void ho1(void) {
    fx f;
    bbf_error e;
    char *sum;
    classes(0);
    CHECK(setup(&f, "ho1"));
    if (!f.w.s) return;
    /* the unresolved state permits ordinary local writes */
    CHECK(rename_asset(&f.w, f.a, &f.ra, "renamed while unresolved") == BBF_OK && f.ra.rev == 2);
    sum = bb_stg_emit_summary_json(f.w.s, &e);
    CHECK(sum && stg_contains(sum, "\"ownership_unresolved_entities\":1") && stg_contains(sum, "\"local_only_entities\":1"));
    printf("EVIDENCE HO-1 summary: %.200s\n", sum ? sum : "(null)");
    bbf_free(sum);
    CHECK(link_refused_unresolved(&f));
    printf("EVIDENCE HO-1 unresolved real asset: local write accepted (rev %lld), link refused, nothing queued\n", (long long)f.ra.rev);
    /* a deleted unresolved asset would not be queued: it never blocks link (and is not queued) */
    CHECK(bbf_entity_delete(f.w.s, &f.w.sc, "asset", f.a, f.ra.rev, f.ra.sha256, NULL, &e) == BBF_OK);
    CHECK(bbf_sync_link(f.w.s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(ops_of(f.w.s, f.a) == 0 && ops_of(f.w.s, f.d) == 0 && ops_of(f.w.s, f.c) >= 1);
    printf("EVIDENCE HO-1 deleted unresolved asset: link succeeds, asset and draft never queued\n");
    bbf_store_close(f.w.s);
}

/* ---------------------------------------------------------------- HO-2 (+ HO-3 / HO-4) */
static void ho2(int choice /* 1 Keep on this device, 2 Allow it to sync */) {
    fx f;
    bbf_error e;
    char buf[700], sent[8192], *ra0, *rx0, *ra1, *rx1, *sum, cl[37];
    long long before;
    int n, k, claimed_held = 0;
    classes(0);
    CHECK(setup(&f, choice == 1 ? "ho2-keep" : "ho2-allow"));
    if (!f.w.s) return;
    CHECK(link_refused_unresolved(&f));
    linked_by_older_build(&f);
    /* linked: writes of the unresolved asset are enqueued (never refused) -- two, so same-entity order is observable */
    before = stg_sql_int(f.w.s, "SELECT count(*) FROM pending_operation");
    CHECK(rename_asset(&f.w, f.a, &f.ra, "export v2") == BBF_OK);
    CHECK(rename_asset(&f.w, f.a, &f.ra, "export v3") == BBF_OK && f.ra.rev == 3);
    CHECK(stg_sql_int(f.w.s, "SELECT count(*) FROM pending_operation") == before + 2 && ops_of(f.w.s, f.a) == 2);
    /* a synchronisable dependant: an ordinary document that structurally references the asset */
    snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"cut list\",\"refs\":[{\"asset_id\":\"%s\"}],\"body\":{}}", f.c, f.a);
    mk(&f.w, "document", NULL, buf, f.x, &f.rx);
    CHECK(f.x[0] && ops_of(f.w.s, f.x) == 1);
    /* ordinary content keeps synchronising */
    {
        bbf_rev_ref n2;
        BBF_STRUCT_INIT_HEADER(n2, bbf_rev_ref, 1);
        CHECK(bbf_entity_update(f.w.s, &f.w.sc, "content_item", f.c, f.rc.rev, f.rc.sha256, "{\"title\":\"Saffron v2\",\"format\":\"reel\",\"stage\":\"draft\"}",
                                &n2, NULL, &e) == BBF_OK);
        f.rc = n2;
    }
    CHECK(held_reason(f.w.s, &f.w.sc, f.a, BB_EMIT_UNRESOLVED, &n) == 2);
    CHECK(held_reason(f.w.s, &f.w.sc, f.x, BB_EMIT_DEPENDENCY, NULL) == 1);
    CHECK(held_reason(f.w.s, &f.w.sc, f.a, BB_EMIT_LOCAL_ONLY, NULL) == 0);
    sum = bb_stg_emit_summary_json(f.w.s, &e);
    CHECK(sum && stg_contains(sum, "\"ownership_unresolved\":2") && stg_contains(sum, "\"ownership_unresolved_entities\":1"));
    bbf_free(sum);
    ra0 = rows_of(f.w.s, f.a);
    rx0 = rows_of(f.w.s, f.x);
    /* both emission paths: the Phase 02 claim never selects a held op, push sends only the content */
    for (k = 0; k < 20; k++) {
        if (!claim_once(&f.w, cl)) break;
        if (!strcmp(cl, f.a) || !strcmp(cl, f.x) || !strcmp(cl, f.d)) claimed_held++;
        {   /* put it back exactly as a transport failure would (retry), so push can take it */
            char sql[300];
            snprintf(sql, sizeof sql, "UPDATE pending_operation SET state='pending', attempts=attempts-1 WHERE state='in_flight'");
            CHECK(stg_sql_exec(f.w.s, sql) == 0);
        }
    }
    CHECK(claimed_held == 0);
    CHECK(drain(&f.w, sent, sizeof sent) >= 1 && rank(sent, f.c, f.rc.rev) >= 0);
    CHECK(rank(sent, f.a, 2) < 0 && rank(sent, f.a, 3) < 0 && !stg_contains(sent, f.x) && !stg_contains(sent, f.d));
    printf("EVIDENCE HO-2 unresolved (%s path): emitted %s; asset 2 ops ownership_unresolved, dependant dependency, claim took no held op\n",
           choice == 1 ? "keep" : "allow", sent);
    /* held = byte-identical and durable (re-open: a fresh connection recomputes the same hold) */
    reopen(&f.w);
    CHECK(f.w.s != NULL);
    if (!f.w.s) { bbf_free(ra0); bbf_free(rx0); return; }
    ra1 = rows_of(f.w.s, f.a);
    rx1 = rows_of(f.w.s, f.x);
    CHECK(ra0 && ra1 && !strcmp(ra0, ra1) && rx0 && rx1 && !strcmp(rx0, rx1));
    CHECK(held_reason(f.w.s, &f.w.sc, f.a, BB_EMIT_UNRESOLVED, NULL) == 2 && drain(&f.w, sent, sizeof sent) == 0);
    bbf_free(ra1);
    bbf_free(rx1);
    printf("EVIDENCE HO-2 held rows byte-identical after push, claim and re-open\n");

    if (choice == 1) {
        /* HO-3 Keep on this device: the ownership marker (as bb_stg_pub_resolve_asset writes it) */
        char sql[300];
        snprintf(sql, sizeof sql, "INSERT INTO workspace_setting VALUES('pubown/asset/%s','{\"by\":\"user_resolution\"}',0)", f.a);
        CHECK(stg_sql_exec(f.w.s, sql) == 0);
        CHECK(held_reason(f.w.s, &f.w.sc, f.a, BB_EMIT_LOCAL_ONLY, NULL) == 2 && held_reason(f.w.s, &f.w.sc, f.a, BB_EMIT_UNRESOLVED, NULL) == 0);
        CHECK(held_reason(f.w.s, &f.w.sc, f.x, BB_EMIT_DEPENDENCY, NULL) == 1);
        classes(1);   /* another hold class matching the asset: explicit local ownership still wins */
        CHECK(held_reason(f.w.s, &f.w.sc, f.a, BB_EMIT_LOCAL_ONLY, NULL) == 2 && held_reason(f.w.s, &f.w.sc, f.a, BB_EMIT_UNRESOLVED, NULL) == 0);
        sum = bb_stg_emit_summary_json(f.w.s, &e);
        CHECK(sum && stg_contains(sum, "\"ownership_unresolved\":0") && stg_contains(sum, "\"ownership_unresolved_entities\":0"));
        bbf_free(sum);
        classes(0);
        CHECK(drain(&f.w, sent, sizeof sent) == 0);
        CHECK(rename_asset(&f.w, f.a, &f.ra, "after keep") == BBF_E_UNSUPPORTED && ops_of(f.w.s, f.a) == 2);
        ra1 = rows_of(f.w.s, f.a);
        CHECK(ra0 && ra1 && !strcmp(ra0, ra1));
        bbf_free(ra1);
        printf("EVIDENCE HO-3 Keep on this device: asset ops held local_only (not ownership_unresolved, also beside a matching hold class),"
               " dependant held, a further write refused, rows unchanged\n");
    } else {
        /* HO-4 Allow it to sync: the resolution record; the hold lifts, nothing is rewritten, original order kept */
        char sql[300];
        int r2, r3, rxp;
        snprintf(sql, sizeof sql, "INSERT INTO workspace_setting VALUES('pubown/resolution/%s','{\"choice\":\"allow\"}',0)", f.a);
        CHECK(stg_sql_exec(f.w.s, sql) == 0);
        CHECK(held_reason(f.w.s, &f.w.sc, f.a, BB_EMIT_UNRESOLVED, NULL) == 0 && held_reason(f.w.s, &f.w.sc, f.x, BB_EMIT_DEPENDENCY, NULL) == 0);
        ra1 = rows_of(f.w.s, f.a);
        CHECK(ra0 && ra1 && !strcmp(ra0, ra1));   /* released exactly as queued */
        bbf_free(ra1);
        CHECK(drain(&f.w, sent, sizeof sent) == 3);
        r2 = rank(sent, f.a, 2); r3 = rank(sent, f.a, 3); rxp = rank(sent, f.x, 1);
        CHECK(r2 >= 0 && r3 > r2 && rxp > r2 && !stg_contains(sent, f.d));
        CHECK(qi(f.w.s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1 AND state='succeeded'", f.a) == 2);
        printf("EVIDENCE HO-4 Allow it to sync: emitted %s (asset rev 2 before rev 3, dependant released; draft held)\n", sent);
    }
    bbf_free(ra0);
    bbf_free(rx0);
    bbf_store_close(f.w.s);
}

/* ---------------------------------------------------------------- HO-5 resolutions before link */
static void ho5(void) {
    fx f;
    bbf_error e;
    char sql[300];
    classes(0);
    CHECK(setup(&f, "ho5-allow"));
    if (!f.w.s) return;
    CHECK(link_refused_unresolved(&f));
    snprintf(sql, sizeof sql, "INSERT INTO workspace_setting VALUES('pubown/resolution/%s','{\"choice\":\"allow\"}',0)", f.a);
    CHECK(stg_sql_exec(f.w.s, sql) == 0);
    CHECK(bbf_sync_link(f.w.s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(ops_of(f.w.s, f.a) == 1 && ops_of(f.w.s, f.d) == 0);
    printf("EVIDENCE HO-5 Allow before link: link succeeds, the asset is queued (ordinary), the draft is not\n");
    bbf_store_close(f.w.s);

    CHECK(setup(&f, "ho5-keep"));
    if (!f.w.s) return;
    snprintf(sql, sizeof sql, "INSERT INTO workspace_setting VALUES('pubown/asset/%s','{\"by\":\"user_resolution\"}',0)", f.a);
    CHECK(stg_sql_exec(f.w.s, sql) == 0);
    CHECK(bbf_sync_link(f.w.s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(ops_of(f.w.s, f.a) == 0 && ops_of(f.w.s, f.d) == 0 && ops_of(f.w.s, f.c) >= 1);
    printf("EVIDENCE HO-5 Keep before link: link succeeds, neither the asset nor the draft is queued\n");
    bbf_store_close(f.w.s);
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    setvbuf(stdout, NULL, _IONBF, 0);
    stg_env_init(&V, "test_storage_emit_hold");
    ho1();
    ho2(1);
    ho2(2);
    ho5();
    bb_stg_test_emit_classes(NULL, 0);
    stg_rmtree(V.root);
    return CHECK_DONE("test_storage_emit_hold");
}
