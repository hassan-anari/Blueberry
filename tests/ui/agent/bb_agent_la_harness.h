/* PH04-L02 F-M1-07 (owner: L-AGENT-UI, TEST AND OWNER-PREVIEW CODE ONLY, never in blueberry.exe): the set-up the
 * local-action card evidence shares between the headless test (test_ui_local_action.c) and the owner-review preview
 * (agent_preview_main.c). It installs exactly what the product composition provides, nothing more:
 *   - a REAL workspace store (bbf_store_create_workspace) handed to the UI through a bbf_ui_context, whose
 *     workspace_setting rows hold the bridge ledger;
 *   - a published bb_agent_host (IR-L-01/02 binding path) whose transport is the LABELLED fixture and whose identity is
 *     a signed-in synthetic account + originating device;
 *   - LocalActionRequests built with the digest over their complete identity (as the server builds them).
 * The controller, the ledger code, the gate, the confirmation policy and the router are the product's own. */
#ifndef BB_AGENT_LA_HARNESS_H
#define BB_AGENT_LA_HARNESS_H
#include "bb_agent_preview.h"
#include "bb_agent_host.h"
#include "bb_bridge_ctl.h"
#include "bb_services.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include <stdio.h>
#include <string.h>

#define LA_ACC "77777777-7777-4777-8777-777777777777"
#define LA_ACC2 "79999999-7777-4777-8777-777777777777"
#define LA_DEV "88888888-8888-4888-8888-888888888888"
#define LA_FUTURE "2099-01-01T00:00:00Z"
#define LA_PAST "2000-01-01T00:00:00Z"
#define LA_NAME_EN "Open the Overview"
#define LA_NAME_FA "\xD8\xA8\xD8\xA7\xD8\xB2 \xDA\xA9\xD8\xB1\xD8\xAF\xD9\x86 \xD9\x86\xD9\x85\xD8\xA7\xDB\x8C \xDA\xA9\xD9\x84\xDB\x8C"
#define LA_PLAN_EN "Open the publishing calendar"
#define LA_PLAN_FA "\xD8\xA8\xD8\xA7\xD8\xB2 \xDA\xA9\xD8\xB1\xD8\xAF\xD9\x86 \xD8\xAA\xD9\x82\xD9\x88\xDB\x8C\xD9\x85 \xD8\xA7\xD9\x86\xD8\xAA\xD8\xB4\xD8\xA7\xD8\xB1"

typedef struct la_harness {
    bbf_store *store;
    bbf_ui_context ctx;
    bb_agent_host host;
    bb_agent_transport tr;
} la_harness;

static int g_la_signed_out;   /* 1: the host reports signed out (a re-bind to a new transport passes through it) */
static int la_h_identity(void *u, char a[37], char d[37]) {
    (void)u;
    if (g_la_signed_out) { a[0] = d[0] = 0; return 0; }
    snprintf(a, 37, LA_ACC);
    snprintf(d, 37, LA_DEV);
    return 1;
}
static int la_h_account_state(void *u) { (void)u; return 0; }

/* creates the store under root; BBF_E_NOT_IMPLEMENTED in the stubs configuration */
static inline int la_store_open(la_harness *h, const char *root) {
    bbf_store_config cfg;
    bbf_scope sc;
    bbf_error e;
    char du[800], db[800], dt[800], ws[37], brand[37], content[37];
    int64_t rev;
    int rc;
    memset(&cfg, 0, sizeof cfg);
    BBF_STRUCT_INIT_HEADER(cfg, bbf_store_config, 1);
    snprintf(du, sizeof du, "%s/user", root); bbf_mkdirs(du);
    snprintf(db, sizeof db, "%s/backups", root); bbf_mkdirs(db);
    snprintf(dt, sizeof dt, "%s/temp", root); bbf_mkdirs(dt);
    cfg.user_root = du; cfg.backups_root = db; cfg.temp_root = dt;
    rc = bbf_store_create_workspace(&cfg, "Local action evidence", ws, &e);
    if (rc != BBF_OK) return rc;
    h->store = bbf_store_open(&cfg, ws, &e);
    if (!h->store) return e.code ? e.code : BBF_E_INTERNAL;
    if (bbf_brand_create(h->store, "Brand", "en", brand, &e) != BBF_OK || bbf_scope_for(h->store, brand, &sc, &e) != BBF_OK ||
        bbf_content_create(h->store, &sc, "Original", content, &rev, &e) != BBF_OK)
        return e.code ? e.code : BBF_E_INTERNAL;
    return BBF_OK;
}

/* publishes the host (fixture transport, signed-in identity) and the context (open == 0: no workspace handle yet) */
static inline void la_bind(la_harness *h, fx_server *s, int open) {
    h->tr = fx_transport(s);
    memset(&h->host, 0, sizeof h->host);
    h->host.transport = &h->tr;
    h->host.identity = la_h_identity;
    h->host.account_state = la_h_account_state;
    bb_agent_host_publish(&h->host);
    agent_preview_scope(FX_WS, FX_BRAND);   /* the fixture's server-side workspace / brand ids */
    memset(&h->ctx, 0, sizeof h->ctx);
    h->ctx.abi = 1;
    h->ctx.size = (uint32_t)sizeof h->ctx;
    h->ctx.generation = 1;
    h->ctx.workspace = open ? h->store : NULL;
    bb_services_bind(&h->ctx);
}
static inline void la_open_workspace(la_harness *h, int open) {
    h->ctx.workspace = open ? h->store : NULL;
    h->ctx.generation++;
}
static inline void la_unbind(la_harness *h) {
    bb_agent_host_publish(NULL);
    bb_services_bind(NULL);
    (void)h;
}

/* LocalActionRequest with the digest over its complete identity (same canonicalisation as test_bridge_ctl) */
static inline int la_request(bb_shell *sh, char *out, size_t cap, const char *action_id, const char *account, const char *route, const char *expires) {
    char ident[4096], dg[65];
    const bb_br_catalogue *cat = bb_brc_catalogue(bb_shell_agent_bridge(sh));
    int w = snprintf(ident, sizeof ident,
                     "{\"action_id\":\"%s\",\"run_id\":\"55555555-5555-4555-8555-555555555555\",\"scope\":{\"workspace_id\":\"%s\","
                     "\"brand_id\":\"%s\"},\"account_id\":\"%s\",\"device_id\":\"%s\",\"op\":\"ui.navigate\",\"op_version\":1,"
                     "\"args\":{\"route_id\":\"%s\",\"params\":{}},\"inputs\":[],\"catalogue_digest\":\"%s\",\"policy_version\":\"m1.1\","
                     "\"expires_at\":\"%s\"}",
                     action_id, FX_WS, FX_BRAND, account, LA_DEV, route, cat ? cat->digest : "", expires);
    if (w < 0 || (size_t)w >= sizeof ident || bb_ag_jcs_sha256(ident, strlen(ident), dg) != 0) return 0;
    ident[strlen(ident) - 1] = 0;
    w = snprintf(out, cap, "%s,\"conversation_id\":\"66666666-6666-4666-8666-666666666666\",\"requires_confirmation\":\"confirm\","
                           "\"digest\":\"%s\"}", ident, dg);
    return w > 0 && (size_t)w < cap;
}
#endif
