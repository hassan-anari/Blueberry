/* PH08-ANL-I02 — Analytics metric correctness (model, deterministic, no storage, no provider, no network).
 * Every value is a SYNTHETIC fixture (not Instagram data). Inclusion rules: docs/development/phase08/anl-i02/METRIC_RULES.md.
 *
 *  AM-01 (F03) pooled engagement: reach 0 (undefined rate) and missing parts are EXCLUDED from the pool and counted;
 *        the pool is the exact sum over defined rates only
 *  AM-02 (F04) duplicate remote media ids across content items: every member of the group is not counted (totals,
 *        medians, pool, cohorts), one finding names every member; snapshots of ONE content item sharing an id are
 *        not a duplicate
 *  AM-03 (F05) provenance: unverified, provider-fetched, provider flag absent, unsupported source and unreadable records
 *        are excluded from every figure and named one by one with their reason
 *  AM-04 (F06) arithmetic: exact 128-bit ppm over the whole int64 range (checked against a reference), the supported
 *        metric limit (10^12) in single and pooled rates, out-of-range results unavailable (never clipped/negative)
 *  AM-05 (F06) missing stays unavailable: a metric nobody reported has n_present 0, no median, null in JSON; an
 *        observed 0 is a value
 *  AM-06 (F07) findings carry the exact cohort members (content id + recorded rev/sha256 + head rev, record id + rev +
 *        sha256, value, post age), in deterministic order
 *  AM-07 determinism: the same records in another input order give a byte-identical findings JSON */
#include "bb_analytics.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BB_ANL_EXAMPLES
#define BB_ANL_EXAMPLES "docs/development/phase08/anl-i02/examples"
#endif
/* AM-08 validation fixture: the ANL-CR-02 example is the exact output of AM-06 (golden; ANL_WRITE_GOLDEN=1 rewrites it) */
static int golden(const char *json) {
    char path[600], *buf;
    FILE *f;
    long n;
    int ok;
    snprintf(path, sizeof path, "%s/valid/findings-cohort.json", BB_ANL_EXAMPLES);
    if (getenv("ANL_WRITE_GOLDEN")) {
        f = fopen(path, "wb");
        if (!f) return 0;
        fputs(json, f);
        fputs("\n", f);
        fclose(f);
        return 1;
    }
    f = fopen(path, "rb");
    if (!f) { printf("  no golden %s\n", path); return 0; }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (char *)calloc((size_t)n + 1, 1);
    ok = buf && fread(buf, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    while (ok && n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    ok = ok && !strcmp(buf, json);
    if (!ok) printf("  findings JSON differs from %s\n", path);
    free(buf);
    return ok;
}
#if defined(__SIZEOF_INT128__)
__extension__ typedef unsigned __int128 ref_u128;   /* reference only (GCC/Clang); the model itself never uses it */
#endif
#define SHA_A "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"

typedef struct { const char *rid, *cid, *pub, *remote, *prov; long long m[BB_ANL_M_COUNT]; long long rev; } fx;

/* one entity-list row (bbf_entity_list_json shape) of a SYNTHETIC record; m[i] < 0 = not provided (null) */
static void row(cJSON *arr, const fx *f) {
    cJSON *e = cJSON_CreateObject(), *d = cJSON_CreateObject(), *b, *c, *per, *pub, *met;
    char sha[65];
    int i;
    snprintf(sha, sizeof sha, "%.*s%s", 64 - 4, SHA_A, "bbbb");
    sha[0] = f->rid[0];   /* distinct, deterministic record digests (record ids start with a hex digit) */
    cJSON_AddStringToObject(e, "id", f->rid);
    cJSON_AddNumberToObject(e, "rev", (double)(f->rev ? f->rev : 1));
    cJSON_AddStringToObject(e, "sha256", sha);
    cJSON_AddStringToObject(d, "content_id", f->cid);
    cJSON_AddStringToObject(d, "doc_kind", "note");
    cJSON_AddStringToObject(d, "schema", BB_ANL_SCHEMA);
    b = cJSON_AddObjectToObject(d, "body");
    cJSON_AddStringToObject(b, "platform", "instagram");
    c = cJSON_AddObjectToObject(b, "content");
    cJSON_AddStringToObject(c, "id", f->cid);
    cJSON_AddNumberToObject(c, "rev", 1);
    cJSON_AddStringToObject(c, "sha256", SHA_A);
    per = cJSON_AddObjectToObject(b, "period");
    cJSON_AddStringToObject(per, "start", "2026-11-01");
    cJSON_AddStringToObject(per, "end", "2026-11-07");
    cJSON_AddBoolToObject(per, "inclusive", 1);
    cJSON_AddStringToObject(b, "observed_on", "2026-11-08");
    pub = cJSON_AddObjectToObject(b, "publication");
    if (f->pub) cJSON_AddStringToObject(pub, "published_on", f->pub); else cJSON_AddNullToObject(pub, "published_on");
    if (f->remote) cJSON_AddStringToObject(pub, "remote_media_id", f->remote); else cJSON_AddNullToObject(pub, "remote_media_id");
    cJSON_AddItemToObject(b, "provenance", cJSON_Parse(f->prov ? f->prov :
        "{\"source\":\"manual_entry\",\"verified_by_user\":true,\"reference\":\"SYNTHETIC\",\"entered_at\":null,\"provider_fetched\":false}"));
    met = cJSON_AddObjectToObject(b, "metrics");
    for (i = 0; i < BB_ANL_M_COUNT; i++) {
        if (f->m[i] < 0) cJSON_AddNullToObject(met, bb_anl_metric_name(i));
        else cJSON_AddNumberToObject(met, bb_anl_metric_name(i), (double)f->m[i]);
    }
    cJSON_AddItemToObject(e, "data", d);
    cJSON_AddItemToArray(arr, e);
}
typedef struct { bb_anl_record *recs; int nrec; bb_anl_content *cs; int nc; bb_anl_entry *ents; int n; bb_anl_summary sum; } run_t;
static void run(run_t *r, const fx *f, int nf, const int *order, const char *const *cids, int ncid) {
    cJSON *arr = cJSON_CreateArray();
    char *j;
    long long from = 0, to = 0;
    int i;
    for (i = 0; i < nf; i++) row(arr, &f[order ? order[i] : i]);
    j = cJSON_PrintUnformatted(arr);
    cJSON_Delete(arr);
    memset(r, 0, sizeof *r);
    r->nrec = bb_anl_records_of(j, NULL, &r->recs);
    cJSON_free(j);
    r->cs = (bb_anl_content *)calloc((size_t)ncid, sizeof *r->cs);
    for (i = 0; i < ncid; i++) {
        bbf_strlcpy(r->cs[i].id, cids[i], sizeof r->cs[i].id);
        snprintf(r->cs[i].title, sizeof r->cs[i].title, "SYNTHETIC item %d", i);
        bbf_strlcpy(r->cs[i].format, "reel", sizeof r->cs[i].format);
        r->cs[i].rev = 1;
        bbf_strlcpy(r->cs[i].sha256, SHA_A, sizeof r->cs[i].sha256);
    }
    r->nc = ncid;
    r->ents = (bb_anl_entry *)calloc((size_t)(ncid ? ncid : 1), sizeof *r->ents);
    bb_anl_date_parse("2026-11-01", &from);
    bb_anl_date_parse("2026-11-30", &to);
    r->n = bb_anl_select(r->recs, r->nrec, r->cs, r->nc, from, to, r->ents, &r->sum);
}
static void run_free(run_t *r) { bb_anl_records_free(r->recs, r->nrec); free(r->cs); free(r->ents); }
static char *findings(run_t *r, int m) {
    bb_anl_finding f[64];
    int nf = bb_anl_findings(r->ents, r->n, &r->sum, m, f, 64);
    return bb_anl_findings_json(r->ents, r->n, &r->sum, m, f, nf, "11111111-1111-4111-8111-111111111111", "22222222-2222-4222-8222-222222222222");
}
static const cJSON *finding_of(const cJSON *root, const char *kind, int nth) {
    const cJSON *a = cJSON_GetObjectItem(root, "findings"), *e;
    cJSON_ArrayForEach(e, a) {
        const cJSON *k = cJSON_GetObjectItem(e, "kind");
        if (cJSON_IsString(k) && !strcmp(k->valuestring, kind) && nth-- == 0) return e;
    }
    return NULL;
}
static const char *C[] = { "c0000000-0000-4000-8000-000000000001", "c0000000-0000-4000-8000-000000000002", "c0000000-0000-4000-8000-000000000003",
                           "c0000000-0000-4000-8000-000000000004", "c0000000-0000-4000-8000-000000000005", "c0000000-0000-4000-8000-000000000006" };
#define NP -1
/* views, reach, likes, comments, shares, saves, profile_visits, follows */

int main(void) {
    run_t r;
    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);

    /* ---- AM-01 (F03) */
    {
        fx f[3] = {
            { "a0000000-0000-4000-8000-000000000001", NULL, NULL, NULL, NULL, { 5000, 1000, 60, 10, 10, 20, NP, NP }, 0 },
            { "a0000000-0000-4000-8000-000000000002", NULL, NULL, NULL, NULL, { 300, 0, 30, 5, 5, 10, NP, NP }, 0 },     /* reach 0 */
            { "a0000000-0000-4000-8000-000000000003", NULL, NULL, NULL, NULL, { 800, 400, NP, 1, 1, 1, NP, NP }, 0 } };  /* likes missing */
        f[0].cid = C[0]; f[1].cid = C[1]; f[2].cid = C[2];
        run(&r, f, 3, NULL, C, 3);
        CHECK_EQ_INT(r.n, 3);
        CHECK_EQ_INT(r.sum.engagement.state, BB_ANL_R_OK);
        CHECK_EQ_INT(r.sum.engagement_n, 1);
        CHECK_EQ_INT(r.sum.engagement_zero_reach, 1);
        CHECK_EQ_INT(r.sum.engagement_missing, 1);
        CHECK(r.sum.engagement.num == 100 && r.sum.engagement.den == 1000 && r.sum.engagement.ppm == 100000);   /* 10.00%, not 15% */
        {
            char *j = findings(&r, BB_ANL_M_VIEWS);
            cJSON *root = cJSON_Parse(j);
            const cJSON *inc = cJSON_GetObjectItem(cJSON_GetObjectItem(root, "method"), "inclusion");
            CHECK(inc && cJSON_GetObjectItem(inc, "engagement_zero_reach")->valueint == 1);
            CHECK(inc && cJSON_GetObjectItem(inc, "engagement_pooled")->valueint == 1);
            CHECK(finding_of(root, "rate_unavailable", 0) != NULL && finding_of(root, "rate_unavailable", 1) != NULL);
            cJSON_Delete(root);
            bbf_free(j);
        }
        run_free(&r);
        /* only zero-reach entries: unavailable (zero denominator), never 0% */
        run(&r, &f[1], 1, NULL, &C[1], 1);
        CHECK_EQ_INT(r.sum.engagement.state, BB_ANL_R_ZERO_DEN);
        CHECK(r.sum.engagement.ppm == 0 && r.sum.engagement_n == 0);
        run_free(&r);
    }
    printf("AM-01 done\n");

    /* ---- AM-02 (F04) */
    {
        fx f[5] = {
            { "b0000000-0000-4000-8000-000000000001", NULL, "2026-11-01", "17900000000000001", NULL, { 1000, 500, NP, NP, NP, NP, NP, NP }, 0 },
            { "b0000000-0000-4000-8000-000000000002", NULL, "2026-11-01", "17900000000000001", NULL, { 1000, 500, NP, NP, NP, NP, NP, NP }, 0 },
            { "b0000000-0000-4000-8000-000000000003", NULL, "2026-11-01", "17900000000000003", NULL, { 2000, 900, NP, NP, NP, NP, NP, NP }, 2 },
            { "b0000000-0000-4000-8000-000000000004", NULL, "2026-11-01", NULL, NULL, { 4000, 700, NP, NP, NP, NP, NP, NP }, 0 },
            /* an earlier snapshot of the third item with the same id: not a duplicate (same content) */
            { "b0000000-0000-4000-8000-000000000005", NULL, "2026-11-01", "17900000000000003", NULL, { 10, 5, NP, NP, NP, NP, NP, NP }, 0 } };
        f[0].cid = C[0]; f[1].cid = C[1]; f[2].cid = C[2]; f[3].cid = C[3]; f[4].cid = C[2];
        run(&r, f, 5, NULL, C, 4);
        CHECK_EQ_INT(r.n, 4);
        CHECK_EQ_INT(r.sum.dup_groups, 1);
        CHECK_EQ_INT(r.sum.dup_entries, 2);
        CHECK_EQ_INT(r.sum.counted, 2);
        CHECK(r.sum.m[BB_ANL_M_VIEWS].sum == 6000 && r.sum.m[BB_ANL_M_VIEWS].n_present == 2 && r.sum.m[BB_ANL_M_VIEWS].n_total == 2);   /* not 8000 */
        {
            bb_anl_cohort c;
            int i;
            for (i = 0; i < r.n; i++) if (r.ents[i].dup_group >= 0) { bb_anl_compare(r.ents, r.n, i, BB_ANL_M_VIEWS, &c); CHECK_EQ_INT(c.state, BB_ANL_K_NOT_COUNTED); }
        }
        {
            char *j = findings(&r, BB_ANL_M_VIEWS);
            cJSON *root = cJSON_Parse(j);
            const cJSON *d = finding_of(root, "duplicate_remote_media", 0), *mem;
            CHECK(d != NULL && finding_of(root, "duplicate_remote_media", 1) == NULL);
            mem = d ? cJSON_GetObjectItem(d, "members") : NULL;
            CHECK(cJSON_GetArraySize(mem) == 2);
            CHECK(d && !strcmp(cJSON_GetObjectItem(d, "remote_media_id")->valuestring, "17900000000000001"));
            CHECK(mem && !strcmp(cJSON_GetObjectItem(cJSON_GetArrayItem(mem, 0), "content_id")->valuestring, C[0]));
            CHECK(mem && !strcmp(cJSON_GetObjectItem(cJSON_GetArrayItem(mem, 1), "record_id")->valuestring, "b0000000-0000-4000-8000-000000000002"));
            cJSON_Delete(root);
            bbf_free(j);
        }
        run_free(&r);
    }
    printf("AM-02 done\n");

    /* ---- AM-03 (F05) */
    {
        fx f[6] = {
            { "d0000000-0000-4000-8000-000000000001", NULL, NULL, NULL, NULL, { 1000, NP, NP, NP, NP, NP, NP, NP }, 0 },
            { "d0000000-0000-4000-8000-000000000002", NULL, NULL, NULL, "{\"source\":\"manual_entry\",\"verified_by_user\":false,\"provider_fetched\":false}", { 900000, NP, NP, NP, NP, NP, NP, NP }, 0 },
            { "d0000000-0000-4000-8000-000000000003", NULL, NULL, NULL, "{\"source\":\"manual_entry\",\"verified_by_user\":true,\"provider_fetched\":true}", { 900000, NP, NP, NP, NP, NP, NP, NP }, 0 },
            { "d0000000-0000-4000-8000-000000000004", NULL, NULL, NULL, "{\"source\":\"manual_entry\",\"verified_by_user\":true}", { 900000, NP, NP, NP, NP, NP, NP, NP }, 0 },
            { "d0000000-0000-4000-8000-000000000005", NULL, NULL, NULL, "{\"source\":\"instagram_insights\",\"verified_by_user\":true,\"provider_fetched\":false}", { 900000, NP, NP, NP, NP, NP, NP, NP }, 0 },
            { "d0000000-0000-4000-8000-000000000006", NULL, NULL, NULL, "\"not an object\"", { 900000, NP, NP, NP, NP, NP, NP, NP }, 0 } };
        int i;
        for (i = 0; i < 6; i++) f[i].cid = C[i];
        run(&r, f, 6, NULL, C, 6);
        CHECK_EQ_INT(r.n, 1);
        CHECK_EQ_INT(r.sum.excluded, 5);
        CHECK(r.sum.m[BB_ANL_M_VIEWS].sum == 1000);
        CHECK_EQ_INT(r.recs[1].excluded, BB_ANL_X_UNVERIFIED);
        CHECK_EQ_INT(r.recs[2].excluded, BB_ANL_X_PROVIDER);
        CHECK_EQ_INT(r.recs[3].excluded, BB_ANL_X_PROVIDER);
        CHECK_EQ_INT(r.recs[4].excluded, BB_ANL_X_SOURCE);
        CHECK(r.recs[5].excluded != BB_ANL_X_NONE);
        {
            char *j = findings(&r, BB_ANL_M_VIEWS);
            cJSON *root = cJSON_Parse(j);
            const cJSON *x = finding_of(root, "excluded_record", 0);
            CHECK(finding_of(root, "excluded_record", 4) != NULL && finding_of(root, "excluded_record", 5) == NULL);
            CHECK(x && !strcmp(cJSON_GetObjectItem(x, "reason")->valuestring, "unverified"));
            CHECK(x && !strcmp(cJSON_GetObjectItem(cJSON_GetObjectItem(x, "record"), "id")->valuestring, "d0000000-0000-4000-8000-000000000002"));
            CHECK(!strstr(j, "900000"));   /* no excluded value reaches any figure */
            cJSON_Delete(root);
            bbf_free(j);
        }
        run_free(&r);
    }
    printf("AM-03 done\n");

    /* ---- AM-04 (F06) */
    {
        static const long long a[] = { 0, 1, 2, 3, 999999, 1000000000000LL, 4000000000000LL, 9223372036854LL, 9223372036855LL,
                                       4611686018427387903LL, 9223372036854775807LL };
        static const long long b[] = { 1, 2, 3, 7, 1000, 98900, 1000000000000LL, 3000000000000LL, 9223372036854775807LL };
        size_t i, k;
        for (i = 0; i < sizeof a / sizeof a[0]; i++)
            for (k = 0; k < sizeof b / sizeof b[0]; k++) {
                long long got = bb_anl_ppm(a[i], b[k]);
#if defined(__SIZEOF_INT128__)
                ref_u128 q = ((ref_u128)(unsigned long long)a[i] * 1000000u + (unsigned long long)b[k] / 2) / (unsigned long long)b[k];
                long long want = q > (ref_u128)9223372036854775807LL ? -1 : (long long)q;
                if (got != want) printf("  ppm(%lld, %lld) = %lld want %lld\n", a[i], b[k], got, want);
                CHECK(got == want);
#else
                CHECK(got >= -1);
#endif
            }
        CHECK(bb_anl_ppm(9223372036854LL, 1) == 9223372036854000000LL);
        CHECK(bb_anl_ppm(9223372036855LL, 1) == -1);                 /* out of range: unavailable */
        CHECK(bb_anl_ppm(-1, 5) == -1 && bb_anl_ppm(5, 0) == -1);
        {   /* the supported limit in a single and a pooled rate (I01 refused a > 4e12 and showed -1 ppm) */
            enum { N = 600 };
            static fx f[N];
            static char ids[N][37];
            static const char *cids[N];
            static char cidbuf[N][37];
            char t[64];
            int i2;
            for (i2 = 0; i2 < N; i2++) {
                snprintf(ids[i2], 37, "e0000000-0000-4000-8000-%012d", i2);
                snprintf(cidbuf[i2], 37, "f0000000-0000-4000-8000-%012d", i2);
                cids[i2] = cidbuf[i2];
                memset(&f[i2], 0, sizeof f[i2]);
                f[i2].rid = ids[i2];
                f[i2].cid = cidbuf[i2];
                f[i2].m[0] = 1000000000000LL; f[i2].m[1] = 1; f[i2].m[2] = 1000000000000LL; f[i2].m[3] = 1000000000000LL;
                f[i2].m[4] = 1000000000000LL; f[i2].m[5] = 1000000000000LL; f[i2].m[6] = NP; f[i2].m[7] = NP;
            }
            run(&r, f, N, NULL, cids, N);
            CHECK_EQ_INT(r.n, N);
            CHECK_EQ_INT(r.sum.engagement.state, BB_ANL_R_OK);
            CHECK(r.sum.engagement.num == 2400000000000000LL && r.sum.engagement.den == N);
            CHECK(r.sum.engagement.ppm == 4000000000000000000LL);
            CHECK(r.sum.m[BB_ANL_M_VIEWS].sum == 600000000000000LL && !r.sum.m[BB_ANL_M_VIEWS].overflow);
            bb_anl_fmt_percent(r.sum.engagement.ppm, t, sizeof t);
            CHECK(!strcmp(t, "400000000000000.00%"));
            bb_anl_fmt_percent(9223372036854775807LL, t, sizeof t);     /* no intermediate overflow in display */
            CHECK(!strcmp(t, "922337203685477.58%"));
            bb_anl_fmt_ratio(9223372036854775807LL, t, sizeof t);
            CHECK(!strcmp(t, "9223372036854.78x"));
            run_free(&r);
        }
    }
    printf("AM-04 done\n");

    /* ---- AM-05 (F06 missing) */
    {
        fx f[2] = {
            { "90000000-0000-4000-8000-000000000001", NULL, "2026-11-01", NULL, NULL, { 100, 50, NP, NP, NP, 0, NP, NP }, 0 },
            { "90000000-0000-4000-8000-000000000002", NULL, "2026-11-02", NULL, NULL, { 200, 60, NP, NP, NP, NP, NP, NP }, 0 } };
        f[0].cid = C[0]; f[1].cid = C[1];
        run(&r, f, 2, NULL, C, 2);
        CHECK(r.sum.m[BB_ANL_M_FOLLOWS].n_present == 0 && r.sum.m[BB_ANL_M_FOLLOWS].median_x2 == 0);
        CHECK(r.sum.m[BB_ANL_M_SAVES].n_present == 1 && r.sum.m[BB_ANL_M_SAVES].sum == 0);   /* an observed 0 */
        CHECK_EQ_INT(r.sum.engagement.state, BB_ANL_R_MISSING_DEN);
        {
            char *j = findings(&r, BB_ANL_M_VIEWS);
            cJSON *root = cJSON_Parse(j);
            const cJSON *s = finding_of(root, "small_cohort", 0), *c = s ? cJSON_GetObjectItem(s, "comparison") : NULL;
            CHECK(c && cJSON_IsNull(cJSON_GetObjectItem(c, "ratio")));
            CHECK(c && cJSON_GetObjectItem(c, "cohort_n")->valueint == 1);
            cJSON_Delete(root);
            bbf_free(j);
        }
        run_free(&r);
    }
    printf("AM-05 done\n");

    /* ---- AM-06 (F07) + AM-07 determinism */
    {
        fx f[5] = {
            { "80000000-0000-4000-8000-000000000001", NULL, "2026-11-01", NULL, NULL, { 90000, NP, NP, NP, NP, NP, NP, NP }, 3 },
            { "80000000-0000-4000-8000-000000000002", NULL, "2026-11-02", NULL, NULL, { 10000, NP, NP, NP, NP, NP, NP, NP }, 1 },
            { "80000000-0000-4000-8000-000000000003", NULL, "2026-11-01", NULL, NULL, { 12000, NP, NP, NP, NP, NP, NP, NP }, 2 },
            { "80000000-0000-4000-8000-000000000004", NULL, "2026-11-03", NULL, NULL, { 14000, NP, NP, NP, NP, NP, NP, NP }, 1 },
            { "80000000-0000-4000-8000-000000000005", NULL, "2026-10-01", NULL, NULL, { 11000, NP, NP, NP, NP, NP, NP, NP }, 1 } };   /* age 38: not a member */
        static const int order[5] = { 4, 2, 0, 3, 1 };
        char *j1, *j2;
        int i;
        for (i = 0; i < 5; i++) f[i].cid = C[i];
        run(&r, f, 5, NULL, C, 5);
        j1 = findings(&r, BB_ANL_M_VIEWS);
        {
            cJSON *root = cJSON_Parse(j1);
            const cJSON *a = finding_of(root, "above_cohort", 0), *c = a ? cJSON_GetObjectItem(a, "comparison") : NULL;
            const cJSON *mem = c ? cJSON_GetObjectItem(c, "cohort_members") : NULL, *m0;
            CHECK(a != NULL);
            CHECK(c && cJSON_GetObjectItem(c, "cohort_n")->valueint == 3 && !strcmp(cJSON_GetObjectItem(c, "cohort_median")->valuestring, "12000"));
            CHECK(cJSON_GetArraySize(mem) == 3);
            m0 = cJSON_GetArrayItem(mem, 0);
            CHECK(m0 && !strcmp(cJSON_GetObjectItem(m0, "content_id")->valuestring, C[1]));
            CHECK(m0 && !strcmp(cJSON_GetObjectItem(m0, "record_id")->valuestring, "80000000-0000-4000-8000-000000000002"));
            CHECK(m0 && cJSON_GetObjectItem(m0, "record_rev")->valueint == 1 && cJSON_GetObjectItem(m0, "content_recorded_rev")->valueint == 1);
            CHECK(m0 && strlen(cJSON_GetObjectItem(m0, "record_sha256")->valuestring) == 64);
            CHECK(m0 && strlen(cJSON_GetObjectItem(m0, "content_recorded_sha256")->valuestring) == 64);
            CHECK(m0 && cJSON_GetObjectItem(m0, "value")->valueint == 10000 && cJSON_GetObjectItem(m0, "post_age_days")->valueint == 6);
            CHECK(cJSON_GetArraySize(mem) == 3 && !strcmp(cJSON_GetObjectItem(cJSON_GetArrayItem(mem, 2), "content_id")->valuestring, C[3]));
            cJSON_Delete(root);
        }
        run_free(&r);
        run(&r, f, 5, order, C, 5);
        j2 = findings(&r, BB_ANL_M_VIEWS);
        CHECK(j1 && j2 && !strcmp(j1, j2));
        CHECK(j1 && golden(j1));
        bbf_free(j1);
        bbf_free(j2);
        run_free(&r);
    }
    printf("AM-06 done\nAM-07 done\nAM-08 done\n");
    return CHECK_DONE("test_anl_metrics");
}
