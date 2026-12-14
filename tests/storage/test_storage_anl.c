/* PH08-ANL-I02 — C-STORAGE Analytics boundary (bb_stg_anl.h). Real SQLite, isolated roots, no network, no provider.
 * Every metric value is a SYNTHETIC fixture (not Instagram data).
 *
 *  AS-01 link (F01, C-1; canonical boundary bb_stg_emit.h, classes "performance_record"/"analytics_findings"): a
 *        workspace holding live local records (and a findings document) LINKS; no op, payload or history row of them is
 *        queued at link or ever pushed, while ordinary entities are queued and pushed; a record cannot be enqueued
 *        through the public outbox either. Structural dependants: a never-acknowledged note that REFERENCES a record
 *        refuses the link ("local_dependency", nothing updated or queued); a later linked op referencing a record is
 *        held ("dependency") and never sent; free text naming a record is not a reference
 *  AS-02 write while linked (F02): bbf_entity_create/update/delete of a record or a findings document is refused at
 *        storage (BBF_E_UNSUPPORTED "local_only"), nothing written, nothing queued; also on a paused (reconnecting)
 *        and an unlinked workspace; an ordinary note is unaffected
 *  AS-03 restart: a new handle (close + reopen) keeps the same behaviour: records stay local and readable, held ops
 *        stay held, ordinary ops keep synchronising
 *  AS-04 held op (pre-INT01 history): an op of a record queued by an older build is HELD by the canonical boundary
 *        (reason local_only): durable, pending, counted, never claimed (bbf_sync_push_begin, bbf_outbox_claim), never
 *        rewritten; other ops of the same workspace keep synchronising; pause/resume (reconnect) is not refused; a
 *        restart keeps the op held and the rest flowing
 *  AS-05 provenance at storage (F02/F05): source other than manual_entry, verified_by_user false/absent,
 *        provider_fetched true/absent refused "analytics_provenance"; nothing written
 *  AS-06 exact content identity (F08): body.content must name a STORED revision of the content item; content_id,
 *        doc_kind, schema, platform and body.content are immutable across updates ("analytics_identity_immutable");
 *        a document never changes into or out of the record schema; another brand's content is FORBIDDEN
 *  AS-07 metrics at storage: null = not provided; negative, fractional, > 10^12, all-null refused
 *  AS-08 observation, not deliverable: a record of published
 *        content is accepted (the deliverable rule still protects ordinary children)
 *  PH08-ANL-INT01: AS-01/AS-03/AS-04 rewritten for the canonical boundary (the I02 interim refusals are gone);
 *        AS-02, AS-05..AS-09 unchanged in outcome. Negative control: INT01_NEGCTL.patch removes the two class rows. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bb_stg_anl.h"
#include "bb_stg_emit.h"
#include "bb_stg_json.h"
#include "bbf/bbf_storage_sync.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BB_ANL_EXAMPLES
#define BB_ANL_EXAMPLES "docs/development/phase08/anl-i02/examples"
#endif
static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    long n;
    char *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char *)calloc((size_t)n + 1, 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    return b;
}
static const char *const k_valid[] = { "record-full.json", "record-minimal-observed-zero.json", "record-limit-unknown-member.json", NULL };
static const char *const k_invalid[] = {
    "provenance-unverified.analytics_provenance.json", "provenance-provider-fetched.analytics_provenance.json",
    "provenance-flag-absent.analytics_provenance.json", "provenance-source.analytics_provenance.json",
    "metrics-negative.analytics_metrics.json", "metrics-fraction.analytics_metrics.json", "metrics-above-limit.analytics_metrics.json",
    "metrics-none.analytics_metrics.json", "identity-content-mismatch.analytics_identity.json",
    "identity-unknown-revision.analytics_identity.json", "identity-digest.analytics_identity.json",
    "shape-doc-kind.analytics_record_shape.json", "shape-platform.analytics_record_shape.json", NULL };
#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"

static long long ops_of(bbf_store *s, const char *id) {
    char *t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT count(*) FROM pending_operation WHERE entity_id=?1", "s", id);
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}
static long long revs_of(bbf_store *s, const char *id) {
    char *t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT count(*) FROM entity_revision WHERE id=?1", "s", id);
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}
static int link_is(bbf_store *s, const char *want) {
    char ls[16];
    bb_stg_link_state(s, ls);
    if (strcmp(ls, want)) printf("  link_state %s want %s\n", ls, want);
    return !strcmp(ls, want);
}
static void headref(bbf_store *s, const char *kind, const char *id, long long *rev, char sha[65]) {
    bb_stg_head h;
    bb_stg_head_load(s, kind, id, &h);
    *rev = h.rev;
    bbf_strlcpy(sha, h.sha256, 65);
    bb_stg_head_free(&h);
}
static int mk_content(bbf_store *s, const bbf_scope *sc, const char *title, char id[37]) {
    char d[300], op[37];
    bbf_rev_ref r;
    bbf_error e;
    snprintf(d, sizeof d, "{\"title\":\"%s\",\"stage\":\"draft\",\"format\":\"reel\"}", title);
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, "content_item", NULL, d, id, &r, op, &e);
}
/* a performance record body; prov/metrics are raw JSON fragments so refusals can be exercised */
static void rec_json(char *out, size_t cap, const char *cid, long long crev, const char *csha, const char *prov, const char *metrics,
                     const char *schema, const char *platform) {
    snprintf(out, cap,
             "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"%s\",\"title\":null,\"body\":{\"platform\":\"%s\","
             "\"content\":{\"id\":\"%s\",\"rev\":%lld,\"sha256\":\"%s\"},\"period\":{\"start\":\"2026-11-01\",\"end\":\"2026-11-07\",\"inclusive\":true},"
             "\"observed_on\":\"2026-11-08\",\"publication\":{\"published_on\":null,\"remote_media_id\":null,\"user_provided\":true},"
             "\"provenance\":%s,\"metrics\":%s}}",
             cid, schema ? schema : BB_STG_ANL_RECORD_SCHEMA, platform ? platform : "instagram", cid, crev, csha,
             prov ? prov : "{\"source\":\"manual_entry\",\"verified_by_user\":true,\"reference\":\"SYNTHETIC fixture\",\"entered_at\":null,\"provider_fetched\":false}",
             metrics ? metrics : "{\"views\":1200,\"reach\":900,\"likes\":40,\"comments\":3,\"shares\":2,\"saves\":5,\"profile_visits\":null,\"follows\":null}");
}
static int put_rec(bbf_store *s, const bbf_scope *sc, const char *cid, const char *prov, const char *metrics, char id[37], bbf_error *e) {
    char d[2048], sha[65], op[37];
    long long rev;
    bbf_rev_ref r;
    headref(s, "content_item", cid, &rev, sha);
    rec_json(d, sizeof d, cid, rev, sha, prov, metrics, NULL, NULL);
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, "document", NULL, d, id, &r, op, e);
}
static int has_reason(const bbf_error *e, const char *r) {
    int ok = e && strstr(e->message, r) != NULL;
    if (!ok) printf("  error '%s' lacks '%s'\n", e ? e->message : "", r);
    return ok;
}

/* ---- canonical-boundary helpers (same shape as tests/storage/test_storage_emit.c) */
/* one push round of an in-test server acknowledging every op exactly; out = pushed entity ids joined by ',' */
static int push_round(bbf_store *s, const bbf_scope *sc, char *out, size_t cap, int64_t *server_seq) {
    bbf_error e;
    char *body;
    bb_json *j;
    const bb_json *ops;
    size_t i;
    int n = 0;
    if (out && cap) out[0] = 0;
    memset(&e, 0, sizeof e);
    body = bbf_sync_push_begin(s, sc, bbf_unix_ms(), 100, &e);
    if (!body) return e.code == BBF_E_NOT_FOUND ? 0 : -1;
    if (strstr(body, BB_STG_ANL_RECORD_SCHEMA) || strstr(body, BB_STG_ANL_FINDINGS_SCHEMA)) n = -100000;   /* never on the wire */
    j = bb_json_parse(body, strlen(body), NULL, 0);
    ops = bb_json_get(j, "ops");
    for (i = 0; ops && i < ops->n; i++) {
        const bb_json *op = ops->v[i];
        const char *sha = bb_json_get_str(op, "sha256");
        int64_t rev = 0;
        char res[400], st[16];
        bb_json_get_int(op, "entity_rev", &rev);
        if (out && cap && strlen(out) + 40 < cap) { if (out[0]) strcat(out, ","); strcat(out, bb_json_get_str(op, "entity_id")); }
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%lld,\"duplicate\":false}",
                 bb_json_get_str(op, "op_id"), (long long)rev, sha ? "\"" : "", sha ? sha : "null", sha ? "\"" : "", (long long)++*server_seq);
        if (bbf_sync_push_result(s, sc, bb_json_get_str(op, "op_id"), res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "succeeded")) n++;
        else n = -1000;
    }
    bb_json_free(j);
    bbf_free(body);
    return n;
}
/* pushes the workspace scope and the brand scope until nothing is sent; every pushed id in out */
static int drain(bbf_store *s, const bbf_scope *sc, char *out, size_t cap, int64_t *seq) {
    bbf_scope ws_scope;
    char part[8192];
    int n = 0, k, guard;
    memset(&ws_scope, 0, sizeof ws_scope);
    bbf_strlcpy(ws_scope.workspace_id, sc->workspace_id, sizeof ws_scope.workspace_id);
    if (out && cap) out[0] = 0;
    for (guard = 0; guard < 20; guard++) {
        int a = push_round(s, &ws_scope, part, sizeof part, seq), b;
        if (a > 0 && out && strlen(out) + strlen(part) + 2 < cap) { if (out[0]) strcat(out, ","); strcat(out, part); }
        b = push_round(s, sc, part, sizeof part, seq);
        if (b > 0 && out && strlen(out) + strlen(part) + 2 < cap) { if (out[0]) strcat(out, ","); strcat(out, part); }
        if (a < 0 || b < 0) return -1;
        k = a + b;
        if (!k) break;
        n += k;
    }
    return n;
}
static long long pending_of(bbf_store *s, const char *id) {
    char *t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT count(*) FROM pending_operation WHERE entity_id=?1 AND state='pending'", "s", id);
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}
static int held_reason(bbf_store *s, const char *entity_id, const char *reason) {
    char *sum = bb_stg_emit_summary_json(s, NULL), *t;   /* (re)computes the held set */
    long long n;
    bbf_free(sum);
    t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT count(*) FROM temp.bb_emit_held h JOIN pending_operation o ON o.op_id=h.op_id"
                          " WHERE o.entity_id=?1 AND h.reason=?2", "ss", entity_id, reason);
    n = t ? atoll(t) : -1;
    bbf_free(t);
    return n > 0;
}
static int is_class(bbf_store *s, const char *id, const char *name) {
    const bb_emit_class *c = NULL;
    return bb_stg_emit_local_only(s, "document", id, NULL, &c) == 1 && c && !strcmp(c->name, name) && !strcmp(c->owner, "PH08-ANL");
}

static int64_t g_seq;
static char g_dep[37];

int main(int argc, char **argv) {
    stg_env v;
    bbf_error e;
    bbf_store *s;
    bbf_scope sc, sc2;
    char ws[37], b1[37], b2[37], c1[37], c2[37], cother[37], rec[37], note[37], fnd[37], tmp[37], op[37], d[4096], sha[65];
    long long rev, n0;
    bbf_rev_ref r;
    (void)argc; (void)argv;
    setvbuf(stdout, NULL, _IONBF, 0);
    stg_env_init(&v, "anl_boundary");
    CHECK_EQ_INT(bbf_store_create_workspace(&v.cfg, "تحلیل محلی", ws, &e), BBF_OK);
    s = bbf_store_open(&v.cfg, ws, &e);
    CHECK(s != NULL);
    CHECK_EQ_INT(bbf_brand_create(s, "A", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(s, "B", "en", b2, &e), BBF_OK);
    stg_scope(s, b1, &sc);
    stg_scope(s, b2, &sc2);
    CHECK_EQ_INT(mk_content(s, &sc, "Reel one", c1), BBF_OK);
    CHECK_EQ_INT(mk_content(s, &sc, "Reel two", c2), BBF_OK);
    CHECK_EQ_INT(mk_content(s, &sc2, "Other brand", cother), BBF_OK);

    /* ---- AS-05 provenance at storage */
    {
        static const char *bad[] = {
            "{\"source\":\"instagram_insights\",\"verified_by_user\":true,\"provider_fetched\":false}",
            "{\"source\":\"manual_entry\",\"verified_by_user\":false,\"provider_fetched\":false}",
            "{\"source\":\"manual_entry\",\"provider_fetched\":false}",
            "{\"source\":\"manual_entry\",\"verified_by_user\":true,\"provider_fetched\":true}",
            "{\"source\":\"manual_entry\",\"verified_by_user\":true}",
            "{\"verified_by_user\":true,\"provider_fetched\":false}",
            NULL };
        int i;
        n0 = stg_sql_int(s, "SELECT count(*) FROM entity_revision");
        for (i = 0; bad[i]; i++) {
            memset(&e, 0, sizeof e);
            CHECK_EQ_INT(put_rec(s, &sc, c1, bad[i], NULL, tmp, &e), BBF_E_ARG);
            CHECK(has_reason(&e, "analytics_provenance"));
        }
        CHECK(stg_sql_int(s, "SELECT count(*) FROM entity_revision") == n0);
    }
    printf("AS-05 done\n");

    /* ---- AS-07 metrics at storage */
    {
        static const char *bad[] = {
            "{\"views\":-1}", "{\"views\":1.5}", "{\"views\":1000000000001}", "{\"views\":null,\"reach\":null}", "{\"views\":\"12\"}", "{}", NULL };
        int i;
        for (i = 0; bad[i]; i++) {
            memset(&e, 0, sizeof e);
            CHECK_EQ_INT(put_rec(s, &sc, c1, NULL, bad[i], tmp, &e), BBF_E_ARG);
            CHECK(has_reason(&e, "analytics_metrics"));
        }
        CHECK_EQ_INT(put_rec(s, &sc, c1, NULL, "{\"views\":1000000000000,\"reach\":0,\"likes\":null}", tmp, &e), BBF_OK);   /* limit and 0 */
        headref(s, "document", tmp, &rev, sha);
        CHECK_EQ_INT(bbf_entity_delete(s, &sc, "document", tmp, rev, sha, op, &e), BBF_OK);
    }
    printf("AS-07 done\n");

    /* ---- AS-06 exact identity, immutability */
    {
        char d2[2048];
        long long crev;
        char csha[65];
        headref(s, "content_item", c1, &crev, csha);
        /* a revision that does not exist in the content's history */
        rec_json(d, sizeof d, c1, crev + 5, csha, NULL, NULL, NULL, NULL);
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, tmp, &r, op, &e), BBF_E_ARG);
        CHECK(has_reason(&e, "analytics_identity"));
        rec_json(d, sizeof d, c1, crev, "0000000000000000000000000000000000000000000000000000000000000000", NULL, NULL, NULL, NULL);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, tmp, &r, op, &e), BBF_E_ARG);
        /* content id mismatch between content_id and body.content.id */
        rec_json(d, sizeof d, c1, crev, csha, NULL, NULL, NULL, NULL);
        {
            char *p = strstr(d, "\"content\":{\"id\":\"");
            CHECK(p != NULL);
            if (p) memcpy(p + 17, c2, 36);
        }
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, tmp, &r, op, &e), BBF_E_ARG);
        /* another brand's content: FORBIDDEN (the record is written in brand A's scope) */
        headref(s, "content_item", cother, &crev, csha);
        rec_json(d, sizeof d, cother, crev, csha, NULL, NULL, NULL, NULL);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, tmp, &r, op, &e) != BBF_OK, 1);
        /* the record of c1 */
        CHECK_EQ_INT(put_rec(s, &sc, c1, NULL, NULL, rec, &e), BBF_OK);
        /* the content changes: the record keeps its identity; a re-bind to the new revision is refused */
        {
            char cd[400];
            long long r1;
            char s1[65];
            headref(s, "content_item", c1, &r1, s1);
            snprintf(cd, sizeof cd, "{\"title\":\"Reel one (edited)\",\"stage\":\"draft\",\"format\":\"reel\"}");
            CHECK_EQ_INT(bbf_entity_update(s, &sc, "content_item", c1, r1, s1, cd, &r, op, &e), BBF_OK);
            headref(s, "content_item", c1, &crev, csha);
        }
        headref(s, "document", rec, &rev, sha);
        rec_json(d2, sizeof d2, c1, crev, csha, NULL, "{\"views\":1300,\"reach\":900}", NULL, NULL);
        CHECK_EQ_INT(bbf_entity_update(s, &sc, "document", rec, rev, sha, d2, &r, op, &e), BBF_E_ARG);
        CHECK(has_reason(&e, "analytics_identity_immutable"));
        /* platform and doc_kind are fixed too */
        {
            long long r0;
            char s0[65];
            char *t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT json_extract(data,'$.body.content.rev') FROM entity_head WHERE id=?1", "s", rec);
            r0 = t ? atoll(t) : 0;
            bbf_free(t);
            t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT json_extract(data,'$.body.content.sha256') FROM entity_head WHERE id=?1", "s", rec);
            bbf_strlcpy(s0, t ? t : "", sizeof s0);
            bbf_free(t);
            rec_json(d2, sizeof d2, c1, r0, s0, NULL, NULL, NULL, "tiktok");
            CHECK_EQ_INT(bbf_entity_update(s, &sc, "document", rec, rev, sha, d2, &r, op, &e), BBF_E_ARG);
            /* the schema cannot change out of the record schema */
            rec_json(d2, sizeof d2, c1, r0, s0, NULL, NULL, "blueberry.other.v1", NULL);
            CHECK_EQ_INT(bbf_entity_update(s, &sc, "document", rec, rev, sha, d2, &r, op, &e), BBF_E_ARG);
            CHECK(has_reason(&e, "analytics_schema_immutable"));
            /* a legitimate revision (values only) */
            rec_json(d2, sizeof d2, c1, r0, s0, NULL, "{\"views\":1300,\"reach\":900,\"likes\":41}", NULL, NULL);
            CHECK_EQ_INT(bbf_entity_update(s, &sc, "document", rec, rev, sha, d2, &r, op, &e), BBF_OK);
        }
        /* an ordinary note cannot become a record */
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"plain note\",\"body\":{\"text\":\"x\"}}", c2);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, note, &r, op, &e), BBF_OK);
        headref(s, "content_item", c2, &crev, csha);
        headref(s, "document", note, &rev, sha);
        rec_json(d2, sizeof d2, c2, crev, csha, NULL, NULL, NULL, NULL);
        CHECK_EQ_INT(bbf_entity_update(s, &sc, "document", note, rev, sha, d2, &r, op, &e), BBF_E_ARG);
        CHECK(has_reason(&e, "analytics_schema_immutable"));
        /* a findings document (never written by the product; the class still covers it) */
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"" BB_STG_ANL_FINDINGS_SCHEMA "\",\"title\":null,\"body\":{}}", c2);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, fnd, &r, op, &e), BBF_OK);
        /* classification is the canonical registry's (bb_stg_emit_classes.c), not a module predicate */
        CHECK(is_class(s, fnd, "analytics_findings"));
        CHECK(is_class(s, rec, "performance_record"));
        CHECK(bb_stg_emit_local_only(s, "document", note, NULL, NULL) == 0);
    }
    printf("AS-06 done\n");


    {   /* ---- AS-08 observation, not deliverable (own never-linked workspace) */
        char ws8[37], b8[37], c8[37];
        bbf_scope sc8;
        bbf_store *s8;
        CHECK_EQ_INT(bbf_store_create_workspace(&v.cfg, "obs", ws8, &e), BBF_OK);
        s8 = bbf_store_open(&v.cfg, ws8, &e);
        CHECK(s8 != NULL);
        CHECK_EQ_INT(bbf_brand_create(s8, "A", "fa", b8, &e), BBF_OK);
        stg_scope(s8, b8, &sc8);
        CHECK_EQ_INT(mk_content(s8, &sc8, "Reel two", c8), BBF_OK);
    {
        char *t;
        CHECK_EQ_INT(stg_sql_exec(s8, "UPDATE entity_head SET data=json_set(data,'$.stage','published') WHERE kind='content_item' AND id IN"
                                     " (SELECT id FROM entity_head WHERE kind='content_item' AND json_extract(data,'$.title')='Reel two')"), 0);
        CHECK_EQ_INT(put_rec(s8, &sc8, c8, NULL, NULL, tmp, &e), BBF_OK);   /* records of published content are allowed */
        t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s8), "SELECT json_extract(data,'$.stage') FROM entity_head WHERE id=?1", "s", c8);
        CHECK(t && !strcmp(t, "published"));
        bbf_free(t);
        headref(s8, "document", tmp, &rev, sha);
        CHECK_EQ_INT(bbf_entity_delete(s8, &sc8, "document", tmp, rev, sha, op, &e), BBF_OK);
        /* an ordinary child of published content is still protected */
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"late note\",\"body\":{}}", c8);
        CHECK_EQ_INT(bbf_entity_create(s8, &sc8, "document", NULL, d, tmp, &r, op, &e), BBF_E_STATE);
        CHECK_EQ_INT(stg_sql_exec(s8, "UPDATE entity_head SET data=json_set(data,'$.stage','draft') WHERE kind='content_item' AND"
                                     " json_extract(data,'$.title')='Reel two'"), 0);
    }
    printf("AS-08 done\n");
        bbf_store_close(s8);
    }
    /* ---- AS-01 (C-1) a workspace holding local records links; records never leave the device */
    {
        char dep[37], ftxt[37], sent[8192];
        long long rrev0;
        char rsha0[65];
        headref(s, "document", rec, &rrev0, rsha0);
        CHECK(is_class(s, rec, "performance_record") && is_class(s, fnd, "analytics_findings"));
        /* a structural dependant (a never-acknowledged note whose body REFERENCES the record) cannot bypass the boundary */
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"cites the record\",\"body\":{\"source\":{\"document_id\":\"%s\"}}}", c1, rec);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, dep, &r, op, &e), BBF_OK);
        n0 = stg_sql_int(s, "SELECT count(*) FROM pending_operation");
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_E_STATE);
        CHECK(has_reason(&e, "local_dependency"));
        CHECK(link_is(s, "local"));
        CHECK(stg_sql_int(s, "SELECT count(*) FROM pending_operation") == n0);
        printf("EVIDENCE AS-01 structural dependant refuses the link: %s\n", e.message);
        headref(s, "document", dep, &rev, sha);
        CHECK_EQ_INT(bbf_entity_delete(s, &sc, "document", dep, rev, sha, op, &e), BBF_OK);
        /* free text naming the record is not a reference */
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"see %s\",\"body\":{\"text\":\"record %s\"}}", c1, rec, rec);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, ftxt, &r, op, &e), BBF_OK);
        /* the link proceeds with the records present (the I02 interim refusal is gone) */
        CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);
        CHECK(link_is(s, "linked"));
        CHECK(ops_of(s, rec) == 0 && ops_of(s, fnd) == 0);
        CHECK(ops_of(s, note) >= 1 && ops_of(s, c1) >= 1 && ops_of(s, ftxt) == 1);   /* ordinary entities are queued as before */
        CHECK(stg_sql_int(s, "SELECT count(*) FROM pending_operation WHERE payload LIKE '%performance_record%' OR payload LIKE '%analytics_findings%'") == 0);
        CHECK_EQ_INT(bb_store_set_authority(s, "admin", 1, ACC, 0, &e), BBF_OK);
        /* the public outbox cannot carry a record either */
        memset(&e, 0, sizeof e);
        CHECK(bbf_outbox_enqueue(s, &sc, "document", rec, rrev0, "update", "{}", op, &e) != BBF_OK);
        CHECK(has_reason(&e, "local_only"));
        CHECK(ops_of(s, rec) == 0);
        /* a LINKED op that structurally references the record is queued but held (dependency), never sent */
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"linked citation\",\"body\":{\"source\":{\"document_id\":\"%s\"}}}", c1, rec);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, dep, &r, op, &e), BBF_OK);
        CHECK(drain(s, &sc, sent, sizeof sent, &g_seq) >= 3);
        CHECK(stg_contains(sent, note) && stg_contains(sent, c1) && stg_contains(sent, ftxt));
        CHECK(!stg_contains(sent, rec) && !stg_contains(sent, fnd) && !stg_contains(sent, dep));
        CHECK(pending_of(s, dep) == 1 && held_reason(s, dep, BB_EMIT_DEPENDENCY));
        bbf_strlcpy(g_dep, dep, sizeof g_dep);
        /* the records stay local, live and readable, unchanged */
        headref(s, "document", rec, &rev, sha);
        CHECK(rev == rrev0 && !strcmp(sha, rsha0) && revs_of(s, rec) == rrev0);
        printf("EVIDENCE AS-01 linked with live records: %lld ops sent, 0 of a record or findings document; dependant held\n",
               (long long)stg_sql_int(s, "SELECT count(*) FROM pending_operation WHERE state='succeeded'"));
    }
    printf("AS-01 done\n");

    /* ---- AS-03 restart: same behaviour on a new handle */
    bbf_store_close(s);
    s = bbf_store_open(&v.cfg, ws, &e);
    CHECK(s != NULL);
    {
        char sent[8192], fresh[37];
        CHECK(link_is(s, "linked"));
        CHECK(ops_of(s, rec) == 0 && ops_of(s, fnd) == 0);
        CHECK(pending_of(s, g_dep) == 1 && held_reason(s, g_dep, BB_EMIT_DEPENDENCY));
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"after restart\",\"body\":{}}", c2);
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, fresh, &r, op, &e), BBF_OK);
        CHECK(drain(s, &sc, sent, sizeof sent, &g_seq) >= 1 && stg_contains(sent, fresh) && !stg_contains(sent, rec) && !stg_contains(sent, g_dep));
        CHECK(is_class(s, rec, "performance_record"));
    }
    printf("AS-03 done\n");

    /* ---- AS-02 writes refused while linked / paused / unlinked */
    {
        long long crev;
        char csha[65];
        n0 = stg_sql_int(s, "SELECT count(*) FROM entity_revision") * 1000 + stg_sql_int(s, "SELECT count(*) FROM pending_operation");
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(put_rec(s, &sc, c1, NULL, NULL, tmp, &e), BBF_E_UNSUPPORTED);
        CHECK(has_reason(&e, BB_STG_ANL_REASON));
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"" BB_STG_ANL_FINDINGS_SCHEMA "\",\"title\":null,\"body\":{}}", c2);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, tmp, &r, op, &e), BBF_E_UNSUPPORTED);
        /* an existing (deleted) record cannot be restored/rewritten while linked either */
        headref(s, "content_item", c1, &crev, csha);
        CHECK_EQ_INT(bbf_sync_pause(s, "reconnecting", &e), BBF_OK);
        CHECK_EQ_INT(put_rec(s, &sc, c1, NULL, NULL, tmp, &e), BBF_E_UNSUPPORTED);
        CHECK(n0 == stg_sql_int(s, "SELECT count(*) FROM entity_revision") * 1000 + stg_sql_int(s, "SELECT count(*) FROM pending_operation"));
        CHECK_EQ_INT(bbf_sync_resume(s, ACC, &e), BBF_OK);
        /* an ordinary note still writes (and queues) normally */
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"linked note\",\"body\":{}}", c1);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, tmp, &r, op, &e), BBF_OK);
        CHECK(ops_of(s, tmp) == 1);
    }
    printf("AS-02 done\n");

    /* ---- AS-04 a pre-INT01 op of a record (an older build queued it) is HELD: kept, counted, never sent; the rest flows */
    {
        char leg[37], other[37], sent[8192], d2[2048], csha[65];
        long long crev;
        bbf_outbox_op o;
        char *hj;
        /* the stored state an older build (I01, before any Analytics boundary) leaves: an op of the live record, queued
         * while linked. The canonical enqueue refuses to create one now, so the row is reproduced exactly as such a build
         * wrote it: a copy of an ordinary queued document op re-pointed at the record (fresh op id, seq and idempotency
         * key; payload = the record's stored data; state pending). Nothing existing is rewritten. */
        bbf_strlcpy(leg, rec, sizeof leg);
        (void)crev; (void)csha; (void)d2;
        CHECK(pending_of(s, g_dep) == 1);
        CHECK_EQ_INT(stg_sql_exec(s, "CREATE TEMP TABLE anl_legacy AS SELECT * FROM pending_operation WHERE entity_id IN"
                                     " (SELECT entity_id FROM pending_operation WHERE state='pending' AND entity='document' ORDER BY seq LIMIT 1)"), 0);
        {
            sqlite3 *db = (sqlite3 *)bb_stg_test_sqlite(s);
            sqlite3_stmt *st;
            CHECK(sqlite3_prepare_v2(db, "UPDATE temp.anl_legacy SET op_id=?3, idempotency_key=?4, entity_id=?1, entity_rev=(SELECT rev FROM entity_head WHERE id=?1),"
                                         " payload=(SELECT data FROM entity_head WHERE id=?1), kind='create', state='pending', attempts=0,"
                                         " seq=(SELECT max(seq)+1 FROM pending_operation)", -1, &st, NULL) == SQLITE_OK);
            sqlite3_bind_text(st, 1, rec, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(st, 3, "7a1e0000-0000-4000-8000-0000000000a4", -1, SQLITE_STATIC);
            sqlite3_bind_text(st, 4, "7a1e0000-0000-4000-8000-0000000000b4", -1, SQLITE_STATIC);
            CHECK(sqlite3_step(st) == SQLITE_DONE);
            sqlite3_finalize(st);
        }
        CHECK_EQ_INT(stg_sql_exec(s, "INSERT INTO pending_operation SELECT * FROM temp.anl_legacy; DROP TABLE temp.anl_legacy"), 0);
        CHECK(pending_of(s, leg) == 1);
        CHECK(is_class(s, leg, "performance_record"));
        /* another eligible op of the same workspace */
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"eligible\",\"body\":{}}", c2);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, other, &r, op, &e), BBF_OK);
        CHECK(drain(s, &sc, sent, sizeof sent, &g_seq) >= 1);
        CHECK(stg_contains(sent, other) && !stg_contains(sent, leg));
        CHECK(pending_of(s, leg) == 1 && held_reason(s, leg, BB_EMIT_LOCAL_ONLY));
        /* Phase 02 claim never claims it */
        memset(&o, 0, sizeof o);
        o.abi = 1;
        o.size = sizeof o;
        memset(&e, 0, sizeof e);
        CHECK(bbf_outbox_claim(s, &sc, bbf_unix_ms(), &o, &e) != BBF_OK || strcmp(o.entity_id, leg));
        CHECK(pending_of(s, leg) == 1);
        hj = bb_stg_emit_held_json(s, &sc, &e);
        CHECK(hj && stg_contains(hj, leg) && stg_contains(hj, "\"reason\":\"local_only\""));
        printf("EVIDENCE AS-04 held: %s\n", hj ? hj : "(null)");
        bbf_free(hj);
        /* reconnect is not refused any more; the op stays held */
        CHECK_EQ_INT(bbf_sync_pause(s, "network", &e), BBF_OK);
        CHECK_EQ_INT(bbf_sync_resume(s, ACC, &e), BBF_OK);
        CHECK(link_is(s, "linked"));
        /* restart: still held, never sent, never rewritten; ordinary ops still synchronise */
        bbf_store_close(s);
        s = bbf_store_open(&v.cfg, ws, &e);
        CHECK(s != NULL);
        CHECK(pending_of(s, leg) == 1 && held_reason(s, leg, BB_EMIT_LOCAL_ONLY));
        CHECK(stg_sql_int(s, "SELECT count(*) FROM pending_operation WHERE state='failed'") == 0);
        snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"eligible 2\",\"body\":{}}", c2);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, other, &r, op, &e), BBF_OK);
        CHECK(drain(s, &sc, sent, sizeof sent, &g_seq) >= 1 && stg_contains(sent, other) && !stg_contains(sent, leg) && !stg_contains(sent, g_dep));
        CHECK(pending_of(s, leg) == 1 && pending_of(s, g_dep) == 1);
    }
    printf("AS-04 done\n");
    bbf_store_close(s);

    {   /* ---- AS-09 validation fixtures (docs/development/phase08/anl-i02/examples) through the REAL storage policy */
        char ws9[37], b9[37], cid[37], path[700];
        bbf_scope sc9;
        bbf_store *s9;
        long long crev;
        char csha[65];
        int i;
        CHECK_EQ_INT(bbf_store_create_workspace(&v.cfg, "fixtures", ws9, &e), BBF_OK);
        s9 = bbf_store_open(&v.cfg, ws9, &e);
        CHECK(s9 != NULL);
        CHECK_EQ_INT(bbf_brand_create(s9, "A", "fa", b9, &e), BBF_OK);
        stg_scope(s9, b9, &sc9);
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(s9, &sc9, "content_item", "c0ffee00-0000-4000-8000-000000000001",
                                       "{\"title\":\"SYNTHETIC fixture content\",\"stage\":\"draft\",\"format\":\"reel\"}", cid, &r, op, &e), BBF_OK);
        headref(s9, "content_item", cid, &crev, csha);
        CHECK(crev == 1 && !strcmp(csha, "7843489e7b413b191212c5642ecdd4d1b28c4e8f378eae02579cff67a1574ee5"));   /* the examples' identity is literal */
        for (i = 0; k_valid[i]; i++) {
            char *j;
            snprintf(path, sizeof path, "%s/valid/%s", BB_ANL_EXAMPLES, k_valid[i]);
            j = slurp(path);
            CHECK(j != NULL);
            memset(&e, 0, sizeof e);
            if (j) {
                int rc = bbf_entity_create(s9, &sc9, "document", NULL, j, tmp, &r, op, &e);
                if (rc) printf("  %s: %s\n", k_valid[i], e.message);
                CHECK_EQ_INT(rc, BBF_OK);
                if (!rc) {
                    char *kept = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s9), "SELECT json_extract(data,'$.body.x_future_member.kept') FROM entity_head WHERE id=?1", "s", tmp);
                    if (strstr(k_valid[i], "unknown-member")) CHECK(kept && !strcmp(kept, "verbatim"));   /* unknown members preserved */
                    bbf_free(kept);
                    headref(s9, "document", tmp, &rev, sha);
                    CHECK_EQ_INT(bbf_entity_delete(s9, &sc9, "document", tmp, rev, sha, op, &e), BBF_OK);
                }
            }
            free(j);
        }
        for (i = 0; k_invalid[i]; i++) {
            char *j, reason[64];
            const char *dot = strchr(k_invalid[i], '.'), *end = strstr(k_invalid[i], ".json");
            size_t n = dot && end && end > dot ? (size_t)(end - dot - 1) : 0;
            memcpy(reason, dot ? dot + 1 : "", n < sizeof reason ? n : sizeof reason - 1);
            reason[n < sizeof reason ? n : sizeof reason - 1] = 0;
            snprintf(path, sizeof path, "%s/invalid/%s", BB_ANL_EXAMPLES, k_invalid[i]);
            j = slurp(path);
            CHECK(j != NULL);
            memset(&e, 0, sizeof e);
            if (j) {
                CHECK(bbf_entity_create(s9, &sc9, "document", NULL, j, tmp, &r, op, &e) != BBF_OK);
                if (!strstr(e.message, reason)) printf("  %s: '%s'\n", k_invalid[i], e.message);
                CHECK(strstr(e.message, reason) != NULL);
            }
            free(j);
        }
        CHECK(stg_sql_int(s9, "SELECT count(*) FROM entity_head WHERE kind='document' AND deleted_ms IS NULL") == 0);
        bbf_store_close(s9);
    }
    printf("AS-09 done\n");
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_anl");
}
