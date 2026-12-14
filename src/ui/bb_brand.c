/* Brand Profile & Strategy model (PH03-W05-I01; owner: B-UI). See bb_brand.h. Calls only the admitted native storage
 * contract (bbf_storage_sync.h) on the store and scope of the live REQ-9 context; parses with cJSON (unknown keys kept). */
#include "bb_brand.h"
#include "bb_date_input.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_sec[BB_BR_SECTIONS] = { "profile", "audience", "goals", "voice", "visual", "pillars", "offers", "constraints" };
const char *bb_br_section_key(int s) { return s >= 0 && s < BB_BR_SECTIONS ? k_sec[s] : ""; }

static const char *const k_kinds[] = { "product", "service", "offer", NULL };
static const char *const k_currency[] = { "IRT", "IRR", "USD", "EUR", NULL };
static const char *const k_period[] = { "week", "month", "quarter", "year", NULL };

static int in_list(const char *v, const char *const *l) {
    int i;
    for (i = 0; l[i]; i++) if (!strcmp(v, l[i])) return 1;
    return 0;
}

/* ------------------------------------------------------------------ parse */
static void *zalloc(size_t n) { void *p = bbf_alloc(n); if (p) memset(p, 0, n); return p; }

/* Parse results are bit flags so a section can say WHY it is unfit (QA-F2 / QA-F1): */
#define UNFIT_VALUE 1   /* a member of the wrong type, too long, invalid UTF-8, too many items */
#define UNFIT_NUMBER 2  /* a number that is not finite, not integral or out of this editor's range */
#define UNFIT_ID 4      /* a list item without a valid, unique id (never re-identified, never rebuilt) */

/* QA-F1: a JSON number -> long long, ONLY when it is finite, integral and inside [lo, hi]. The range is checked on the
 * double BEFORE the conversion (lo/hi are within +-2^53, so they are exact doubles), so the cast is always defined. */
int bb_br_json_int(double v, long long lo, long long hi, long long *out) {
    if (out) *out = 0;
    if (!isfinite(v) || v < (double)lo || v > (double)hi || v != floor(v)) return 0;
    if (out) *out = (long long)v;
    return 1;
}
/* QA-F1: decimal text -> long long, ONLY digits (no sign, space or exponent), at most 15 digits, value <= hi. No atoll /
 * atoi: the digit count bounds the value below 10^15 < 2^53 before any arithmetic. 1 ok, 0 refused ("" refused). */
int bb_br_text_int(const char *s, long long hi, long long *out) {
    long long v = 0;
    size_t i, n = s ? strlen(s) : 0;
    if (out) *out = 0;
    if (!n || n > 15) return 0;
    for (i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return 0;
        v = v * 10 + (s[i] - '0');
    }
    if (v > hi) return 0;
    if (out) *out = v;
    return 1;
}

/* copy a string member into buf when it fits the editor (valid UTF-8, <= max_cp); absent -> "". 0 ok, UNFIT_VALUE */
static int take(const cJSON *o, const char *k, char *buf, size_t cap, size_t max_cp) {
    const cJSON *v = o ? cJSON_GetObjectItemCaseSensitive(o, k) : NULL;
    long n;
    buf[0] = 0;
    if (!v || cJSON_IsNull(v)) return 0;
    if (!cJSON_IsString(v)) return UNFIT_VALUE;
    n = bb_utf8_cps(v->valuestring);
    if (n < 0 || (size_t)n > max_cp || strlen(v->valuestring) + 1 > cap) return UNFIT_VALUE;
    bbf_strlcpy(buf, v->valuestring, cap);
    return 0;
}
/* integer member 0..hi -> decimal text; absent -> "". 0 ok, UNFIT_NUMBER (non-number, non-finite, fractional, negative,
 * above hi): validated before any conversion (QA-F1) */
static int take_int(const cJSON *o, const char *k, char *buf, size_t cap, long long hi) {
    const cJSON *v = o ? cJSON_GetObjectItemCaseSensitive(o, k) : NULL;
    long long n = 0;
    buf[0] = 0;
    if (!v || cJSON_IsNull(v)) return 0;
    if (!cJSON_IsNumber(v) || !bb_br_json_int(v->valuedouble, 0, hi, &n)) return UNFIT_NUMBER;
    snprintf(buf, cap, "%lld", n);
    return 0;
}
/* the item's identity: a canonical UUID string. Absent, null, non-string or non-UUID -> UNFIT_ID (QA-F2: an existing item
 * without a valid identity is never given a new one; its section is shown read-only and the stored item is kept as is) */
static int take_id(const cJSON *o, char out[37]) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, "id");
    out[0] = 0;
    if (!cJSON_IsString(v) || !bb_uuid_valid(v->valuestring)) return UNFIT_ID;
    bbf_strlcpy(out, v->valuestring, 37);
    return 0;
}
/* QA-F2: two items with the same id would be merged into the first one's stored members on rebuild */
#define DUP_SCAN(arr, n, bad)                                                                                 \
    do {                                                                                                      \
        int i_, j_;                                                                                           \
        for (i_ = 1; i_ < (n); i_++)                                                                          \
            for (j_ = 0; j_ < i_; j_++)                                                                       \
                if ((arr)[i_].id[0] && !strcmp((arr)[i_].id, (arr)[j_].id)) (bad) |= UNFIT_ID;                \
    } while (0)
static int unfit_why_of(int bad) { return bad & UNFIT_ID ? BB_BR_UNFIT_IDENTITY : bad & UNFIT_NUMBER ? BB_BR_UNFIT_NUMBER : bad ? BB_BR_UNFIT_VALUE : 0; }
/* array of strings -> "a, b, c" */
static int take_list(const cJSON *o, const char *k, char *buf, size_t cap, size_t item_cp, int max_items) {
    const cJSON *a = o ? cJSON_GetObjectItemCaseSensitive(o, k) : NULL, *it;
    int n = 0;
    buf[0] = 0;
    if (!a || cJSON_IsNull(a)) return 0;
    if (!cJSON_IsArray(a)) return UNFIT_VALUE;
    cJSON_ArrayForEach(it, a) {
        long c;
        if (!cJSON_IsString(it) || ++n > max_items) return UNFIT_VALUE;
        c = bb_utf8_cps(it->valuestring);
        if (c < 0 || (size_t)c > item_cp || strlen(buf) + strlen(it->valuestring) + 3 >= cap) return UNFIT_VALUE;
        if (buf[0]) strcat(buf, ", ");
        strcat(buf, it->valuestring);
    }
    return 0;
}

static void parse_data(const cJSON *d, bb_brand_profile *p) {
    const cJSON *a, *it, *o;
    int bad;
    /* profile: summary + extensions.identity */
    o = cJSON_GetObjectItemCaseSensitive(d, "extensions");
    o = cJSON_IsObject(o) ? cJSON_GetObjectItemCaseSensitive(o, "identity") : NULL;
    bad = take(d, "summary", p->summary, sizeof p->summary, BB_BR_TEXT_CP);
    if (o && !cJSON_IsObject(o)) bad = UNFIT_VALUE;
    else if (o) {
        bad |= take(o, "tagline", p->tagline, sizeof p->tagline, BB_BR_NAME_CP);
        bad |= take(o, "industry", p->industry, sizeof p->industry, BB_BR_NAME_CP);
        bad |= take(o, "website", p->website, sizeof p->website, BB_BR_NAME_CP);
    }
    p->unfit[BB_BR_PROFILE] = bad != 0;
    p->unfit_why[BB_BR_PROFILE] = unfit_why_of(bad);
    /* goals */
    a = cJSON_GetObjectItemCaseSensitive(d, "goals");
    bad = a && !cJSON_IsArray(a) && !cJSON_IsNull(a) ? UNFIT_VALUE : 0;
    if (cJSON_IsArray(a)) cJSON_ArrayForEach(it, a) {
        bb_br_goal *g;
        if (p->ngoals >= BB_BR_GOALS_MAX || !cJSON_IsObject(it)) { bad |= UNFIT_VALUE; break; }
        g = &p->goals[p->ngoals++];
        bad |= take_id(it, g->id) | take(it, "title", g->title, sizeof g->title, BB_BR_NAME_CP) |
               take(it, "kpi", g->kpi, sizeof g->kpi, BB_BR_NAME_CP) | take(it, "target", g->target, sizeof g->target, BB_BR_NAME_CP) |
               take(it, "due", g->due, sizeof g->due, 10);
    }
    DUP_SCAN(p->goals, p->ngoals, bad);
    p->unfit[BB_BR_GOALS] = bad != 0;
    p->unfit_why[BB_BR_GOALS] = unfit_why_of(bad);
    /* audience */
    a = cJSON_GetObjectItemCaseSensitive(d, "audience");
    bad = a && !cJSON_IsArray(a) && !cJSON_IsNull(a) ? UNFIT_VALUE : 0;
    if (cJSON_IsArray(a)) cJSON_ArrayForEach(it, a) {
        bb_br_persona *q;
        if (p->npersonas >= BB_BR_PERSONAS_MAX || !cJSON_IsObject(it)) { bad |= UNFIT_VALUE; break; }
        q = &p->personas[p->npersonas++];
        bad |= take_id(it, q->id) | take(it, "name", q->name, sizeof q->name, BB_BR_NAME_CP) |
               take(it, "description", q->description, sizeof q->description, BB_BR_TEXT_CP) |
               take(it, "channel", q->channel, sizeof q->channel, BB_BR_NAME_CP) |
               take(it, "objection", q->objection, sizeof q->objection, BB_BR_TEXT_CP);
    }
    DUP_SCAN(p->personas, p->npersonas, bad);
    p->unfit[BB_BR_AUDIENCE] = bad != 0;
    p->unfit_why[BB_BR_AUDIENCE] = unfit_why_of(bad);
    /* voice */
    o = cJSON_GetObjectItemCaseSensitive(d, "voice");
    bad = o && !cJSON_IsObject(o) && !cJSON_IsNull(o) ? UNFIT_VALUE : 0;
    if (cJSON_IsObject(o))
        bad |= take(o, "tone", p->tone, sizeof p->tone, BB_BR_NAME_CP) |
               take_list(o, "traits", p->traits, sizeof p->traits, BB_BR_TRAIT_CP, BB_BR_TRAITS_MAX) |
               take(o, "sample", p->sample, sizeof p->sample, BB_BR_TEXT_CP) |
               take(o, "prohibited", p->prohibited, sizeof p->prohibited, BB_BR_TEXT_CP);
    p->unfit[BB_BR_VOICE] = bad != 0;
    p->unfit_why[BB_BR_VOICE] = unfit_why_of(bad);
    /* visual kit */
    o = cJSON_GetObjectItemCaseSensitive(d, "visual_kit");
    bad = o && !cJSON_IsObject(o) && !cJSON_IsNull(o) ? UNFIT_VALUE : 0;
    if (cJSON_IsObject(o))
        bad |= take_list(o, "colors", p->colors, sizeof p->colors, 7, BB_BR_COLORS_MAX) |
               take(o, "font", p->font, sizeof p->font, BB_BR_NAME_CP) |
               take(o, "subtitle_preset", p->subtitle_preset, sizeof p->subtitle_preset, BB_BR_NAME_CP) |
               take(o, "logo_note", p->logo_note, sizeof p->logo_note, BB_BR_NAME_CP);
    p->unfit[BB_BR_VISUAL] = bad != 0;
    p->unfit_why[BB_BR_VISUAL] = unfit_why_of(bad);
    /* pillars (admitted closed shape) */
    a = cJSON_GetObjectItemCaseSensitive(d, "pillars");
    bad = a && !cJSON_IsArray(a) && !cJSON_IsNull(a) ? UNFIT_VALUE : 0;
    if (cJSON_IsArray(a)) cJSON_ArrayForEach(it, a) {
        bb_br_pillar *q;
        if (p->npillars >= BB_BR_PILLARS_MAX || !cJSON_IsObject(it)) { bad |= UNFIT_VALUE; break; }
        q = &p->pillars[p->npillars++];
        bad |= take_id(it, q->id) |
               take(it, "name", q->name, sizeof q->name, BB_BR_NAME_CP) | take_int(it, "weight", q->weight, sizeof q->weight, 100);
    }
    DUP_SCAN(p->pillars, p->npillars, bad);
    p->unfit[BB_BR_PILLARS] = bad != 0;
    p->unfit_why[BB_BR_PILLARS] = unfit_why_of(bad);
    /* products */
    a = cJSON_GetObjectItemCaseSensitive(d, "products");
    bad = a && !cJSON_IsArray(a) && !cJSON_IsNull(a) ? UNFIT_VALUE : 0;
    if (cJSON_IsArray(a)) cJSON_ArrayForEach(it, a) {
        bb_br_product *q;
        if (p->nproducts >= BB_BR_PRODUCTS_MAX || !cJSON_IsObject(it)) { bad |= UNFIT_VALUE; break; }
        q = &p->products[p->nproducts++];
        bad |= take_id(it, q->id) | take(it, "kind", q->kind, sizeof q->kind, 12) | take(it, "name", q->name, sizeof q->name, BB_BR_NAME_CP) |
               take(it, "description", q->description, sizeof q->description, BB_BR_TEXT_CP) |
               take(it, "price", q->price, sizeof q->price, BB_BR_NAME_CP) | take(it, "cta", q->cta, sizeof q->cta, BB_BR_NAME_CP) |
               take(it, "valid_until", q->valid_until, sizeof q->valid_until, 10);
    }
    DUP_SCAN(p->products, p->nproducts, bad);
    p->unfit[BB_BR_OFFERS] = bad != 0;
    p->unfit_why[BB_BR_OFFERS] = unfit_why_of(bad);
    /* constraints */
    o = cJSON_GetObjectItemCaseSensitive(d, "constraints");
    bad = o && !cJSON_IsObject(o) && !cJSON_IsNull(o) ? UNFIT_VALUE : 0;
    if (cJSON_IsObject(o)) {
        const cJSON *b = cJSON_GetObjectItemCaseSensitive(o, "budget");
        bad |= take_int(o, "filming_hours_max", p->filming_hours_max, sizeof p->filming_hours_max, BB_BR_INT_MAX) |
               take_int(o, "travel_days_max", p->travel_days_max, sizeof p->travel_days_max, BB_BR_INT_MAX) |
               take(o, "blocked_dates", p->blocked_dates, sizeof p->blocked_dates, BB_BR_TEXT_CP) |
               take(o, "notes", p->notes, sizeof p->notes, BB_BR_TEXT_CP);
        if (b && !cJSON_IsObject(b) && !cJSON_IsNull(b)) bad |= UNFIT_VALUE;
        else if (cJSON_IsObject(b))
            bad |= take_int(b, "amount", p->budget_amount, sizeof p->budget_amount, BB_BR_INT_MAX) |
                   take(b, "currency", p->budget_currency, sizeof p->budget_currency, 3) |
                   take(b, "period", p->budget_period, sizeof p->budget_period, 8);
    }
    p->unfit[BB_BR_CONSTRAINTS] = bad != 0;
    p->unfit_why[BB_BR_CONSTRAINTS] = unfit_why_of(bad);
}

int bb_brand_parse(const char *env, bb_brand_profile *p) {
    cJSON *o = env ? cJSON_Parse(env) : NULL, *d, *l;
    const cJSON *r, *h, *del;
    long long rv = 0;
    memset(p, 0, sizeof *p);
    if (!o) return -1;
    r = cJSON_GetObjectItemCaseSensitive(o, "rev");
    h = cJSON_GetObjectItemCaseSensitive(o, "sha256");
    d = cJSON_GetObjectItemCaseSensitive(o, "data");
    del = cJSON_GetObjectItemCaseSensitive(o, "deleted_at");
    /* QA-F1: rev is a revision number 1..2^53-1 (validated before the conversion; 0 would mean "create") */
    if (!cJSON_IsNumber(r) || !bb_br_json_int(r->valuedouble, 1, BB_BR_REV_MAX, &rv) || !cJSON_IsString(h) || !cJSON_IsObject(d)) {
        cJSON_Delete(o);
        return -1;
    }
    if (del && !cJSON_IsNull(del)) { cJSON_Delete(o); return 0; }   /* tombstone: no live profile */
    p->present = 1;
    p->rev = rv;
    bbf_strlcpy(p->sha256, h->valuestring, sizeof p->sha256);
    l = cJSON_GetObjectItemCaseSensitive(o, "local");
    if (cJSON_IsObject(l)) {
        const cJSON *po = cJSON_GetObjectItemCaseSensitive(l, "pending_ops");
        long long n = 0;
        if (po && !cJSON_IsNull(po) && (!cJSON_IsNumber(po) || !bb_br_json_int(po->valuedouble, 0, 2147483647LL, &n))) {
            memset(p, 0, sizeof *p);   /* QA-F1: not a count: not an envelope this page can trust */
            cJSON_Delete(o);
            return -1;
        }
        p->pending_ops = (int)n;
    }
    parse_data(d, p);
    {
        char *t = cJSON_PrintUnformatted(d);
        p->data_json = t ? bbf_strdup(t) : NULL;
        cJSON_free(t);
    }
    cJSON_Delete(o);
    return 0;
}

void bb_brand_free(bb_brand_profile *p) { if (p) { bbf_free(p->data_json); p->data_json = NULL; } }
void bb_brand_copy(bb_brand_profile *dst, const bb_brand_profile *src) {
    if (dst == src) return;
    bb_brand_free(dst);
    memcpy(dst, src, sizeof *dst);
    dst->data_json = src->data_json ? bbf_strdup(src->data_json) : NULL;
}

/* ------------------------------------------------------------------ validation */
int bb_br_date_valid(const char *s) { return bb_date_iso_valid(s); }   /* PRV-R05: the one shared canonical rule */
/* "" or an integer lo..hi (no sign, no spaces, at most 15 digits) */
static int num_ok(const char *s, long long lo, long long hi) {
    long long v = 0;
    if (!s[0]) return 1;
    return bb_br_text_int(s, hi, &v) && v >= lo;
}
static int hex_color(const char *s, size_t n) {
    size_t i;
    if (n != 7 || s[0] != '#') return 0;
    for (i = 1; i < 7; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') || (s[i] >= 'A' && s[i] <= 'F'))) return 0;
    return 1;
}
static const char *trim_tok(const char *s, size_t *len) {   /* next comma-separated token, trimmed; NULL at end */
    const char *e;
    while (*s == ' ' || *s == ',') s++;
    if (!*s) return NULL;
    e = s;
    while (*e && *e != ',') e++;
    *len = (size_t)(e - s);
    while (*len && s[*len - 1] == ' ') (*len)--;
    return s;
}

static int set_issue(bb_br_issue *is, int sec, int item, const char *field, int why, long cps) {
    if (is) { is->section = sec; is->item = item; bbf_strlcpy(is->field, field, sizeof is->field); is->why = why; is->cps = cps; }
    return why;
}
static int text_ok(const char *s, size_t max_cp, size_t cap, int required, bb_br_issue *is, int sec, int item, const char *f) {
    long c = 0;
    int w = bb_text_check(s, required ? 1 : 0, max_cp, cap, &c);
    if (w == BB_TEXT_EMPTY && required) w = BB_BR_REQUIRED;
    return w ? set_issue(is, sec, item, f, w, c) : 0;
}
#define T(s, max, req, sec, item, f) do { int w_ = text_ok((s), (max), sizeof(s), (req), issue, (sec), (item), (f)); if (w_) return w_; } while (0)

int bb_brand_validate(const bb_brand_profile *p, unsigned mask, bb_br_issue *issue) {
    int i;
    if (issue) { memset(issue, 0, sizeof *issue); issue->section = -1; issue->item = -1; }
    if (mask & (1u << BB_BR_PROFILE)) {
        T(p->summary, BB_BR_TEXT_CP, 0, BB_BR_PROFILE, -1, "summary");
        T(p->tagline, BB_BR_NAME_CP, 0, BB_BR_PROFILE, -1, "tagline");
        T(p->industry, BB_BR_NAME_CP, 0, BB_BR_PROFILE, -1, "industry");
        T(p->website, BB_BR_NAME_CP, 0, BB_BR_PROFILE, -1, "website");
    }
    if (mask & (1u << BB_BR_GOALS)) {
        if (p->ngoals > BB_BR_GOALS_MAX) return set_issue(issue, BB_BR_GOALS, -1, "goals", BB_BR_TOO_MANY, 0);
        for (i = 0; i < p->ngoals; i++) {
            const bb_br_goal *g = &p->goals[i];
            T(g->title, BB_BR_NAME_CP, 1, BB_BR_GOALS, i, "title");
            T(g->kpi, BB_BR_NAME_CP, 0, BB_BR_GOALS, i, "kpi");
            T(g->target, BB_BR_NAME_CP, 0, BB_BR_GOALS, i, "target");
            if (g->due_bad || (g->due[0] && !bb_br_date_valid(g->due))) return set_issue(issue, BB_BR_GOALS, i, "due", BB_BR_BAD_DATE, 0);
        }
    }
    if (mask & (1u << BB_BR_AUDIENCE)) {
        if (p->npersonas > BB_BR_PERSONAS_MAX) return set_issue(issue, BB_BR_AUDIENCE, -1, "audience", BB_BR_TOO_MANY, 0);
        for (i = 0; i < p->npersonas; i++) {
            const bb_br_persona *q = &p->personas[i];
            T(q->name, BB_BR_NAME_CP, 1, BB_BR_AUDIENCE, i, "name");
            T(q->description, BB_BR_TEXT_CP, 0, BB_BR_AUDIENCE, i, "description");
            T(q->channel, BB_BR_NAME_CP, 0, BB_BR_AUDIENCE, i, "channel");
            T(q->objection, BB_BR_TEXT_CP, 0, BB_BR_AUDIENCE, i, "objection");
        }
    }
    if (mask & (1u << BB_BR_VOICE)) {
        const char *s = p->traits, *t;
        size_t n;
        int k = 0;
        T(p->tone, BB_BR_NAME_CP, 0, BB_BR_VOICE, -1, "tone");
        T(p->traits, BB_BR_NAME_CP, 0, BB_BR_VOICE, -1, "traits");
        while ((t = trim_tok(s, &n)) != NULL) {
            char tok[BB_BR_NAME_BUF];
            long c;
            memcpy(tok, t, n); tok[n] = 0;
            c = bb_utf8_cps(tok);
            if (++k > BB_BR_TRAITS_MAX) return set_issue(issue, BB_BR_VOICE, -1, "traits", BB_BR_TOO_MANY, 0);
            if (c < 0 || c > BB_BR_TRAIT_CP) return set_issue(issue, BB_BR_VOICE, -1, "traits", c < 0 ? BB_TEXT_INVALID : BB_TEXT_TOO_LONG, c);
            s = t + n;
        }
        T(p->sample, BB_BR_TEXT_CP, 0, BB_BR_VOICE, -1, "sample");
        T(p->prohibited, BB_BR_TEXT_CP, 0, BB_BR_VOICE, -1, "prohibited");
    }
    if (mask & (1u << BB_BR_VISUAL)) {
        const char *s = p->colors, *t;
        size_t n;
        int k = 0;
        T(p->colors, BB_BR_NAME_CP, 0, BB_BR_VISUAL, -1, "colors");
        while ((t = trim_tok(s, &n)) != NULL) {
            if (++k > BB_BR_COLORS_MAX) return set_issue(issue, BB_BR_VISUAL, -1, "colors", BB_BR_TOO_MANY, 0);
            if (!hex_color(t, n)) return set_issue(issue, BB_BR_VISUAL, -1, "colors", BB_BR_BAD_COLOR, 0);
            s = t + n;
        }
        T(p->font, BB_BR_NAME_CP, 0, BB_BR_VISUAL, -1, "font");
        T(p->subtitle_preset, BB_BR_NAME_CP, 0, BB_BR_VISUAL, -1, "subtitle_preset");
        T(p->logo_note, BB_BR_NAME_CP, 0, BB_BR_VISUAL, -1, "logo_note");
    }
    if (mask & (1u << BB_BR_PILLARS)) {
        if (p->npillars > BB_BR_PILLARS_MAX) return set_issue(issue, BB_BR_PILLARS, -1, "pillars", BB_BR_TOO_MANY, 0);
        for (i = 0; i < p->npillars; i++) {
            T(p->pillars[i].name, BB_BR_NAME_CP, 1, BB_BR_PILLARS, i, "name");
            if (!num_ok(p->pillars[i].weight, 0, 100)) return set_issue(issue, BB_BR_PILLARS, i, "weight", BB_BR_BAD_NUMBER, 0);
        }
    }
    if (mask & (1u << BB_BR_OFFERS)) {
        if (p->nproducts > BB_BR_PRODUCTS_MAX) return set_issue(issue, BB_BR_OFFERS, -1, "products", BB_BR_TOO_MANY, 0);
        for (i = 0; i < p->nproducts; i++) {
            const bb_br_product *q = &p->products[i];
            if (!in_list(q->kind, k_kinds)) return set_issue(issue, BB_BR_OFFERS, i, "kind", BB_BR_BAD_CHOICE, 0);
            T(q->name, BB_BR_NAME_CP, 1, BB_BR_OFFERS, i, "name");
            T(q->description, BB_BR_TEXT_CP, 0, BB_BR_OFFERS, i, "description");
            T(q->price, BB_BR_NAME_CP, 0, BB_BR_OFFERS, i, "price");
            T(q->cta, BB_BR_NAME_CP, 0, BB_BR_OFFERS, i, "cta");
            if (q->valid_bad || (q->valid_until[0] && !bb_br_date_valid(q->valid_until))) return set_issue(issue, BB_BR_OFFERS, i, "valid_until", BB_BR_BAD_DATE, 0);
        }
    }
    if (mask & (1u << BB_BR_CONSTRAINTS)) {
        if (!num_ok(p->filming_hours_max, 0, 24)) return set_issue(issue, BB_BR_CONSTRAINTS, -1, "filming_hours_max", BB_BR_BAD_NUMBER, 0);
        if (!num_ok(p->travel_days_max, 0, 31)) return set_issue(issue, BB_BR_CONSTRAINTS, -1, "travel_days_max", BB_BR_BAD_NUMBER, 0);
        T(p->blocked_dates, BB_BR_TEXT_CP, 0, BB_BR_CONSTRAINTS, -1, "blocked_dates");
        if (!num_ok(p->budget_amount, 0, 999999999999999LL)) return set_issue(issue, BB_BR_CONSTRAINTS, -1, "budget_amount", BB_BR_BAD_NUMBER, 0);
        if (p->budget_amount[0] && !in_list(p->budget_currency, k_currency))
            return set_issue(issue, BB_BR_CONSTRAINTS, -1, "budget_currency", BB_BR_BAD_CHOICE, 0);
        if (p->budget_amount[0] && !in_list(p->budget_period, k_period))
            return set_issue(issue, BB_BR_CONSTRAINTS, -1, "budget_period", BB_BR_BAD_CHOICE, 0);
        T(p->notes, BB_BR_TEXT_CP, 0, BB_BR_CONSTRAINTS, -1, "notes");
    }
    return 0;
}
#undef T

/* ------------------------------------------------------------------ build */
static void put_str(cJSON *o, const char *k, const char *v) {
    cJSON_DeleteItemFromObjectCaseSensitive(o, k);
    if (v && v[0]) cJSON_AddStringToObject(o, k, v);
}
/* QA-F1: the write path converts only text that is digits within [0, hi] (validated, not atoll); -1 refused, member untouched */
static int put_int(cJSON *o, const char *k, const char *v, long long hi) {
    long long n = 0;
    if (v && v[0] && !bb_br_text_int(v, hi, &n)) return -1;
    cJSON_DeleteItemFromObjectCaseSensitive(o, k);
    if (v && v[0]) cJSON_AddNumberToObject(o, k, (double)n);
    return 0;
}
static void put_list(cJSON *o, const char *k, const char *csv) {
    cJSON *a = NULL;
    const char *t, *s = csv;
    size_t n;
    cJSON_DeleteItemFromObjectCaseSensitive(o, k);
    while ((t = trim_tok(s, &n)) != NULL) {
        char tok[BB_BR_NAME_BUF];
        memcpy(tok, t, n); tok[n] = 0;
        if (!a) a = cJSON_AddArrayToObject(o, k);
        cJSON_AddItemToArray(a, cJSON_CreateString(tok));
        s = t + n;
    }
}
/* the object to rebuild a member on: a copy of base[k] when it is an object, else a new object */
static cJSON *obj_from(const cJSON *base, const char *k) {
    const cJSON *b = base ? cJSON_GetObjectItemCaseSensitive(base, k) : NULL;
    return cJSON_IsObject(b) ? cJSON_Duplicate(b, 1) : cJSON_CreateObject();
}
/* the item to rebuild: a copy of the base item with the same id (unknown keys kept), else a new object; ensures an id */
static cJSON *item_from(const cJSON *base_arr, char id[37]) {
    const cJSON *it;
    if (!id[0]) bb_br_new_id(id);
    if (cJSON_IsArray(base_arr)) cJSON_ArrayForEach(it, base_arr) {
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(it, "id");
        if (cJSON_IsObject(it) && cJSON_IsString(v) && !strcmp(v->valuestring, id)) return cJSON_Duplicate(it, 1);
    }
    return cJSON_CreateObject();
}
/* QA-F2: a rebuilt list section must not start from a stored list whose items lack a valid, unique id (they would be
 * given a new id and lose their unknown members). 1 refused (issue: section, item, "id", BB_BR_BAD_IDENTITY). */
static int base_identity_bad(const cJSON *base, unsigned mask, bb_br_issue *issue) {
    static const struct { int sec; const char *key; } L[] = {
        { BB_BR_GOALS, "goals" }, { BB_BR_AUDIENCE, "audience" }, { BB_BR_PILLARS, "pillars" }, { BB_BR_OFFERS, "products" } };
    size_t k;
    for (k = 0; base && k < sizeof L / sizeof L[0]; k++) {
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(base, L[k].key), *it, *jt;
        int i = 0;
        if (!(mask & (1u << L[k].sec)) || !cJSON_IsArray(a)) continue;
        cJSON_ArrayForEach(it, a) {
            const cJSON *v = cJSON_IsObject(it) ? cJSON_GetObjectItemCaseSensitive(it, "id") : NULL;
            int j = 0, dup = 0;
            if (cJSON_IsString(v) && bb_uuid_valid(v->valuestring))
                cJSON_ArrayForEach(jt, a) {
                    const cJSON *w;
                    if (j++ >= i) break;
                    w = cJSON_IsObject(jt) ? cJSON_GetObjectItemCaseSensitive(jt, "id") : NULL;
                    if (cJSON_IsString(w) && !strcmp(w->valuestring, v->valuestring)) { dup = 1; break; }
                }
            if (!cJSON_IsString(v) || !bb_uuid_valid(v->valuestring) || dup) {
                set_issue(issue, L[k].sec, i, "id", BB_BR_BAD_IDENTITY, 0);
                return 1;
            }
            i++;
        }
    }
    return 0;
}
/* QA-O4: a masked section whose STORED members this editor classifies as unfit (IDENTITY, NUMBER or VALUE: the same
 * classification bb_brand_parse shows read-only) is never rebuilt, so no invalid member can be silently dropped or
 * rewritten by a direct model caller. Other sections are unaffected. 1 refused (issue: section, -1, "stored", why). */
static int base_unfit(const cJSON *base, unsigned mask, bb_br_issue *issue, bbf_error *err) {
    bb_brand_profile *q;
    int s, rc = 0;
    if (!base) return 0;
    q = (bb_brand_profile *)zalloc(sizeof *q);
    if (!q) { bbf_err(err, BBF_E_INTERNAL, "ui", "no memory"); return -1; }
    parse_data(base, q);
    for (s = 0; s < BB_BR_SECTIONS; s++) {
        if (!(mask & (1u << s)) || !q->unfit[s]) continue;
        set_issue(issue, s, -1, "stored",
                  q->unfit_why[s] == BB_BR_UNFIT_IDENTITY ? BB_BR_BAD_IDENTITY
                  : q->unfit_why[s] == BB_BR_UNFIT_NUMBER ? BB_BR_BAD_NUMBER : BB_TEXT_INVALID, 0);
        bbf_err(err, BBF_E_ARG, "ui", "a stored section does not fit this editor");
        rc = 1;
        break;
    }
    bbf_free(q);
    return rc;
}
static void replace(cJSON *d, const char *k, cJSON *v) {
    cJSON_DeleteItemFromObjectCaseSensitive(d, k);
    if (v) cJSON_AddItemToObject(d, k, v);
}

char *bb_brand_build(const char *base_json, const bb_brand_profile *in, unsigned mask, bb_br_issue *issue, bbf_error *err) {
    cJSON *base = base_json ? cJSON_Parse(base_json) : NULL, *d;
    bb_brand_profile *p;
    char *t, *out = NULL;
    int i, numbad = 0;
    if (base_json && !cJSON_IsObject(base)) { cJSON_Delete(base); bbf_err(err, BBF_E_FORMAT, "ui", "brand profile data is not an object"); return NULL; }
    if (bb_brand_validate(in, mask, issue)) { cJSON_Delete(base); bbf_err(err, BBF_E_ARG, "ui", "brand profile field refused"); return NULL; }
    if (base_identity_bad(base, mask, issue)) {   /* QA-F2: never re-identify or drop the members of a stored item */
        cJSON_Delete(base);
        bbf_err(err, BBF_E_ARG, "ui", "a stored item has no valid identity");
        return NULL;
    }
    if (base_unfit(base, mask, issue, err)) { cJSON_Delete(base); return NULL; }   /* QA-O4 */
    p = (bb_brand_profile *)zalloc(sizeof *p);
    if (!p) { cJSON_Delete(base); bbf_err(err, BBF_E_INTERNAL, "ui", "no memory"); return NULL; }
    memcpy(p, in, sizeof *p);   /* ids may be minted on this copy */
    d = base ? cJSON_Duplicate(base, 1) : cJSON_CreateObject();
    if (mask & (1u << BB_BR_PROFILE)) {
        cJSON *ext = obj_from(base, "extensions"), *idn = obj_from(cJSON_GetObjectItemCaseSensitive(base, "extensions"), "identity");
        put_str(d, "summary", p->summary);
        put_str(idn, "tagline", p->tagline);
        put_str(idn, "industry", p->industry);
        put_str(idn, "website", p->website);
        replace(ext, "identity", cJSON_GetArraySize(idn) ? idn : (cJSON_Delete(idn), (cJSON *)NULL));
        replace(d, "extensions", cJSON_GetArraySize(ext) ? ext : (cJSON_Delete(ext), (cJSON *)NULL));
    }
    if (mask & (1u << BB_BR_GOALS)) {
        const cJSON *ba = base ? cJSON_GetObjectItemCaseSensitive(base, "goals") : NULL;
        cJSON *a = cJSON_CreateArray();
        for (i = 0; i < p->ngoals; i++) {
            bb_br_goal *g = &p->goals[i];
            cJSON *it = item_from(ba, g->id);
            put_str(it, "id", g->id); put_str(it, "title", g->title); put_str(it, "kpi", g->kpi);
            put_str(it, "target", g->target); put_str(it, "due", g->due);
            cJSON_AddItemToArray(a, it);
        }
        replace(d, "goals", a);
    }
    if (mask & (1u << BB_BR_AUDIENCE)) {
        const cJSON *ba = base ? cJSON_GetObjectItemCaseSensitive(base, "audience") : NULL;
        cJSON *a = cJSON_CreateArray();
        for (i = 0; i < p->npersonas; i++) {
            bb_br_persona *q = &p->personas[i];
            cJSON *it = item_from(ba, q->id);
            put_str(it, "id", q->id); put_str(it, "name", q->name); put_str(it, "description", q->description);
            put_str(it, "channel", q->channel); put_str(it, "objection", q->objection);
            cJSON_AddItemToArray(a, it);
        }
        replace(d, "audience", a);
    }
    if (mask & (1u << BB_BR_VOICE)) {
        cJSON *o = obj_from(base, "voice");
        put_str(o, "tone", p->tone); put_list(o, "traits", p->traits);
        put_str(o, "sample", p->sample); put_str(o, "prohibited", p->prohibited);
        replace(d, "voice", o);
    }
    if (mask & (1u << BB_BR_VISUAL)) {
        cJSON *o = obj_from(base, "visual_kit");
        put_list(o, "colors", p->colors); put_str(o, "font", p->font);
        put_str(o, "subtitle_preset", p->subtitle_preset); put_str(o, "logo_note", p->logo_note);
        replace(d, "visual_kit", o);
    }
    if (mask & (1u << BB_BR_PILLARS)) {   /* admitted closed shape: exactly id, name, weight */
        cJSON *a = cJSON_CreateArray();
        for (i = 0; i < p->npillars; i++) {
            bb_br_pillar *q = &p->pillars[i];
            cJSON *it = cJSON_CreateObject();
            if (!q->id[0]) bb_br_new_id(q->id);
            cJSON_AddStringToObject(it, "id", q->id);
            cJSON_AddStringToObject(it, "name", q->name);
            if (put_int(it, "weight", q->weight, 100)) numbad = set_issue(issue, BB_BR_PILLARS, i, "weight", BB_BR_BAD_NUMBER, 0);
            cJSON_AddItemToArray(a, it);
        }
        replace(d, "pillars", a);
    }
    if (mask & (1u << BB_BR_OFFERS)) {
        const cJSON *ba = base ? cJSON_GetObjectItemCaseSensitive(base, "products") : NULL;
        cJSON *a = cJSON_CreateArray();
        for (i = 0; i < p->nproducts; i++) {
            bb_br_product *q = &p->products[i];
            cJSON *it = item_from(ba, q->id);
            put_str(it, "id", q->id); put_str(it, "kind", q->kind); put_str(it, "name", q->name);
            put_str(it, "description", q->description); put_str(it, "price", q->price); put_str(it, "cta", q->cta);
            put_str(it, "valid_until", q->valid_until);
            cJSON_AddItemToArray(a, it);
        }
        replace(d, "products", a);
    }
    if (mask & (1u << BB_BR_CONSTRAINTS)) {
        cJSON *o = obj_from(base, "constraints"), *b = obj_from(cJSON_GetObjectItemCaseSensitive(base, "constraints"), "budget");
        if (put_int(o, "filming_hours_max", p->filming_hours_max, 24))
            numbad = set_issue(issue, BB_BR_CONSTRAINTS, -1, "filming_hours_max", BB_BR_BAD_NUMBER, 0);
        if (put_int(o, "travel_days_max", p->travel_days_max, 31))
            numbad = set_issue(issue, BB_BR_CONSTRAINTS, -1, "travel_days_max", BB_BR_BAD_NUMBER, 0);
        put_str(o, "blocked_dates", p->blocked_dates); put_str(o, "notes", p->notes);
        if (put_int(b, "amount", p->budget_amount, BB_BR_INT_MAX))
            numbad = set_issue(issue, BB_BR_CONSTRAINTS, -1, "budget_amount", BB_BR_BAD_NUMBER, 0);
        put_str(b, "currency", p->budget_amount[0] ? p->budget_currency : "");
        put_str(b, "period", p->budget_amount[0] ? p->budget_period : "");
        replace(o, "budget", cJSON_GetArraySize(b) ? b : (cJSON_Delete(b), (cJSON *)NULL));
        replace(d, "constraints", o);
    }
    if (numbad) {   /* unreachable after bb_brand_validate; kept so no unchecked conversion can ever be written */
        cJSON_Delete(d);
        cJSON_Delete(base);
        bbf_free(p);
        bbf_err(err, BBF_E_ARG, "ui", "brand profile number refused");
        return NULL;
    }
    t = cJSON_PrintUnformatted(d);
    if (t) { out = bbf_strdup(t); cJSON_free(t); }
    if (!out) bbf_err(err, BBF_E_INTERNAL, "ui", "no memory");
    cJSON_Delete(d);
    cJSON_Delete(base);
    bbf_free(p);
    return out;
}

/* ------------------------------------------------------------------ derived values */
int bb_brand_pillar_total(const bb_brand_profile *p) {
    int i, t = 0;
    for (i = 0; i < p->npillars; i++) t += bb_brand_pillar_weight(&p->pillars[i]);
    return t;
}
int bb_brand_pillar_weight(const bb_br_pillar *q) {
    long long v = 0;
    return q && bb_br_text_int(q->weight, 100, &v) ? (int)v : 0;
}
const char *bb_brand_unfit_key(int why) {
    return why == BB_BR_UNFIT_IDENTITY ? "brand.unfit_identity" : why == BB_BR_UNFIT_NUMBER ? "brand.unfit_number" : "brand.unfit";
}
int bb_brand_allocation_warning(const bb_brand_profile *p) { return p->npillars > 0 && bb_brand_pillar_total(p) != 100; }
int bb_brand_price_expired(const bb_br_product *pr, const char *today) {
    return pr->valid_until[0] && bb_br_date_valid(pr->valid_until) && today && strcmp(pr->valid_until, today) < 0;
}
int bb_br_new_id(char out[37]) {
    int rc = bbf_uuid_v4(out);
    if (rc != BBF_OK) out[0] = 0;
    return rc;
}
int bb_brand_goal_move(bb_brand_profile *p, int i, int delta) {
    int j = i + delta;
    bb_br_goal t;
    if (i < 0 || i >= p->ngoals || j < 0 || j >= p->ngoals) return 0;
    t = p->goals[i]; p->goals[i] = p->goals[j]; p->goals[j] = t;
    return 1;
}

/* ------------------------------------------------------------------ PRV-R05 editor dates and dirty state */
static void date_to_text(const char *iso, char *text, size_t cap, int *bad, int calendar, int locale, int digits_pref) {
    bb_date_input_format(iso, calendar, locale, digits_pref, text, cap);
    *bad = 0;
}
void bb_brand_dates_to_text(bb_brand_profile *p, int calendar, int locale, int digits_pref) {
    int i;
    for (i = 0; i < p->ngoals; i++)
        date_to_text(p->goals[i].due, p->goals[i].due_text, sizeof p->goals[i].due_text, &p->goals[i].due_bad, calendar, locale, digits_pref);
    for (i = 0; i < p->nproducts; i++)
        date_to_text(p->products[i].valid_until, p->products[i].valid_text, sizeof p->products[i].valid_text, &p->products[i].valid_bad,
                     calendar, locale, digits_pref);
}
static int date_from_text(const char *text, char *iso, size_t cap, int *bad, int calendar) {
    char got[11];
    int rc = bb_date_input_parse(text, calendar, got);
    if (rc == BB_DIN_EMPTY) { iso[0] = 0; *bad = 0; return 0; }
    if (rc == BB_DIN_OK) { bbf_strlcpy(iso, got, cap); *bad = 0; return 0; }
    *bad = rc;   /* the canonical member keeps its last value; validation refuses the section */
    return 1;
}
int bb_brand_dates_from_text(bb_brand_profile *p, int calendar) {
    int i, n = 0;
    for (i = 0; i < p->ngoals; i++) n += date_from_text(p->goals[i].due_text, p->goals[i].due, sizeof p->goals[i].due, &p->goals[i].due_bad, calendar);
    for (i = 0; i < p->nproducts; i++)
        n += date_from_text(p->products[i].valid_text, p->products[i].valid_until, sizeof p->products[i].valid_until, &p->products[i].valid_bad, calendar);
    return n;
}
#define NE(a, b) (strcmp((a), (b)) != 0)
static const char *eff_or(const char *v, const char *dflt) { return v[0] ? v : dflt; }
int bb_brand_section_dirty(const bb_brand_profile *h, const bb_brand_profile *d, int sec) {
    int i;
    if (!h || !d) return 0;
    switch (sec) {
    case BB_BR_PROFILE: return NE(h->summary, d->summary) || NE(h->tagline, d->tagline) || NE(h->industry, d->industry) || NE(h->website, d->website);
    case BB_BR_GOALS:
        if (h->ngoals != d->ngoals) return 1;
        for (i = 0; i < d->ngoals; i++) {
            const bb_br_goal *a = &h->goals[i], *b = &d->goals[i];
            if (NE(a->id, b->id) || NE(a->title, b->title) || NE(a->kpi, b->kpi) || NE(a->target, b->target) || NE(a->due, b->due) || b->due_bad) return 1;
        }
        return 0;
    case BB_BR_AUDIENCE:
        if (h->npersonas != d->npersonas) return 1;
        for (i = 0; i < d->npersonas; i++) {
            const bb_br_persona *a = &h->personas[i], *b = &d->personas[i];
            if (NE(a->id, b->id) || NE(a->name, b->name) || NE(a->description, b->description) || NE(a->channel, b->channel) || NE(a->objection, b->objection))
                return 1;
        }
        return 0;
    case BB_BR_VOICE: return NE(h->tone, d->tone) || NE(h->traits, d->traits) || NE(h->sample, d->sample) || NE(h->prohibited, d->prohibited);
    case BB_BR_VISUAL: return NE(h->colors, d->colors) || NE(h->font, d->font) || NE(h->subtitle_preset, d->subtitle_preset) || NE(h->logo_note, d->logo_note);
    case BB_BR_PILLARS:
        if (h->npillars != d->npillars) return 1;
        for (i = 0; i < d->npillars; i++)
            if (NE(h->pillars[i].id, d->pillars[i].id) || NE(h->pillars[i].name, d->pillars[i].name) || NE(h->pillars[i].weight, d->pillars[i].weight)) return 1;
        return 0;
    case BB_BR_OFFERS:
        if (h->nproducts != d->nproducts) return 1;
        for (i = 0; i < d->nproducts; i++) {
            const bb_br_product *a = &h->products[i], *b = &d->products[i];
            if (NE(a->id, b->id) || NE(a->kind, b->kind) || NE(a->name, b->name) || NE(a->description, b->description) || NE(a->price, b->price) ||
                NE(a->cta, b->cta) || NE(a->valid_until, b->valid_until) || b->valid_bad)
                return 1;
        }
        return 0;
    case BB_BR_CONSTRAINTS:
        if (NE(h->filming_hours_max, d->filming_hours_max) || NE(h->travel_days_max, d->travel_days_max) || NE(h->blocked_dates, d->blocked_dates) ||
            NE(h->budget_amount, d->budget_amount) || NE(h->notes, d->notes))
            return 1;
        /* currency / period are written only with an amount; the editor's selects show IRT / month for an empty value */
        return d->budget_amount[0] && (NE(eff_or(h->budget_currency, "IRT"), eff_or(d->budget_currency, "IRT")) ||
                                       NE(eff_or(h->budget_period, "month"), eff_or(d->budget_period, "month")));
    default: return 0;
    }
}
#undef NE

/* ------------------------------------------------------------------ storage */
static int scope_of(const bb_content_service *s, bbf_scope *sc, bbf_error *err) {
    memset(sc, 0, sizeof *sc);
    if (!s || !s->available || !s->store) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "no open workspace");
    bbf_strlcpy(sc->workspace_id, s->workspace_id, sizeof sc->workspace_id);
    bbf_strlcpy(sc->brand_id, s->brand_id, sizeof sc->brand_id);
    return BBF_OK;
}

int bb_brand_info_load(const bb_content_service *s, bb_brand_info *out, bbf_error *err) {
    bbf_scope sc;
    char *j;
    cJSON *o, *d;
    memset(out, 0, sizeof *out);
    if (scope_of(s, &sc, err)) return err ? err->code : BBF_E_UNAVAILABLE;
    if (!(j = bbf_entity_get_json((bbf_store *)s->store, &sc, "brand", sc.brand_id, err))) return err && err->code ? err->code : BBF_E_IO;
    o = cJSON_Parse(j);
    bbf_free(j);
    d = o ? cJSON_GetObjectItemCaseSensitive(o, "data") : NULL;
    if (!cJSON_IsObject(d)) { cJSON_Delete(o); return bbf_err(err, BBF_E_FORMAT, "ui", "brand envelope"); }
    take(d, "name", out->name, sizeof out->name, BB_BR_NAME_CP);
    take(d, "locale", out->locale, sizeof out->locale, 2);
    {
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(d, "archived_at"), *r = cJSON_GetObjectItemCaseSensitive(o, "rev");
        out->archived = a && !cJSON_IsNull(a);
        long long rv = 0;
        out->rev = cJSON_IsNumber(r) && bb_br_json_int(r->valuedouble, 1, BB_BR_REV_MAX, &rv) ? rv : 0;   /* QA-F1 */
    }
    out->ok = 1;
    cJSON_Delete(o);
    return BBF_OK;
}

int bb_brand_load(const bb_content_service *s, bb_brand_profile *p, bbf_error *err) {
    bbf_scope sc;
    bbf_error e;
    char *j;
    bb_brand_free(p);
    memset(p, 0, sizeof *p);
    if (scope_of(s, &sc, err)) return err ? err->code : BBF_E_UNAVAILABLE;
    memset(&e, 0, sizeof e);
    j = bbf_entity_get_json((bbf_store *)s->store, &sc, "brand_profile", sc.brand_id, &e);
    if (!j) {
        if (e.code == BBF_E_NOT_FOUND) return BBF_OK;   /* no profile yet: the first save creates it */
        if (err) *err = e;
        return e.code ? e.code : BBF_E_IO;
    }
    if (bb_brand_parse(j, p) != 0) { bbf_free(j); return bbf_err(err, BBF_E_FORMAT, "ui", "brand_profile envelope"); }
    bbf_free(j);
    return BBF_OK;
}

int bb_brand_save(const bb_content_service *s, long long base_rev, const char *base_sha, const char *data_json, long long *new_rev,
                  char new_sha[65], char out_op_id[37], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref ref;
    char id[37];
    int rc;
    if (new_rev) *new_rev = 0;
    if (new_sha) new_sha[0] = 0;
    if (out_op_id) out_op_id[0] = 0;
    if (scope_of(s, &sc, err)) return err ? err->code : BBF_E_UNAVAILABLE;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    if (base_rev == 0) rc = bbf_entity_create((bbf_store *)s->store, &sc, "brand_profile", sc.brand_id, data_json, id, &ref, out_op_id, err);
    else rc = bbf_entity_update((bbf_store *)s->store, &sc, "brand_profile", sc.brand_id, base_rev, base_sha, data_json, &ref, out_op_id, err);
    if (rc == BBF_OK) {
        if (new_rev) *new_rev = ref.rev;
        if (new_sha) bbf_strlcpy(new_sha, ref.sha256, 65);
    }
    return rc;
}

char *bb_brand_history_json(const bb_content_service *s, bbf_error *err) {
    bbf_scope sc;
    if (scope_of(s, &sc, err)) return NULL;
    return bbf_entity_history_json((bbf_store *)s->store, &sc, "brand_profile", sc.brand_id, err);
}

int bb_brand_pillar_usage(const bb_content_service *s, const bb_brand_profile *p, int counts[BB_BR_PILLARS_MAX], int *assigned, int *total,
                          bbf_error *err) {
    bbf_scope sc;
    char *j;
    cJSON *a, *it;
    int i;
    memset(counts, 0, sizeof(int) * BB_BR_PILLARS_MAX);
    *assigned = *total = 0;
    if (scope_of(s, &sc, err)) return err ? err->code : BBF_E_UNAVAILABLE;
    if (!(j = bbf_entity_list_json((bbf_store *)s->store, &sc, "content_item", 0, err))) return err && err->code ? err->code : BBF_E_IO;
    a = cJSON_Parse(j);
    bbf_free(j);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return bbf_err(err, BBF_E_FORMAT, "ui", "content list"); }
    cJSON_ArrayForEach(it, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(it, "data"), *pid = d ? cJSON_GetObjectItemCaseSensitive(d, "pillar_id") : NULL;
        const cJSON *st = d ? cJSON_GetObjectItemCaseSensitive(d, "stage") : NULL;
        if (cJSON_IsString(st) && !strcmp(st->valuestring, "archived")) continue;
        (*total)++;
        if (!cJSON_IsString(pid)) continue;
        for (i = 0; i < p->npillars; i++)
            if (!strcmp(p->pillars[i].id, pid->valuestring)) { counts[i]++; (*assigned)++; break; }
    }
    cJSON_Delete(a);
    return BBF_OK;
}
