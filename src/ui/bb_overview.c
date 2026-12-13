/* PRV-R07 Overview read model and plan-slot projection (see bb_overview.h). Read-only: nothing here writes. */
#include "bb_overview.h"
#include "bb_publish.h"
#include "bb_analytics.h"
#include <cJSON.h>
#include <stdlib.h>
#include <string.h>

static const char *jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static int live_entity(const cJSON *e) {   /* the list envelopes mark a deletion either way */
    return !jstr(e, "deleted_at") && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "deleted")) &&
           cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(e, "data"));
}

int bb_ovw_row_of(const bb_cnt_row *rows, int n, const char *id) {
    int i;
    if (!rows || !id || !id[0]) return -1;
    for (i = 0; i < n; i++) if (!rows[i].deleted && !strcmp(rows[i].id, id)) return i;
    return -1;
}

static int slot_cmp(const void *a, const void *b) {
    const bb_ovw_slot *x = (const bb_ovw_slot *)a, *y = (const bb_ovw_slot *)b;
    if (x->day != y->day) return x->day < y->day ? -1 : 1;
    return strcmp(x->content_id, y->content_id);
}

int bb_ovw_plan_slots(const char *plan_list_json, const bb_cnt_row *board, int nboard, const bb_cal_entry *cal, int ncal,
                      bb_ovw_slot **out, bb_ovw_slot_stats *stats) {
    cJSON *a = plan_list_json ? cJSON_Parse(plan_list_json) : NULL, *e;
    bb_ovw_slot_stats st;
    bb_ovw_slot *s = NULL, *seen = NULL;
    int cap = 0, n = 0, nseen = 0, seen_cap = 0;
    memset(&st, 0, sizeof st);
    if (out) *out = NULL;
    if (stats) memset(stats, 0, sizeof *stats);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        const cJSON *items, *it;
        if (!live_entity(e)) continue;
        st.plans++;
        items = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(e, "data"), "items");
        cJSON_ArrayForEach(it, items) {
            const char *cid = jstr(it, "content_id");
            int day = 0, row, k, dup = 0, covered = 0;
            st.items++;
            if (!cid || !bb_uuid_valid(cid)) { st.missing++; continue; }
            if (bb_cal_date_parse(jstr(it, "slot_date"), &day) != 0) { st.undated++; continue; }
            /* one (content, day) pair is decided once, whichever plan record repeats it: hidden reasons are not
             * counted twice and a slot is never drawn twice */
            for (k = 0; k < nseen && !dup; k++) dup = seen[k].day == day && !strcmp(seen[k].content_id, cid);
            if (dup) { st.duplicate++; continue; }
            if (nseen == seen_cap) {
                int nc = seen_cap ? seen_cap * 2 : 16;
                bb_ovw_slot *t = (bb_ovw_slot *)bbf_alloc(sizeof *t * (size_t)nc);
                if (!t) { bbf_free(seen); bbf_free(s); cJSON_Delete(a); return -1; }
                if (seen) memcpy(t, seen, sizeof *t * (size_t)nseen);
                bbf_free(seen);
                seen = t;
                seen_cap = nc;
            }
            memset(&seen[nseen], 0, sizeof seen[nseen]);
            bbf_strlcpy(seen[nseen].content_id, cid, sizeof seen[nseen].content_id);
            seen[nseen++].day = day;
            if ((row = bb_ovw_row_of(board, nboard, cid)) < 0) { st.missing++; continue; }
            if (bb_stage_of(board[row].stage) == BB_STAGE_ARCHIVED) { st.archived++; continue; }
            for (k = 0; cal && k < ncal && !covered; k++)
                covered = !cal[k].deleted && cal[k].dated && cal[k].kind == BB_CALK_PUBLICATION && !strcmp(cal[k].content_id, cid) &&
                          cal[k].start_day <= day && day <= cal[k].end_day;
            if (covered) { st.covered++; continue; }
            if (n == cap) {
                int nc = cap ? cap * 2 : 16;
                bb_ovw_slot *t = (bb_ovw_slot *)bbf_alloc(sizeof *t * (size_t)nc);
                if (!t) { bbf_free(seen); bbf_free(s); cJSON_Delete(a); return -1; }
                if (s) memcpy(t, s, sizeof *t * (size_t)n);
                bbf_free(s);
                s = t;
                cap = nc;
            }
            memset(&s[n], 0, sizeof s[n]);
            bbf_strlcpy(s[n].content_id, cid, sizeof s[n].content_id);
            bbf_strlcpy(s[n].plan_id, jstr(e, "id") ? jstr(e, "id") : "", sizeof s[n].plan_id);
            s[n].day = day;
            s[n].row = row;
            n++;
        }
    }
    cJSON_Delete(a);
    bbf_free(seen);
    if (n > 1) qsort(s, (size_t)n, sizeof *s, slot_cmp);
    st.projected = n;
    if (stats) *stats = st;
    if (out) *out = s; else bbf_free(s);
    return n;
}

int bb_ovw_pipeline(const bb_cnt_row *rows, int n, int out[BB_OVW_PIPE], int *published, int *archived, int *unknown) {
    int i, live = 0, pub = 0, arc = 0, unk = 0;
    for (i = 0; i < BB_OVW_PIPE; i++) out[i] = 0;
    for (i = 0; rows && i < n; i++) {
        int c;
        if (rows[i].deleted) continue;
        live++;
        c = bb_stage_column(bb_stage_of(rows[i].stage));
        if (c >= 0 && c < BB_OVW_PIPE) out[c]++;
        else if (c == BB_COL_PUBLISHED) pub++;
        else if (c == BB_COL_ARCHIVED) arc++;
        else unk++;
    }
    if (published) *published = pub;
    if (archived) *archived = arc;
    if (unknown) *unknown = unk;
    return live;
}

int bb_ovw_recent(const bb_cnt_row *rows, int n, int *idx, int cap) {
    int i, k = 0;
    for (i = 0; rows && i < n; i++) {
        int st = bb_stage_of(rows[i].stage), j;
        if (rows[i].deleted || st == BB_STAGE_ARCHIVED || st == BB_STAGE_PUBLISHED) continue;
        /* insertion into the newest-first top list */
        for (j = k; j > 0; j--) {
            const bb_cnt_row *p = &rows[idx[j - 1]];
            int c = strcmp(rows[i].updated_at, p->updated_at);
            if (c < 0 || (c == 0 && strcmp(rows[i].id, p->id) < 0)) break;
            if (j < cap) idx[j] = idx[j - 1];
        }
        if (j < cap) { idx[j] = i; if (k < cap) k++; }
    }
    return k;
}

int bb_ovw_attention(const bb_cnt_row *rows, int n, const unsigned char *review_unapproved, int *idx, int cap) {
    int i, k = 0;
    for (i = 0; rows && i < n; i++) {
        int st = bb_stage_of(rows[i].stage);
        if (rows[i].deleted || st == BB_STAGE_ARCHIVED) continue;
        if (!(rows[i].refused || rows[i].conflicts || rows[i].blocked || (review_unapproved && review_unapproved[i]))) continue;
        if (idx && k < cap) idx[k] = i;
        k++;
    }
    return k;
}

static int is_pub_draft(const cJSON *d) {   /* the publishing model's own predicate (bb_publish.c is_pub_doc) */
    const char *k = jstr(d, "doc_kind"), *s = jstr(d, "schema");
    const cJSON *b = cJSON_GetObjectItemCaseSensitive(d, "body");
    const char *pl = cJSON_IsObject(b) ? jstr(b, "platform") : NULL;
    return k && s && pl && !strcmp(k, BB_PUB_DOC_KIND) && !strcmp(s, BB_PUB_SCHEMA) && !strcmp(pl, BB_PUB_PLATFORM);
}
static int is_perf_record(const cJSON *d) {   /* the analytics model's own predicate (bb_analytics.c) */
    const char *k = jstr(d, "doc_kind"), *s = jstr(d, "schema");
    return k && s && !strcmp(k, BB_ANL_DOC_KIND) && !strcmp(s, BB_ANL_SCHEMA) && jstr(d, "content_id");
}

int bb_ovw_docs_count(const char *doc_list_json, const bb_cnt_row *rows, int n, bb_ovw_docs *out) {
    cJSON *a = doc_list_json ? cJSON_Parse(doc_list_json) : NULL, *e;
    unsigned char *seen = NULL;
    memset(out, 0, sizeof *out);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    if (n > 0) { seen = (unsigned char *)bbf_alloc((size_t)n); if (seen) memset(seen, 0, (size_t)n); }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data");
        int row;
        if (!live_entity(e)) continue;
        row = bb_ovw_row_of(rows, n, jstr(d, "content_id"));
        if (row < 0) continue;   /* a document of deleted / foreign content is not counted */
        if (is_pub_draft(d)) {
            out->pub_drafts++;
            if (seen && !(seen[row] & 1)) { seen[row] |= 1; out->pub_contents++; }
        } else if (is_perf_record(d)) {
            out->perf_records++;
            if (seen && !(seen[row] & 2)) { seen[row] |= 2; out->perf_contents++; }
        }
    }
    bbf_free(seen);
    cJSON_Delete(a);
    return 0;
}
