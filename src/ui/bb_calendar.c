/* PLAN-02 Calendar model (PH03-W03-A; owner: B-UI). See bb_calendar.h. Calls only the admitted native storage contract
 * (bbf_storage_sync.h 1.4.0) on the store and scope of the live REQ-9 context; parses the owned documents with cJSON. */
#include "bb_calendar.h"
#include "bb_services.h"
#include "bb_ui_core.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <stdio.h>
#include <string.h>

static const char *const k_kind[BB_CALK_COUNT] = { "filming", "editing", "approval", "publication", "custom" };
const char *bb_cal_kind_name(int k) { return k >= 0 && k < BB_CALK_COUNT ? k_kind[k] : "custom"; }
int bb_cal_kind_of(const char *n) {
    int i;
    for (i = 0; n && i < BB_CALK_COUNT; i++) if (!strcmp(n, k_kind[i])) return i;
    return BB_CALK_CUSTOM;
}
int bb_cal_kind_creatable(int k) { return k == BB_CALK_FILMING || k == BB_CALK_EDITING || k == BB_CALK_APPROVAL; }

static void cpy(char *d, size_t cap, const char *s) {
    if (!cap) return;
    if (!s) { d[0] = 0; return; }
    bbf_strlcpy(d, s, cap);
}
static const char *jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static long long jll(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0;
}

/* ------------------------------------------------------------------ dates */
static int is_leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
int bb_cal_greg_month_len(int y, int m) {
    static const int ml[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m < 1 || m > 12) return 0;
    return m == 2 && is_leap(y) ? 29 : ml[m - 1];
}
int bb_cal_date_parse(const char *s, int *days) {
    int y, m, d, i;
    if (days) *days = 0;
    if (!s || strlen(s) != 10 || s[4] != '-' || s[7] != '-') return -1;
    for (i = 0; i < 10; i++) if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return -1;
    y = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    m = (s[5] - '0') * 10 + (s[6] - '0');
    d = (s[8] - '0') * 10 + (s[9] - '0');
    if (y < 1 || m < 1 || m > 12 || d < 1 || d > bb_cal_greg_month_len(y, m)) return -1;
    if (days) *days = bb_days_from_civil(y, m, d);
    return 0;
}
void bb_cal_date_fmt(int days, char out[11]) {
    bb_date g = bb_civil_from_days(days);
    if (g.y < 1 || g.y > 9999) { out[0] = 0; return; }
    snprintf(out, 11, "%04d-%02d-%02d", g.y, g.m, g.d);
}
int bb_cal_jalali_month(int jy, int jm, int *first_day, int *length) {
    int gy, gm, gd, ny = jm == 12 ? jy + 1 : jy, nm = jm == 12 ? 1 : jm + 1, a, b;
    *first_day = *length = 0;
    if (jm < 1 || jm > 12 || jy < 1 || jy > 9000) return -1;
    bb_from_jalali(jy, jm, 1, &gy, &gm, &gd);
    if (!gy) return -1;
    a = bb_days_from_civil(gy, gm, gd);
    bb_from_jalali(ny, nm, 1, &gy, &gm, &gd);
    if (!gy) return -1;
    b = bb_days_from_civil(gy, gm, gd);
    if (b - a < 29 || b - a > 31) return -1;
    *first_day = a;
    *length = b - a;
    return 0;
}

/* ------------------------------------------------------------------ parse */
static int local_date(const char *local, int *days) {   /* LocalDateTime "YYYY-MM-DDTHH:MM[:SS]": its date part */
    char d[11];
    if (!local || strlen(local) < 16 || local[10] != 'T') return -1;
    memcpy(d, local, 10);
    d[10] = 0;
    return bb_cal_date_parse(d, days);
}

static int entry_from(const cJSON *env, bb_cal_entry *r) {
    const cJSON *d = cJSON_GetObjectItemCaseSensitive(env, "data"), *l = cJSON_GetObjectItemCaseSensitive(env, "local");
    const cJSON *ad, *dep, *x, *t, *cid;
    const char *id = jstr(env, "id"), *kind;
    char *txt;
    memset(r, 0, sizeof *r);
    if (!id || !bb_uuid_valid(id) || !cJSON_IsObject(d) || !jstr(env, "sha256")) return -1;
    cpy(r->id, sizeof r->id, id);
    r->rev = jll(env, "rev");
    cpy(r->sha256, sizeof r->sha256, jstr(env, "sha256"));
    r->deleted = jstr(env, "deleted_at") != NULL;
    if (cJSON_IsObject(l)) { r->pending_ops = (int)jll(l, "pending_ops"); r->synced_rev = jll(l, "synced_rev"); }
    kind = jstr(d, "kind");
    cpy(r->kind_raw, sizeof r->kind_raw, kind ? kind : "");
    r->kind = bb_cal_kind_of(kind);
    ad = cJSON_GetObjectItemCaseSensitive(d, "all_day");
    r->all_day = cJSON_IsTrue(ad);
    if (r->all_day) {
        const char *sd = jstr(d, "start_date"), *ed = jstr(d, "end_date");
        const cJSON *edn = cJSON_GetObjectItemCaseSensitive(d, "end_date");
        int a, b;
        if (bb_cal_date_parse(sd, &a) == 0) {
            if (ed && bb_cal_date_parse(ed, &b) == 0 && b >= a) { r->dated = 1; r->start_day = a; r->end_day = b; }
            else if (!edn || cJSON_IsNull(edn)) { r->dated = 1; r->start_day = r->end_day = a; }
        }
    } else {
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(d, "start");
        int a;
        if (cJSON_IsObject(st)) {
            cpy(r->local, sizeof r->local, jstr(st, "local"));
            cpy(r->zone, sizeof r->zone, jstr(st, "time_zone"));
            /* the stored local date is the user's intent; shown on that day, never re-resolved to another instant */
            if (local_date(r->local, &a) == 0) { r->dated = 1; r->start_day = r->end_day = a; }
        }
    }
    cid = cJSON_GetObjectItemCaseSensitive(d, "content_id");
    if (cJSON_IsString(cid) && bb_uuid_valid(cid->valuestring)) cpy(r->content_id, sizeof r->content_id, cid->valuestring);
    t = cJSON_GetObjectItemCaseSensitive(d, "title");
    if (cJSON_IsString(t)) {
        r->has_title = 1;
        cpy(r->title, sizeof r->title, t->valuestring);
        if (bb_text_check(r->title, 1, BB_TITLE_MAX_CP, 0, NULL) != BB_TEXT_OK) r->has_title = 2;   /* shown as stored, unfit */
    }
    dep = cJSON_GetObjectItemCaseSensitive(d, "depends_on");
    if (!cJSON_IsArray(dep) || cJSON_GetArraySize(dep) > BB_CAL_DEPS_MAX) r->deps_unfit = 1;
    else
        cJSON_ArrayForEach(x, dep) {
            if (!cJSON_IsString(x) || !bb_uuid_valid(x->valuestring)) { r->deps_unfit = 1; continue; }
            cpy(r->deps[r->ndeps++], 37, x->valuestring);
        }
    r->editable_shape = r->all_day && r->dated && bb_cal_kind_creatable(r->kind) && !strcmp(r->kind_raw, bb_cal_kind_name(r->kind)) &&
                        !r->deps_unfit && r->has_title != 2 && !r->deleted &&
                        (cJSON_IsNull(cid) || cid == NULL || r->content_id[0]);
    txt = cJSON_PrintUnformatted(d);
    if (txt) { r->data_json = bbf_strdup(txt); cJSON_free(txt); }
    return 0;
}

int bb_cal_rows_all(const char *json, bb_cal_entry **out) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    int n = 0, cnt;
    *out = NULL;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cnt = cJSON_GetArraySize(a);
    if (cnt > 0) {
        *out = (bb_cal_entry *)bbf_alloc((size_t)cnt * sizeof **out);
        if (!*out) { cJSON_Delete(a); return -1; }
    }
    cJSON_ArrayForEach(e, a) {
        if (n < cnt && entry_from(e, &(*out)[n]) == 0) n++;
    }
    cJSON_Delete(a);
    return n;
}
void bb_cal_entries_free(bb_cal_entry *e, int n) {
    int i;
    if (!e) return;
    for (i = 0; i < n; i++) bbf_free(e[i].data_json);
    bbf_free(e);
}
int bb_cal_find(const bb_cal_entry *e, int n, const char *id) {
    int i;
    for (i = 0; id && i < n; i++) if (!strcmp(e[i].id, id)) return i;
    return -1;
}

/* ------------------------------------------------------------------ build */
static char *take(cJSON *d, bbf_error *err) {
    char *txt = cJSON_PrintUnformatted(d), *out;
    cJSON_Delete(d);
    if (!txt) { bbf_err(err, BBF_E_INTERNAL, "ui", "calendar entry serialisation"); return NULL; }
    out = bbf_strdup(txt);
    cJSON_free(txt);
    return out;
}
char *bb_cal_build_new(int kind, const char *content_id, const char *title, int start_day, int end_day, const char *const *deps,
                       int ndeps, bbf_error *err) {
    char sd[11], ed[11];
    cJSON *d, *a;
    int i, k;
    if (!bb_cal_kind_creatable(kind)) { bbf_err(err, BBF_E_ARG, "ui", "only filming / editing / approval entries are created here"); return NULL; }
    if (content_id && content_id[0] && !bb_uuid_valid(content_id)) { bbf_err(err, BBF_E_ARG, "ui", "content id is not a Uuid"); return NULL; }
    if (title && title[0]) {
        int w = bb_text_check(title, 1, BB_TITLE_MAX_CP, 0, NULL);
        if (w != BB_TEXT_OK) { bbf_err(err, w == BB_TEXT_INVALID ? BBF_E_FORMAT : BBF_E_ARG, "ui", "title must be 1..500 characters of text"); return NULL; }
    }
    bb_cal_date_fmt(start_day, sd);
    bb_cal_date_fmt(end_day, ed);
    if (!sd[0] || !ed[0] || end_day < start_day || end_day - start_day >= BB_CAL_SPAN_MAX) {
        bbf_err(err, BBF_E_ARG, "ui", "dates must be real days, end on or after start, at most %d days", BB_CAL_SPAN_MAX);
        return NULL;
    }
    if (ndeps < 0 || ndeps > BB_CAL_DEPS_MAX) { bbf_err(err, BBF_E_ARG, "ui", "at most 20 dependencies"); return NULL; }
    for (i = 0; i < ndeps; i++) {
        if (!deps[i] || !bb_uuid_valid(deps[i])) { bbf_err(err, BBF_E_ARG, "ui", "dependency is not a Uuid"); return NULL; }
        for (k = 0; k < i; k++) if (!strcmp(deps[i], deps[k])) { bbf_err(err, BBF_E_ARG, "ui", "dependencies must be unique"); return NULL; }
    }
    d = cJSON_CreateObject();
    if (content_id && content_id[0]) cJSON_AddStringToObject(d, "content_id", content_id);
    else cJSON_AddNullToObject(d, "content_id");
    cJSON_AddStringToObject(d, "kind", bb_cal_kind_name(kind));
    if (title && title[0]) cJSON_AddStringToObject(d, "title", title);
    else cJSON_AddNullToObject(d, "title");
    cJSON_AddTrueToObject(d, "all_day");
    cJSON_AddStringToObject(d, "start_date", sd);
    cJSON_AddStringToObject(d, "end_date", ed);
    a = cJSON_AddArrayToObject(d, "depends_on");
    for (i = 0; i < ndeps; i++) cJSON_AddItemToArray(a, cJSON_CreateString(deps[i]));
    return take(d, err);
}
char *bb_cal_build_move(const bb_cal_entry *e, int new_start, bbf_error *err) {
    char sd[11], ed[11];
    cJSON *d;
    int span;
    if (!e || !e->editable_shape || !e->data_json) {
        bbf_err(err, BBF_E_STATE, "ui", "this entry cannot be moved in this version (timed, publication, custom or unfit data)");
        return NULL;
    }
    span = e->end_day - e->start_day;
    bb_cal_date_fmt(new_start, sd);
    bb_cal_date_fmt(new_start + span, ed);
    if (!sd[0] || !ed[0]) { bbf_err(err, BBF_E_ARG, "ui", "date out of range"); return NULL; }
    d = cJSON_Parse(e->data_json);
    if (!cJSON_IsObject(d)) { cJSON_Delete(d); bbf_err(err, BBF_E_FORMAT, "ui", "stored data is not an object"); return NULL; }
    cJSON_ReplaceItemInObjectCaseSensitive(d, "start_date", cJSON_CreateString(sd));
    if (cJSON_GetObjectItemCaseSensitive(d, "end_date")) cJSON_ReplaceItemInObjectCaseSensitive(d, "end_date", cJSON_CreateString(ed));
    else cJSON_AddStringToObject(d, "end_date", ed);
    return take(d, err);
}

/* ------------------------------------------------------------------ dependencies */
static int comparable(const bb_cal_entry *x) { return !x->deleted && x->all_day && x->dated; }
void bb_cal_dep_check(const bb_cal_entry *e, int n, int idx, int ns, int ne, bb_cal_dep_report *out) {
    int i, k;
    memset(out, 0, sizeof *out);
    out->first_other = -1;
    if (!e || idx < 0 || idx >= n) return;
    if (e[idx].deps_unfit) out->unresolved++;
    for (k = 0; k < e[idx].ndeps; k++) {   /* idx depends on A: idx must not start before A ends */
        int a = bb_cal_find(e, n, e[idx].deps[k]);
        if (a < 0 || a == idx || !comparable(&e[a])) { out->unresolved++; continue; }
        if (ns < e[a].end_day) {
            if (out->first_other < 0) { out->first_other = a; out->first_is_dependent = 0; }
            out->violations++;
        }
    }
    for (i = 0; i < n; i++) {               /* B depends on idx: B must not start before idx ends */
        if (i == idx || e[i].deleted) continue;
        for (k = 0; k < e[i].ndeps; k++)
            if (!strcmp(e[i].deps[k], e[idx].id)) {
                if (!comparable(&e[i])) { out->unresolved++; break; }
                if (e[i].start_day < ne) {
                    if (out->first_other < 0) { out->first_other = i; out->first_is_dependent = 1; }
                    out->violations++;
                }
                break;
            }
    }
}

/* ------------------------------------------------------------------ service */
static int scope_of(const bb_content_service *s, bbf_scope *sc, bbf_error *err) {
    memset(sc, 0, sizeof *sc);
    if (!s || !s->available || !s->store) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "no open workspace");
    cpy(sc->workspace_id, sizeof sc->workspace_id, s->workspace_id);
    cpy(sc->brand_id, sizeof sc->brand_id, s->brand_id);
    return BBF_OK;
}
int bb_cal_authority(const bb_content_service *s, char link_state[24]) {
    bbf_error e;
    int unsettled = 0, conflicts = 0;
    char ls[24];
    memset(&e, 0, sizeof e);
    ls[0] = 0;
    if (link_state) link_state[0] = 0;
    if (!s || !s->available) return BB_CAL_AUTH_UNKNOWN;
    if (bb_content_sync_state(s, ls, &unsettled, &conflicts, &e) != BBF_OK) return BB_CAL_AUTH_UNKNOWN;
    if (link_state) cpy(link_state, 24, ls);
    if (!strcmp(ls, "local")) return BB_CAL_AUTH_LOCAL;
    if (!strcmp(ls, "linked")) return BB_CAL_AUTH_LINKED;
    return BB_CAL_AUTH_UNKNOWN;   /* paused, unlinking, unknown token: fail closed */
}
static int write_gate(const bb_content_service *s, bbf_scope *sc, bbf_error *err) {
    int rc = scope_of(s, sc, err);
    if (rc) return rc;
    if (bb_cal_authority(s, NULL) != BB_CAL_AUTH_LOCAL)
        return bbf_err(err, BBF_E_FORBIDDEN, "ui", "calendar writes need the unlinked local owner (linked authority not integrated)");
    return BBF_OK;
}

char *bb_cal_list_json(const bb_content_service *s, bbf_error *err) {
    bbf_scope sc;
    if (scope_of(s, &sc, err)) return NULL;
    return bbf_entity_list_json((bbf_store *)s->store, &sc, "calendar_entry", 0, err);
}
int bb_cal_sync(const bb_content_service *s, bb_cal_entry *e, int n, int *rt, int *ct, bbf_error *err) {
    bb_cnt_row *rows;
    int i, rc;
    if (rt) *rt = 0;
    if (ct) *ct = 0;
    if (n <= 0) return BBF_OK;
    rows = (bb_cnt_row *)bbf_alloc((size_t)n * sizeof *rows);
    if (!rows) return bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory");
    for (i = 0; i < n; i++) {
        memset(&rows[i], 0, sizeof rows[i]);
        cpy(rows[i].id, sizeof rows[i].id, e[i].id);
        rows[i].rev = e[i].rev;
        rows[i].synced_rev = e[i].synced_rev;
    }
    rc = bb_sync_entities(s, rows, n, NULL, NULL, NULL, err);
    for (i = 0; i < n; i++) {   /* totals of THIS page's entries only (not the scope's content items) */
        e[i].refused = rows[i].refused;
        e[i].conflicts = rows[i].conflicts;
        e[i].blocked = rows[i].blocked;
        cpy(e[i].refused_reason, sizeof e[i].refused_reason, rows[i].refused_reason);
        if (rt && e[i].refused) (*rt)++;
        if (ct && (e[i].conflicts || e[i].blocked)) (*ct)++;
    }
    bbf_free(rows);
    return rc;
}
int bb_cal_create(const bb_content_service *s, const char *data_json, char out_id[37], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref ref;
    char op[37];
    int rc;
    if (out_id) out_id[0] = 0;
    if ((rc = write_gate(s, &sc, err))) return rc;
    if (!data_json) return bbf_err(err, BBF_E_ARG, "ui", "no data");
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_create((bbf_store *)s->store, &sc, "calendar_entry", NULL, data_json, out_id, &ref, op, err);
}
int bb_cal_update(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha, const char *data_json,
                  long long *new_rev, bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref ref;
    char op[37];
    int rc;
    if (new_rev) *new_rev = 0;
    if ((rc = write_gate(s, &sc, err))) return rc;
    if (!bb_uuid_valid(id) || base_rev <= 0 || !base_sha || !base_sha[0] || !data_json)
        return bbf_err(err, BBF_E_ARG, "ui", "an update needs the exact base revision");
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    rc = bbf_entity_update((bbf_store *)s->store, &sc, "calendar_entry", id, (int64_t)base_rev, base_sha, data_json, &ref, op, err);
    if (rc == BBF_OK && new_rev) *new_rev = (long long)ref.rev;
    return rc;
}
int bb_cal_delete(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha, bbf_error *err) {
    bbf_scope sc;
    char op[37];
    int rc;
    if ((rc = write_gate(s, &sc, err))) return rc;
    if (!bb_uuid_valid(id) || base_rev <= 0 || !base_sha || !base_sha[0]) return bbf_err(err, BBF_E_ARG, "ui", "a delete needs the exact base revision");
    return bbf_entity_delete((bbf_store *)s->store, &sc, "calendar_entry", id, (int64_t)base_rev, base_sha, op, err);
}
