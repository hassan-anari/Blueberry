/* Content Workspace model (PH03-W01; owner: B-UI). See bb_content.h. Calls only the admitted native storage contract
 * (bbf_storage_sync.h 1.4.0) on the store and scope of the live REQ-9 context; parses the owned documents with cJSON
 * (unknown keys ignored, missing values reported). Nothing here opens a database or keeps content across scopes. */
#include "bb_content.h"
#include "bb_services.h"
#include "bbf/bbf_storage_sync.h"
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

static void cpy(char *d, size_t cap, const char *s) { if (cap) snprintf(d, cap, "%s", s ? s : ""); }
static const char *jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static long long jll(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0;
}
static size_t cp_len(const char *s) {   /* UTF-8 code points */
    size_t n = 0;
    for (; s && *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++;
    return n;
}

static int row_from(const cJSON *e, bb_cnt_row *r) {
    const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *l = cJSON_GetObjectItemCaseSensitive(e, "local");
    const char *id = jstr(e, "id");
    memset(r, 0, sizeof *r);
    if (!id || !cJSON_IsObject(d) || !jstr(e, "sha256")) return -1;
    cpy(r->id, sizeof r->id, id);
    cpy(r->title, sizeof r->title, jstr(d, "title"));
    cpy(r->stage, sizeof r->stage, jstr(d, "stage"));
    cpy(r->format, sizeof r->format, jstr(d, "format"));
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
        if (cJSON_IsObject(l)) out->pending_ops = (int)jll(l, "pending_ops");
        for (f = 0; f < BB_BRIEF_FIELDS; f++) cpy(out->text[f], sizeof out->text[f], jstr(d, k_brief[f]));
        cpy(out->format, sizeof out->format, jstr(d, "format"));
        refs = cJSON_GetObjectItemCaseSensitive(d, "references");
        out->refs = cJSON_IsArray(refs) ? cJSON_GetArraySize(refs) : 0;
        txt = cJSON_PrintUnformatted(d);
        if (txt) { out->data_json = bbf_strdup(txt); cJSON_free(txt); }
    }
    cJSON_Delete(a);
    return 0;
}

char *bb_brief_build(const char *base, const char *content_id, char text[BB_BRIEF_FIELDS][BB_BRIEF_TEXT_MAX], bbf_error *err) {
    cJSON *d = base ? cJSON_Parse(base) : cJSON_CreateObject();
    char *txt, *out;
    int f;
    if (!d || !cJSON_IsObject(d)) { cJSON_Delete(d); bbf_err(err, BBF_E_FORMAT, "ui", "brief data is not an object"); return NULL; }
    if (!bb_uuid_valid(content_id)) { cJSON_Delete(d); bbf_err(err, BBF_E_ARG, "ui", "invalid content id"); return NULL; }
    /* content_id is immutable (merge.v1): kept as stored; set only on a new brief */
    if (!cJSON_GetObjectItemCaseSensitive(d, "content_id")) cJSON_AddStringToObject(d, "content_id", content_id);
    for (f = 0; f < BB_BRIEF_FIELDS; f++) {
        if (cp_len(text[f]) > 2000) { cJSON_Delete(d); bbf_err(err, BBF_E_ARG, "ui", "%s longer than 2000 characters", k_brief[f]); return NULL; }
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

int bb_hist_rows(const char *json, bb_hist_row *out, int cap) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    int n = 0;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        bb_hist_row *h;
        const cJSON *ch = cJSON_GetObjectItemCaseSensitive(e, "changed_fields"), *c;
        size_t k = 0;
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
    if (!title || !title[0] || cp_len(title) > 500) return bbf_err(err, BBF_E_ARG, "ui", "title must be 1..500 characters");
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
