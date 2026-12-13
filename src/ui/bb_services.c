/* Services as the UI consumes them (owner: B-UI; REQ-9 product binding wired by A-CORE for the final composition).
 * See bb_services.h. The product binding is the accepted public contract functions over the handles of the root's
 * live context (bbf_ui_context): nothing here implements package, storage or update behaviour.
 *  - package manager calls are serialised (D: "thread: owner of pm"): job threads wait their turn, the UI thread never
 *    waits and gets BBF_E_BUSY while a job uses the package manager (shown as "busy", never as a result);
 *  - workspace pins are taken with bbf_pin_add_verified in the open workspace's scope (CR-003 §7 D3, CR-C-06); the
 *    registry-local, CAS-protected bbf_pkg_pin stays D's and is not used by the UI;
 *  - quarantined runs offer no pin of any kind (CR3-04): the pin function is not bound then;
 *  - tests swap in labelled fixtures with bb_services_set (never the product). */
#include "bb_services.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_update.h"
#include <cJSON.h>
#include <stdio.h>
#include <string.h>

static const bbf_ui_context *g_ctx;
static bbf_mutex *g_mu;
static bbf_cond *g_cv;
static int g_pm_busy;

/* 1: acquired. wait = 0 (UI thread): never blocks, 0 when another call holds the package manager */
static int pm_enter(int wait) {
    int got = 0;
    if (!g_mu) return 1;
    bbf_mutex_lock(g_mu);
    while (g_pm_busy && wait) bbf_cond_wait(g_cv, g_mu, 1000);
    if (!g_pm_busy) { g_pm_busy = 1; got = 1; }
    bbf_mutex_unlock(g_mu);
    return got;
}
static void pm_leave(void) {
    if (!g_mu) return;
    bbf_mutex_lock(g_mu);
    g_pm_busy = 0;
    bbf_cond_broadcast(g_cv);
    bbf_mutex_unlock(g_mu);
}
#define PM_JOB(expr) do { pm_enter(1); rc = (expr); pm_leave(); } while (0)

static char *p_list(void *pm, bbf_error *e) { char *r; pm_enter(1); r = bbf_pkg_list_json((bbf_pkgmgr *)pm, e); pm_leave(); return r; }
static int p_plan(void *pm, const char *id, const char *c, char **o, bbf_error *e) { int rc; PM_JOB(bbf_pkg_plan((bbf_pkgmgr *)pm, id, c, o, e)); return rc; }
static int p_install(void *pm, const char *id, const char *c, const bbf_progress *pr, bbf_error *e) {
    int rc;
    PM_JOB(bbf_pkg_install((bbf_pkgmgr *)pm, id, c, pr, e));
    return rc;
}
static int p_import(void *pm, const char *d, const char *id, const char *v, const bbf_progress *pr, bbf_error *e) {
    int rc;
    PM_JOB(bbf_pkg_import((bbf_pkgmgr *)pm, d, id, v, pr, e));
    return rc;
}
static int p_remove(void *pm, const char *id, const char *v, char *impact, size_t icap, bbf_error *e) {
    int rc;
    PM_JOB(bbf_pkg_remove((bbf_pkgmgr *)pm, id, v, 0, impact, icap, e));   /* never forced from the UI */
    return rc;
}
static int p_verify(void *pm, const char *id, bbf_error *e) { int rc; PM_JOB(bbf_pkg_verify((bbf_pkgmgr *)pm, id, e)); return rc; }
static int p_rollback(void *pm, const char *id, bbf_error *e) { int rc; PM_JOB(bbf_pkg_rollback((bbf_pkgmgr *)pm, id, e)); return rc; }
static int p_trust_add(void *pm, const char *k, const char *pub, const char *allow, bbf_error *e) {
    int rc;
    PM_JOB(bbf_pkg_trust_add((bbf_pkgmgr *)pm, k, pub, allow, e));
    return rc;
}
static char *p_catalog(void *pm, bbf_error *e) {   /* job thread: the cached verified catalogue (never the network) */
    char *r = NULL;
    pm_enter(1);
    bbf_error ignore;
    memset(&ignore, 0, sizeof ignore);
    (void)bbf_pkg_catalog_load_cached((bbf_pkgmgr *)pm, &ignore);   /* none cached: catalog_json says NOT_FOUND */
    r = bbf_pkg_catalog_json((bbf_pkgmgr *)pm, e);
    pm_leave();
    return r;
}

/* ---- PRV-008 registry-change notification: a lock-free monotonic counter */
static volatile uint64_t g_reg_rev;
static const char *volatile g_reg_origin;
#if defined(_MSC_VER)
#include <intrin.h>
#define REV_INC() ((uint64_t)_InterlockedIncrement64((volatile __int64 *)&g_reg_rev))
#define REV_GET() ((uint64_t)_InterlockedCompareExchange64((volatile __int64 *)&g_reg_rev, 0, 0))
#else
#define REV_INC() __atomic_add_fetch(&g_reg_rev, 1, __ATOMIC_SEQ_CST)
#define REV_GET() __atomic_load_n(&g_reg_rev, __ATOMIC_SEQ_CST)
#endif
void bb_pkg_notify_changed(const char *origin) {
    g_reg_origin = origin ? origin : "unknown";
    (void)REV_INC();
}
uint64_t bb_pkg_registry_revision(void) { return REV_GET(); }
const char *bb_pkg_last_change_origin(void) { const char *o = g_reg_origin; return o ? o : ""; }

static int p_provider(void *pm, const char *cap, char *out, size_t n) {   /* UI thread */
    int rc;
    if (!pm_enter(0)) { if (out && n) out[0] = 0; return BBF_E_BUSY; }
    rc = bbf_pkg_provider((bbf_pkgmgr *)pm, cap, out, n);
    pm_leave();
    return rc;
}
static int p_reconcile(void *pm, const char *pins, char **report, bbf_error *e) {   /* UI thread: never waits */
    int rc;
    if (report) *report = NULL;
    if (!pm_enter(0)) return bbf_err(e, BBF_E_BUSY, "ui", "the package manager is busy with another operation");
    rc = bbf_pkg_reconcile_pins((bbf_pkgmgr *)pm, pins, report, e);
    pm_leave();
    return rc;
}

/* the open workspace (store + scope) the pin functions act on; refreshed from the context */
typedef struct bb_ws_ref { bbf_store *s; bbf_scope sc; } bb_ws_ref;
static bb_ws_ref g_ws;
static int w_pin(void *pm, const char *project_id, const char *id, const char *v, bbf_error *e) {
    char pin_id[37];
    (void)pm;
    if (!g_ws.s) return bbf_err(e, BBF_E_STATE, "ui", "no workspace is open");
    /* storage proves installation from the registry's membership with fresh reads (V0..V4); never a weaker pin */
    return bbf_pin_add_verified(g_ws.s, &g_ws.sc, "workspace", project_id, id, v, pin_id, e);   /* holder: the workspace */
}
static char *w_pin_list(void *store, bbf_error *e) {
    bb_ws_ref *w = (bb_ws_ref *)store;
    return w && w->s ? bbf_pin_list_json(w->s, &w->sc, e) : NULL;
}
static int w_pin_release(void *store, const char *pin_id, bbf_error *e) {
    bb_ws_ref *w = (bb_ws_ref *)store;
    if (!w || !w->s) return bbf_err(e, BBF_E_STATE, "ui", "no workspace is open");
    return bbf_pin_release(w->s, &w->sc, pin_id, e);
}

static int u_state(void *u) { return bbf_update_state_get((bbf_update *)u); }
static char *u_status(void *u) { return bbf_update_status_json((bbf_update *)u); }
static int u_check(void *u, int force, int *found, bbf_error *e) {   /* job thread; network authorized by the caller */
    int rc;
    PM_JOB(bbf_update_check((bbf_update *)u, force, found, e));   /* the update manager borrows pm's trust store */
    return rc;
}

static bb_pkg_service g_live_pkg;
static bb_update_service g_live_upd;
static const bb_pkg_service *g_pkg_fx;
static const bb_update_service *g_upd_fx;

void bb_services_bind(const bbf_ui_context *ctx) {
    g_ctx = ctx && ctx->abi == 1 && ctx->size >= (uint32_t)sizeof *ctx ? ctx : NULL;
    if (g_ctx && !g_mu) { g_mu = bbf_mutex_new(); g_cv = bbf_cond_new(); }
}
uint64_t bb_services_generation(void) { return g_ctx ? g_ctx->generation : 0; }
const bbf_ui_context *bb_services_context(void) { return g_ctx; }

const bb_pkg_service *bb_services_pkg(void) {
    bb_pkg_service *p = &g_live_pkg;
    const bbf_ui_context *c = g_ctx;
    if (g_pkg_fx) return g_pkg_fx;
    memset(p, 0, sizeof *p);
    p->list_json = p_list;
    p->plan = p_plan;
    p->install = p_install;
    p->import_dir = p_import;
    p->provider = p_provider;
    p->remove = p_remove;
    p->verify = p_verify;
    p->rollback = p_rollback;
    p->trust_add = p_trust_add;
    p->catalog_json = p_catalog;
    if (!c) { p->why_key = "svc.pkg_not_connected"; return p; }
    p->pm = c->pkgmgr;
    p->quarantined = c->registry_quarantined != 0;
    p->why_key = p->quarantined ? "svc.pkg_quarantined" : c->pkgmgr ? NULL : "svc.pkg_failed";
    if (c->workspace) {
        g_ws.s = c->workspace;
        g_ws.sc = c->scope;
        p->store = &g_ws;
        p->pin_list_json = w_pin_list;
        p->pin_release = w_pin_release;
        if (c->pkgmgr) p->reconcile = p_reconcile;
        if (!p->quarantined && c->project_id[0]) { p->project_id = c->project_id; p->pin = w_pin; }   /* CR3-04 */
    } else {
        memset(&g_ws, 0, sizeof g_ws);
    }
    return p;
}

const bb_update_service *bb_services_update(void) {
    bb_update_service *u = &g_live_upd;
    const bbf_ui_context *c = g_ctx;
    if (g_upd_fx) return g_upd_fx;
    memset(u, 0, sizeof *u);
    if (!c) { u->why_key = "svc.update_not_connected"; return u; }
    u->u = c->update;
    u->why_key = c->update ? NULL : c->registry_quarantined ? "svc.pkg_quarantined" : "svc.update_failed";
    if (c->update) { u->state = u_state; u->status_json = u_status; u->check = u_check; }
    return u;
}

void bb_services_set(const bb_pkg_service *pkg, const bb_update_service *upd) {
    g_pkg_fx = pkg;
    g_upd_fx = upd;
}

static void str(const cJSON *o, const char *k, char *out, size_t cap) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    out[0] = 0;
    if (cJSON_IsString(v) && v->valuestring) snprintf(out, cap, "%s", v->valuestring);
}
static double num(const cJSON *o, const char *k, double def) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? v->valuedouble : def;
}

int bb_pkg_rows(const char *list_json, bb_pkg_row *out, int cap, int *verification_pending) {
    cJSON *root = list_json ? cJSON_Parse(list_json) : NULL, *arr, *p;
    int n = 0;
    if (verification_pending) *verification_pending = 0;
    if (!cJSON_IsObject(root)) { cJSON_Delete(root); return BBF_E_FORMAT; }
    if (verification_pending) *verification_pending = (int)num(root, "verification_pending", 0);
    arr = cJSON_GetObjectItemCaseSensitive(root, "packages");
    cJSON_ArrayForEach(p, arr) {
        bb_pkg_row *r;
        if (!cJSON_IsObject(p) || n >= cap) { n += cJSON_IsObject(p) ? 1 : 0; continue; }
        r = &out[n++];
        memset(r, 0, sizeof *r);
        str(p, "id", r->id, sizeof r->id);
        str(p, "version", r->version, sizeof r->version);
        str(p, "state", r->state, sizeof r->state);   /* the registry's CURRENT state; never a pin's "installed" key */
        str(p, "kind", r->kind, sizeof r->kind);
        r->active = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "active"));
        r->pins = (int)num(p, "pins", 0);
        r->disk_bytes = num(p, "disk_bytes", -1);
        r->loaded = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "loaded"));
        {   /* dependencies as the registry recorded them for this version */
            const cJSON *d;
            cJSON_ArrayForEach(d, cJSON_GetObjectItemCaseSensitive(p, "dependencies")) {
                char di[96], dv[48];
                size_t l = strlen(r->deps);
                str(d, "id", di, sizeof di);
                str(d, "version", dv, sizeof dv);
                if (di[0] && l + 4 < sizeof r->deps) snprintf(r->deps + l, sizeof r->deps - l, "%s%s %s", l ? ", " : "", di, dv);
            }
        }
    }
    {   /* versions of the same id (rollback is offered only where another installed version exists) */
        int i, k, m = n < cap ? n : cap;
        for (i = 0; i < m; i++) for (k = 0; k < m; k++) if (!strcmp(out[i].id, out[k].id) && !strcmp(out[k].state, "installed")) out[i].versions++;
    }
    cJSON_Delete(root);
    return n;
}

int bb_cat_rows(const char *catalog_json, bb_cat_row *out, int cap, int *stale) {
    cJSON *root = catalog_json ? cJSON_Parse(catalog_json) : NULL, *p;
    int n = 0;
    if (stale) *stale = 0;
    if (!cJSON_IsObject(root)) { cJSON_Delete(root); return BBF_E_FORMAT; }
    if (stale) *stale = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "stale"));
    cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(root, "packages")) {
        bb_cat_row *r;
        if (!cJSON_IsObject(p)) continue;
        if (n >= cap) { n++; continue; }
        r = &out[n++];
        memset(r, 0, sizeof *r);
        str(p, "id", r->id, sizeof r->id);
        str(p, "version", r->version, sizeof r->version);
        str(p, "kind", r->kind, sizeof r->kind);
        str(p, "state", r->state, sizeof r->state);
        r->download_bytes = num(p, "download_bytes", num(p, "archive_bytes", -1));
    }
    cJSON_Delete(root);
    return n;
}

static int pins(const cJSON *arr, bb_pin_row *out, int cap, int want_pending) {
    const cJSON *p;
    int n = 0;
    cJSON_ArrayForEach(p, arr) {
        char reason[32];
        str(p, "reason", reason, sizeof reason);
        if ((strcmp(reason, "verification_pending") == 0) != (want_pending != 0)) continue;
        if (n < cap) {
            bb_pin_row *r = &out[n];
            memset(r, 0, sizeof *r);
            str(p, "pin_id", r->pin_id, sizeof r->pin_id);
            str(p, "package_id", r->package_id, sizeof r->package_id);
            str(p, "version", r->version, sizeof r->version);
            snprintf(r->reason, sizeof r->reason, "%s", reason);
        }
        n++;
    }
    return n;
}

/* CR-003 r2 (CR3-02/CR3-05): a "verification_pending" entry of the report is NEVER a stale pin: it is returned in
 * its own list and must not be offered for release until verification decides */
int bb_pin_report(const char *report_json, bb_pin_row *stale, int scap, int *nstale, bb_pin_row *pending, int pcap,
                  int *npending, int *ok) {
    cJSON *root = report_json ? cJSON_Parse(report_json) : NULL, *arr;
    *nstale = *npending = 0;
    if (ok) *ok = 0;
    if (!cJSON_IsObject(root)) { cJSON_Delete(root); return BBF_E_FORMAT; }
    arr = cJSON_GetObjectItemCaseSensitive(root, "stale");
    *nstale = pins(arr, stale, scap, 0);
    *npending = pins(arr, pending, pcap, 1);
    arr = cJSON_GetObjectItemCaseSensitive(root, "verification_pending");   /* tolerated as a separate array too */
    if (cJSON_IsArray(arr)) *npending += pins(arr, pending + (*npending < pcap ? *npending : pcap),
                                             pcap > *npending ? pcap - *npending : 0, 1);
    if (ok) *ok = (int)num(root, "ok", 0);
    cJSON_Delete(root);
    return BBF_OK;
}

int bb_plan_items(const char *plan_json, bb_plan_item *out, int cap, double *download, double *disk) {
    cJSON *root = plan_json ? cJSON_Parse(plan_json) : NULL, *arr, *p;
    int n = 0;
    if (!cJSON_IsObject(root)) { cJSON_Delete(root); return BBF_E_FORMAT; }
    if (download) *download = num(root, "download_bytes", -1);
    if (disk) *disk = num(root, "disk_bytes", -1);
    arr = cJSON_GetObjectItemCaseSensitive(root, "items");
    cJSON_ArrayForEach(p, arr) {
        if (n < cap) {
            bb_plan_item *r = &out[n];
            memset(r, 0, sizeof *r);
            str(p, "id", r->id, sizeof r->id);
            str(p, "version", r->version, sizeof r->version);
            str(p, "action", r->action, sizeof r->action);
            r->download_bytes = num(p, "download_bytes", -1);
            r->disk_bytes = num(p, "disk_bytes", -1);
        }
        n++;
    }
    cJSON_Delete(root);
    return n;
}
