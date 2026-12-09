/* Workspace / brand / account / sync services for the UI (owner: B-UI). See bb_workspace.h.
 * Product binding: the identity of the open workspace comes from the live REQ-9 context (bbf_store_id of
 * context->workspace and context->scope.brand_id). The operations are NOT bound: the accepted bbf_ui_context has no
 * workspace, brand, account or sync operations (INTERFACE_REQUIREMENTS.md REQ-B-A-01..03, REQ-B-C-01), and the UI must
 * neither open databases nor build a second storage path, so they report unavailable with the reason. */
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
    return w;   /* list/create/open/brands: unbound until REQ-B-A-01 / REQ-B-C-01 land */
}

const bb_account_service *bb_services_account(void) {
    bb_account_service *a = &g_acct_live;
    if (g_acct_fx) return g_acct_fx;
    memset(a, 0, sizeof *a);
    a->why_key = "acct.not_in_build";   /* REQ-B-A-03: no account / session / sync API in any accepted header */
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
