/* PH03-W06-I01 PLAN-03 Plan Builder model + services (bb_plan.h). Every service is one storage call on the open
 * workspace's store and returns its status unchanged; nothing is cached across calls and nothing is retried. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L   /* readlink */
#endif
#include "bb_plan.h"
#include "bb_calendar.h"
#include "bb_ui_core.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_content_batch.h"
#include "../storage/bb_stg_emit.h"   /* BB-SYNC-I01: capability decision of the canonical emission boundary */
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cui/cui_sysdll.h>
#else
#include <unistd.h>
#endif

static void cpy(char *d, size_t cap, const char *s) { if (cap) bbf_strlcpy(d, s ? s : "", cap); }
static const char *jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static long long jll(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0;
}

/* ---------------------------------------------------------------- blocked kinds */
static const char *const BLK[BB_BLK_COUNT] = { "holiday", "day_off", "crew_unavailable", "equipment_unavailable", "travel", "other" };
const char *bb_blk_kind_name(int k) { return k >= 0 && k < BB_BLK_COUNT ? BLK[k] : "other"; }
int bb_blk_kind_of(const char *n) {
    int i;
    for (i = 0; n && i < BB_BLK_COUNT; i++) if (!strcmp(BLK[i], n)) return i;
    return -1;
}
int bb_blk_kind_stored_ok(const char *r) {   /* reader token_pattern ^[a-z][a-z0-9_.]{0,63}$ (ASCII, so bytes == code points) */
    size_t i;
    if (!r || !(r[0] >= 'a' && r[0] <= 'z')) return 0;
    for (i = 1; r[i]; i++) {
        if (i >= BB_BLK_KIND_MAX_CP) return 0;
        if (!((r[i] >= 'a' && r[i] <= 'z') || (r[i] >= '0' && r[i] <= '9') || r[i] == '_' || r[i] == '.')) return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- I03 emission gate (AC-2) */
int bb_semver_parse(const char *v, int out[3]) {
    int k;
    if (!v) return -1;
    for (k = 0; k < 3; k++) {
        long n = 0;
        int d = 0;
        while (*v >= '0' && *v <= '9') { n = n * 10 + (*v - '0'); v++; if (++d > 6) return -1; }
        if (!d) return -1;
        out[k] = (int)n;
        if (k < 2) { if (*v != '.') return -1; v++; }
    }
    return *v ? -1 : 0;
}
int bb_plan_emit_check(const bb_content_service *s, char *advertised, size_t cap, bbf_error *err) {
    char ls[24] = "";
    const char *v;
    int unsettled = 0, conflicts = 0, rc, ok;
    if (advertised && cap) advertised[0] = 0;
    if (!s || !s->available || !s->store) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "no workspace is open");
    if ((rc = bb_content_sync_state(s, ls, &unsettled, &conflicts, err))) return rc;   /* unknown link state: fail closed */
    if (!strcmp(ls, "local")) return BBF_OK;                                          /* never linked: kept on this device */
    /* BB-SYNC-I01 (A-D2): the decision of the canonical emission boundary on capability evidence bound to this
     * workspace's server origin, account and tenant and read in this session; never a setting a caller could write */
    {
        char why[96], ver[24];
        int cs = bb_sync_capability_check((bbf_store *)s->store, BB_PLAN_MEMBERS_SINCE, NULL, NULL, why, ver);
        v = ver;
        if (advertised && cap) cpy(advertised, cap, v);
        ok = cs == BB_EMIT_CAP_COMPATIBLE;
        rc = ok ? BBF_OK
                : bbf_err(err, BBF_E_INCOMPATIBLE, "ui", "plan_schema_unsupported: the linked server's blueberry.domain is %s (%s); plan settings"
                          " need %s (nothing was written or queued)", v[0] ? v : "(unknown)", why[0] ? why : "unknown", BB_PLAN_MEMBERS_SINCE);
    }
    return rc;
}

/* ---------------------------------------------------------------- settings */
static int year_ok(int day) { bb_date d = bb_civil_from_days(day); return d.y >= 2000 && d.y <= 2100; }
int bb_plan_horizon_end(int horizon, int start, int custom_end) {
    if (horizon == BB_HZ_WEEK) return start + 6;
    if (horizon == BB_HZ_30) return start + 29;
    return custom_end;
}
int bb_plan_mask_count(unsigned m) {
    int n = 0, i;
    for (i = 0; i < 7; i++) if (m & (1u << i)) n++;
    return n;
}
int bb_plan_blocked_validate(int start, int end, int kind, const char *note) {
    long cps;
    if (end < start) return BB_PV_RANGE;
    if (end - start + 1 > BB_PLAN_BLOCK_SPAN_MAX) return BB_PV_TOO_LONG;
    if (!year_ok(start) || !year_ok(end)) return BB_PV_YEAR;
    if (kind < 0 || kind >= BB_BLK_COUNT) return BB_PV_KIND;
    if (note && note[0] && bb_text_check(note, 0, BB_PLAN_NOTE_MAX_CP, BB_PLAN_NOTE_BUF, &cps) != BB_TEXT_OK) return BB_PV_NOTE;
    return BB_PV_OK;
}
int bb_plan_validate(const bb_plan_settings *s) {
    if (!s) return BB_PV_RANGE;
    if (s->end < s->start) return BB_PV_RANGE;
    if (s->end - s->start + 1 > BB_PLAN_SPAN_MAX) return BB_PV_TOO_LONG;
    if (!year_ok(s->start) || !year_ok(s->end)) return BB_PV_YEAR;
    if (!(s->days_mask & 0x7Fu)) return BB_PV_NO_DAYS;
    return BB_PV_OK;
}
int bb_plan_blocked_at(const bb_plan_settings *s, int day) {
    int i;
    for (i = 0; s && i < s->nblocked; i++) if (day >= s->blocked[i].start && day <= s->blocked[i].end) return i;
    return -1;
}
int bb_plan_settings_equal(const bb_plan_settings *a, const bb_plan_settings *b) {
    int i;
    if (a->horizon != b->horizon || a->start != b->start || a->end != b->end || (a->days_mask & 0x7Fu) != (b->days_mask & 0x7Fu) ||
        a->nblocked != b->nblocked || strcmp(a->format, b->format))
        return 0;
    for (i = 0; i < a->nblocked; i++) {
        const bb_blocked *x = &a->blocked[i], *y = &b->blocked[i];
        if (x->start != y->start || x->end != y->end || x->kind != y->kind || strcmp(x->kind_raw, y->kind_raw) || strcmp(x->note, y->note)) return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- stored plan */
static const char *const WD[7] = { "mon", "tue", "wed", "thu", "fri", "sat", "sun" };
static void parse_settings(const cJSON *d, bb_plan_head *h) {
    const cJSON *hz = cJSON_GetObjectItemCaseSensitive(d, "horizon"), *bl, *pd, *it;
    bb_plan_settings *s = &h->set;
    int a, b;
    memset(s, 0, sizeof *s);
    s->horizon = BB_HZ_CUSTOM;
    cpy(s->format, sizeof s->format, "reel");
    if (!cJSON_IsObject(hz)) return;
    cpy(h->zone, sizeof h->zone, jstr(hz, "time_zone"));
    if (bb_cal_date_parse(jstr(hz, "start_date"), &a) || bb_cal_date_parse(jstr(hz, "end_date"), &b)) return;
    s->start = a;
    s->end = b;
    s->horizon = b - a == 6 ? BB_HZ_WEEK : b - a == 29 ? BB_HZ_30 : BB_HZ_CUSTOM;
    {   /* the builder's own choice wins when it recorded one (a custom 7-day range stays custom) */
        const char *hk = jstr(d, "horizon_kind");
        if (hk && !strcmp(hk, "custom")) s->horizon = BB_HZ_CUSTOM;
    }
    h->has_settings = 1;
    pd = cJSON_GetObjectItemCaseSensitive(d, "publishing_days");
    cJSON_ArrayForEach(it, pd) {
        int k;
        for (k = 0; k < 7; k++) if (cJSON_IsString(it) && !strcmp(it->valuestring, WD[k])) s->days_mask |= 1u << k;
    }
    if (jstr(d, "item_format")) cpy(s->format, sizeof s->format, jstr(d, "item_format"));
    bl = cJSON_GetObjectItemCaseSensitive(d, "blocked_dates");
    cJSON_ArrayForEach(it, bl) {
        bb_blocked *x;
        int bs, be;
        if (s->nblocked >= BB_PLAN_BLOCKED_MAX) break;
        if (bb_cal_date_parse(jstr(it, "start_date"), &bs)) continue;
        if (bb_cal_date_parse(jstr(it, "end_date"), &be)) be = bs;
        x = &s->blocked[s->nblocked++];
        x->start = bs;
        x->end = be;
        if (!bb_blk_kind_stored_ok(jstr(it, "kind"))) h->blocked_unreadable = 1;   /* shown as "other"; never rewritten */
        cpy(x->kind_raw, sizeof x->kind_raw, jstr(it, "kind"));
        x->kind = bb_blk_kind_of(x->kind_raw);
        cpy(x->note, sizeof x->note, jstr(it, "note"));
    }
}

void bb_plan_head_free(bb_plan_head *h) {
    if (!h) return;
    bbf_free(h->items);
    bbf_free(h->data_json);
    memset(h, 0, sizeof *h);
}

int bb_plan_parse_list(const char *list_json, bb_plan_head *h) {
    cJSON *a = list_json ? cJSON_Parse(list_json) : NULL, *e, *best = NULL;
    const char *best_t = NULL;
    memset(h, 0, sizeof *h);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {   /* the newest live plan of the scope (updated_at, then id for a stable choice) */
        const cJSON *dl = cJSON_GetObjectItemCaseSensitive(e, "deleted");
        const char *t = jstr(e, "updated_at");
        if (cJSON_IsTrue(dl) || !cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(e, "data"))) continue;
        if (!best || (t && best_t && strcmp(t, best_t) > 0) || (t && best_t && !strcmp(t, best_t) && strcmp(jstr(e, "id"), jstr(best, "id")) > 0)) {
            best = e;
            best_t = t;
        }
    }
    if (best) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(best, "data"), *items = cJSON_GetObjectItemCaseSensitive(d, "items"), *it;
        const cJSON *loc = cJSON_GetObjectItemCaseSensitive(best, "local");
        int n = cJSON_GetArraySize(items), k = 0;
        h->present = 1;
        cpy(h->id, sizeof h->id, jstr(best, "id"));
        h->rev = jll(best, "rev");
        cpy(h->sha256, sizeof h->sha256, jstr(best, "sha256"));
        h->pending_ops = (int)jll(loc, "pending_ops");
        h->data_json = cJSON_PrintUnformatted(d);
        parse_settings(d, h);
        if (n > 0) h->items = (bb_plan_entry *)bbf_alloc(sizeof(bb_plan_entry) * (size_t)n);
        cJSON_ArrayForEach(it, items) {
            int sd;
            if (!h->items || k >= n || !jstr(it, "content_id")) continue;
            cpy(h->items[k].content_id, sizeof h->items[k].content_id, jstr(it, "content_id"));
            h->items[k].slot = bb_cal_date_parse(jstr(it, "slot_date"), &sd) ? -1 : sd;
            k++;
        }
        h->nitems = k;
    }
    cJSON_Delete(a);
    if (h->data_json) {   /* cJSON_PrintUnformatted allocates with cJSON's allocator: keep a bbf copy */
        size_t l = strlen(h->data_json);
        char *c = (char *)bbf_alloc(l + 1);
        if (c) memcpy(c, h->data_json, l + 1);
        cJSON_free(h->data_json);
        h->data_json = c;
    }
    return 0;
}

char *bb_plan_build_doc(const char *base, const bb_plan_settings *s, const char *zone, const char *title, bbf_error *err) {
    cJSON *d = base ? cJSON_Parse(base) : cJSON_CreateObject(), *hz, *bl, *pd;
    char a[11], b[11], *t, *out;
    int i;
    if (!cJSON_IsObject(d)) { cJSON_Delete(d); bbf_err(err, BBF_E_FORMAT, "ui", "plan data is not an object"); return NULL; }
    if (!bb_plan_zone_valid(zone)) { cJSON_Delete(d); bbf_err(err, BBF_E_UNAVAILABLE, "ui", "time_zone_unavailable: no validated system time zone"); return NULL; }
    for (i = 0; i < s->nblocked; i++)   /* S-W06-1 (I02): an unknown stored kind is written back verbatim; one that is not a
                                         * schema-valid kind cannot be, so the plan is never rewritten with it changed */
        if (s->blocked[i].kind < 0 && !bb_blk_kind_stored_ok(s->blocked[i].kind_raw)) {
            cJSON_Delete(d);
            bbf_err(err, BBF_E_FORMAT, "ui", "blocked_kind_unreadable: a stored blocked-date type is not a valid type; it is kept as stored");
            return NULL;
        }
    if (title) { cJSON_DeleteItemFromObjectCaseSensitive(d, "title"); cJSON_AddStringToObject(d, "title", title); }
    if (!cJSON_GetObjectItemCaseSensitive(d, "status")) cJSON_AddStringToObject(d, "status", "draft");
    if (!cJSON_GetObjectItemCaseSensitive(d, "items")) cJSON_AddItemToObject(d, "items", cJSON_CreateArray());
    bb_cal_date_fmt(s->start, a);
    bb_cal_date_fmt(s->end, b);
    hz = cJSON_CreateObject();
    cJSON_AddStringToObject(hz, "start_date", a);
    cJSON_AddStringToObject(hz, "end_date", b);
    cJSON_AddStringToObject(hz, "time_zone", zone);
    cJSON_DeleteItemFromObjectCaseSensitive(d, "horizon");
    cJSON_AddItemToObject(d, "horizon", hz);
    cJSON_DeleteItemFromObjectCaseSensitive(d, "horizon_kind");
    cJSON_AddStringToObject(d, "horizon_kind", s->horizon == BB_HZ_WEEK ? "week" : s->horizon == BB_HZ_30 ? "30_days" : "custom");
    cJSON_DeleteItemFromObjectCaseSensitive(d, "cadence");
    {
        cJSON *c = cJSON_CreateObject();
        cJSON_AddNumberToObject(c, "posts_per_week", bb_plan_mask_count(s->days_mask));
        cJSON_AddItemToObject(d, "cadence", c);
    }
    pd = cJSON_CreateArray();
    for (i = 0; i < 7; i++) if (s->days_mask & (1u << i)) cJSON_AddItemToArray(pd, cJSON_CreateString(WD[i]));
    cJSON_DeleteItemFromObjectCaseSensitive(d, "publishing_days");
    cJSON_AddItemToObject(d, "publishing_days", pd);
    cJSON_DeleteItemFromObjectCaseSensitive(d, "item_format");
    cJSON_AddStringToObject(d, "item_format", s->format[0] ? s->format : "reel");
    bl = cJSON_CreateArray();
    for (i = 0; i < s->nblocked; i++) {
        cJSON *x = cJSON_CreateObject();
        bb_cal_date_fmt(s->blocked[i].start, a);
        bb_cal_date_fmt(s->blocked[i].end, b);
        cJSON_AddStringToObject(x, "start_date", a);
        cJSON_AddStringToObject(x, "end_date", b);
        cJSON_AddStringToObject(x, "kind", s->blocked[i].kind >= 0 ? bb_blk_kind_name(s->blocked[i].kind) : s->blocked[i].kind_raw);
        if (s->blocked[i].note[0]) cJSON_AddStringToObject(x, "note", s->blocked[i].note);
        cJSON_AddItemToArray(bl, x);
    }
    cJSON_DeleteItemFromObjectCaseSensitive(d, "blocked_dates");
    cJSON_AddItemToObject(d, "blocked_dates", bl);
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    if (!t) { bbf_err(err, BBF_E_INTERNAL, "ui", "plan document"); return NULL; }
    out = (char *)bbf_alloc(strlen(t) + 1);
    if (out) memcpy(out, t, strlen(t) + 1);
    cJSON_free(t);
    return out;
}

/* ---------------------------------------------------------------- preview rows */
static void trim(const char *s, const char **b, size_t *n) {
    size_t l;
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
    l = strlen(s);
    while (l > 0 && (s[l - 1] == ' ' || s[l - 1] == '\t' || s[l - 1] == '\n' || s[l - 1] == '\r')) l--;
    *b = s;
    *n = l;
}
int bb_title_equal(const char *a, const char *b) {
    const char *x, *y;
    size_t nx, ny, i;
    if (!a || !b) return 0;
    trim(a, &x, &nx);
    trim(b, &y, &ny);
    if (nx != ny || nx == 0) return 0;
    for (i = 0; i < nx; i++) {
        unsigned char c = (unsigned char)x[i], d = (unsigned char)y[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
        if (d >= 'A' && d <= 'Z') d = (unsigned char)(d + 32);
        if (c != d) return 0;
    }
    return 1;
}
static const bb_cnt_row *board_find(const bb_cnt_row *b, int n, const char *id) {
    int i;
    for (i = 0; i < n; i++) if (!strcmp(b[i].id, id)) return &b[i];
    return NULL;
}

int bb_plan_build_rows(const bb_plan_settings *s, const bb_plan_head *h, const bb_cnt_row *board, int nboard, bb_plan_title_fn title_of,
                       void *user, bb_plan_row **out, int *skipped) {
    int cap, n = 0, d, i, sk = 0;
    bb_plan_row *r;
    *out = NULL;
    if (skipped) *skipped = 0;
    if (bb_plan_validate(s) != BB_PV_OK) return 0;
    cap = (s->end - s->start + 1) + (h && h->present ? h->nitems : 0) + 1;
    r = (bb_plan_row *)bbf_alloc(sizeof *r * (size_t)cap);
    if (!r) return -1;
    memset(r, 0, sizeof *r * (size_t)cap);
    for (d = s->start; d <= s->end; d++) {
        int stored = 0, wd = bb_weekday(d), blk = bb_plan_blocked_at(s, d);
        /* stored plan items on this day: unchanged when live on the board, else a conflict with its reason */
        for (i = 0; h && h->present && i < h->nitems; i++) {
            const bb_cnt_row *c;
            bb_plan_row *x;
            if (h->items[i].slot != d || n >= cap) continue;
            stored = 1;
            x = &r[n++];
            x->slot = d;
            x->blk = -1;
            cpy(x->content_id, sizeof x->content_id, h->items[i].content_id);
            c = board_find(board, nboard, h->items[i].content_id);
            if (!c || c->deleted) { x->kind = BB_ROW_CONFLICT; x->reason = BB_RC_MISSING; x->title = NULL; continue; }
            x->rev = c->rev;
            cpy(x->sha256, sizeof x->sha256, c->sha256);
            cpy(x->stage, sizeof x->stage, c->stage);
            x->title = c->title;
            if (blk >= 0) { x->kind = BB_ROW_CONFLICT; x->reason = BB_RC_BLOCKED; x->blk = blk; }
            else { x->kind = BB_ROW_UNCHANGED; x->reason = BB_RC_ON_BOARD; }
        }
        if (stored || !(s->days_mask & (1u << wd))) continue;
        if (blk >= 0) { sk++; continue; }   /* a blocked publishing day never receives a slot */
        if (n >= cap) break;
        {
            bb_plan_row *x = &r[n++];
            const char *t = title_of ? title_of(d, user) : NULL;
            long cps;
            x->slot = d;
            x->blk = -1;
            x->kind = BB_ROW_NEW;
            x->title = t;
            x->selectable = 1;
            x->selected = 1;
            const char *tb;
            size_t tn = 0;
            if (t) trim(t, &tb, &tn);
            if (!t || tn == 0 || bb_text_check(t, 1, BB_TITLE_MAX_CP, BB_TITLE_BUF, &cps) != BB_TEXT_OK) {
                x->kind = BB_ROW_CONFLICT; x->reason = BB_RC_TITLE_INVALID; x->selectable = 0; x->selected = 0;
            } else {
                for (i = 0; i < nboard; i++) {
                    if (board[i].deleted || !bb_title_equal(board[i].title, t)) continue;
                    x->kind = BB_ROW_CONFLICT;   /* never silent: shown, unselected; the user may still add it as a separate item */
                    x->reason = BB_RC_TITLE_DUP;
                    x->selected = 0;
                    cpy(x->content_id, sizeof x->content_id, board[i].id);
                    x->rev = board[i].rev;
                    cpy(x->sha256, sizeof x->sha256, board[i].sha256);
                    cpy(x->stage, sizeof x->stage, board[i].stage);
                    break;
                }
            }
        }
    }
    *out = r;
    if (skipped) *skipped = sk;
    return n;
}

/* ---------------------------------------------------------------- OD-PL-01 system time zone */
static char g_zone_override[BB_PLAN_ZONE_BUF];
static int g_zone_override_set;
void bb_plan_set_zone_override(const char *z) {
    g_zone_override_set = z != NULL;
    cpy(g_zone_override, sizeof g_zone_override, z);
}
int bb_plan_zone_valid(const char *z) {   /* ^(UTC|[A-Z][A-Za-z_]+(/[A-Za-z0-9_+-]+){1,2})$, not Etc/Unknown */
    size_t i, n;
    int parts = 0;
    if (!z || !z[0]) return 0;
    n = strlen(z);
    if (n > 64) return 0;
    if (!strcmp(z, "UTC")) return 1;
    if (!strcmp(z, "Etc/Unknown") || !strcmp(z, "Factory")) return 0;
    if (!(z[0] >= 'A' && z[0] <= 'Z')) return 0;
    for (i = 1; i < n && z[i] != '/'; i++)
        if (!((z[i] >= 'A' && z[i] <= 'Z') || (z[i] >= 'a' && z[i] <= 'z') || z[i] == '_')) return 0;
    while (i < n) {   /* at z[i] == '/' */
        size_t k = ++i;
        if (k >= n) return 0;
        for (; i < n && z[i] != '/'; i++)
            if (!((z[i] >= 'A' && z[i] <= 'Z') || (z[i] >= 'a' && z[i] <= 'z') || (z[i] >= '0' && z[i] <= '9') || z[i] == '_' || z[i] == '+' || z[i] == '-'))
                return 0;
        if (i == k) return 0;
        parts++;
    }
    return parts >= 1 && parts <= 2;
}

#if defined(_WIN32)
typedef unsigned short bb_uchar;
typedef int32_t (*ucal_win_fn)(const bb_uchar *winid, int32_t len, const char *region, bb_uchar *id, int32_t cap, int *status);
typedef int32_t (*ucal_def_fn)(bb_uchar *result, int32_t cap, int *status);
static int from_u16(const bb_uchar *u, int32_t n, char out[BB_PLAN_ZONE_BUF]) {
    int32_t i;
    if (n <= 0 || n >= BB_PLAN_ZONE_BUF) return 0;
    for (i = 0; i < n; i++) { if (u[i] == 0 || u[i] > 127) return 0; out[i] = (char)u[i]; }
    out[n] = 0;
    return 1;
}
static int win_zone(char out[BB_PLAN_ZONE_BUF], char why[32]) {
    HMODULE icu = cui_win32_load_system_dll(L"icu.dll");          /* Windows 10 1903+: the combined ICU */
    ucal_win_fn win;
    ucal_def_fn def;
    DYNAMIC_TIME_ZONE_INFORMATION tz;
    bb_uchar buf[BB_PLAN_ZONE_BUF];
    int status = 0;
    int32_t n;
    if (!icu) icu = cui_win32_load_system_dll(L"icuin.dll");     /* Windows 10 1703..1809 */
    if (!icu) { cpy(why, 32, "no_icu"); return BBF_E_UNAVAILABLE; }
    win = (ucal_win_fn)(void (*)(void))GetProcAddress(icu, "ucal_getTimeZoneIDForWindowsID");
    def = (ucal_def_fn)(void (*)(void))GetProcAddress(icu, "ucal_getDefaultTimeZone");
    memset(&tz, 0, sizeof tz);
    if (GetDynamicTimeZoneInformation(&tz) == TIME_ZONE_ID_INVALID) { cpy(why, 32, "unknown"); return BBF_E_UNAVAILABLE; }
    if (tz.DynamicDaylightTimeDisabled) { cpy(why, 32, "dst_disabled"); return BBF_E_UNAVAILABLE; }   /* rules != IANA: ambiguous */
    if (win && tz.TimeZoneKeyName[0]) {   /* the system setting (Windows key) mapped by the system ICU, region "001" */
        status = 0;
        n = win((const bb_uchar *)tz.TimeZoneKeyName, -1, "001", buf, BB_PLAN_ZONE_BUF - 1, &status);
        if (status <= 0 && n > 0 && from_u16(buf, n, out) && bb_plan_zone_valid(out)) return BBF_OK;
    }
    if (def) {   /* ICU's own default: on Windows it is derived from the same system setting */
        status = 0;
        n = def(buf, BB_PLAN_ZONE_BUF - 1, &status);
        if (status <= 0 && n > 0 && from_u16(buf, n, out) && bb_plan_zone_valid(out)) return BBF_OK;
    }
    out[0] = 0;
    cpy(why, 32, win || def ? "unmapped" : "no_icu");
    return BBF_E_UNAVAILABLE;
}
#else
static int posix_zone(char out[BB_PLAN_ZONE_BUF], char why[32]) {
    const char *tz = getenv("TZ");
    char link[512];
    ssize_t n;
    if (tz && tz[0] == ':') tz++;
    if (tz && tz[0]) {
        cpy(out, BB_PLAN_ZONE_BUF, tz);
        if (bb_plan_zone_valid(out)) return BBF_OK;
        out[0] = 0;
        cpy(why, 32, "invalid");
        return BBF_E_UNAVAILABLE;   /* a TZ that is not an IANA id (e.g. "EST5EDT" rules) is never guessed */
    }
    n = readlink("/etc/localtime", link, sizeof link - 1);
    if (n > 0) {
        const char *p;
        link[n] = 0;
        p = strstr(link, "zoneinfo/");
        if (p) {
            cpy(out, BB_PLAN_ZONE_BUF, p + 9);
            if (bb_plan_zone_valid(out)) return BBF_OK;
        }
    }
    out[0] = 0;
    cpy(why, 32, "unknown");
    return BBF_E_UNAVAILABLE;
}
#endif
int bb_plan_system_zone(char out[BB_PLAN_ZONE_BUF], char why[32]) {
    out[0] = 0;
    why[0] = 0;
    if (g_zone_override_set) {
        cpy(out, BB_PLAN_ZONE_BUF, g_zone_override);
        if (bb_plan_zone_valid(out)) return BBF_OK;
        out[0] = 0;
        cpy(why, 32, "invalid");
        return BBF_E_UNAVAILABLE;
    }
#if defined(_WIN32)
    return win_zone(out, why);
#else
    return posix_zone(out, why);
#endif
}

/* ---------------------------------------------------------------- services */
static int scope(const bb_content_service *s, bbf_scope *sc, bbf_error *err) {
    if (!s || !s->available || !s->store) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "no workspace is open");
    memset(sc, 0, sizeof *sc);
    bbf_strlcpy(sc->workspace_id, s->workspace_id, sizeof sc->workspace_id);
    bbf_strlcpy(sc->brand_id, s->brand_id, sizeof sc->brand_id);
    return BBF_OK;
}
char *bb_plan_list_json(const bb_content_service *s, bbf_error *err) {
    bbf_scope sc;
    if (scope(s, &sc, err)) return NULL;
    return bbf_entity_list_json((bbf_store *)s->store, &sc, "plan", 0, err);
}
int bb_plan_save(const bb_content_service *s, const bb_plan_head *h, const char *doc, char out_id[37], long long *new_rev, char new_sha[65],
                 bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref r;
    char op[37];
    int rc;
    if (out_id) out_id[0] = 0;
    if ((rc = scope(s, &sc, err))) return rc;
    if ((rc = bb_plan_emit_check(s, NULL, 0, err))) return rc;   /* I03 AC-2: never queue members the server cannot read */
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    if (h && h->present) {
        rc = bbf_entity_update((bbf_store *)s->store, &sc, "plan", h->id, h->rev, h->sha256, doc, &r, op, err);
        if (!rc && out_id) cpy(out_id, 37, h->id);
    } else {
        char id[37];
        rc = bbf_entity_create((bbf_store *)s->store, &sc, "plan", NULL, doc, id, &r, op, err);
        if (!rc && out_id) cpy(out_id, 37, id);
    }
    if (!rc) {
        if (new_rev) *new_rev = r.rev;
        if (new_sha) cpy(new_sha, 65, r.sha256);
    }
    return rc;
}
int bb_plan_approval(const bb_content_service *s, const char *plan_id, bb_plan_approval_view *v, bbf_error *err) {
    bbf_scope sc;
    char *j;
    cJSON *o, *as, *it;
    int rc;
    memset(v, 0, sizeof *v);
    if ((rc = scope(s, &sc, err))) { v->rc = rc; return rc; }
    j = bbf_plan_approval_state_json((bbf_store *)s->store, &sc, plan_id, err);
    o = j ? cJSON_Parse(j) : NULL;
    bbf_free(j);
    if (!o) { v->rc = err && err->code ? err->code : BBF_E_FORMAT; return v->rc; }
    v->loaded = 1;
    v->effective = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "effective"));
    v->linked = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "linked"));
    as = cJSON_GetObjectItemCaseSensitive(o, "approvals");
    cJSON_ArrayForEach(it, as) {
        const char *st = jstr(it, "state");
        if (st && !strcmp(st, "effective") && !v->effective_id[0]) cpy(v->effective_id, sizeof v->effective_id, jstr(it, "id"));
        if (v->n >= 4) continue;
        cpy(v->a[v->n].id, sizeof v->a[v->n].id, jstr(it, "id"));
        cpy(v->a[v->n].approver, sizeof v->a[v->n].approver, jstr(it, "approver"));
        cpy(v->a[v->n].state, sizeof v->a[v->n].state, st);
        cpy(v->a[v->n].granted_at, sizeof v->a[v->n].granted_at, jstr(it, "granted_at"));
        v->a[v->n].rev = jll(cJSON_GetObjectItemCaseSensitive(it, "bound"), "rev");
        v->n++;
    }
    cJSON_Delete(o);
    return BBF_OK;
}
int bb_plan_approve_head(const bb_content_service *s, const char *plan_id, long long rev, const char *sha, const char *approver,
                         char out_id[37], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref r;
    int rc;
    if (out_id) out_id[0] = 0;
    if ((rc = scope(s, &sc, err))) return rc;
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    r.rev = rev;
    cpy(r.sha256, sizeof r.sha256, sha);
    return bbf_plan_approve((bbf_store *)s->store, &sc, plan_id, &r, approver, out_id, err);
}

int bb_plan_snapshot_load(const bb_content_service *s, bb_plan_snapshot *x, bbf_error *err) {
    bbf_scope sc;
    char *j, *ci = NULL, *pl = NULL;
    cJSON *o;
    int rc, n;
    memset(x, 0, sizeof *x);
    if ((rc = scope(s, &sc, err))) return rc;
    j = bbf_board_snapshot_json((bbf_store *)s->store, &sc, err);
    if (!j) return err && err->code ? err->code : BBF_E_DB;
    o = cJSON_Parse(j);
    bbf_free(j);
    if (o) {
        const char *dg = jstr(o, "board_digest");
        if (dg && strlen(dg) == 64) cpy(x->digest, sizeof x->digest, dg);
        x->heads = jll(o, "heads");
        ci = cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(o, "content_items"));
        pl = cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(o, "plans"));
        cJSON_Delete(o);
    }
    rc = BBF_OK;
    if (!x->digest[0] || !ci || !pl) rc = bbf_err(err, BBF_E_FORMAT, "ui", "board snapshot");
    if (!rc) {
        n = bb_cnt_rows_all(ci, &x->board);
        if (n < 0) rc = bbf_err(err, BBF_E_FORMAT, "ui", "board snapshot rows");
        else x->nboard = n;
    }
    if (!rc && bb_plan_parse_list(pl, &x->head) != 0) rc = bbf_err(err, BBF_E_FORMAT, "ui", "board snapshot plans");
    if (ci) cJSON_free(ci);
    if (pl) cJSON_free(pl);
    if (rc) bb_plan_snapshot_free(x);
    return rc;
}
void bb_plan_snapshot_free(bb_plan_snapshot *x) {
    if (!x) return;
    bbf_free(x->board);
    bb_plan_head_free(&x->head);
    memset(x, 0, sizeof *x);
}

int bb_plan_apply(const bb_content_service *s, const bb_plan_apply_in *in, char (*out_ids)[37], int *ncreated, int64_t *failed_index,
                  char out_plan_id[37], long long *plan_rev, bbf_error *err) {
    bbf_scope sc;
    bbf_content_batch b;
    bbf_content_batch_result res;
    bbf_rev_ref base;
    const char **data = NULL, **dates = NULL;
    char **owned = NULL, (*dbuf)[11] = NULL;
    bbf_batch_expect *x = NULL;
    int i, n = 0, nsel, nx = 0, rc;
    if (ncreated) *ncreated = 0;
    if (failed_index) *failed_index = -1;
    if (out_plan_id) out_plan_id[0] = 0;
    if (plan_rev) *plan_rev = 0;
    if ((rc = scope(s, &sc, err))) return rc;
    if ((rc = bb_plan_emit_check(s, NULL, 0, err))) return rc;   /* I03 AC-2: refused before any write, nothing queued */
    for (i = 0; i < in->nrows; i++) if (in->rows[i].selectable && in->rows[i].selected) n++;
    if (n < 1) return bbf_err(err, BBF_E_ARG, "ui", "batch_invalid: nothing is selected");
    if (n > BB_PLAN_APPLY_MAX) return bbf_err(err, BBF_E_ARG, "ui", "batch_invalid: at most %d items per application", BB_PLAN_APPLY_MAX);
    nsel = n;
    data = (const char **)bbf_alloc(sizeof *data * (size_t)n);
    owned = (char **)bbf_alloc(sizeof *owned * (size_t)n);
    if (owned) memset(owned, 0, sizeof *owned * (size_t)n);
    dates = (const char **)bbf_alloc(sizeof *dates * (size_t)n);
    dbuf = (char (*)[11])bbf_alloc(sizeof *dbuf * (size_t)n);
    x = (bbf_batch_expect *)bbf_alloc(sizeof *x * (size_t)(in->nrows + in->nboard + 1));
    if (!data || !owned || !dates || !dbuf || !x) { rc = bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory"); goto done; }
    /* I02: the board digest of the preview snapshot is the guarantee (every content_item and plan head of the scope, and
     * their count, recomputed by storage under the write lock); the per-row heads below stay as diagnostics that name the
     * exact record that changed. Nothing is truncated: a board past the bound is refused as a whole. */
    if (!in->board_digest || !in->board_digest[0]) { rc = bbf_err(err, BBF_E_ARG, "ui", "batch_invalid: the preview has no board digest"); goto done; }
    if (in->nboard > BB_PLAN_BOARD_MAX) {
        rc = bbf_err(err, BBF_E_STATE, "ui", "board_too_large: %d board records; a plan application is limited to %d", in->nboard, BB_PLAN_BOARD_MAX);
        goto done;
    }
    for (i = 0; i < in->nrows; i++) {
        const bb_plan_row *r = &in->rows[i];
        if (!r->content_id[0] || r->rev <= 0) continue;
        x[nx].kind = "content_item"; x[nx].id = r->content_id; x[nx].rev = r->rev; x[nx].sha256 = r->sha256; nx++;
    }
    {
        int nrowx = nx;   /* board ids are unique: only the row heads can repeat one */
        for (i = 0; i < in->nboard; i++) {
            int k, dup = 0;
            if (in->board[i].deleted || in->board[i].rev <= 0) continue;
            for (k = 0; k < nrowx && !dup; k++) dup = !strcmp(x[k].id, in->board[i].id);
            if (dup) continue;
            x[nx].kind = "content_item"; x[nx].id = in->board[i].id; x[nx].rev = in->board[i].rev; x[nx].sha256 = in->board[i].sha256; nx++;
        }
    }
    for (i = 0, n = 0; i < in->nrows; i++) {
        const bb_plan_row *r = &in->rows[i];
        cJSON *d;
        char *t;
        if (!(r->selectable && r->selected)) continue;
        d = cJSON_CreateObject();
        cJSON_AddStringToObject(d, "title", r->title ? r->title : "");
        cJSON_AddStringToObject(d, "stage", "draft");
        cJSON_AddStringToObject(d, "format", in->format && in->format[0] ? in->format : "reel");
        t = cJSON_PrintUnformatted(d);
        cJSON_Delete(d);
        if (!t) { rc = bbf_err(err, BBF_E_INTERNAL, "ui", "item document"); goto done; }
        owned[n] = t;
        data[n] = t;
        bb_cal_date_fmt(r->slot, dbuf[n]);
        dates[n] = dbuf[n];
        n++;
    }
    BBF_STRUCT_INIT_HEADER(b, bbf_content_batch, 1);
    BBF_STRUCT_INIT_HEADER(res, bbf_content_batch_result, 1);
    BBF_STRUCT_INIT_HEADER(base, bbf_rev_ref, 1);
    b.n = (size_t)n;
    b.data_json = data;
    b.slot_dates = dates;
    b.to_stage = "planned";   /* OD-CD-02 B: draft + the planned transition, never a direct planned create */
    b.nexpect = (size_t)nx;
    b.expect = x;
    if (in->head && in->head->present) {
        base.rev = in->head->rev;
        cpy(base.sha256, sizeof base.sha256, in->head->sha256);
        b.plan_id = in->head->id;
        b.plan_base = &base;
    }
    b.plan_data_json = in->doc;
    b.plan_approval_id = in->approval_id && in->approval_id[0] ? in->approval_id : NULL;
    b.board_digest = in->board_digest;
    rc = bbf_content_create_staged_batch((bbf_store *)s->store, &sc, &b, out_ids, &res, err);
    if (failed_index) *failed_index = res.failed_index;
    if (!rc) {
        if (ncreated) *ncreated = (int)res.created;
        if (out_plan_id) cpy(out_plan_id, 37, res.plan_id);
        if (plan_rev) *plan_rev = res.plan_ref.rev;
    }
done:
    for (i = 0; owned && i < nsel; i++) if (owned[i]) cJSON_free(owned[i]);
    bbf_free(owned);
    bbf_free(data);
    bbf_free(dates);
    bbf_free(dbuf);
    bbf_free(x);
    return rc;
}
