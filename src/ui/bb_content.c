/* Content Workspace model (PH03-W01; owner: B-UI). See bb_content.h. Calls only the admitted native storage contract
 * (bbf_storage_sync.h 1.4.0) on the store and scope of the live REQ-9 context; parses the owned documents with cJSON
 * (unknown keys ignored, missing values reported). Nothing here opens a database or keeps content across scopes. */
#include "bb_content.h"
#include "bb_services.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include <stdlib.h>
#include <cJSON.h>
#include <stdio.h>
#include <string.h>

static const char *const k_stage[BB_STAGE_COUNT] = { "draft", "planned", "scripting", "pre_production", "filming", "editing",
                                                     "post_production", "review", "approved", "scheduled", "published", "archived" };
static const int k_col[BB_STAGE_COUNT] = { BB_COL_IDEAS, BB_COL_IDEAS, BB_COL_SCRIPTING, BB_COL_SCRIPTING, BB_COL_FILMING,
                                           BB_COL_EDITING, BB_COL_EDITING, BB_COL_APPROVAL, BB_COL_APPROVAL, BB_COL_SCHEDULED,
                                           BB_COL_PUBLISHED, BB_COL_ARCHIVED };
static const char *const k_brief[BB_BRIEF_FIELDS] = { "topic", "goal", "audience", "hook", "cta" };

const char *bb_stage_name(int s) { return s >= 0 && s < BB_STAGE_COUNT ? k_stage[s] : ""; }
int bb_stage_of(const char *n) {
    int i;
    for (i = 0; n && i < BB_STAGE_COUNT; i++) if (!strcmp(n, k_stage[i])) return i;
    return BB_STAGE_UNKNOWN;
}
int bb_stage_column(int s) { return s >= 0 && s < BB_STAGE_COUNT ? k_col[s] : BB_COL_UNKNOWN; }
const char *bb_brief_key(int f) { return f >= 0 && f < BB_BRIEF_FIELDS ? k_brief[f] : ""; }

int bb_uuid_valid(const char *s) {
    int i, nz = 0;
    if (!s || strlen(s) != 36) return 0;
    for (i = 0; i < 36; i++) {
        char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (c != '-') return 0; continue; }
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
        if (c != '0') nz = 1;
    }
    return nz;   /* the nil UUID is never an entity id */
}

static void cpy(char *d, size_t cap, const char *s) { if (cap) bbf_strlcpy(d, s ? s : "", cap); }
static const char *jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static long long jll(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0;
}
long bb_utf8_cps(const char *s) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    long n = 0;
    while (*p) {
        unsigned c = *p, cp;
        int k, i;
        if (c < 0x80) { p++; n++; continue; }
        if (c >= 0xC2 && c <= 0xDF) { k = 1; cp = c & 0x1F; }
        else if (c >= 0xE0 && c <= 0xEF) { k = 2; cp = c & 0x0F; }
        else if (c >= 0xF0 && c <= 0xF4) { k = 3; cp = c & 0x07; }
        else return -1;                                           /* continuation byte, overlong lead, > U+10FFFF lead */
        for (i = 1; i <= k; i++) {
            if ((p[i] & 0xC0) != 0x80) return -1;
            cp = (cp << 6) | (p[i] & 0x3F);
        }
        if ((k == 2 && cp < 0x800) || (k == 3 && (cp < 0x10000 || cp > 0x10FFFF))) return -1;   /* overlong / range */
        if (cp >= 0xD800 && cp <= 0xDFFF) return -1;                /* UTF-16 surrogates are not characters */
        p += k + 1;
        n++;
    }
    return n;
}

int bb_text_check(const char *s, size_t min_cp, size_t max_cp, size_t cap, long *cps_out) {
    long n = bb_utf8_cps(s);
    if (cps_out) *cps_out = n;
    if (n < 0) return BB_TEXT_INVALID;
    if (cap && strlen(s) + 1 >= cap) return BB_TEXT_TOO_LONG;   /* the buffer is full: the input may have been cut */
    if ((size_t)n > max_cp) return BB_TEXT_TOO_LONG;
    if ((size_t)n < min_cp) return BB_TEXT_EMPTY;
    return BB_TEXT_OK;
}
/* display copy that never splits a code point (used only for values that cannot be held: shown, never written) */
static void cpy_disp(char *d, size_t cap, const char *s) {
    size_t n;
    if (!cap) return;
    s = s ? s : "";
    n = strlen(s);
    if (n < cap) { memcpy(d, s, n + 1); return; }
    n = cap > 4 ? cap - 4 : 0;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    memcpy(d, s, n);
    memcpy(d + n, "\xE2\x80\xA6", 4);   /* "..." marks a display cut */
    if (n + 4 > cap - 1) d[cap - 1] = 0;
}

static int row_from(const cJSON *e, bb_cnt_row *r) {
    const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *l = cJSON_GetObjectItemCaseSensitive(e, "local");
    const char *id = jstr(e, "id");
    memset(r, 0, sizeof *r);
    if (!id || !cJSON_IsObject(d) || !jstr(e, "sha256")) return -1;
    cpy(r->id, sizeof r->id, id);
    {
        const char *t = jstr(d, "title");
        r->title_ok = t && bb_text_check(t, 1, BB_TITLE_MAX_CP, 0, NULL) == BB_TEXT_OK;
        cpy_disp(r->title, sizeof r->title, t);
    }
    cpy(r->stage, sizeof r->stage, jstr(d, "stage"));
    cpy(r->format, sizeof r->format, jstr(d, "format"));
    {   /* PH03-W04-I01: card metadata (first tag, tag count) */
        const cJSON *tg = cJSON_GetObjectItemCaseSensitive(d, "tags");
        if (cJSON_IsArray(tg)) {
            r->ntags = cJSON_GetArraySize(tg);
            if (r->ntags > 0 && cJSON_IsString(cJSON_GetArrayItem(tg, 0))) cpy_disp(r->tag, sizeof r->tag, cJSON_GetArrayItem(tg, 0)->valuestring);
        }
    }
    r->rev = jll(e, "rev");
    cpy(r->sha256, sizeof r->sha256, jstr(e, "sha256"));
    cpy(r->updated_at, sizeof r->updated_at, jstr(e, "updated_at"));
    cpy(r->brand_id, sizeof r->brand_id, jstr(e, "brand_id"));
    r->deleted = jstr(e, "deleted_at") != NULL;
    if (cJSON_IsObject(l)) { r->pending_ops = (int)jll(l, "pending_ops"); r->synced_rev = jll(l, "synced_rev"); }
    return 0;
}

int bb_cnt_parse(const char *json, bb_cnt_row *out) {
    cJSON *e = json ? cJSON_Parse(json) : NULL;
    int rc = e && cJSON_IsObject(e) ? row_from(e, out) : -1;
    cJSON_Delete(e);
    return rc;
}

int bb_cnt_rows_all(const char *json, bb_cnt_row **out) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    int n = 0, cnt;
    *out = NULL;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cnt = cJSON_GetArraySize(a);
    if (cnt > 0) {
        *out = (bb_cnt_row *)bbf_alloc((size_t)cnt * sizeof **out);
        if (!*out) { cJSON_Delete(a); return -1; }
    }
    cJSON_ArrayForEach(e, a) {
        if (n < cnt && row_from(e, &(*out)[n]) == 0) n++;
    }
    cJSON_Delete(a);
    return n;
}

int bb_cnt_rows(const char *json, bb_cnt_row *out, int cap) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    int n = 0;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        if (n >= cap) break;
        if (row_from(e, &out[n]) == 0) n++;
    }
    cJSON_Delete(a);
    return n;
}

void bb_brief_free(bb_brief *b) {
    if (b && b->data_json) { bbf_free(b->data_json); b->data_json = NULL; }
}

int bb_brief_find(const char *json, const char *content_id, bb_brief *out) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    memset(out, 0, sizeof *out);
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *l = cJSON_GetObjectItemCaseSensitive(e, "local");
        const cJSON *refs;
        char *txt;
        int f;
        if (!cJSON_IsObject(d) || jstr(e, "deleted_at")) continue;
        if (!jstr(d, "content_id") || strcmp(jstr(d, "content_id"), content_id)) continue;
        out->live_count++;
        if (out->present) continue;   /* the first (oldest) live brief is shown; > 1 is reported as a conflict */
        out->present = 1;
        cpy(out->id, sizeof out->id, jstr(e, "id"));
        out->rev = jll(e, "rev");
        cpy(out->sha256, sizeof out->sha256, jstr(e, "sha256"));
        if (cJSON_IsObject(l)) { out->pending_ops = (int)jll(l, "pending_ops"); out->synced_rev = jll(l, "synced_rev"); }
        for (f = 0; f < BB_BRIEF_FIELDS; f++) {
            const cJSON *m = cJSON_GetObjectItemCaseSensitive(d, k_brief[f]);
            if (!m) { out->text[f][0] = 0; continue; }
            if (!cJSON_IsString(m) || bb_text_check(m->valuestring, 0, BB_SHORT_MAX_CP, 0, NULL) != BB_TEXT_OK) out->unfit = 1;
            cpy_disp(out->text[f], sizeof out->text[f], cJSON_IsString(m) ? m->valuestring : "");
        }
        cpy(out->format, sizeof out->format, jstr(d, "format"));
        refs = cJSON_GetObjectItemCaseSensitive(d, "references");
        out->refs = cJSON_IsArray(refs) ? cJSON_GetArraySize(refs) : 0;
        txt = cJSON_PrintUnformatted(d);
        if (txt) { out->data_json = bbf_strdup(txt); cJSON_free(txt); }
    }
    cJSON_Delete(a);
    return 0;
}

char *bb_brief_build(const char *base, const char *content_id, char text[BB_BRIEF_FIELDS][BB_BRIEF_TEXT_MAX],
                     char orig[BB_BRIEF_FIELDS][BB_BRIEF_TEXT_MAX], int *bad_field, int *why, bbf_error *err) {
    cJSON *d = base ? cJSON_Parse(base) : cJSON_CreateObject();
    char *txt, *out;
    int f;
    if (bad_field) *bad_field = -1;
    if (why) *why = BB_TEXT_OK;
    if (!d || !cJSON_IsObject(d)) { cJSON_Delete(d); bbf_err(err, BBF_E_FORMAT, "ui", "brief data is not an object"); return NULL; }
    if (!bb_uuid_valid(content_id)) { cJSON_Delete(d); bbf_err(err, BBF_E_ARG, "ui", "invalid content id"); return NULL; }
    /* content_id is immutable (merge.v1): kept as stored; set only on a new brief */
    if (!cJSON_GetObjectItemCaseSensitive(d, "content_id")) cJSON_AddStringToObject(d, "content_id", content_id);
    for (f = 0; f < BB_BRIEF_FIELDS; f++) {
        int w;
        if (orig && !strcmp(text[f], orig[f])) continue;   /* untouched: the stored member stays byte for byte */
        if (!orig && !text[f][0]) continue;
        w = text[f][0] ? bb_text_check(text[f], 0, BB_SHORT_MAX_CP, BB_BRIEF_TEXT_MAX, NULL) : BB_TEXT_OK;
        if (w != BB_TEXT_OK) {
            cJSON_Delete(d);
            if (bad_field) *bad_field = f;
            if (why) *why = w;
            bbf_err(err, w == BB_TEXT_INVALID ? BBF_E_FORMAT : BBF_E_ARG, "ui", "brief.%s: %s", k_brief[f],
                    w == BB_TEXT_INVALID ? "not valid UTF-8 text" : "longer than 2000 characters");
            return NULL;
        }
        cJSON_DeleteItemFromObjectCaseSensitive(d, k_brief[f]);
        if (text[f][0]) cJSON_AddStringToObject(d, k_brief[f], text[f]);
    }
    txt = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    if (!txt) { bbf_err(err, BBF_E_INTERNAL, "ui", "brief serialisation"); return NULL; }
    out = bbf_strdup(txt);
    cJSON_free(txt);
    return out;
}

int bb_hist_rows(const char *json, bb_hist_row *out, int cap) { return bb_hist_rows_total(json, out, cap, NULL); }

int bb_hist_rows_total(const char *json, bb_hist_row *out, int cap, int *total) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    int n = 0, all, skip, i = 0;
    if (total) *total = 0;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    all = cJSON_GetArraySize(a);
    if (total) *total = all;
    skip = all > cap ? all - cap : 0;   /* history is ordered by rev: keep the newest cap (the head is the last) */
    cJSON_ArrayForEach(e, a) {
        bb_hist_row *h;
        const cJSON *ch = cJSON_GetObjectItemCaseSensitive(e, "changed_fields"), *c;
        size_t k = 0;
        if (i++ < skip) continue;
        if (n >= cap) break;
        h = &out[n++];
        memset(h, 0, sizeof *h);
        h->rev = jll(e, "rev");
        cpy(h->sha256, sizeof h->sha256, jstr(e, "sha256"));
        cpy(h->op, sizeof h->op, jstr(e, "op"));
        cpy(h->origin, sizeof h->origin, jstr(e, "origin"));
        cpy(h->created_at, sizeof h->created_at, jstr(e, "created_at"));
        h->on_head = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "on_head"));
        h->deleted = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "deleted"));
        h->purged = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "payload_purged"));
        h->parent_rev = jll(e, "parent_rev");
        cpy(h->parent_sha, sizeof h->parent_sha, jstr(e, "parent_sha256"));
        if (cJSON_IsArray(ch))
            cJSON_ArrayForEach(c, ch) {
                if (!cJSON_IsString(c)) continue;
                k += (size_t)snprintf(h->changed + k, k < sizeof h->changed ? sizeof h->changed - k : 0, "%s%s", k ? ", " : "",
                                      c->valuestring[0] == '/' ? c->valuestring + 1 : c->valuestring);
                if (k >= sizeof h->changed) break;
            }
    }
    cJSON_Delete(a);
    return n;
}

/* ------------------------------------------------------------------ service on the live context */
static bb_content_service g_svc;
static const char *g_fixture;
void bb_content_set_fixture_label(const char *label) { g_fixture = label; }

const bb_content_service *bb_content_svc(void) {
    const bbf_ui_context *c = bb_services_context();
    bb_content_service *s = &g_svc;
    memset(s, 0, sizeof *s);
    s->fixture = g_fixture;
    if (!c) { s->reason_key = "cnt.not_connected"; return s; }
    if (!c->workspace) { s->reason_key = "cnt.no_workspace"; return s; }
    if (!c->scope.brand_id[0]) { s->reason_key = "cnt.no_brand"; return s; }
    s->available = 1;
    s->store = c->workspace;
    cpy(s->workspace_id, sizeof s->workspace_id, c->scope.workspace_id);
    cpy(s->brand_id, sizeof s->brand_id, c->scope.brand_id);
    return s;
}

static int scope_of(const bb_content_service *s, bbf_scope *sc, bbf_error *err) {
    memset(sc, 0, sizeof *sc);
    if (!s || !s->available || !s->store) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "no open workspace");
    cpy(sc->workspace_id, sizeof sc->workspace_id, s->workspace_id);
    cpy(sc->brand_id, sizeof sc->brand_id, s->brand_id);
    return BBF_OK;
}

char *bb_content_list_json(const bb_content_service *s, bbf_error *err) {
    bbf_scope sc;
    if (scope_of(s, &sc, err)) return NULL;
    return bbf_entity_list_json((bbf_store *)s->store, &sc, "content_item", 0, err);
}
char *bb_brief_list_json(const bb_content_service *s, bbf_error *err) {
    bbf_scope sc;
    if (scope_of(s, &sc, err)) return NULL;
    return bbf_entity_list_json((bbf_store *)s->store, &sc, "brief", 0, err);
}
char *bb_content_get_json(const bb_content_service *s, const char *id, bbf_error *err) {
    bbf_scope sc;
    if (scope_of(s, &sc, err)) return NULL;
    if (!bb_uuid_valid(id)) { bbf_err(err, BBF_E_ARG, "ui", "not a canonical content id"); return NULL; }
    return bbf_entity_get_json((bbf_store *)s->store, &sc, "content_item", id, err);
}
char *bb_content_history_json(const bb_content_service *s, const char *kind, const char *id, bbf_error *err) {
    bbf_scope sc;
    if (scope_of(s, &sc, err)) return NULL;
    return bbf_entity_history_json((bbf_store *)s->store, &sc, kind, id, err);
}

int bb_content_create(const bb_content_service *s, const char *title, char out_id[37], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref ref;
    char op[37];
    cJSON *d;
    char *txt;
    int rc;
    if (out_id) out_id[0] = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    switch (bb_text_check(title ? title : "", 1, BB_TITLE_MAX_CP, 0, NULL)) {
    case BB_TEXT_OK: break;
    case BB_TEXT_INVALID: return bbf_err(err, BBF_E_FORMAT, "ui", "title is not valid UTF-8 text");
    default: return bbf_err(err, BBF_E_ARG, "ui", "title must be 1..500 characters");
    }
    d = cJSON_CreateObject();
    cJSON_AddStringToObject(d, "title", title);
    cJSON_AddStringToObject(d, "stage", "draft");   /* ContentStage initial state (state-machines.v1 content_stage) */
    txt = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    if (!txt) return bbf_err(err, BBF_E_INTERNAL, "ui", "content serialisation");
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    rc = bbf_entity_create((bbf_store *)s->store, &sc, "content_item", NULL, txt, out_id, &ref, op, err);
    cJSON_free(txt);
    return rc;
}

int bb_brief_save(const bb_content_service *s, const char *content_id, const char *brief_id, long long base_rev,
                  const char *base_sha256, const char *data_json, long long *new_rev, char new_sha[65], char out_op_id[37],
                  bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref ref;
    char nid[37];
    int rc;
    if (new_rev) *new_rev = 0;
    if (new_sha) new_sha[0] = 0;
    if (out_op_id) out_op_id[0] = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    if (!bb_uuid_valid(content_id)) return bbf_err(err, BBF_E_ARG, "ui", "invalid content id");
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    if (base_rev <= 0)
        rc = bbf_entity_create((bbf_store *)s->store, &sc, "brief", NULL, data_json, nid, &ref, out_op_id, err);
    else {
        if (!bb_uuid_valid(brief_id) || !base_sha256 || !base_sha256[0]) return bbf_err(err, BBF_E_ARG, "ui", "no base revision");
        rc = bbf_entity_update((bbf_store *)s->store, &sc, "brief", brief_id, (int64_t)base_rev, base_sha256, data_json, &ref,
                               out_op_id, err);
    }
    if (rc == BBF_OK) {
        if (new_rev) *new_rev = (long long)ref.rev;
        if (new_sha) cpy(new_sha, 65, ref.sha256);
    }
    return rc;
}

int bb_content_sync_state(const bb_content_service *s, char link_state[24], int *unsettled, int *conflicts, bbf_error *err) {
    bbf_scope sc;
    char *j;
    cJSON *d, *ob;
    int rc;
    link_state[0] = 0;
    *unsettled = *conflicts = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    if (!(j = bbf_sync_state_json((bbf_store *)s->store, err))) return err && err->code ? err->code : BBF_E_IO;
    d = cJSON_Parse(j);
    bbf_free(j);
    if (!d || !cJSON_IsObject(d)) { cJSON_Delete(d); return bbf_err(err, BBF_E_FORMAT, "ui", "sync state"); }
    cpy(link_state, 24, jstr(d, "link_state"));
    ob = cJSON_GetObjectItemCaseSensitive(d, "outbox");
    if (cJSON_IsObject(ob)) {
        *unsettled = (int)(jll(ob, "pending") + jll(ob, "in_flight") + jll(ob, "retry_wait") + jll(ob, "unknown"));
        *conflicts = (int)jll(ob, "conflict");
    }
    cJSON_Delete(d);
    return BBF_OK;
}

/* ------------------------------------------------------------------ per-entity sync outcomes (outbox) */
static int superseded(const char *why) {   /* bookkeeping of a resolution, not a refusal the user must see */
    return why && (!strncmp(why, "obsoleted", 9) || !strncmp(why, "resolved", 8) || !strncmp(why, "reconciled", 10));
}
static void reason_of(const char *why, char *out, size_t cap) {
    const char *r = why ? why : "";
    if (!strncmp(r, "rejected: ", 10)) r += 10;
    else if (!strncmp(r, "rejected", 8)) r = "";
    cpy(out, cap, r);
}
typedef struct sync_hit { char id[37]; long long rev; int refused, conflicts, blocked; char reason[96]; } sync_hit;
/* one pass over the outbox: calls back for every unsettled outcome (failed-not-superseded, conflict, blocked) */
static int outbox_scan(const bb_content_service *s, sync_hit **hits, int *nhits, bbf_error *err) {
    bbf_scope sc;
    char *j;
    cJSON *a, *op;
    int rc, n = 0, cap = 0;
    *hits = NULL;
    *nhits = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    if (!(j = bbf_outbox_list_json((bbf_store *)s->store, &sc, err))) return err && err->code ? err->code : BBF_E_IO;
    a = cJSON_Parse(j);
    bbf_free(j);
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return bbf_err(err, BBF_E_FORMAT, "ui", "outbox list"); }
    cJSON_ArrayForEach(op, a) {
        const char *st = jstr(op, "state"), *id = jstr(op, "entity_id"), *why = jstr(op, "last_error");
        int f = 0, c = 0, b = 0, k;
        if (!st || !id) continue;
        if (!strcmp(st, "failed") && !superseded(why)) f = 1;
        else if (!strcmp(st, "conflict")) c = 1;
        else if (!strcmp(st, "blocked") && !superseded(why)) b = 1;
        else continue;
        for (k = 0; k < n && strcmp((*hits)[k].id, id); k++) {}
        if (k == n) {
            if (n == cap) {
                sync_hit *nh = (sync_hit *)bbf_alloc((size_t)(cap ? cap * 2 : 16) * sizeof *nh);
                if (!nh) { cJSON_Delete(a); bbf_free(*hits); *hits = NULL; return bbf_err(err, BBF_E_INTERNAL, "ui", "outbox scan: out of memory"); }
                if (n) memcpy(nh, *hits, (size_t)n * sizeof *nh);
                bbf_free(*hits);
                *hits = nh;
                cap = cap ? cap * 2 : 16;
            }
            memset(&(*hits)[n], 0, sizeof **hits);
            cpy((*hits)[n].id, sizeof (*hits)[n].id, id);
            n++;
        }
        /* only the outcome of the newest revision that has one counts per entity (seq order: later replaces earlier) */
        if (jll(op, "rev") >= (*hits)[k].rev) {
            (*hits)[k].rev = jll(op, "rev");
            (*hits)[k].refused = f;
            (*hits)[k].conflicts = c;
            (*hits)[k].blocked = b;
            if (f || b) reason_of(why, (*hits)[k].reason, sizeof (*hits)[k].reason);
            else (*hits)[k].reason[0] = 0;
        }
    }
    cJSON_Delete(a);
    *nhits = n;
    return BBF_OK;
}

int bb_sync_entities(const bb_content_service *s, bb_cnt_row *rows, int n, int *rt, int *ct, int *bt, bbf_error *err) {
    sync_hit *h = NULL;
    int nh = 0, rc, i, k;
    if (rt) *rt = 0;
    if (ct) *ct = 0;
    if (bt) *bt = 0;
    for (i = 0; i < n; i++) { rows[i].refused = rows[i].conflicts = rows[i].blocked = 0; rows[i].refused_reason[0] = 0; }
    if ((rc = outbox_scan(s, &h, &nh, err))) return rc;
    for (k = 0; k < nh; k++) {
        int shown = 1;
        for (i = 0; i < n; i++)
            if (!strcmp(rows[i].id, h[k].id)) {
                if (h[k].rev <= rows[i].synced_rev) { shown = 0; break; }   /* a later revision reached the server */
                rows[i].refused = h[k].refused;
                rows[i].conflicts = h[k].conflicts;
                rows[i].blocked = h[k].blocked;
                cpy(rows[i].refused_reason, sizeof rows[i].refused_reason, h[k].reason);
                break;
            }
        if (!shown) continue;
        if (rt && h[k].refused) (*rt)++;
        if (ct && h[k].conflicts) (*ct)++;
        if (bt && h[k].blocked) (*bt)++;
    }
    bbf_free(h);
    return BBF_OK;
}

int bb_sync_brief(const bb_content_service *s, bb_brief *b, bbf_error *err) {
    sync_hit *h = NULL;
    int nh = 0, rc, k;
    b->refused = b->conflicts = b->blocked = 0;
    b->refused_reason[0] = 0;
    if (!b->present) return BBF_OK;
    if ((rc = outbox_scan(s, &h, &nh, err))) return rc;
    for (k = 0; k < nh; k++)
        if (!strcmp(h[k].id, b->id) && h[k].rev > b->synced_rev) {
            b->refused = h[k].refused;
            b->conflicts = h[k].conflicts;
            b->blocked = h[k].blocked;
            cpy(b->refused_reason, sizeof b->refused_reason, h[k].reason);
        }
    bbf_free(h);
    return BBF_OK;
}
