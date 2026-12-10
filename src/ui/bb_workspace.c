/* Workspace / brand / account / sync services for the UI (owner: B-UI). See bb_workspace.h.
 * Product binding: the identity of the open workspace comes from the live REQ-9 context (bbf_store_id of
 * context->workspace and context->scope.brand_id). Since native contract 1.4.0 (owner decisions OD-6/OD-8) the
 * operations are the root's bbf_ui_context.workspace_ops / account_ops, read only when the context's size covers them;
 * an older root (or a run without them) still reports unavailable with the reason. The UI never opens databases and
 * builds no second storage path. */
#include "bb_workspace.h"
#include "bb_services.h"
#include "bbf/bbf_storage_ext.h"
#include <cJSON.h>
#include <stdio.h>
#include <string.h>

static const bb_ws_service *g_ws_fx;
static const bb_account_service *g_acct_fx;
static bb_ws_service g_ws_live;
static bb_account_service g_acct_live;

void bb_services_set_ws(const bb_ws_service *ws, const bb_account_service *acct) {
    g_ws_fx = ws;
    g_acct_fx = acct;
}

static void cpy(char *dst, size_t cap, const char *src) {
    if (!cap) return;
    snprintf(dst, cap, "%s", src ? src : "");
}

const bb_ws_service *bb_services_ws(void) {
    const bbf_ui_context *c = bb_services_context();
    bb_ws_service *w = &g_ws_live;
    if (g_ws_fx) return g_ws_fx;
    memset(w, 0, sizeof *w);
    w->why_key = c ? "ws.ops_not_in_contract" : "ws.not_connected";
    if (c && c->workspace) {
        const char *id = bbf_store_id(c->workspace);
        cpy(w->open_ws, sizeof w->open_ws, id);
        cpy(w->open_brand, sizeof w->open_brand, c->scope.brand_id);
    }
    /* 1.4.0 OD-6 (REQ-B-A-01/02): the root's workspace operations, read only when the context's size covers them */
    if (c && BBF_STRUCT_HAS(c, bbf_ui_context, workspace_ops) && c->workspace_ops && c->workspace_ops->abi == 1 &&
        BBF_STRUCT_HAS(c->workspace_ops, bbf_ui_workspace_ops, brand_create)) {
        const bbf_ui_workspace_ops *o = c->workspace_ops;
        w->user = o->user;
        w->why_key = NULL;
        w->list_json = o->list_json;
        w->create = o->create;
        w->open = o->open;
        w->brands_json = o->brands_json;
        w->brand_create = o->brand_create;
        w->close = o->close;                     /* F-INT-02: OD-6 close and last selection are bound too */
        w->last_selection = o->last_selection;
    }
    return w;
}

const bb_account_service *bb_services_account(void) {
    bb_account_service *a = &g_acct_live;
    if (g_acct_fx) return g_acct_fx;
    memset(a, 0, sizeof *a);
    a->why_key = "acct.not_in_build";   /* the root provides no account operations in this run */
    {   /* 1.4.0 OD-8 (REQ-B-A-03): the root's account/session/sync operations (state() also advances the engine) */
        const bbf_ui_context *c = bb_services_context();
        if (c && BBF_STRUCT_HAS(c, bbf_ui_context, account_ops) && c->account_ops && c->account_ops->abi == 1 &&
            BBF_STRUCT_HAS(c->account_ops, bbf_ui_account_ops, sync_json)) {
            const bbf_ui_account_ops *o = c->account_ops;
            a->user = o->user;
            a->why_key = NULL;
            a->state = o->state;
            a->current_json = o->current_json;
            a->sign_in = o->sign_in;
            a->sign_out = o->sign_out;
            a->recover = o->recover;
            a->sync_json = o->sync_json;
            a->register_account = o->register_account;   /* F-INT-02: OD-8 registration is bound */
            /* OD-10 (native contract 1.5.0, P03-D-24): each appended member is read only when the root's size covers it
             * (exact per-member size negotiation); a 1.4.0 root (BBF_UI_ACCOUNT_OPS_V1_SIZE 72) has none of them and the
             * UI shows the online actions as unavailable (sync.online_unavailable) without calling anything */
            if (BBF_STRUCT_HAS(o, bbf_ui_account_ops, verify_email)) a->verify_email = o->verify_email;
            if (BBF_STRUCT_HAS(o, bbf_ui_account_ops, link_workspace)) a->link_workspace = o->link_workspace;
            if (BBF_STRUCT_HAS(o, bbf_ui_account_ops, sync_now)) a->sync_now = o->sync_now;
            if (BBF_STRUCT_HAS(o, bbf_ui_account_ops, set_live)) a->set_live = o->set_live;
            if (BBF_STRUCT_HAS(o, bbf_ui_account_ops, export_start)) a->export_start = o->export_start;
            if (BBF_STRUCT_HAS(o, bbf_ui_account_ops, status_json)) a->status_json = o->status_json;
        }
    }
    return a;
}

static const char *jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}
static int jint(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valueint : 0;
}

int bb_ws_rows(const char *json, bb_ws_row *out, int cap) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *it;
    int n = 0;
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(it, a) {
        bb_ws_row *r;
        if (!cJSON_IsObject(it) || strlen(jstr(it, "id")) != 36) continue;   /* malformed rows are not shown */
        if (n >= cap) break;
        r = &out[n++];
        memset(r, 0, sizeof *r);
        cpy(r->id, sizeof r->id, jstr(it, "id"));
        cpy(r->name, sizeof r->name, jstr(it, "name"));
        cpy(r->state, sizeof r->state, *jstr(it, "state") ? jstr(it, "state") : "ok");
        cpy(r->kind, sizeof r->kind, strcmp(jstr(it, "kind"), "online") ? "local" : "online");
        cpy(r->account_id, sizeof r->account_id, jstr(it, "account_id"));
    }
    cJSON_Delete(a);
    return n;
}

int bb_brand_rows(const char *json, bb_brand_row *out, int cap) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *it;
    int n = 0;
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(it, a) {
        bb_brand_row *r;
        if (!cJSON_IsObject(it) || strlen(jstr(it, "id")) != 36) continue;
        if (n >= cap) break;
        r = &out[n++];
        memset(r, 0, sizeof *r);
        cpy(r->id, sizeof r->id, jstr(it, "id"));
        cpy(r->name, sizeof r->name, jstr(it, "name"));
        cpy(r->locale, sizeof r->locale, jstr(it, "locale"));
    }
    cJSON_Delete(a);
    return n;
}

int bb_account_parse(const char *json, bb_account_info *out) {
    cJSON *o = json ? cJSON_Parse(json) : NULL;
    memset(out, 0, sizeof *out);
    if (!cJSON_IsObject(o) || !*jstr(o, "account_id")) { cJSON_Delete(o); return BBF_E_FORMAT; }
    cpy(out->account_id, sizeof out->account_id, jstr(o, "account_id"));
    cpy(out->email, sizeof out->email, jstr(o, "email"));
    cpy(out->display_name, sizeof out->display_name, jstr(o, "display_name"));
    cpy(out->server, sizeof out->server, jstr(o, "server"));
    cJSON_Delete(o);
    return BBF_OK;
}

int bb_sync_parse(const char *json, bb_sync_info *out) {
    static const char *const states[] = { "local_only", "idle", "pending", "syncing", "conflict", "paused", "error" };
    cJSON *o = json ? cJSON_Parse(json) : NULL;
    size_t i;
    int known = 0;
    memset(out, 0, sizeof *out);
    if (!cJSON_IsObject(o)) { cJSON_Delete(o); return BBF_E_FORMAT; }
    cpy(out->mode, sizeof out->mode, strcmp(jstr(o, "mode"), "online") ? "local" : "online");
    for (i = 0; i < sizeof states / sizeof states[0]; i++) if (!strcmp(jstr(o, "state"), states[i])) known = 1;
    cpy(out->state, sizeof out->state, known ? jstr(o, "state") : "error");   /* an unknown state is never "synced" */
    out->pending_ops = jint(o, "pending_ops");
    out->conflicts = jint(o, "conflicts");
    cpy(out->last_sync, sizeof out->last_sync, jstr(o, "last_sync"));
    cJSON_Delete(o);
    return BBF_OK;
}

int bb_origin_valid(const char *o) {
    const char *h, *p;
    size_t hl;
    int loop = 0;
    if (!o) return 0;
    if (!strncmp(o, "https://", 8)) h = o + 8;
    else if (!strncmp(o, "http://", 7)) { h = o + 7; loop = 1; }
    else return 0;
    for (p = h; *p && *p != ':'; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '.' || *p == '-')) return 0;
    hl = (size_t)(p - h);
    if (hl == 0 || hl > 253 || h[0] == '.' || h[0] == '-' || h[hl - 1] == '.') return 0;
    if (*p == ':') {
        const char *q = p + 1;
        long port = 0;
        if (!*q) return 0;
        for (; *q; q++) { if (*q < '0' || *q > '9') return 0; port = port * 10 + (*q - '0'); if (port > 65535) return 0; }
        if (port < 1) return 0;
    }
    if (loop) return (hl == 9 && !strncmp(h, "127.0.0.1", 9)) || (hl == 9 && !strncmp(h, "localhost", 9));
    return 1;
}

static int jbool(const cJSON *o, const char *k) { return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, k)) ? 1 : 0; }
int bb_online_status_parse(const char *json, bb_online_status *out) {
    cJSON *o = json ? cJSON_Parse(json) : NULL;
    const cJSON *sv, *ac, *ws, *lv, *ex;
    memset(out, 0, sizeof *out);
    if (!cJSON_IsObject(o)) { cJSON_Delete(o); return BBF_E_FORMAT; }
    sv = cJSON_GetObjectItemCaseSensitive(o, "server");
    ac = cJSON_GetObjectItemCaseSensitive(o, "account");
    ws = cJSON_GetObjectItemCaseSensitive(o, "workspace");
    lv = cJSON_GetObjectItemCaseSensitive(o, "live");
    ex = cJSON_GetObjectItemCaseSensitive(o, "export");
    cpy(out->origin, sizeof out->origin, jstr(sv, "origin"));
    cpy(out->source, sizeof out->source, jstr(sv, "source"));
    out->configured = jbool(sv, "configured");
    cpy(out->acct_state, sizeof out->acct_state, jstr(ac, "state"));
    cpy(out->last_error, sizeof out->last_error, jstr(ac, "last_error"));
    cpy(out->request, sizeof out->request, jstr(ac, "request"));
    cpy(out->verify, sizeof out->verify, jstr(ac, "verify"));
    out->network = jbool(ac, "network");
    out->ws_open = jbool(ws, "open");
    out->linked = jbool(ws, "linked");
    out->other_account = jbool(ws, "other_account");
    out->linking = jbool(ws, "linking");
    cpy(out->live_mode, sizeof out->live_mode, *jstr(lv, "mode") ? jstr(lv, "mode") : "disconnected");
    out->live_on = jbool(lv, "on");
    cpy(out->export_state, sizeof out->export_state, *jstr(ex, "state") ? jstr(ex, "state") : "idle");
    cpy(out->export_path, sizeof out->export_path, jstr(ex, "path"));
    cpy(out->export_error, sizeof out->export_error, jstr(ex, "error"));
    cJSON_Delete(o);
    return BBF_OK;
}
