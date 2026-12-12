/* PH06-MA-I03 C: Media-owned shared transcript conformance suite (TRANSCRIPT_REF.md §7, native-1.6.0 HANDOFF §3 Media 6).
 *
 * Consumes contracts/v1/fixtures/transcript/ (verbatim from PR #115 e76354bf, provisional: not admitted) through MEDIA's own code (src/ui/
 * bb_media_tref.c: bb_ma_jcs_*, bb_ma_data_digests, bb_ma_tref_verify, bb_ma_rev_read_store) and Media's producer
 * (bb_ma_transcript_store, the record's transcript_ref):
 *   MC-01 jcs.json: every vector's JCS text byte for byte and its SHA-256; never the non-canonical digest, and the I02
 *         basis (SHA-256 of cJSON_PrintUnformatted) is shown to differ where member order or number spelling differ
 *   MC-02 store.json: every row's storage-revision digest SHA-256(JCS(data)) and source-body digest SHA-256(JCS(body))
 *         equal "computed"; the two differ for every row
 *   MC-03 cases.json (63 cases, final candidate e76354bf) over the fixture rows restricted to each case's store_view:
 *         status AND reason AND the deciding rule (normative precedence R0a..R14); accepted cases give the compose
 *         transcript_sha256, counts, range, the P1-P3 report (confidence with null unknown, set-wide timing provenance,
 *         complete-set provenance) and ok_three_parts' reassembly byte for byte under JCS
 *   MC-04 the same 63 cases over REAL workspaces, one per distinct store_view (storage's own create/update digests must
 *         equal the fixture digests; the tampered row and the oversize part_size row are raw stored rows; R14 enumerates
 *         the real store through bbf_entity_list_json)
 *   MC-05 Media's producer, single document and multi-part: the record's transcript_ref validates against the shared
 *         schema (embedded subtitle_project.v1.json) and verifies; missing, reordered, duplicated, tampered (body digest,
 *         stored row, stale revision digest, swapped digests), mutated, cross-content (project and part),
 *         cross-transcript, truncated (final part dropped: incomplete_set; prefix re-committed: unreferenced_part) and
 *         commitment-less references made from it are refused with the contract reason
 *   MC-06 producer checkpoint (stable input for the combined MA-06 D1 test): a deterministic generator, fixed ids, the
 *         stored transcript_ref and digests are compared with tests/media_workflow/fixtures/producer_checkpoint/
 *         (--write regenerates them; --dump DIR writes the stored rows as store.json for the Python reference model)
 * Markers: ma_conformance jcs=<n> rows=<n> cases=<n>/<n> store_cases=<n>/<n> producer=<n> checkpoint=<ok|...> */
#include "bb_media.h"
#include "stg_test_util.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include "bbf_check.h"
#include "bbf_jschema.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MA_SOURCE_DIR
#define MA_SOURCE_DIR "."
#endif

static char *slurp_path(const char *p) {
    char *d = NULL, *b;
    size_t n = 0;
    if (bbf_read_file(p, &d, &n) != BBF_OK || !d) { bbf_free(d); return NULL; }
    b = (char *)malloc(n + 1);
    if (b) { memcpy(b, d, n); b[n] = 0; }
    bbf_free(d);
    return b;
}
static char *fixture(const char *name) {
    char p[1200];
    snprintf(p, sizeof p, "%s/contracts/v1/fixtures/transcript/%s", MA_SOURCE_DIR, name);
    return slurp_path(p);
}
static int eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }
static char *raw_dup(const bj_val *v) {
    char *r;
    if (!v) return NULL;
    r = (char *)malloc(v->rawlen + 1);
    if (r) { memcpy(r, v->raw, v->rawlen); r[v->rawlen] = 0; }
    return r;
}
static const char *status_name(int rc) { return bbf_status_name(rc); }

/* ------------------------------------------------------------------ fixture store reader (store.json rows, case store_view) */
typedef struct fx_store { const bj_val *rows, *view; } fx_store;
static int in_view(const bj_val *view, const char *doc, int64_t rev) {
    const bj_val *x;
    if (!view) return 1;
    for (x = view->child; x; x = x->next) {
        int64_t r = 0;
        if (eq(bj_str(x->child), doc) && x->child && bj_int(x->child->next, &r) && r == rev) return 1;
    }
    return 0;
}
static int fx_read(void *ctx, const char *doc, int64_t rev, char **out, char sha[65], bbf_error *err) {
    const fx_store *f = (const fx_store *)ctx;
    const bj_val *r;
    *out = NULL;
    sha[0] = 0;
    for (r = f->rows->child; r; r = r->next) {
        int64_t rv = 0;
        if (!eq(bj_str(bj_get(r, "document_id")), doc) || !bj_int(bj_get(r, "rev"), &rv) || rv != rev || !in_view(f->view, doc, rv)) continue;
        bbf_strlcpy(sha, bj_str(bj_get(r, "sha256")), 65);
        {   const bj_val *d = bj_get(r, "data");
            char *t = (char *)bbf_alloc(d->rawlen + 1);
            if (!t) return bbf_err(err, BBF_E_INTERNAL, "test", "oom");
            memcpy(t, d->raw, d->rawlen); t[d->rawlen] = 0;
            *out = t; }
        return BBF_OK;
    }
    return bbf_err(err, BBF_E_NOT_FOUND, "test", "no row");
}
/* R14 over the fixture rows the case's store_view lets the reader see */
static int fx_list(void *ctx, const char *cid, const char *tid, char ***out_ids, int *out_n, bbf_error *err) {
    const fx_store *f = (const fx_store *)ctx;
    const bj_val *r;
    char **ids = NULL;
    int n = 0;
    (void)err;
    for (r = f->rows->child; r; r = r->next) {
        int64_t rv = 0;
        const bj_val *d = bj_get(r, "data"), *b = bj_get(d, "body");
        const char *doc = bj_str(bj_get(r, "document_id"));
        if (!bj_int(bj_get(r, "rev"), &rv) || rv != 1 || !in_view(f->view, doc, rv)) continue;
        if (!eq(bj_str(bj_get(d, "doc_kind")), "transcript") || !eq(bj_str(bj_get(d, "schema")), "blueberry.transcript.v1") ||
            !eq(bj_str(bj_get(d, "content_id")), cid) || !b || b->type != BJ_OBJ || !eq(bj_str(bj_get(b, "transcript_id")), tid)) continue;
        ids = (char **)realloc(ids, (size_t)(n + 1) * sizeof *ids);
        ids[n++] = bbf_strdup(doc);
    }
    *out_ids = ids; *out_n = n;
    return BBF_OK;
}

/* ------------------------------------------------------------------ MC-01 / MC-02 */
static int mc01(void) {
    char *t = fixture("jcs.json");
    bbf_error e;
    bj_doc *d;
    const bj_val *x;
    int n = 0, legacy_differs = 0;
    memset(&e, 0, sizeof e);
    d = t ? bj_parse(t, strlen(t), 64, &e) : NULL;
    CHECK(d != NULL);
    if (!d) { free(t); return 0; }
    for (x = bj_get(bj_root(d), "vectors")->child; x; x = x->next) {
        const char *in = bj_str(bj_get(x, "input"));
        char *c = bb_ma_jcs_text(in, &e), h[65] = "", lg[65] = "";
        cJSON *cj = cJSON_Parse(in);
        char *cp = cj ? cJSON_PrintUnformatted(cj) : NULL;
        CHECK(c && eq(c, bj_str(bj_get(x, "jcs"))));
        if (!eq(c, bj_str(bj_get(x, "jcs")))) printf("MC-01 JCS mismatch %s: %s\n", bj_str(bj_get(x, "name")), c ? c : "(null)");
        CHECK(bb_ma_jcs_sha256_text(in, h, &e) == BBF_OK && eq(h, bj_str(bj_get(x, "sha256"))));
        CHECK(!eq(h, bj_str(bj_get(x, "noncanonical_sha256"))));
        if (cp) { bbf_sha256_hex(cp, strlen(cp), lg); if (strcmp(lg, h)) legacy_differs++; cJSON_free(cp); }
        cJSON_Delete(cj);
        bbf_free(c);
        n++;
    }
    printf("MC-01 jcs vectors %d: canonical text and digest reproduced; the I02 cJSON basis differs on %d of them\n", n, legacy_differs);
    CHECK(n >= 7 && legacy_differs >= 1);
    bj_free(d);
    free(t);
    return n;
}
static int mc02(const bj_val *rows) {
    const bj_val *r;
    int n = 0;
    for (r = rows->child; r; r = r->next) {
        char *data = raw_dup(bj_get(r, "data")), rv[65] = "", bd[65] = "";
        bbf_error e;
        size_t jl = 0;
        memset(&e, 0, sizeof e);
        CHECK(bb_ma_data_digests(data, rv, bd, &jl, &e) == BBF_OK);
        CHECK(eq(rv, bj_str(bj_get(bj_get(r, "computed"), "revision_sha256"))) && eq(bd, bj_str(bj_get(bj_get(r, "computed"), "body_sha256"))));
        CHECK(strcmp(rv, bd) != 0);
        if (!eq(rv, bj_str(bj_get(bj_get(r, "computed"), "revision_sha256")))) printf("MC-02 revision digest mismatch %s\n", bj_str(bj_get(r, "document_id")));
        free(data);
        n++;
    }
    printf("MC-02 store rows %d: revision and body digests reproduced, never equal\n", n);
    CHECK(n >= 14);
    return n;
}

/* ------------------------------------------------------------------ MC-03 / MC-04: every case */
/* the accepted case's P1-P3 report from Media's reassembled text: {confidence:{unknown,low,threshold}, provenance:{...}}
 * (TRANSCRIPT_REF.md §4a), compared with expect under JCS */
static int report_ok(const char *reassembled, const char *ref_json, const bj_val *ex) {
    cJSON *w = cJSON_Parse(reassembled), *r = cJSON_Parse(ref_json), *o = cJSON_CreateObject(), *c, *p, *x, *cm, *src, *eng;
    double thr;
    int unk = 0, low = 0, good;
    char *mine, *mj, *want, *wj;
    bbf_error e;
    memset(&e, 0, sizeof e);
    thr = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(w, "low_confidence_threshold"));
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(w, "words")) {
        cJSON *cf = cJSON_GetObjectItemCaseSensitive(x, "confidence");
        if (cJSON_IsNull(cf)) unk++;
        else if (cJSON_IsNumber(cf) && cf->valuedouble < thr) low++;
    }
    c = cJSON_AddObjectToObject(o, "confidence");
    cJSON_AddNumberToObject(c, "unknown", unk);
    cJSON_AddNumberToObject(c, "low", low);
    cJSON_AddItemToObject(c, "threshold", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(w, "low_confidence_threshold"), 1));
    p = cJSON_AddObjectToObject(o, "provenance");
    eng = cJSON_GetObjectItemCaseSensitive(w, "engine");
    src = cJSON_GetObjectItemCaseSensitive(w, "source");
    cm = cJSON_GetObjectItemCaseSensitive(r, "commitment");
    cJSON_AddItemToObject(p, "engine", cJSON_Duplicate(eng, 1));
    cJSON_AddItemToObject(p, "word_timing", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(eng, "word_timing"), 1));
    cJSON_AddItemToObject(p, "asset_id", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(src, "asset_id"), 1));
    cJSON_AddItemToObject(p, "asset_sha256", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(src, "asset_sha256"), 1));
    cJSON_AddItemToObject(p, "audio_stream", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(src, "audio_stream"), 1));
    cJSON_AddItemToObject(p, "language", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(w, "language"), 1));
    cJSON_AddItemToObject(p, "created_at", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(w, "created_at"), 1));
    cJSON_AddItemToObject(p, "scope", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(cm, "scope"), 1));
    cJSON_AddItemToObject(p, "extent_us", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(cm, "extent_us"), 1));
    cJSON_AddItemToObject(p, "part_count", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(cm, "part_count"), 1));
    mine = cJSON_PrintUnformatted(o);
    {   /* expect's two members, as one object */
        size_t n = 64 + (bj_get(ex, "confidence") ? bj_get(ex, "confidence")->rawlen : 0) + (bj_get(ex, "provenance") ? bj_get(ex, "provenance")->rawlen : 0);
        want = (char *)malloc(n);
        if (want && bj_get(ex, "confidence") && bj_get(ex, "provenance"))
            snprintf(want, n, "{\"confidence\":%.*s,\"provenance\":%.*s}", (int)bj_get(ex, "confidence")->rawlen, bj_get(ex, "confidence")->raw,
                     (int)bj_get(ex, "provenance")->rawlen, bj_get(ex, "provenance")->raw);
        else if (want) want[0] = 0;
    }
    mj = mine ? bb_ma_jcs_text(mine, &e) : NULL;
    wj = want && want[0] ? bb_ma_jcs_text(want, &e) : NULL;
    good = mj && wj && !strcmp(mj, wj);
    if (!good) printf("  report differs:\n    media  %s\n    expect %s\n", mj ? mj : "(null)", wj ? wj : "(null)");
    bbf_free(mj); bbf_free(wj); free(want);
    if (mine) cJSON_free(mine);
    cJSON_Delete(o); cJSON_Delete(w); cJSON_Delete(r);
    return good;
}
/* one case through Media's verifier with the reader/enumerator the caller set up for its store_view */
static int one_case(const bj_val *x, bb_ma_rev_read_fn rd, bb_ma_set_list_fn ls, void *ctx, const char *label) {
    const bj_val *ex = bj_get(x, "expect");
    char *ref = raw_dup(bj_get(x, "transcript_ref"));
    const char *want_st = bj_str(bj_get(ex, "status")), *want_rs = bj_str(bj_get(ex, "reason")), *want_rule = bj_str(bj_get(ex, "rule"));
    bb_ma_tref_result res;
    bbf_error e;
    int rc, good;
    memset(&e, 0, sizeof e);
    rc = bb_ma_tref_verify(ref, bj_str(bj_get(x, "project_content_id")), rd, ls, ctx, 1, &res, &e);
    good = eq(status_name(rc), want_st) && (rc == BBF_OK ? res.reason[0] == 0 && res.rule[0] == 0 : eq(res.reason, want_rs) && eq(res.rule, want_rule));
    if (rc == BBF_OK && good) {
        int64_t w = -1, sg = -1;
        const bj_val *rg = bj_get(ex, "range_us");
        bj_int(bj_get(ex, "words"), &w);
        bj_int(bj_get(ex, "segments"), &sg);
        good = eq(res.transcript_sha256, bj_str(bj_get(ex, "transcript_sha256"))) && res.words == w && res.segments == sg;
        if (rg && rg->type == BJ_OBJ) {
            int64_t a = -2, b = -2;
            bj_int(bj_get(rg, "start_us"), &a); bj_int(bj_get(rg, "end_us"), &b);
            good = good && !res.range_null && res.start_us == a && res.end_us == b;
        } else good = good && res.range_null;
        if (bj_get(ex, "reassembled")) {   /* byte for byte under JCS */
            char *want = raw_dup(bj_get(ex, "reassembled")), *wj = bb_ma_jcs_text(want, &e);
            good = good && wj && res.reassembled && !strcmp(wj, res.reassembled);
            if (!(wj && res.reassembled && !strcmp(wj, res.reassembled))) printf("%s %s: reassembled differs\n", label, bj_str(bj_get(x, "name")));
            bbf_free(wj); free(want);
        }
        good = good && res.reassembled && report_ok(res.reassembled, ref, ex);   /* P1-P3 */
    }
    printf("%s %-46s want %s/%s/%s got %s/%s/%s %s\n", label, bj_str(bj_get(x, "name")), want_st, want_rs ? want_rs : "-", want_rule ? want_rule : "-",
           status_name(rc), res.reason[0] ? res.reason : "-", res.rule[0] ? res.rule : "-", good ? "OK" : "MISMATCH");
    CHECK(good);
    bb_ma_tref_result_free(&res);
    free(ref);
    return good;
}
static int run_cases_fx(const bj_val *cases, const bj_val *rows, int *total) {
    const bj_val *x;
    int ok = 0, n = 0;
    fx_store f;
    for (x = cases->child; x; x = x->next) {
        f.rows = rows; f.view = bj_get(x, "store_view");
        ok += one_case(x, fx_read, fx_list, &f, "MC-03");
        n++;
    }
    *total = n;
    return ok;
}

/* ------------------------------------------------------------------ a real workspace */
typedef struct env { stg_env se; char ws[37], brand[37]; bbf_store *s; bbf_scope sc; } env;
static int env_open_in(env *v, const stg_env *shared, const char *name) {
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (shared) v->se = *shared; else stg_env_init(&v->se, name);
    if (bbf_store_create_workspace(&v->se.cfg, "Media conformance \xd8\xaa\xd8\xb3\xd8\xaa", v->ws, &e)) { printf("create: %s\n", e.message); return 0; }
    if (!(v->s = bbf_store_open(&v->se.cfg, v->ws, &e))) { printf("open: %s\n", e.message); return 0; }
    if (bbf_brand_create(v->s, "\xd8\xa8\xd8\xb1\xd9\x86\xd8\xaf", "fa", v->brand, &e) || bbf_scope_for(v->s, v->brand, &v->sc, &e)) { printf("brand: %s\n", e.message); return 0; }
    return 1;
}
static int env_open(env *v, const char *name) { return env_open_in(v, NULL, name); }
/* a content item with a given id (the fixtures' C1 / C2; the producer checkpoint's fixed id) */
static int content_with_id(env *v, const char *id, const char *title) {
    bbf_error e;
    char out[37], op[37], data[400];
    bbf_rev_ref r;
    memset(&e, 0, sizeof e);
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    snprintf(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"draft\"}", title);
    if (bbf_entity_create(v->s, &v->sc, "content_item", id, data, out, &r, op, &e) != BBF_OK) { printf("content_item %s: %s\n", id, e.message); return 0; }
    return 1;
}
/* MC-04 store: the fixture rows written through storage's own API (its digests must equal the fixture's); the tampered
 * row (stored digest != SHA-256(JCS(data))) is a raw stored row, as corruption or a foreign writer would leave it */
static int load_rows(env *v, const bj_val *rows, const bj_val *view, int quiet) {
    const bj_val *r;
    int n = 0, agree = 0;
    for (r = rows->child; r; r = r->next) {
        const char *id = bj_str(bj_get(r, "document_id")), *sha = bj_str(bj_get(r, "sha256"));
        char *data, out[37], op[37], rs[65], bs[65];
        int64_t rev = 0;
        bbf_rev_ref rf;
        bbf_error e;
        size_t jl = 0;
        int tampered;
        bj_int(bj_get(r, "rev"), &rev);
        if (!in_view(view, id, rev)) continue;
        data = raw_dup(bj_get(r, "data"));
        /* raw rows: a stored digest that no longer hashes (tamper), and data storage itself would refuse as oversize
         * (R10 part_size: what a foreign writer or an earlier limit could leave) */
        tampered = !eq(sha, bj_str(bj_get(bj_get(r, "computed"), "revision_sha256")));
        if (bb_ma_data_digests(data, rs, bs, &jl, NULL) == BBF_OK && jl > BB_MA_DOC_MAX_BYTES) tampered = 1;
        memset(&e, 0, sizeof e);
        BBF_STRUCT_INIT_HEADER(rf, bbf_rev_ref, 1);
        if (tampered) {
            char *sql = (char *)malloc(strlen(data) * 2 + 2000), *q = sql, *p;
            int64_t now = bbf_unix_ms();
            q += sprintf(q, "INSERT INTO entity_revision(kind,id,rev,sha256,parent_rev,parent_sha256,workspace_id,brand_id,op,data,deleted,origin,created_ms)"
                            " VALUES('document','%s',%lld,'%s',NULL,NULL,'%s','%s','create','", id, (long long)rev, sha, v->ws, v->brand);
            for (p = data; *p; p++) { if (*p == '\'') *q++ = '\''; *q++ = *p; }
            q += sprintf(q, "',0,'local',%lld);", (long long)now);
            q += sprintf(q, "INSERT INTO entity_head(kind,id,workspace_id,brand_id,rev,parent_rev,sha256,data,deleted_ms,created_ms,updated_ms,origin)"
                            " SELECT kind,id,workspace_id,brand_id,rev,NULL,sha256,data,NULL,created_ms,created_ms,'local' FROM entity_revision WHERE kind='document' AND id='%s';", id);
            CHECK(stg_sql_exec(v->s, sql) == 0);
            free(sql);
            n++;
        } else if (rev == 1) {
            CHECK(bbf_entity_create(v->s, &v->sc, "document", id, data, out, &rf, op, &e) == BBF_OK);
            if (e.code) printf("create %s: %s\n", id, e.message);
            agree += rf.rev == 1 && eq(rf.sha256, sha);
            CHECK(rf.rev == 1 && eq(rf.sha256, sha));
            n++;
        } else {
            char *hj = bbf_entity_get_json(v->s, &v->sc, "document", id, &e);
            cJSON *h = hj ? cJSON_Parse(hj) : NULL;
            CHECK(h && bbf_entity_update(v->s, &v->sc, "document", id, (int64_t)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(h, "rev")),
                                         cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(h, "sha256")), data, &rf, op, &e) == BBF_OK);
            agree += rf.rev == rev && eq(rf.sha256, sha);
            CHECK(rf.rev == rev && eq(rf.sha256, sha));
            cJSON_Delete(h); bbf_free(hj);
            n++;
        }
        free(data);
    }
    if (!quiet) printf("MC-04 store: %d fixture rows stored, storage's own revision digest equals the fixture for %d written rows\n", n, agree);
    return n;
}

/* MC-04: each case against a REAL workspace holding exactly its store_view (one workspace per distinct view) */
#define MAX_VIEWS 40
static int run_cases_store(const bj_val *cases, const bj_val *rows, const stg_env *shared, int *total, int *nviews) {
    static env ws[MAX_VIEWS];
    static char *key[MAX_VIEWS];
    const bj_val *x;
    int ok = 0, n = 0, nv = 0, i;
    for (x = cases->child; x; x = x->next) {
        const bj_val *view = bj_get(x, "store_view");
        char *k = raw_dup(view);
        bb_ma_store_ctx c;
        for (i = 0; i < nv && strcmp(key[i], k); i++) {}
        if (i == nv) {
            char nm[40];
            CHECK(nv < MAX_VIEWS);
            if (nv >= MAX_VIEWS) { free(k); break; }
            snprintf(nm, sizeof nm, "view %d", nv);
            if (!env_open_in(&ws[nv], shared, nm) || !content_with_id(&ws[nv], "6f1c2a90-3b4d-4e5f-8a6b-7c8d9e0f1a01", "C1") ||
                !content_with_id(&ws[nv], "6f1c2a90-3b4d-4e5f-8a6b-7c8d9e0f1a02", "C2")) { CHECK(0); free(k); break; }
            {   int m = 0; const bj_val *q;
                for (q = view ? view->child : NULL; q; q = q->next) m++;
                CHECK(load_rows(&ws[nv], rows, view, 1) == m); }
            key[nv++] = k;
        } else free(k);
        c.s = ws[i].s; c.sc = &ws[i].sc;
        ok += one_case(x, bb_ma_rev_read_store, bb_ma_set_list_store, &c, "MC-04");
        n++;
    }
    for (i = 0; i < nv; i++) { bbf_store_close(ws[i].s); free(key[i]); }
    *total = n;
    *nviews = nv;
    return ok;
}

/* ------------------------------------------------------------------ MC-05: Media's producer + negative references */
static void fill_job(bb_ma_job *j, const env *v, const char *cid, const char *aid, const char *asha) {
    const bb_ma_model_decl *md;
    memset(j, 0, sizeof *j);
    bb_ma_model_decls(&md);
    bbf_strlcpy(j->workspace_id, v->ws, sizeof j->workspace_id);
    bbf_strlcpy(j->brand_id, v->brand, sizeof j->brand_id);
    bbf_strlcpy(j->content_id, cid, sizeof j->content_id);
    bbf_strlcpy(j->asset_id, aid, sizeof j->asset_id);
    bbf_strlcpy(j->asset_sha256, asha, sizeof j->asset_sha256);
    bbf_strlcpy(j->asset_name, "\xd9\x85\xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8\xd9\x87 conformance.wav", sizeof j->asset_name);
    bbf_strlcpy(j->language, "fa", sizeof j->language);
    j->model = md[0].pin;
    j->runtime = *bb_ma_dep_pin(0); j->media = *bb_ma_dep_pin(1); j->asr = *bb_ma_dep_pin(2);
    bb_ma_job_init(j, NULL);
}
/* deterministic engine-shaped transcript (integers and fixed decimal text only: identical bytes on every platform):
 * n_seg segments x 12 words, Persian with ZWNJ, Latin, ASCII and Persian digits, confidence null or 0.50..0.99 */
static char *gen_transcript(const char *tid, const char *cid, const char *aid, const char *asha, const bb_ma_pin *model, int n_seg,
                            int64_t at0, int with_range) {
    static const char *const W[8] = { "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85", "\xd9\x85\xdb\x8c\xe2\x80\x8c\xd8\xb1\xd9\x88\xdb\x8c\xd9\x85",
                                      "Blueberry", "\xd8\xaa\xd9\x87\xd8\xb1\xd8\xa7\xd9\x86", "2026", "\xdb\xb1\xdb\xb4\xdb\xb0\xdb\xb5",
                                      "Kooch", "\xd8\xa8\xd8\xa7\xd8\xb2\xd8\xa7\xd8\xb1" };
    size_t cap = (size_t)n_seg * 2600 + 4096, n = 0;
    char *b = (char *)malloc(cap), *segs = (char *)malloc(cap), *words = (char *)malloc(cap);
    size_t ns = 0, nw = 0;
    int si, k, wi = 0;
    int64_t at = at0, end_all;
    if (!b || !segs || !words) { free(b); free(segs); free(words); return NULL; }
    segs[0] = words[0] = 0;
    for (si = 0; si < n_seg; si++) {
        int64_t s0 = at;
        char text[400] = "";
        for (k = 0; k < 12; k++) {
            char conf[16];
            if ((si + k) % 3) snprintf(conf, sizeof conf, "0.%02d", 50 + (si * 7 + k) % 50); else snprintf(conf, sizeof conf, "null");
            nw += (size_t)snprintf(words + nw, cap - nw, "%s{\"id\":\"w%06d\",\"text\":\"%s\",\"start_us\":%lld,\"end_us\":%lld,\"confidence\":%s,\"segment_id\":\"s%06d\"}",
                                   wi ? "," : "", wi + 1, W[(si + k) % 8], (long long)at, (long long)(at + 350000), conf, si + 1);
            wi++;
            if (k) strcat(text, " ");
            strcat(text, W[(si + k) % 8]);
            at += 416000;
        }
        ns += (size_t)snprintf(segs + ns, cap - ns, "%s{\"id\":\"s%06d\",\"start_us\":%lld,\"end_us\":%lld,\"text\":\"%s\",\"confidence\":null}",
                               si ? "," : "", si + 1, (long long)s0, (long long)(at - 66000), text);
        at += 300000;
    }
    end_all = at;
    n = (size_t)snprintf(b, cap, "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"%s\",\"content_id\":\"%s\",\"source\":{\"asset_id\":\"%s\","
                         "\"asset_sha256\":\"%s\",\"audio_stream\":1,", tid, cid, aid, asha);
    if (with_range) n += (size_t)snprintf(b + n, cap - n, "\"range_us\":{\"start_us\":%lld,\"end_us\":%lld}},", (long long)at0, (long long)end_all);
    else n += (size_t)snprintf(b + n, cap - n, "\"range_us\":null},");
    n += (size_t)snprintf(b + n, cap - n, "\"language\":\"fa\",\"direction\":\"rtl\",\"engine\":{\"id\":\"sherpa-onnx\",\"version\":\"1.12.0\",\"package_id\":\"%s\","
                          "\"package_version\":\"%s\",\"word_timing\":\"native\"},\"low_confidence_threshold\":0.5,\"segments\":[", model->package_id, model->version);
    {   char *r = (char *)malloc(n + ns + nw + 200);
        if (r) sprintf(r, "%s%s],\"words\":[%s],\"created_at\":\"2026-12-11T09:00:00Z\"}", b, segs, words);
        free(b); free(segs); free(words);
        return r; }
}
static int verify_ref(env *v, const char *ref, const char *project, const char *want_reason) {
    bb_ma_store_ctx c;
    bb_ma_tref_result res;
    bbf_error e;
    int rc, good;
    memset(&e, 0, sizeof e);
    c.s = v->s; c.sc = &v->sc;
    rc = bb_ma_tref_verify(ref, project, bb_ma_rev_read_store, bb_ma_set_list_store, &c, 0, &res, &e);
    good = want_reason ? rc != BBF_OK && eq(res.reason, want_reason) : rc == BBF_OK;
    if (!good) printf("MC-05 want %s got %s/%s (%s)\n", want_reason ? want_reason : "accepted", status_name(rc), res.reason, e.message);
    bb_ma_tref_result_free(&res);
    return good;
}
static int schema_ok(const char *ref) {
    bbf_error e; bj_doc *d; char msg[256] = ""; int r;
    memset(&e, 0, sizeof e);
    d = bj_parse(ref, strlen(ref), 64, &e);
    r = d ? bbf_jschema_validate("native/subtitle_project.v1.json#/$defs/TranscriptRef", bj_root(d), msg, sizeof msg) : BBF_E_FORMAT;
    if (r != BBF_OK) printf("schema: %s\n", msg);
    if (d) bj_free(d);
    return r == BBF_OK;
}
/* textual edit of a ref: replace the first occurrence of a by b (same length or not) */
static char *subst(const char *s, const char *a, const char *b) {
    const char *p = strstr(s, a);
    char *r;
    if (!p) return NULL;
    r = (char *)malloc(strlen(s) + strlen(b) + 1);
    memcpy(r, s, (size_t)(p - s));
    strcpy(r + (p - s), b);
    strcat(r, p + strlen(a));
    return r;
}
static char *parts_reordered(const bb_ma_job *j, int dup) {   /* swap parts 0 and 1 (or repeat part 0) */
    char *ref = bb_ma_transcript_ref_json(j, NULL);
    cJSON *o = ref ? cJSON_Parse(ref) : NULL, *pa = cJSON_GetObjectItemCaseSensitive(o, "parts");
    char *p, *r;
    if (dup) cJSON_AddItemToArray(pa, cJSON_Duplicate(cJSON_GetArrayItem(pa, 0), 1));
    else { cJSON *a = cJSON_DetachItemFromArray(pa, 0); cJSON_InsertItemInArray(pa, 1, a); }
    p = cJSON_PrintUnformatted(o);
    r = p ? bbf_strdup(p) : NULL;
    if (p) cJSON_free(p);
    cJSON_Delete(o); bbf_free(ref);
    return r;
}
static int mc05(env *v) {
    static bb_ma_job one, many, other;
    char cid[37], cid2[37], aid[37] = "7a2b3c4d-5e6f-4a1b-9c2d-3e4f5a6b7c99", asha[65], *t, *ref, *x;
    bbf_error e;
    int64_t rv;
    int n = 0;
    memset(&e, 0, sizeof e);
    bbf_sha256_hex("conformance asset", 17, asha);
    CHECK(bbf_content_create(v->s, &v->sc, "MC-05 \xd9\x85\xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8\xd9\x87", cid, &rv, &e) == BBF_OK);
    CHECK(bbf_content_create(v->s, &v->sc, "MC-05 other", cid2, &rv, &e) == BBF_OK);
    /* single document (range_us null: whole source) */
    fill_job(&one, v, cid, aid, asha);
    t = gen_transcript(one.transcript_id, cid, aid, asha, &one.model, 40, 1000000, 0);
    CHECK(bb_ma_transcript_store(v->s, &v->sc, &one, t, &e) == BBF_OK && one.nparts == 1 && one.part[0].range_null);
    { char s1[65] = ""; CHECK(bb_ma_jcs_sha256_text(t, s1, &e) == BBF_OK && eq(s1, one.part[0].body_sha256)); }   /* one part: body == whole */
    free(t);
    ref = bb_ma_transcript_ref_json(&one, &e);
    CHECK(ref && schema_ok(ref) && verify_ref(v, ref, cid, NULL)); n++;
    CHECK(ref && verify_ref(v, ref, cid2, "cross_content")); n++;                                    /* other project */
    x = ref ? subst(ref, "\"range_us\":null", "\"range_us\":{\"start_us\":0,\"end_us\":1}") : NULL;
    CHECK(x && verify_ref(v, x, cid, "range_mismatch")); free(x); n++;
    bbf_free(ref);
    /* multi-part, with an engine range (absolute, starting at 12.345 s) */
    fill_job(&many, v, cid, aid, asha);
    t = gen_transcript(many.transcript_id, cid, aid, asha, &many.model, 900, 12345000, 1);
    CHECK(bb_ma_transcript_store(v->s, &v->sc, &many, t, &e) == BBF_OK && many.nparts >= 3);
    free(t);
    ref = bb_ma_transcript_ref_json(&many, &e);
    printf("MC-05 producer: single part + %d parts, refs schema-valid\n", many.nparts);
    CHECK(ref && schema_ok(ref) && verify_ref(v, ref, cid, NULL)); n++;
    if (ref) {
        char bad[65];
        /* missing: a part document that is not stored */
        x = subst(ref, many.part[1].doc_id, "0f0f0f0f-0f0f-4f0f-8f0f-0f0f0f0f0f0f");
        CHECK(x && verify_ref(v, x, cid, "missing_part")); free(x); n++;
        /* missing middle part (the ref skips it): the gap is detected */
        {   cJSON *o = cJSON_Parse(ref); char *p;
            cJSON_DeleteItemFromArray(cJSON_GetObjectItemCaseSensitive(o, "parts"), 1);
            p = cJSON_PrintUnformatted(o);
            CHECK(p && verify_ref(v, p, cid, "range_gap")); if (p) cJSON_free(p); cJSON_Delete(o); n++; }
        /* final contract completeness (R13/R14): the final part dropped with the producer's commitment kept, and the
         * same prefix with a rewritten commitment, are both refused; the commitment is carried verbatim */
        {   cJSON *o = cJSON_Parse(ref), *pa = cJSON_GetObjectItemCaseSensitive(o, "parts"), *cm = cJSON_GetObjectItemCaseSensitive(o, "commitment");
            char *p;
            int last = cJSON_GetArraySize(pa) - 1;
            CHECK(cJSON_IsObject(cm) && (int)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(cm, "part_count")) == many.nparts &&
                  !strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cm, "scope")), "requested_range"));
            cJSON_DeleteItemFromArray(pa, last);
            p = cJSON_PrintUnformatted(o);
            CHECK(p && verify_ref(v, p, cid, "incomplete_set")); if (p) cJSON_free(p); n++;
            {   cJSON *ex = cJSON_GetObjectItemCaseSensitive(cm, "extent_us");
                cJSON_ReplaceItemInObjectCaseSensitive(cm, "part_count", cJSON_CreateNumber(last));
                cJSON_ReplaceItemInObjectCaseSensitive(ex, "end_us", cJSON_CreateNumber((double)many.part[last - 1].end_us)); }
            p = cJSON_PrintUnformatted(o);
            CHECK(p && verify_ref(v, p, cid, "unreferenced_part")); if (p) cJSON_free(p); n++;
            cJSON_Delete(o); }
        /* a ref from before the commitment existed (I03 at edc26286) is refused, never upgraded */
        {   cJSON *o = cJSON_Parse(ref); char *p;
            cJSON_DeleteItemFromObjectCaseSensitive(o, "commitment");
            p = cJSON_PrintUnformatted(o);
            CHECK(p && verify_ref(v, p, cid, "commitment")); if (p) cJSON_free(p); cJSON_Delete(o); n++; }
        x = parts_reordered(&many, 0); CHECK(x && verify_ref(v, x, cid, "part_order")); bbf_free(x); n++;
        x = parts_reordered(&many, 1); CHECK(x && verify_ref(v, x, cid, "duplicate_part")); bbf_free(x); n++;
        /* tampered body digest */
        bbf_strlcpy(bad, many.part[1].body_sha256, sizeof bad); bad[0] = bad[0] == 'a' ? 'b' : 'a';
        x = subst(ref, many.part[1].body_sha256, bad); CHECK(x && verify_ref(v, x, cid, "body_digest")); free(x); n++;
        /* stale revision digest */
        bbf_strlcpy(bad, many.part[2].revision_sha256, sizeof bad); bad[63] = bad[63] == '0' ? '1' : '0';
        x = subst(ref, many.part[2].revision_sha256, bad); CHECK(x && verify_ref(v, x, cid, "revision_digest")); free(x); n++;
        /* swapped digests */
        {   char *y = subst(ref, many.part[0].revision_sha256, "@@REV@@"), *z = y ? subst(y, many.part[0].body_sha256, many.part[0].revision_sha256) : NULL,
                 *w = z ? subst(z, "@@REV@@", many.part[0].body_sha256) : NULL;
            CHECK(w && verify_ref(v, w, cid, "revision_digest")); free(y); free(z); free(w); n++; }
        /* mutated (rev 2 named) */
        {   char pat[80]; snprintf(pat, sizeof pat, "\"document_id\":\"%s\",\"rev\":1", many.part[0].doc_id);
            { char rep[80]; snprintf(rep, sizeof rep, "\"document_id\":\"%s\",\"rev\":2", many.part[0].doc_id);
              x = subst(ref, pat, rep); CHECK(x && verify_ref(v, x, cid, "transcript_mutated")); free(x); n++; } }
        /* wrong basis */
        x = subst(ref, "sha256-jcs-rfc8785", "sha256-cjson-print"); CHECK(x && verify_ref(v, x, cid, "digest_basis")); free(x); n++;
        /* cross-content project */
        CHECK(verify_ref(v, ref, cid2, "cross_content")); n++;
        /* cross-transcript: another transcript's part (same content) spliced in */
        fill_job(&other, v, cid, aid, asha);
        t = gen_transcript(other.transcript_id, cid, aid, asha, &other.model, 900, 12345000, 1);
        CHECK(bb_ma_transcript_store(v->s, &v->sc, &other, t, &e) == BBF_OK);
        free(t);
        {   char *r2 = bb_ma_transcript_ref_json(&other, &e);
            cJSON *o = cJSON_Parse(ref), *o2 = r2 ? cJSON_Parse(r2) : NULL;
            char *p;
            cJSON_ReplaceItemInArray(cJSON_GetObjectItemCaseSensitive(o, "parts"), 1, cJSON_Duplicate(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(o2, "parts"), 1), 1));
            p = cJSON_PrintUnformatted(o);
            CHECK(p && verify_ref(v, p, cid, "cross_transcript")); n++;
            if (p) cJSON_free(p);
            cJSON_Delete(o); cJSON_Delete(o2); bbf_free(r2); }
        /* tampered stored row: the payload of part 2 rev 1 changed under its digest (storage refuses to return it) */
        {   char sql[400];
            snprintf(sql, sizeof sql, "DROP TRIGGER IF EXISTS entity_revision_purge_only; UPDATE entity_revision SET data=json_set(data,'$.title','tampered')"
                                      " WHERE kind='document' AND id='%s' AND rev=1;", many.part[2].doc_id);
            CHECK(stg_sql_exec(v->s, sql) == 0);
            CHECK(verify_ref(v, ref, cid, "revision_tampered")); n++;
            memset(&e, 0, sizeof e);
            { char *l = bb_ma_transcript_load(v->s, &v->sc, &many, &e); CHECK(!l && e.code == BBF_E_VERIFY); bbf_free(l); }   /* the product read refuses too */
        }
        bbf_free(ref);
    }
    /* cross-content part: a transcript document of another content item named by a ref for this one */
    {   static bb_ma_job oc;
        char *r3, *r1;
        cJSON *a, *b2;
        char *p;
        fill_job(&oc, v, cid2, aid, asha);
        t = gen_transcript(oc.transcript_id, cid2, aid, asha, &oc.model, 40, 0, 0);
        CHECK(bb_ma_transcript_store(v->s, &v->sc, &oc, t, &e) == BBF_OK);
        free(t);
        r1 = bb_ma_transcript_ref_json(&one, &e); r3 = bb_ma_transcript_ref_json(&oc, &e);
        a = r1 ? cJSON_Parse(r1) : NULL; b2 = r3 ? cJSON_Parse(r3) : NULL;
        cJSON_ReplaceItemInArray(cJSON_GetObjectItemCaseSensitive(a, "parts"), 0, cJSON_Duplicate(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(b2, "parts"), 0), 1));
        p = cJSON_PrintUnformatted(a);
        CHECK(p && verify_ref(v, p, cid, "cross_content")); n++;
        if (p) cJSON_free(p);
        cJSON_Delete(a); cJSON_Delete(b2); bbf_free(r1); bbf_free(r3);
    }
    printf("MC-05 producer references: %d outcomes checked\n", n);
    return n;
}

/* ------------------------------------------------------------------ MC-06 producer checkpoint */
#define CP_CONTENT "c0de0000-6d06-4d01-8a03-000000000001"
#define CP_ASSET   "a55e0000-6d06-4d01-8a03-000000000001"
#define CP_TRANSCRIPT "7e5c0000-6d06-4d01-8a03-000000000001"
#define CP_DOC_BASE "d0c00000-6d06-4d01-8a03-000000000000"
#define CP_SEGMENTS 1500
static int write_text(const char *path, const char *text) { return bbf_write_file_atomic(path, text, strlen(text)); }
static char *checkpoint_digests(const bb_ma_job *j, const char *input, const char *compose, const char *ref) {
    cJSON *o = cJSON_CreateObject(), *pa;
    char h[65], *p, *r;
    int k;
    cJSON_AddStringToObject(o, "schema", "blueberry.media_producer_checkpoint.local.v1");   /* Media test record, not a contract */
    cJSON_AddStringToObject(o, "generator", "tests/media_workflow/ma_conformance.c gen_transcript(" CP_TRANSCRIPT ", " CP_CONTENT ", " CP_ASSET ", segments=1500, start_us=0, range null)");
    cJSON_AddStringToObject(o, "digest_basis", BB_MA_DIGEST_BASIS);
    bbf_sha256_hex(input, strlen(input), h); cJSON_AddStringToObject(o, "input_bytes_sha256", h);
    bb_ma_jcs_sha256_text(input, h, NULL); cJSON_AddStringToObject(o, "input_jcs_sha256", h);
    cJSON_AddNumberToObject(o, "input_bytes", (double)strlen(input));
    cJSON_AddNumberToObject(o, "words", j->transcript_words);
    cJSON_AddNumberToObject(o, "parts", j->nparts);
    cJSON_AddStringToObject(o, "transcript_sha256", compose);
    bbf_sha256_hex(ref, strlen(ref), h); cJSON_AddStringToObject(o, "transcript_ref_bytes_sha256", h);
    pa = cJSON_AddArrayToObject(o, "part_counts");
    for (k = 0; k < j->nparts; k++) {
        cJSON *x = cJSON_CreateObject();
        cJSON_AddStringToObject(x, "document_id", j->part[k].doc_id);
        cJSON_AddNumberToObject(x, "words", j->part[k].words);
        cJSON_AddNumberToObject(x, "segments", j->part[k].segments);
        cJSON_AddItemToArray(pa, x);
    }
    p = cJSON_Print(o);
    r = p ? bbf_strdup(p) : NULL;
    if (p) cJSON_free(p);
    cJSON_Delete(o);
    return r;
}
static const char *mc06(env *v, int write, const char *dump) {
    static bb_ma_job j;
    char dir[1200], path[1300], asha[65], compose[65] = "", *t, *ref, *dg, *loaded, *want_ref, *want_dg;
    bbf_error e;
    const char *verdict = "ok";
    memset(&e, 0, sizeof e);
    snprintf(dir, sizeof dir, "%s/tests/media_workflow/fixtures/producer_checkpoint", MA_SOURCE_DIR);
    bbf_sha256_hex("blueberry ma-06 d1 producer checkpoint asset", 44, asha);
    CHECK(content_with_id(v, CP_CONTENT, "MA-06 D1 producer checkpoint"));
    fill_job(&j, v, CP_CONTENT, CP_ASSET, asha);
    bbf_strlcpy(j.transcript_id, CP_TRANSCRIPT, sizeof j.transcript_id);
    bbf_strlcpy(j.asset_name, "ma06-d1-checkpoint", sizeof j.asset_name);
    t = gen_transcript(CP_TRANSCRIPT, CP_CONTENT, CP_ASSET, asha, &j.model, CP_SEGMENTS, 0, 0);
    bb_ma_test_doc_ids(CP_DOC_BASE);
    CHECK(t && bb_ma_transcript_store(v->s, &v->sc, &j, t, &e) == BBF_OK);
    bb_ma_test_doc_ids(NULL);
    ref = bb_ma_transcript_ref_json(&j, &e);
    loaded = bb_ma_transcript_load_ex(v->s, &v->sc, &j, compose, &e);
    CHECK(ref && loaded && schema_ok(ref));
    dg = ref && loaded ? checkpoint_digests(&j, t, compose, ref) : NULL;
    printf("MC-06 checkpoint: %d parts, %d words, compose %s\n", j.nparts, j.transcript_words, compose);
    if (write && ref && dg) {
        bbf_mkdirs(dir);
        snprintf(path, sizeof path, "%s/transcript_ref.json", dir); CHECK(write_text(path, ref) == BBF_OK);
        snprintf(path, sizeof path, "%s/digests.json", dir); CHECK(write_text(path, dg) == BBF_OK);
        printf("MC-06 wrote %s\n", dir);
    }
    snprintf(path, sizeof path, "%s/transcript_ref.json", dir); want_ref = slurp_path(path);
    snprintf(path, sizeof path, "%s/digests.json", dir); want_dg = slurp_path(path);
    if (!want_ref || !want_dg) verdict = "missing";
    else if (!eq(want_ref, ref)) verdict = "transcript_ref_differs";
    else {   /* digests.json is pretty-printed by cJSON: compare parsed members exactly */
        cJSON *a = cJSON_Parse(want_dg), *b = dg ? cJSON_Parse(dg) : NULL;
        if (!a || !b || !cJSON_Compare(a, b, 1)) verdict = "digests_differ";
        cJSON_Delete(a); cJSON_Delete(b);
    }
    CHECK(eq(verdict, "ok"));
    if (dump && ref) {   /* rows as store.json for tools/contracts/transcript_ref.py (reference model cross-check) */
        cJSON *o = cJSON_CreateObject(), *rows = cJSON_AddArrayToObject(o, "rows");
        int k;
        char *p;
        bbf_mkdirs(dump);
        for (k = 0; k < j.nparts; k++) {
            char *ej = bbf_entity_get_json(v->s, &v->sc, "document", j.part[k].doc_id, &e);
            cJSON *h = ej ? cJSON_Parse(ej) : NULL, *r = cJSON_CreateObject();
            cJSON_AddStringToObject(r, "document_id", j.part[k].doc_id);
            cJSON_AddNumberToObject(r, "rev", 1);
            cJSON_AddStringToObject(r, "sha256", cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(h, "sha256")));
            cJSON_AddItemToObject(r, "data", cJSON_DetachItemFromObjectCaseSensitive(h, "data"));
            cJSON_AddItemToArray(rows, r);
            cJSON_Delete(h); bbf_free(ej);
        }
        cJSON_AddStringToObject(o, "project_content_id", CP_CONTENT);
        cJSON_AddItemToObject(o, "transcript_ref", cJSON_Parse(ref));
        cJSON_AddStringToObject(o, "transcript_sha256", compose);
        p = cJSON_PrintUnformatted(o);
        snprintf(path, sizeof path, "%s/checkpoint_store.json", dump);
        CHECK(p && write_text(path, p) == BBF_OK);
        snprintf(path, sizeof path, "%s/input.transcript.json", dump);
        CHECK(write_text(path, t) == BBF_OK);
        snprintf(path, sizeof path, "%s/reassembled.jcs.json", dump);
        CHECK(loaded && write_text(path, loaded) == BBF_OK);
        if (p) cJSON_free(p);
        cJSON_Delete(o);
        printf("MC-06 dumped the stored rows to %s\n", dump);
    }
    printf("MC-06 checkpoint vs tests/media_workflow/fixtures/producer_checkpoint: %s\n", verdict);
    free(want_ref); free(want_dg); bbf_free(dg); bbf_free(loaded); bbf_free(ref); free(t);
    return verdict;
}

int main(int argc, char **argv) {
    static env v, w;
    char *st, *ct;
    bbf_error e;
    bj_doc *sd = NULL, *cd = NULL;
    int nj, nr, ok1, n1 = 0, ok2 = 0, n2 = 0, np = 0, write = 0, i;
    const char *dump = NULL, *cp = "not-run";
    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--write")) write = 1;
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc) dump = argv[++i];
    }
    memset(&e, 0, sizeof e);
    st = fixture("store.json");
    ct = fixture("cases.json");
    sd = st ? bj_parse(st, strlen(st), 64, &e) : NULL;
    cd = ct ? bj_parse(ct, strlen(ct), 64, &e) : NULL;
    CHECK(sd && cd);
    if (!sd || !cd) return CHECK_DONE("ma_conformance");
    nj = mc01();
    nr = mc02(bj_get(bj_root(sd), "rows"));
    ok1 = run_cases_fx(bj_get(bj_root(cd), "cases"), bj_get(bj_root(sd), "rows"), &n1);
    CHECK(n1 == 63 && ok1 == n1);
    if (env_open(&v, "ma conformance store")) {
        int nv = 0;
        CHECK(content_with_id(&v, "6f1c2a90-3b4d-4e5f-8a6b-7c8d9e0f1a01", "C1") && content_with_id(&v, "6f1c2a90-3b4d-4e5f-8a6b-7c8d9e0f1a02", "C2"));
        CHECK(load_rows(&v, bj_get(bj_root(sd), "rows"), NULL, 0) == 29);   /* every row once: storage's digests == the fixture's */
        ok2 = run_cases_store(bj_get(bj_root(cd), "cases"), bj_get(bj_root(sd), "rows"), &v.se, &n2, &nv);
        printf("MC-04 %d cases over %d real workspaces (one per store_view)\n", n2, nv);
        CHECK(n2 == 63 && ok2 == n2);
        np = mc05(&v);
        bbf_store_close(v.s);
    } else CHECK(0);
    if (env_open(&w, "ma conformance checkpoint")) { cp = mc06(&w, write, dump); bbf_store_close(w.s); }
    else CHECK(0);
    printf("ma_conformance jcs=%d rows=%d cases=%d/%d store_cases=%d/%d producer=%d checkpoint=%s\n", nj, nr, ok1, n1, ok2, n2, np, cp);
    bj_free(sd); bj_free(cd);
    free(st); free(ct);
    return CHECK_DONE("ma_conformance");
}
