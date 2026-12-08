/* Services as the UI consumes them (owner: B-UI). See bb_services.h. The product binding is the accepted public
 * contract functions with NULL handles (unavailable in this build, CR-003 §6 not wired); tests swap in fixtures. */
#include "bb_services.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_storage_ext.h"
#include <cJSON.h>
#include <stdio.h>
#include <string.h>

static char *p_list(void *pm, bbf_error *e) { return bbf_pkg_list_json((bbf_pkgmgr *)pm, e); }
static int p_plan(void *pm, const char *id, const char *c, char **o, bbf_error *e) { return bbf_pkg_plan((bbf_pkgmgr *)pm, id, c, o, e); }
static int p_install(void *pm, const char *id, const char *c, const bbf_progress *pr, bbf_error *e) {
    return bbf_pkg_install((bbf_pkgmgr *)pm, id, c, pr, e);
}
static int p_import(void *pm, const char *d, const char *id, const char *v, const bbf_progress *pr, bbf_error *e) {
    return bbf_pkg_import((bbf_pkgmgr *)pm, d, id, v, pr, e);
}
static int p_pin(void *pm, const char *proj, const char *id, const char *v, bbf_error *e) { return bbf_pkg_pin((bbf_pkgmgr *)pm, proj, id, v, e); }
static int p_provider(void *pm, const char *cap, char *out, size_t n) { return bbf_pkg_provider((bbf_pkgmgr *)pm, cap, out, n); }
/* bbf_pkg_reconcile_pins (v1.3.0, REQ D-10) is contract-only in the integration tree: no implementation and no seed
 * stub links yet (CR-003 §1 row 4), so it is not bound; pin review stays unavailable until D's implementation lands. */
/* bbf_update.h has no implementation in the integration tree (not even a seed stub: D's update manager is in PR #16),
 * so nothing is bound for it here; the service is unavailable until the composition root provides one. */

/* product: contract functions, no handles in this build (the composition root does not pass them to the UI yet) */
static const bb_pkg_service k_pkg = { NULL, "svc.pkg_not_connected", 0, NULL, NULL, p_list, p_plan, p_install, p_import,
                                      p_pin, p_provider, NULL, NULL, NULL, NULL };
static const bb_update_service k_upd = { NULL, "svc.update_not_connected", NULL, NULL, NULL, NULL };
static const bb_pkg_service *g_pkg = &k_pkg;
static const bb_update_service *g_upd = &k_upd;

const bb_pkg_service *bb_services_pkg(void) { return g_pkg; }
const bb_update_service *bb_services_update(void) { return g_upd; }
void bb_services_set(const bb_pkg_service *pkg, const bb_update_service *upd) {
    g_pkg = pkg ? pkg : &k_pkg;
    g_upd = upd ? upd : &k_upd;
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
