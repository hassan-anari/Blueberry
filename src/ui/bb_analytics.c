/* PH08-ANL-I01 Analytics model (see bb_analytics.h). Calls only admitted native storage functions on the store and scope
 * of the live REQ-9 context: bbf_entity_* / bbf_autosave_* (bbf_storage_sync.h). Parses owned documents with cJSON
 * (unknown keys ignored and preserved on write). Every calculation is integer arithmetic: the same records always give
 * the same figures on every platform. */
#include "bb_analytics.h"
#include "bb_present.h"
#include "bb_services.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* GCC -Wformat-truncation (-O3, MinGW) cannot see that UI text is bounded; display strings are composed through this
 * vsnprintf wrapper (always terminated; a cut display string is never data: stored values are never built here) */
static int sfmt(char *out, size_t cap, const char *fmt, ...) BBF_PRINTF(3, 4);
static int sfmt(char *out, size_t cap, const char *fmt, ...) {
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    return n;
}
static const char *const k_metric[BB_ANL_M_COUNT] = { "views", "reach", "likes", "comments", "shares", "saves",
                                                       "profile_visits", "follows" };
static const char *const k_calc[BB_ANL_C_COUNT] = { "engagement_rate", "save_rate", "share_rate", "views_per_reach",
                                                     "follow_rate" };
static const char *const k_finding[BB_ANL_F_COUNT] = { "above_cohort", "below_cohort", "small_cohort", "no_published",
                                                        "rate_unavailable", "identity_drift", "no_record",
                                                        "duplicate_remote_media", "excluded_record" };
static const char *const k_excl[] = { "", "unfit", "unverified", "provider_fetched", "unsupported_source" };

static void cpy(char *d, size_t cap, const char *s) { if (cap) bbf_strlcpy(d, s ? s : "", cap); }
static const char *jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static long long jll(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0;
}
static int sha_ok(const char *x) {
    size_t i;
    if (!x || strlen(x) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((x[i] >= '0' && x[i] <= '9') || (x[i] >= 'a' && x[i] <= 'f'))) return 0;
    return 1;
}

const char *bb_anl_metric_name(int m) { return m >= 0 && m < BB_ANL_M_COUNT ? k_metric[m] : ""; }
int bb_anl_metric_of(const char *n) {
    int i;
    for (i = 0; n && i < BB_ANL_M_COUNT; i++) if (!strcmp(n, k_metric[i])) return i;
    return -1;
}
const char *bb_anl_calc_name(int c) { return c >= 0 && c < BB_ANL_C_COUNT ? k_calc[c] : ""; }
const char *bb_anl_finding_name(int k) { return k >= 0 && k < BB_ANL_F_COUNT ? k_finding[k] : ""; }
const char *bb_anl_exclusion_name(int x) { return x > 0 && x <= BB_ANL_X_SOURCE ? k_excl[x] : ""; }

/* ------------------------------------------------------------------ dates */
/* days from civil (H. Hinnant's algorithm, proleptic Gregorian) */
static long long days_from_civil(long long y, unsigned m, unsigned d) {
    long long era;
    unsigned yoe, doy, doe;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (unsigned)(y - era * 400);
    doy = (153 * (m + (m > 2 ? (unsigned)-3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}
static void civil_from_days(long long z, int *y, int *m, int *d) {
    long long era, yy;
    unsigned doe, yoe, doy, mp;
    z += 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = (unsigned)(z - era * 146097);
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    yy = (long long)yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yy + (*m <= 2));
}
static int leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
int bb_anl_date_parse(const char *s, long long *days) {
    static const int mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int y, m, d, i;
    if (!s || strlen(s) != 10 || s[4] != '-' || s[7] != '-') return -1;
    for (i = 0; i < 10; i++) if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return -1;
    y = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    m = (s[5] - '0') * 10 + (s[6] - '0');
    d = (s[8] - '0') * 10 + (s[9] - '0');
    if (y < 1970 || y > 9999 || m < 1 || m > 12 || d < 1) return -1;
    if (d > mdays[m - 1] + (m == 2 && leap(y))) return -1;
    if (days) *days = days_from_civil(y, (unsigned)m, (unsigned)d);
    return 0;
}
void bb_anl_date_format(long long days, char out[11]) {
    int y, m, d;
    civil_from_days(days, &y, &m, &d);
    sfmt(out, 11, "%04d-%02d-%02d", y % 10000, m, d);
}
long long bb_anl_today(void) {
    long long now = (long long)(bbf_unix_ms() / 1000);
    long long local = now + (long long)bb_local_offset_min(now) * 60;
    return local >= 0 ? local / 86400 : -((-local + 86399) / 86400);
}

/* ------------------------------------------------------------------ counts */
int bb_anl_parse_count(const char *t, long long *v) {
    const unsigned char *p = (const unsigned char *)(t ? t : "");
    long long acc = 0;
    int digits = 0;
    while (*p) {
        int dg = -1;
        if (*p >= '0' && *p <= '9') { dg = *p - '0'; p++; }
        else if (p[0] == 0xDB && p[1] >= 0xB0 && p[1] <= 0xB9) { dg = p[1] - 0xB0; p += 2; }       /* U+06F0..9 */
        else if (p[0] == 0xD9 && p[1] >= 0xA0 && p[1] <= 0xA9) { dg = p[1] - 0xA0; p += 2; }       /* U+0660..9 */
        else if (*p == ',' || *p == ' ' || *p == '\t') { p++; continue; }
        else if (p[0] == 0xD9 && p[1] == 0xAC) { p += 2; continue; }                              /* U+066C */
        else if (p[0] == 0xD8 && p[1] == 0x8C) { p += 2; continue; }                              /* U+060C */
        else if (p[0] == 0xE2 && p[1] == 0x80 && (p[2] == 0xAF || p[2] == 0x89)) { p += 3; continue; }   /* NNBSP, thin */
        else if (p[0] == 0xC2 && p[1] == 0xA0) { p += 2; continue; }                              /* NBSP */
        else return -1;
        if (acc > (BB_ANL_METRIC_MAX - dg) / 10) return -1;
        acc = acc * 10 + dg;
        digits++;
    }
    if (!digits) return 0;
    if (v) *v = acc;
    return 1;
}

/* ------------------------------------------------------------------ fields */
int bb_anl_fields_equal(const bb_anl_fields *a, const bb_anl_fields *b) {
    int i;
    if (strcmp(a->period_start, b->period_start) || strcmp(a->period_end, b->period_end) || strcmp(a->observed_on, b->observed_on) ||
        strcmp(a->published_on, b->published_on) || strcmp(a->remote_id, b->remote_id) || strcmp(a->reference, b->reference) ||
        a->verified != b->verified)
        return 0;
    for (i = 0; i < BB_ANL_M_COUNT; i++) {
        if (a->has[i] != b->has[i]) return 0;
        if (a->has[i] && a->val[i] != b->val[i]) return 0;
    }
    return 1;
}

static int remote_ok(const char *s) {
    long n = bb_utf8_cps(s);
    size_t i;
    if (n < 0 || n > BB_ANL_REMOTE_MAX) return 0;
    for (i = 0; s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x21 || c > 0x7E) return 0;   /* an id, not text: printable ASCII without spaces */
    }
    return 1;
}

int bb_anl_fields_check(const bb_anl_fields *f, long long today, int *bad_metric) {
    long long ds = 0, de = 0, dob = 0, dp = 0;
    int i, any = 0;
    long cps;
    if (bad_metric) *bad_metric = -1;
    if (bb_anl_date_parse(f->period_start, &ds) || bb_anl_date_parse(f->period_end, &de) || bb_anl_date_parse(f->observed_on, &dob))
        return BB_ANL_V_DATE;
    if (f->published_on[0] && bb_anl_date_parse(f->published_on, &dp)) return BB_ANL_V_DATE;
    if (ds > de) return BB_ANL_V_PERIOD_ORDER;
    if (dob < de) return BB_ANL_V_OBSERVED_BEFORE_END;
    if (today >= 0 && dob > today) return BB_ANL_V_FUTURE;
    if (f->published_on[0] && dp > dob) return BB_ANL_V_PUBLISHED_AFTER;
    for (i = 0; i < BB_ANL_M_COUNT; i++) {
        if (!f->has[i]) continue;
        if (f->val[i] < 0 || f->val[i] > BB_ANL_METRIC_MAX) { if (bad_metric) *bad_metric = i; return BB_ANL_V_METRIC; }
        any = 1;
    }
    if (!any) return BB_ANL_V_NO_METRIC;
    cps = bb_utf8_cps(f->reference);
    if (cps < 0 || cps > BB_ANL_REF_MAX_CP) return BB_ANL_V_REFERENCE;
    if (f->remote_id[0] && !remote_ok(f->remote_id)) return BB_ANL_V_REMOTE_ID;
    if (!f->verified) return BB_ANL_V_NOT_VERIFIED;
    return BB_ANL_V_OK;
}

/* ------------------------------------------------------------------ records */
static int is_record(const cJSON *d) {
    return cJSON_IsObject(d) && jstr(d, "doc_kind") && !strcmp(jstr(d, "doc_kind"), BB_ANL_DOC_KIND) && jstr(d, "schema") &&
           !strcmp(jstr(d, "schema"), BB_ANL_SCHEMA) && jstr(d, "content_id");
}
static int date_member(const cJSON *o, const char *k, char out[11], int optional, int *unfit) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    out[0] = 0;
    if (!v || cJSON_IsNull(v)) { if (!optional) *unfit = 1; return 0; }
    if (!cJSON_IsString(v) || bb_anl_date_parse(v->valuestring, NULL)) { *unfit = 1; return 0; }
    cpy(out, 11, v->valuestring);
    return 1;
}
int bb_anl_record_parse_data(const char *data_json, bb_anl_record *r) {
    cJSON *d = cJSON_Parse(data_json ? data_json : ""), *b, *c, *per, *pub, *prov, *met;
    int unfit = 0, i;
    memset(&r->f, 0, sizeof r->f);
    r->content_id[0] = r->content_sha256[0] = r->source[0] = r->entered_at[0] = 0;
    r->content_rev = 0;
    r->provider_fetched = -1;
    r->excluded = BB_ANL_X_NONE;
    if (!is_record(d)) { cJSON_Delete(d); return -1; }
    cpy(r->content_id, sizeof r->content_id, jstr(d, "content_id"));
    b = cJSON_GetObjectItemCaseSensitive(d, "body");
    if (!cJSON_IsObject(b)) { cJSON_Delete(d); return 1; }
    c = cJSON_GetObjectItemCaseSensitive(b, "content");
    if (cJSON_IsObject(c)) {
        if (!jstr(c, "id") || strcmp(jstr(c, "id"), r->content_id)) unfit = 1;
        r->content_rev = jll(c, "rev");
        cpy(r->content_sha256, sizeof r->content_sha256, jstr(c, "sha256"));
        if (r->content_rev < 1 || !sha_ok(r->content_sha256)) unfit = 1;
    } else unfit = 1;
    per = cJSON_GetObjectItemCaseSensitive(b, "period");
    if (cJSON_IsObject(per)) {
        date_member(per, "start", r->f.period_start, 0, &unfit);
        date_member(per, "end", r->f.period_end, 0, &unfit);
    } else unfit = 1;
    date_member(b, "observed_on", r->f.observed_on, 0, &unfit);
    pub = cJSON_GetObjectItemCaseSensitive(b, "publication");
    if (cJSON_IsObject(pub)) {
        const cJSON *rid = cJSON_GetObjectItemCaseSensitive(pub, "remote_media_id");
        date_member(pub, "published_on", r->f.published_on, 1, &unfit);
        if (cJSON_IsString(rid)) {
            if (!remote_ok(rid->valuestring)) unfit = 1;
            else cpy(r->f.remote_id, sizeof r->f.remote_id, rid->valuestring);
        } else if (rid && !cJSON_IsNull(rid)) unfit = 1;
    } else if (pub && !cJSON_IsNull(pub)) unfit = 1;
    prov = cJSON_GetObjectItemCaseSensitive(b, "provenance");
    if (cJSON_IsObject(prov)) {
        const cJSON *ver = cJSON_GetObjectItemCaseSensitive(prov, "verified_by_user"), *ref = cJSON_GetObjectItemCaseSensitive(prov, "reference");
        cpy(r->source, sizeof r->source, jstr(prov, "source"));
        cpy(r->entered_at, sizeof r->entered_at, jstr(prov, "entered_at"));
        r->f.verified = cJSON_IsTrue(ver);
        {
            const cJSON *pf = cJSON_GetObjectItemCaseSensitive(prov, "provider_fetched");
            r->provider_fetched = cJSON_IsFalse(pf) ? 0 : cJSON_IsTrue(pf) ? 1 : -1;
        }
        if (cJSON_IsString(ref)) {
            long n = bb_utf8_cps(ref->valuestring);
            if (n < 0 || n > BB_ANL_REF_MAX_CP) unfit = 1;
            else cpy(r->f.reference, sizeof r->f.reference, ref->valuestring);
        } else if (ref && !cJSON_IsNull(ref)) unfit = 1;
    } else unfit = 1;
    /* I02 inclusion rule 1 (F05): only the admitted provenance is counted; the order names the first failed condition */
    if (strcmp(r->source, BB_ANL_SOURCE_MANUAL)) r->excluded = BB_ANL_X_SOURCE;
    else if (r->provider_fetched != 0) r->excluded = BB_ANL_X_PROVIDER;
    else if (!r->f.verified) r->excluded = BB_ANL_X_UNVERIFIED;
    met = cJSON_GetObjectItemCaseSensitive(b, "metrics");
    if (cJSON_IsObject(met)) {
        for (i = 0; i < BB_ANL_M_COUNT; i++) {
            const cJSON *v = cJSON_GetObjectItemCaseSensitive(met, k_metric[i]);
            if (!v || cJSON_IsNull(v)) continue;   /* not provided: stays missing, never 0 */
            if (!cJSON_IsNumber(v) || v->valuedouble < 0 || v->valuedouble > (double)BB_ANL_METRIC_MAX ||
                v->valuedouble != (double)(long long)v->valuedouble) { unfit = 1; continue; }
            r->f.has[i] = 1;
            r->f.val[i] = (long long)v->valuedouble;
        }
    } else unfit = 1;
    cJSON_Delete(d);
    return unfit ? 1 : 0;
}

static int rec_cmp(const void *a, const void *b) {
    const bb_anl_record *x = (const bb_anl_record *)a, *y = (const bb_anl_record *)b;
    int c = strcmp(x->content_id, y->content_id);
    if (c) return c;
    if (x->d_obs != y->d_obs) return x->d_obs < y->d_obs ? -1 : 1;
    if (x->d_end != y->d_end) return x->d_end < y->d_end ? -1 : 1;
    return strcmp(x->id, y->id);
}
void bb_anl_records_free(bb_anl_record *r, int n) {
    int i;
    if (!r) return;
    for (i = 0; i < n; i++) bbf_free(r[i].data_json);
    bbf_free(r);
}
int bb_anl_records_of(const char *list_json, const char *content_id, bb_anl_record **out) {
    cJSON *a = cJSON_Parse(list_json ? list_json : ""), *e;
    int n = 0, cap;
    bb_anl_record *rows;
    *out = NULL;
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cap = cJSON_GetArraySize(a);
    rows = (bb_anl_record *)bbf_alloc(sizeof *rows * (size_t)(cap > 0 ? cap : 1));
    if (!rows) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *loc = cJSON_GetObjectItemCaseSensitive(e, "local");
        bb_anl_record *r = &rows[n];
        char *txt;
        int rc;
        if (!is_record(d) || cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "deleted"))) continue;
        if (content_id && strcmp(jstr(d, "content_id"), content_id)) continue;
        memset(r, 0, sizeof *r);
        txt = cJSON_PrintUnformatted(d);
        if (!txt) continue;
        rc = bb_anl_record_parse_data(txt, r);
        if (rc < 0) { cJSON_free(txt); continue; }
        r->unfit = rc == 1;
        if (r->unfit && !r->excluded) r->excluded = BB_ANL_X_UNFIT;
        r->data_json = bbf_strdup(txt);
        cJSON_free(txt);
        cpy(r->id, sizeof r->id, jstr(e, "id"));
        r->rev = jll(e, "rev");
        cpy(r->sha256, sizeof r->sha256, jstr(e, "sha256"));
        cpy(r->updated_at, sizeof r->updated_at, jstr(e, "updated_at"));
        if (cJSON_IsObject(loc)) r->pending_ops = (int)jll(loc, "pending_ops");
        if (bb_anl_date_parse(r->f.period_start, &r->d_start)) r->d_start = -1;
        if (bb_anl_date_parse(r->f.period_end, &r->d_end)) r->d_end = -1;
        if (bb_anl_date_parse(r->f.observed_on, &r->d_obs)) r->d_obs = -1;
        if (!r->f.published_on[0] || bb_anl_date_parse(r->f.published_on, &r->d_pub)) r->d_pub = -1;
        n++;
    }
    cJSON_Delete(a);
    if (n > 1) qsort(rows, (size_t)n, sizeof *rows, rec_cmp);
    *out = rows;
    return n;
}

static cJSON *obj_get(cJSON *o, const char *k) {
    cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    if (cJSON_IsObject(v)) return v;
    if (v) cJSON_DeleteItemFromObjectCaseSensitive(o, k);
    v = cJSON_CreateObject();
    cJSON_AddItemToObject(o, k, v);
    return v;
}
static void set_item(cJSON *o, const char *k, cJSON *v) {
    if (cJSON_GetObjectItemCaseSensitive(o, k)) cJSON_ReplaceItemInObjectCaseSensitive(o, k, v);
    else cJSON_AddItemToObject(o, k, v);
}
char *bb_anl_record_build(const char *base, const char *content_id, long long content_rev, const char *content_sha256,
                          const bb_anl_fields *f, long long today, const char *entered_at, int *why, bbf_error *err) {
    cJSON *d, *b, *c, *per, *pub, *prov, *met;
    char *t, *out;
    int i, v, bad = -1;
    if (why) *why = BB_ANL_V_OK;
    if (!f) { if (why) *why = BB_ANL_V_IDENTITY; bbf_err(err, BBF_E_ARG, "ui", "no fields"); return NULL; }
    if ((v = bb_anl_fields_check(f, today, &bad)) != BB_ANL_V_OK) {
        if (why) *why = v;
        bbf_err(err, BBF_E_ARG, "ui", "performance record refused (%d, metric %d)", v, bad);
        return NULL;
    }
    if (base) {
        bb_anl_record chk;
        d = cJSON_Parse(base);
        memset(&chk, 0, sizeof chk);
        if (!is_record(d) || bb_anl_record_parse_data(base, &chk) < 0 || strcmp(chk.content_id, content_id ? content_id : "")) {
            cJSON_Delete(d);
            if (why) *why = BB_ANL_V_IDENTITY;
            bbf_err(err, BBF_E_FORMAT, "ui", "base is not a performance record of this content");
            return NULL;
        }
    } else {
        if (!bb_uuid_valid(content_id) || content_rev < 1 || !sha_ok(content_sha256)) {
            if (why) *why = BB_ANL_V_IDENTITY;
            bbf_err(err, BBF_E_ARG, "ui", "exact content identity (id, revision, digest) required");
            return NULL;
        }
        d = cJSON_CreateObject();
        cJSON_AddStringToObject(d, "content_id", content_id);
        cJSON_AddStringToObject(d, "doc_kind", BB_ANL_DOC_KIND);
        cJSON_AddStringToObject(d, "schema", BB_ANL_SCHEMA);
        cJSON_AddNullToObject(d, "title");
    }
    b = obj_get(d, "body");
    if (!base) {
        cJSON_AddStringToObject(b, "platform", BB_ANL_PLATFORM);
        c = cJSON_CreateObject();
        cJSON_AddStringToObject(c, "id", content_id);
        cJSON_AddNumberToObject(c, "rev", (double)content_rev);
        cJSON_AddStringToObject(c, "sha256", content_sha256);
        set_item(b, "content", c);
    }
    per = obj_get(b, "period");
    set_item(per, "start", cJSON_CreateString(f->period_start));
    set_item(per, "end", cJSON_CreateString(f->period_end));
    set_item(per, "inclusive", cJSON_CreateTrue());
    set_item(b, "observed_on", cJSON_CreateString(f->observed_on));
    pub = obj_get(b, "publication");
    set_item(pub, "published_on", f->published_on[0] ? cJSON_CreateString(f->published_on) : cJSON_CreateNull());
    set_item(pub, "remote_media_id", f->remote_id[0] ? cJSON_CreateString(f->remote_id) : cJSON_CreateNull());
    set_item(pub, "user_provided", cJSON_CreateTrue());
    prov = obj_get(b, "provenance");
    set_item(prov, "source", cJSON_CreateString(BB_ANL_SOURCE_MANUAL));
    set_item(prov, "verified_by_user", cJSON_CreateBool(f->verified ? 1 : 0));
    set_item(prov, "reference", f->reference[0] ? cJSON_CreateString(f->reference) : cJSON_CreateNull());
    if (!base || !jstr(prov, "entered_at")) set_item(prov, "entered_at", entered_at && *entered_at ? cJSON_CreateString(entered_at) : cJSON_CreateNull());
    set_item(prov, "provider_fetched", cJSON_CreateFalse());
    met = obj_get(b, "metrics");
    for (i = 0; i < BB_ANL_M_COUNT; i++)
        set_item(met, k_metric[i], f->has[i] ? cJSON_CreateNumber((double)f->val[i]) : cJSON_CreateNull());
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    if (!t) { bbf_err(err, BBF_E_INTERNAL, "ui", "serialisation"); return NULL; }
    out = bbf_strdup(t);
    cJSON_free(t);
    return out;
}

/* ------------------------------------------------------------------ calculations */
/* exact unsigned 64 x 64 -> 128 product and 128 / 64 division (portable C89-style; MSVC has no __int128) */
typedef struct { unsigned long long hi, lo; } u128;
static u128 mul64(unsigned long long a, unsigned long long b) {
    unsigned long long a0 = a & 0xFFFFFFFFULL, a1 = a >> 32, b0 = b & 0xFFFFFFFFULL, b1 = b >> 32;
    unsigned long long p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    unsigned long long mid = (p00 >> 32) + (p01 & 0xFFFFFFFFULL) + (p10 & 0xFFFFFFFFULL);
    u128 r;
    r.lo = (mid << 32) | (p00 & 0xFFFFFFFFULL);
    r.hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    return r;
}
static u128 add64(u128 x, unsigned long long y) {
    x.lo += y;
    if (x.lo < y) x.hi++;
    return x;
}
/* floor(x / d), d > 0; 0 when the quotient does not fit 64 bits (*ok = 0) */
static unsigned long long div128(u128 x, unsigned long long d, int *ok) {
    unsigned long long q = 0, r = 0;
    int i;
    *ok = x.hi < d;
    if (!*ok) return 0;
    r = x.hi;
    for (i = 63; i >= 0; i--) {
        int carry = (int)(r >> 63);
        r = (r << 1) | ((x.lo >> i) & 1ULL);
        q <<= 1;
        if (carry || r >= d) { r -= d; q |= 1ULL; }
    }
    return q;
}
long long bb_anl_ppm(long long a, long long b) {
    unsigned long long q;
    int ok;
    if (b <= 0 || a < 0) return -1;
    /* round half up: floor((a * 10^6 + floor(b / 2)) / b), exact in 128 bits for every int64 a and b */
    q = div128(add64(mul64((unsigned long long)a, 1000000ULL), (unsigned long long)b / 2), (unsigned long long)b, &ok);
    if (!ok || q > 9223372036854775807ULL) return -1;
    return (long long)q;
}
/* checked int64 addition of non-negative values: 0 ok, -1 overflow (*acc unchanged) */
static int add_ok(long long *acc, long long v) {
    if (v < 0 || *acc > 9223372036854775807LL - v) return -1;
    *acc += v;
    return 0;
}
int bb_anl_calc(const bb_anl_fields *f, int c, bb_anl_ratio *o) {
    static const int eng[4] = { BB_ANL_M_LIKES, BB_ANL_M_COMMENTS, BB_ANL_M_SHARES, BB_ANL_M_SAVES };
    int den, i;
    memset(o, 0, sizeof *o);
    o->missing = -1;
    switch (c) {
    case BB_ANL_C_ENGAGEMENT:
        den = BB_ANL_M_REACH;
        for (i = 0; i < 4; i++) {
            if (!f->has[eng[i]]) { o->state = BB_ANL_R_MISSING_NUM; o->missing = eng[i]; break; }
            if (add_ok(&o->num, f->val[eng[i]])) { o->state = BB_ANL_R_OVERFLOW; break; }
        }
        break;
    case BB_ANL_C_SAVE_RATE: den = BB_ANL_M_REACH; if (!f->has[BB_ANL_M_SAVES]) { o->state = BB_ANL_R_MISSING_NUM; o->missing = BB_ANL_M_SAVES; } else o->num = f->val[BB_ANL_M_SAVES]; break;
    case BB_ANL_C_SHARE_RATE: den = BB_ANL_M_REACH; if (!f->has[BB_ANL_M_SHARES]) { o->state = BB_ANL_R_MISSING_NUM; o->missing = BB_ANL_M_SHARES; } else o->num = f->val[BB_ANL_M_SHARES]; break;
    case BB_ANL_C_VIEWS_PER_REACH: den = BB_ANL_M_REACH; if (!f->has[BB_ANL_M_VIEWS]) { o->state = BB_ANL_R_MISSING_NUM; o->missing = BB_ANL_M_VIEWS; } else o->num = f->val[BB_ANL_M_VIEWS]; break;
    case BB_ANL_C_FOLLOW_RATE: den = BB_ANL_M_PROFILE_VISITS; if (!f->has[BB_ANL_M_FOLLOWS]) { o->state = BB_ANL_R_MISSING_NUM; o->missing = BB_ANL_M_FOLLOWS; } else o->num = f->val[BB_ANL_M_FOLLOWS]; break;
    default: return -1;
    }
    o->den_metric = den;
    if (o->state == BB_ANL_R_OK || o->state == BB_ANL_R_MISSING_NUM) {
        if (!f->has[den]) { if (o->state == BB_ANL_R_OK) { o->state = BB_ANL_R_MISSING_DEN; o->missing = den; } }
        else o->den = f->val[den];
    }
    if (o->state == BB_ANL_R_OK && o->den == 0) o->state = BB_ANL_R_ZERO_DEN;
    if (o->state == BB_ANL_R_OK) {
        o->ppm = bb_anl_ppm(o->num, o->den);
        if (o->ppm < 0) { o->state = BB_ANL_R_OVERFLOW; o->ppm = 0; }
    }
    return 0;
}
void bb_anl_fmt_percent(long long ppm, char *out, size_t cap) {
    /* percent with 2 decimals: ppm / 10^4, round half up on the 3rd decimal */
    long long hundredths = ppm / 100 + (ppm % 100 >= 50);   /* no intermediate overflow near INT64_MAX */
    sfmt(out, cap, "%lld.%02lld%%", hundredths / 100, hundredths % 100);
}
void bb_anl_fmt_ratio(long long ppm, char *out, size_t cap) {
    long long hundredths = ppm / 10000 + (ppm % 10000 >= 5000);
    sfmt(out, cap, "%lld.%02lldx", hundredths / 100, hundredths % 100);
}

/* ------------------------------------------------------------------ summaries */
static int ll_cmp(const void *a, const void *b) {
    long long x = *(const long long *)a, y = *(const long long *)b;
    return x < y ? -1 : x > y;
}
long long bb_anl_median_x2(const long long *v, int n) {
    long long *c, r;
    if (n <= 0) return 0;
    c = (long long *)bbf_alloc(sizeof *c * (size_t)n);
    if (!c) return 0;
    memcpy(c, v, sizeof *c * (size_t)n);
    qsort(c, (size_t)n, sizeof *c, ll_cmp);
    r = (n & 1) ? 2 * c[n / 2] : c[n / 2 - 1] + c[n / 2];
    bbf_free(c);
    return r;
}
static int later(const bb_anl_record *a, const bb_anl_record *b) {   /* a is a later observation than b */
    if (a->d_obs != b->d_obs) return a->d_obs > b->d_obs;
    if (a->d_end != b->d_end) return a->d_end > b->d_end;
    if (a->rev != b->rev) return a->rev > b->rev;
    return strcmp(a->id, b->id) > 0;
}
/* I02 inclusion rules (docs/development/phase08/anl-i02/METRIC_RULES.md), applied in this order:
 *  R1 provenance (F05): a record with bb_anl_record.excluded != 0 is never selected; counted in excluded.
 *  R2 range: the latest eligible record per live content item whose period lies ENTIRELY in [from, to].
 *  R3 remote identity (F04): when the selected records of two or more content items name the same remote media id,
 *     the same post would be counted more than once; ALL entries of that group are not counted (no entry is preferred
 *     over another: nothing tells which binding is right) and the group is reported as one finding.
 *  R4 missing (F06): a metric that was not provided is absent from its total, median and pool (n of N is stated).
 *  R5 pooled engagement (F03): only counted entries whose own rate is DEFINED (every part provided, reach > 0)
 *     contribute; reach 0 (undefined rate) and missing parts are excluded and counted separately.
 *  R6 range of arithmetic (F06): every sum is checked; an exact result beyond INT64_MAX is unavailable (overflow). */
static int str_cmp_ptr(const void *a, const void *b) {
    const bb_anl_entry *x = *(const bb_anl_entry *const *)a, *y = *(const bb_anl_entry *const *)b;
    int c = strcmp(x->rec->f.remote_id, y->rec->f.remote_id);
    return c ? c : strcmp(x->content_id, y->content_id);
}
int bb_anl_select(const bb_anl_record *recs, int nrec, const bb_anl_content *cs, int nc, long long from, long long to,
                  bb_anl_entry *out, bb_anl_summary *sum) {
    int i, j, n = 0, k;
    long long *vals;
    memset(sum, 0, sizeof *sum);
    sum->from = from;
    sum->to = to;
    sum->recs = recs;
    sum->nrec = nrec;
    sum->cs = cs;
    sum->nc = nc;
    for (j = 0; j < nc; j++) {
        const bb_anl_record *best = NULL;
        if (cs[j].deleted) continue;
        for (i = 0; i < nrec; i++) {
            const bb_anl_record *r = &recs[i];
            if (strcmp(r->content_id, cs[j].id) || r->excluded || r->unfit || r->d_start < 0 || r->d_end < 0) continue;
            if (r->d_start >= from && r->d_end <= to) { if (!best || later(r, best)) best = r; }
        }
        if (!best) { sum->contents_without++; continue; }
        memset(&out[n], 0, sizeof out[n]);
        out[n].rec = best;
        out[n].dup_group = -1;
        out[n].counted = 1;
        cpy(out[n].content_id, sizeof out[n].content_id, cs[j].id);
        cpy(out[n].title, sizeof out[n].title, cs[j].title);
        cpy(out[n].format, sizeof out[n].format, cs[j].format);
        out[n].content_head_rev = cs[j].rev;
        out[n].age_days = best->d_pub >= 0 && best->d_obs >= best->d_pub ? (int)(best->d_obs - best->d_pub) : -1;
        if (best->content_rev != cs[j].rev) sum->identity_drift++;
        n++;
    }
    /* R3: duplicate remote media identities across content items (deterministic: groups ordered by remote id) */
    if (n > 1) {
        const bb_anl_entry **p = (const bb_anl_entry **)bbf_alloc(sizeof *p * (size_t)n);
        int g = 0, a, b;
        if (p) {
            for (i = 0, k = 0; i < n; i++) if (out[i].rec->f.remote_id[0]) p[k++] = &out[i];
            qsort(p, (size_t)k, sizeof *p, str_cmp_ptr);
            for (a = 0; a < k; a = b) {
                for (b = a + 1; b < k && !strcmp(p[b]->rec->f.remote_id, p[a]->rec->f.remote_id); b++) {}
                if (b - a > 1) {
                    for (i = a; i < b; i++) {
                        bb_anl_entry *x = (bb_anl_entry *)p[i];
                        x->dup_group = g;
                        x->counted = 0;
                        sum->dup_entries++;
                    }
                    g++;
                }
            }
            sum->dup_groups = g;
            bbf_free(p);
        } else {   /* cannot check: count nothing rather than risk a double count (fail closed) */
            for (i = 0; i < n; i++) if (out[i].rec->f.remote_id[0]) { out[i].counted = 0; out[i].dup_group = -1; sum->dup_entries++; }
        }
    }
    /* record counts over the scope's live content items only (another brand's records never reach this list) */
    for (i = 0; i < nrec; i++) {
        const bb_anl_record *r = &recs[i];
        int live = 0;
        for (j = 0; j < nc; j++) if (!cs[j].deleted && !strcmp(cs[j].id, r->content_id)) live = 1;
        if (!live) continue;
        sum->records_total++;
        if (r->excluded) { sum->excluded++; continue; }
        if (r->unfit || r->d_start < 0 || r->d_end < 0) continue;
        if (r->d_start >= from && r->d_end <= to) sum->records_in_range++;
        else if (r->d_start <= to && r->d_end >= from) sum->partial_overlap++;
    }
    sum->entries = n;
    sum->counted = n - sum->dup_entries;
    vals = (long long *)bbf_alloc(sizeof *vals * (size_t)(n > 0 ? n : 1));
    for (k = 0; k < BB_ANL_M_COUNT; k++) {
        int m = 0;
        sum->m[k].n_total = sum->counted;
        for (i = 0; i < n; i++)
            if (out[i].counted && out[i].rec->f.has[k]) {
                if (add_ok(&sum->m[k].sum, out[i].rec->f.val[k])) sum->m[k].overflow = 1;
                if (vals) vals[m] = out[i].rec->f.val[k];
                m++;
            }
        sum->m[k].n_present = m;
        if (sum->m[k].overflow) sum->m[k].sum = 0;
        sum->m[k].median_x2 = vals ? bb_anl_median_x2(vals, m) : 0;
    }
    bbf_free(vals);
    {   /* R5 pooled engagement: counted entries with a defined rate only */
        long long num = 0, den = 0;
        int ovf = 0;
        sum->engagement.missing = -1;
        sum->engagement.den_metric = BB_ANL_M_REACH;
        for (i = 0; i < n; i++) {
            bb_anl_ratio r;
            if (!out[i].counted) continue;
            bb_anl_calc(&out[i].rec->f, BB_ANL_C_ENGAGEMENT, &r);
            if (r.state == BB_ANL_R_ZERO_DEN) { sum->engagement_zero_reach++; continue; }
            if (r.state == BB_ANL_R_OVERFLOW) { ovf = 1; continue; }
            if (r.state != BB_ANL_R_OK) { sum->engagement_missing++; continue; }
            if (add_ok(&num, r.num) || add_ok(&den, r.den)) ovf = 1;
            sum->engagement_n++;
        }
        if (ovf) {
            sum->engagement.state = BB_ANL_R_OVERFLOW;
        } else if (!sum->engagement_n) {
            sum->engagement.state = sum->engagement_zero_reach ? BB_ANL_R_ZERO_DEN : BB_ANL_R_MISSING_DEN;
        } else {
            sum->engagement.num = num;
            sum->engagement.den = den;   /* > 0: every contributor has reach > 0 */
            sum->engagement.ppm = bb_anl_ppm(num, den);
            if (sum->engagement.ppm < 0) { sum->engagement.state = BB_ANL_R_OVERFLOW; sum->engagement.ppm = 0; }
        }
    }
    return n;
}

static int member_ok(const bb_anl_entry *e, int i, int j, int m) {
    int d;
    if (j == i || !e[j].counted || strcmp(e[j].format, e[i].format) || e[j].age_days < 0 || !e[j].rec->f.has[m]) return 0;
    d = e[j].age_days - e[i].age_days;
    return d >= -BB_ANL_AGE_TOL_DAYS && d <= BB_ANL_AGE_TOL_DAYS;
}
int bb_anl_compare(const bb_anl_entry *e, int n, int i, int m, bb_anl_cohort *o) {
    long long *v;
    int j, k = 0;
    memset(o, 0, sizeof *o);
    if (i < 0 || i >= n || m < 0 || m >= BB_ANL_M_COUNT) return -1;
    if (!e[i].counted) { o->state = BB_ANL_K_NOT_COUNTED; return 0; }
    if (!e[i].rec->f.has[m]) { o->state = BB_ANL_K_NO_VALUE; return 0; }
    o->value = e[i].rec->f.val[m];
    if (e[i].age_days < 0) { o->state = BB_ANL_K_NO_PUBLISHED; return 0; }
    v = (long long *)bbf_alloc(sizeof *v * (size_t)(n > 0 ? n : 1));
    if (!v) return -1;
    for (j = 0; j < n; j++) if (member_ok(e, i, j, m)) v[k++] = e[j].rec->f.val[m];
    o->n = k;
    o->median_x2 = bb_anl_median_x2(v, k);
    bbf_free(v);
    if (k < BB_ANL_MIN_COHORT) { o->state = BB_ANL_K_SMALL; return 0; }
    if (o->median_x2 == 0) { o->state = BB_ANL_K_ZERO_MEDIAN; return 0; }
    /* value / (median_x2 / 2) = 2 * value / median_x2 (values <= 10^12: 2 * value fits; ppm is exact in 128 bits) */
    o->ratio_ppm = bb_anl_ppm(2 * o->value, o->median_x2);
    if (o->ratio_ppm < 0) { o->state = BB_ANL_K_OVERFLOW; o->ratio_ppm = 0; return 0; }
    o->state = BB_ANL_K_OK;
    return 0;
}
static const bb_anl_entry *g_mem_base;
static int mem_cmp(const void *a, const void *b) {
    const bb_anl_entry *x = &g_mem_base[*(const int *)a], *y = &g_mem_base[*(const int *)b];
    int c = strcmp(x->content_id, y->content_id);
    return c ? c : strcmp(x->rec->id, y->rec->id);
}
int bb_anl_cohort_members(const bb_anl_entry *e, int n, int i, int m, int *idx, int cap) {
    int j, k = 0, *all;
    if (i < 0 || i >= n || m < 0 || m >= BB_ANL_M_COUNT || !e[i].counted || !e[i].rec->f.has[m] || e[i].age_days < 0) return 0;
    all = (int *)bbf_alloc(sizeof *all * (size_t)(n > 0 ? n : 1));
    if (!all) return 0;
    for (j = 0; j < n; j++) if (member_ok(e, i, j, m)) all[k++] = j;
    g_mem_base = e;   /* main (UI) thread only, as the whole model */
    if (k > 1) qsort(all, (size_t)k, sizeof *all, mem_cmp);
    g_mem_base = NULL;
    for (j = 0; j < k && j < cap; j++) idx[j] = all[j];
    bbf_free(all);
    return k;
}

/* ------------------------------------------------------------------ findings */
int bb_anl_findings(const bb_anl_entry *e, int n, const bb_anl_summary *sum, int m, bb_anl_finding *out, int cap) {
    int i, k = 0;
#define PUSH(fd) do { if (k < cap) out[k] = (fd); k++; } while (0)
    for (i = 0; i < n; i++) {
        bb_anl_finding f;
        bb_anl_cohort c;
        bb_anl_ratio r;
        memset(&f, 0, sizeof f);
        f.entry = i;
        f.metric = m;
        if (e[i].dup_group >= 0) {
            /* one finding per group, on its first member (entries of a group are not counted) */
            int j, first = 1;
            for (j = 0; j < i; j++) if (e[j].dup_group == e[i].dup_group) first = 0;
            if (first) {
                f.kind = BB_ANL_F_DUPLICATE_REMOTE;
                f.metric = -1;
                for (j = 0; j < n; j++) if (e[j].dup_group == e[i].dup_group) f.n1++;
                PUSH(f);
            }
        } else {
            bb_anl_compare(e, n, i, m, &c);
            f.cohort = c;
            if (c.state == BB_ANL_K_OK && c.ratio_ppm >= BB_ANL_HIGH_PPM) { f.kind = BB_ANL_F_ABOVE; PUSH(f); }
            else if (c.state == BB_ANL_K_OK && c.ratio_ppm <= BB_ANL_LOW_PPM) { f.kind = BB_ANL_F_BELOW; PUSH(f); }
            else if (c.state == BB_ANL_K_SMALL) { f.kind = BB_ANL_F_SMALL_COHORT; f.n1 = c.n; f.n2 = BB_ANL_MIN_COHORT; PUSH(f); }
            else if (c.state == BB_ANL_K_NO_PUBLISHED) { f.kind = BB_ANL_F_NO_PUBLISHED; PUSH(f); }
            bb_anl_calc(&e[i].rec->f, BB_ANL_C_ENGAGEMENT, &r);
            if (r.state != BB_ANL_R_OK) {
                memset(&f, 0, sizeof f);
                f.kind = BB_ANL_F_RATE_UNAVAILABLE;
                f.entry = i;
                f.metric = r.missing;
                f.rate = r;
                PUSH(f);
            }
        }
        if (e[i].rec->content_rev != e[i].content_head_rev) {
            memset(&f, 0, sizeof f);
            f.kind = BB_ANL_F_IDENTITY_DRIFT;
            f.entry = i;
            f.metric = -1;
            f.n1 = e[i].rec->content_rev;
            f.n2 = e[i].content_head_rev;
            PUSH(f);
        }
    }
    if (sum && sum->recs) {   /* R1: every excluded record of the scope's live content, in record order */
        int j;
        for (j = 0; j < sum->nrec; j++) {
            const bb_anl_record *r = &sum->recs[j];
            bb_anl_finding f;
            if (!r->excluded) continue;
            {   /* only records of the scope's live content items (as the summary's counts) */
                int live = 0, q;
                for (q = 0; q < sum->nc && sum->cs; q++) if (!sum->cs[q].deleted && !strcmp(sum->cs[q].id, r->content_id)) live = 1;
                if (!live) continue;
            }
            memset(&f, 0, sizeof f);
            f.kind = BB_ANL_F_EXCLUDED;
            f.entry = -1;
            f.metric = -1;
            f.n1 = r->excluded;
            f.rec = r;
            PUSH(f);
        }
    }
    if (sum && sum->contents_without > 0) {
        bb_anl_finding f;
        memset(&f, 0, sizeof f);
        f.kind = BB_ANL_F_NO_RECORD;
        f.entry = -1;
        f.metric = -1;
        f.n1 = sum->contents_without;
        PUSH(f);
    }
#undef PUSH
    return k < cap ? k : cap;
}

static void add_ratio(cJSON *o, const char *k, long long ppm) {
    char t[48];
    bb_anl_fmt_ratio(ppm, t, sizeof t);
    t[strlen(t) - 1] = 0;   /* "2.40" */
    cJSON_AddStringToObject(o, k, t);
}
static void add_median(cJSON *o, const char *k, long long mx2) {
    char t[48];
    sfmt(t, sizeof t, "%lld%s", mx2 / 2, (mx2 & 1) ? ".5" : "");
    cJSON_AddStringToObject(o, k, t);
}
/* one entry's exact identity: content (recorded revision + digest, head revision), record (id, rev, sha256), value */
static void add_member(cJSON *arr, const bb_anl_entry *x, int m) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "content_id", x->content_id);
    cJSON_AddNumberToObject(o, "content_recorded_rev", (double)x->rec->content_rev);
    cJSON_AddStringToObject(o, "content_recorded_sha256", x->rec->content_sha256);
    cJSON_AddNumberToObject(o, "content_head_rev", (double)x->content_head_rev);
    cJSON_AddStringToObject(o, "record_id", x->rec->id);
    cJSON_AddNumberToObject(o, "record_rev", (double)x->rec->rev);
    cJSON_AddStringToObject(o, "record_sha256", x->rec->sha256);
    if (m >= 0) {
        if (x->rec->f.has[m]) cJSON_AddNumberToObject(o, "value", (double)x->rec->f.val[m]);
        else cJSON_AddNullToObject(o, "value");
    }
    if (x->age_days >= 0) cJSON_AddNumberToObject(o, "post_age_days", x->age_days);
    else cJSON_AddNullToObject(o, "post_age_days");
    cJSON_AddItemToArray(arr, o);
}
char *bb_anl_findings_json(const bb_anl_entry *e, int n, const bb_anl_summary *sum, int m, const bb_anl_finding *f, int nf,
                           const char *ws, const char *brand) {
    cJSON *root = cJSON_CreateObject(), *scope, *range, *method, *arr, *na;
    char d1[11], d2[11], *t, *out;
    int i;
    cJSON_AddStringToObject(root, "schema", BB_ANL_FINDINGS_SCHEMA);
    scope = cJSON_AddObjectToObject(root, "scope");
    cJSON_AddStringToObject(scope, "workspace_id", ws ? ws : "");
    cJSON_AddStringToObject(scope, "brand_id", brand ? brand : "");
    range = cJSON_AddObjectToObject(root, "range");
    bb_anl_date_format(sum ? sum->from : 0, d1);
    bb_anl_date_format(sum ? sum->to : 0, d2);
    cJSON_AddStringToObject(range, "from", d1);
    cJSON_AddStringToObject(range, "to", d2);
    cJSON_AddBoolToObject(range, "inclusive", 1);
    cJSON_AddStringToObject(range, "selection", "latest record per content item whose observation period lies entirely in the range");
    method = cJSON_AddObjectToObject(root, "method");
    cJSON_AddStringToObject(method, "metric", bb_anl_metric_name(m));
    cJSON_AddStringToObject(method, "cohort", "same content format, publication date provided, post age at observation within the tolerance, metric reported");
    cJSON_AddNumberToObject(method, "age_tolerance_days", BB_ANL_AGE_TOL_DAYS);
    cJSON_AddNumberToObject(method, "min_cohort", BB_ANL_MIN_COHORT);
    add_ratio(method, "above_ratio", BB_ANL_HIGH_PPM);
    add_ratio(method, "below_ratio", BB_ANL_LOW_PPM);
    cJSON_AddStringToObject(method, "engagement_rate", "(likes + comments + shares + saves) / reach");
    cJSON_AddStringToObject(method, "missing", "a metric that was not provided is null and is never counted as 0");
    cJSON_AddStringToObject(method, "data_source", "manual entry of values the user read and confirmed; no provider data");
    cJSON_AddStringToObject(method, "caveat", "observational comparison only; differences are not evidence of a cause");
    {   /* I02: the documented inclusion rules (METRIC_RULES.md R1..R6) and what they excluded in this range */
        cJSON *inc = cJSON_AddObjectToObject(method, "inclusion");
        cJSON_AddStringToObject(inc, "provenance", "counted only when source is manual_entry, verified_by_user is true and provider_fetched is false");
        cJSON_AddStringToObject(inc, "remote_media_id", "a remote media id selected for more than one content item is not counted for any of them");
        cJSON_AddStringToObject(inc, "engagement_pool", "only counted entries with a defined rate (every part provided, reach > 0); reach 0 is undefined and excluded");
        cJSON_AddStringToObject(inc, "arithmetic", "exact integers; parts per million rounded half up; a result beyond the exact range is unavailable");
        if (sum) {
            cJSON_AddNumberToObject(inc, "entries", sum->entries);
            cJSON_AddNumberToObject(inc, "counted", sum->counted);
            cJSON_AddNumberToObject(inc, "duplicate_entries", sum->dup_entries);
            cJSON_AddNumberToObject(inc, "excluded_records", sum->excluded);
            cJSON_AddNumberToObject(inc, "engagement_pooled", sum->engagement_n);
            cJSON_AddNumberToObject(inc, "engagement_zero_reach", sum->engagement_zero_reach);
            cJSON_AddNumberToObject(inc, "engagement_missing_part", sum->engagement_missing);
        }
    }
    arr = cJSON_AddArrayToObject(root, "findings");
    for (i = 0; i < nf; i++) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "kind", bb_anl_finding_name(f[i].kind));
        if (f[i].entry >= 0) {
            const bb_anl_entry *x = &e[f[i].entry];
            cJSON *c = cJSON_AddObjectToObject(o, "content"), *r = cJSON_AddObjectToObject(o, "record"), *p;
            cJSON_AddStringToObject(c, "id", x->content_id);
            cJSON_AddNumberToObject(c, "recorded_rev", (double)x->rec->content_rev);
            cJSON_AddStringToObject(c, "recorded_sha256", x->rec->content_sha256);
            cJSON_AddNumberToObject(c, "head_rev", (double)x->content_head_rev);
            cJSON_AddStringToObject(c, "format", x->format);
            cJSON_AddStringToObject(r, "id", x->rec->id);
            cJSON_AddNumberToObject(r, "rev", (double)x->rec->rev);
            cJSON_AddStringToObject(r, "sha256", x->rec->sha256);
            p = cJSON_AddObjectToObject(r, "period");
            cJSON_AddStringToObject(p, "start", x->rec->f.period_start);
            cJSON_AddStringToObject(p, "end", x->rec->f.period_end);
            cJSON_AddStringToObject(r, "observed_on", x->rec->f.observed_on);
            if (x->age_days >= 0) cJSON_AddNumberToObject(r, "post_age_days", x->age_days);
            else cJSON_AddNullToObject(r, "post_age_days");
        }
        if (f[i].kind == BB_ANL_F_ABOVE || f[i].kind == BB_ANL_F_BELOW || f[i].kind == BB_ANL_F_SMALL_COHORT) {
            cJSON *c = cJSON_AddObjectToObject(o, "comparison");
            cJSON_AddStringToObject(c, "metric", bb_anl_metric_name(f[i].metric));
            cJSON_AddNumberToObject(c, "value", (double)f[i].cohort.value);
            cJSON_AddNumberToObject(c, "cohort_n", f[i].cohort.n);
            if (f[i].cohort.n > 0) add_median(c, "cohort_median", f[i].cohort.median_x2);
            else cJSON_AddNullToObject(c, "cohort_median");   /* no members: unavailable, never 0 */
            if (f[i].cohort.state == BB_ANL_K_OK) add_ratio(c, "ratio", f[i].cohort.ratio_ppm);
            else cJSON_AddNullToObject(c, "ratio");
            if (f[i].entry >= 0 && f[i].cohort.n > 0) {   /* F07: the exact members the median was taken over */
                int *idx = (int *)bbf_alloc(sizeof *idx * (size_t)f[i].cohort.n), q, k;
                cJSON *mem = cJSON_AddArrayToObject(c, "cohort_members");
                k = idx ? bb_anl_cohort_members(e, n, f[i].entry, f[i].metric, idx, f[i].cohort.n) : 0;
                for (q = 0; idx && q < k && q < f[i].cohort.n; q++) add_member(mem, &e[idx[q]], f[i].metric);
                bbf_free(idx);
            }
        }
        if (f[i].kind == BB_ANL_F_RATE_UNAVAILABLE) {
            cJSON *c = cJSON_AddObjectToObject(o, "calculation");
            cJSON_AddStringToObject(c, "name", bb_anl_calc_name(BB_ANL_C_ENGAGEMENT));
            cJSON_AddStringToObject(c, "reason", f[i].rate.state == BB_ANL_R_ZERO_DEN ? "zero_denominator" :
                                                 f[i].rate.state == BB_ANL_R_MISSING_DEN ? "denominator_not_provided" :
                                                 f[i].rate.state == BB_ANL_R_OVERFLOW ? "out_of_range" : "numerator_not_provided");
            if (f[i].metric >= 0) cJSON_AddStringToObject(c, "missing_metric", bb_anl_metric_name(f[i].metric));
        }
        if (f[i].kind == BB_ANL_F_IDENTITY_DRIFT) {
            cJSON_AddNumberToObject(o, "recorded_content_rev", (double)f[i].n1);
            cJSON_AddNumberToObject(o, "head_content_rev", (double)f[i].n2);
        }
        if (f[i].kind == BB_ANL_F_NO_RECORD) cJSON_AddNumberToObject(o, "content_items", (double)f[i].n1);
        if (f[i].kind == BB_ANL_F_DUPLICATE_REMOTE && f[i].entry >= 0) {   /* F04: every member, none counted */
            const bb_anl_entry *x = &e[f[i].entry];
            cJSON *mem = cJSON_CreateArray();
            int q;
            cJSON_AddStringToObject(o, "remote_media_id", x->rec->f.remote_id);
            for (q = 0; q < n; q++) if (e[q].dup_group == x->dup_group) add_member(mem, &e[q], -1);
            cJSON_AddItemToObject(o, "members", mem);
            cJSON_AddStringToObject(o, "treatment", "not counted in totals, medians, pooled rates or cohorts");
        }
        if (f[i].kind == BB_ANL_F_EXCLUDED && f[i].rec) {   /* F05 */
            const bb_anl_record *r = f[i].rec;
            cJSON *x = cJSON_AddObjectToObject(o, "record");
            cJSON_AddStringToObject(x, "id", r->id);
            cJSON_AddNumberToObject(x, "rev", (double)r->rev);
            cJSON_AddStringToObject(x, "sha256", r->sha256);
            cJSON_AddStringToObject(x, "content_id", r->content_id);
            cJSON_AddStringToObject(o, "reason", bb_anl_exclusion_name(r->excluded));
            cJSON_AddStringToObject(o, "treatment", "not counted anywhere");
        }
        cJSON_AddStringToObject(o, "caveat", "observational; not a causal conclusion");
        cJSON_AddItemToArray(arr, o);
    }
    na = cJSON_AddArrayToObject(root, "not_available");
    cJSON_AddItemToArray(na, cJSON_CreateString("live Instagram Insights retrieval (provider gate DD-011)"));
    cJSON_AddItemToArray(na, cJSON_CreateString("retention and watch time (provider-only metrics)"));
    cJSON_AddItemToArray(na, cJSON_CreateString("keyword and form outcome attribution (Automation module)"));
    cJSON_AddItemToArray(na, cJSON_CreateString("AI periodic review and adaptive plan proposals (Phase 08 agent operations not admitted)"));
    t = cJSON_Print(root);
    cJSON_Delete(root);
    if (!t) return NULL;
    out = bbf_strdup(t);
    cJSON_free(t);
    return out;
}

/* ------------------------------------------------------------------ service */
static int scope_of(const bb_content_service *s, bbf_scope *sc, bbf_error *err) {
    memset(sc, 0, sizeof *sc);
    if (!s || !s->available || !s->store) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "no open workspace");
    cpy(sc->workspace_id, sizeof sc->workspace_id, s->workspace_id);
    cpy(sc->brand_id, sizeof sc->brand_id, s->brand_id);
    return BBF_OK;
}
const char *bb_anl_write_block(const bb_content_service *s) {
    char ls[24];
    int uns = 0, con = 0;
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (!s || !s->available) return "anl.ro.no_workspace";
    if (bb_content_sync_state(s, ls, &uns, &con, &e) != BBF_OK) return "anl.ro.unknown";
    if (!strcmp(ls, "local")) return NULL;
    if (!strcmp(ls, "linked")) return "anl.ro.linked";
    return "anl.ro.unknown";   /* paused, unlinking, unknown: fail closed */
}
char *bb_anl_doc_list_json(const bb_content_service *s, bbf_error *err) {
    bbf_scope sc;
    if (scope_of(s, &sc, err)) return NULL;
    return bbf_entity_list_json((bbf_store *)s->store, &sc, "document", 0, err);
}
int bb_anl_contents(const bb_content_service *s, bb_anl_content **out, bbf_error *err) {
    char *j;
    bb_cnt_row *rows = NULL;
    int n, i, k = 0;
    *out = NULL;
    if (!(j = bb_content_list_json(s, err))) return err && err->code ? err->code : BBF_E_IO;
    n = bb_cnt_rows_all(j, &rows);
    bbf_free(j);
    if (n < 0) return bbf_err(err, BBF_E_FORMAT, "ui", "content list");
    *out = (bb_anl_content *)bbf_alloc(sizeof **out * (size_t)(n > 0 ? n : 1));
    if (!*out) { bbf_free(rows); return bbf_err(err, BBF_E_INTERNAL, "ui", "content list"); }
    for (i = 0; i < n; i++) {
        bb_anl_content *c = &(*out)[k++];
        memset(c, 0, sizeof *c);
        cpy(c->id, sizeof c->id, rows[i].id);
        cpy(c->title, sizeof c->title, rows[i].title);
        cpy(c->format, sizeof c->format, rows[i].format);
        cpy(c->sha256, sizeof c->sha256, rows[i].sha256);
        c->rev = rows[i].rev;
        c->deleted = rows[i].deleted;
    }
    bbf_free(rows);
    return k;
}
int bb_anl_record_save(const bb_content_service *s, const char *rid, long long base_rev, const char *base_sha256,
                       const char *data_json, char out_id[37], long long *new_rev, char new_sha[65], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref ref;
    char op[37], nid[37];
    const char *blk;
    int rc;
    if (out_id) out_id[0] = 0;
    if (new_rev) *new_rev = 0;
    if (new_sha) new_sha[0] = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    if ((blk = bb_anl_write_block(s)) != NULL) return bbf_err(err, BBF_E_FORBIDDEN, "ui", "performance records: %s", blk);
    if (!data_json) return bbf_err(err, BBF_E_ARG, "ui", "no data");
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    nid[0] = 0;
    if (base_rev <= 0) rc = bbf_entity_create((bbf_store *)s->store, &sc, "document", NULL, data_json, nid, &ref, op, err);
    else {
        if (!bb_uuid_valid(rid) || !sha_ok(base_sha256)) return bbf_err(err, BBF_E_ARG, "ui", "no exact base revision");
        rc = bbf_entity_update((bbf_store *)s->store, &sc, "document", rid, (int64_t)base_rev, base_sha256, data_json, &ref, op, err);
        cpy(nid, sizeof nid, rid);
    }
    if (rc == BBF_OK) {
        if (out_id) cpy(out_id, 37, nid);
        if (new_rev) *new_rev = (long long)ref.rev;
        if (new_sha) cpy(new_sha, 65, ref.sha256);
    }
    return rc;
}
int bb_anl_autosave(const bb_content_service *s, const char *rid, long long base_rev, const char *base_sha256,
                    const char *data_json, bbf_error *err) {
    bbf_scope sc;
    const char *blk;
    int rc;
    if ((rc = scope_of(s, &sc, err))) return rc;
    if ((blk = bb_anl_write_block(s)) != NULL) return bbf_err(err, BBF_E_FORBIDDEN, "ui", "performance records: %s", blk);
    if (!bb_uuid_valid(rid) || base_rev < 1 || !sha_ok(base_sha256)) return bbf_err(err, BBF_E_ARG, "ui", "autosave needs a saved record");
    return bbf_autosave_save((bbf_store *)s->store, &sc, "document", rid, (int64_t)base_rev, base_sha256, data_json, err);
}
void bb_anl_autosave_free(bb_anl_autosave_rec *r) {
    if (r && r->data_json) { bbf_free(r->data_json); r->data_json = NULL; }
}
int bb_anl_autosave_find(const bb_content_service *s, const char *rid, bb_anl_autosave_rec *out, bbf_error *err) {
    bbf_scope sc;
    char *j;
    cJSON *a, *e;
    int rc;
    memset(out, 0, sizeof *out);
    if ((rc = scope_of(s, &sc, err))) return rc;
    if (!bb_uuid_valid(rid)) return BBF_OK;
    if (!(j = bbf_autosave_list_json((bbf_store *)s->store, &sc, err))) return err && err->code ? err->code : BBF_E_IO;
    a = cJSON_Parse(j);
    bbf_free(j);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return bbf_err(err, BBF_E_FORMAT, "ui", "autosave list"); }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *st = cJSON_GetObjectItemCaseSensitive(e, "stale");
        char *t;
        if (!jstr(e, "kind") || strcmp(jstr(e, "kind"), "document") || !jstr(e, "id") || strcmp(jstr(e, "id"), rid)) continue;
        out->present = 1;
        out->stale = cJSON_IsTrue(st);
        out->base_rev = jll(e, "base_rev");
        cpy(out->base_sha256, sizeof out->base_sha256, jstr(e, "base_sha256"));
        out->updated_ms = jll(e, "updated_ms");
        if (cJSON_IsObject(d) && (t = cJSON_PrintUnformatted(d)) != NULL) { out->data_json = bbf_strdup(t); cJSON_free(t); }
        break;
    }
    cJSON_Delete(a);
    return BBF_OK;
}
int bb_anl_autosave_discard(const bb_content_service *s, const char *rid, bbf_error *err) {
    bbf_scope sc;
    int rc;
    if ((rc = scope_of(s, &sc, err))) return rc;
    if (!bb_uuid_valid(rid)) return bbf_err(err, BBF_E_ARG, "ui", "invalid record id");
    return bbf_autosave_discard((bbf_store *)s->store, &sc, "document", rid, err);
}
