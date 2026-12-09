#include "bbf/bbf_registry.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_MODS 24
typedef struct mod {
    bbf_mod_info info;
    const bbf_module_desc *builtin;
    const bbf_module_desc *desc;
    bbf_module_inst *inst;
    void *lib;
    char dll[1400], dll_base[256], pkg_dir[1200];
    int dependents;               /* loaded modules that required a capability from this one */
    char deps[8][64]; int ndeps;  /* modules this one required */
    void *dll_dirs[4]; int ndirs;  /* search dirs of shared runtime packages (e.g. FFmpeg) */
} mod;
struct bbf_registry {
    bbf_pkgmgr *pm; bbf_jobs *jobs; const bbf_paths *paths;
    mod mods[MAX_MODS]; int n;
    bbf_host_api host;
    char cur_loading[64];
};
static bbf_registry *g_reg; /* host callbacks have no context argument in ABI v1; one registry per process */

const char *bbf_mod_state_name(bbf_mod_state s) {
    static const char *n[] = { "unavailable", "installed", "loading", "ready", "busy", "cancelling", "unloading", "failed" };
    return (unsigned)s < 8 ? n[s] : "?";
}
static mod *find(bbf_registry *r, const char *id) { int i; for (i = 0; i < r->n; i++) if (!strcmp(r->mods[i].info.id, id)) return &r->mods[i]; return NULL; }
static int caps_has(const char *list, const char *cap) {
    char b[512]; char *t; bbf_strlcpy(b, list, sizeof b);
    for (t = strtok(b, ","); t; t = strtok(NULL, ",")) { while (*t == ' ') t++; if (!strcmp(t, cap)) return 1; }
    return 0;
}

/* ---------------------------------------------------------------- host services given to modules */
static void h_log(int level, const char *mid, const char *msg) { bbf_log((bbf_log_level)level, mid, "%s", msg); }
static const void *h_require(const char *mid, const char *cap, bbf_module_inst **provider) {
    bbf_error e; bbf_module_inst *inst = NULL; const void *t; mod *self, *prov = NULL; int i;
    if (!g_reg) return NULL;
    t = bbf_registry_require(g_reg, cap, &inst, &e);
    if (!t) { bbf_log(BBF_LOG_WARN, "registry", "%s requires %s: %s", mid, cap, e.message); return NULL; }
    self = find(g_reg, mid);
    for (i = 0; i < g_reg->n; i++) if (g_reg->mods[i].inst == inst) prov = &g_reg->mods[i];
    if (provider) *provider = inst;
    if (self && prov && prov != self && self->ndeps < 8) { bbf_strlcpy(self->deps[self->ndeps++], prov->info.id, 64); prov->dependents++; }
    return t;
}
static const char *h_path(int k) { return g_reg && k >= 0 && k < BBF_ROOT_COUNT ? g_reg->paths->root[k] : ""; }
static const char *h_locale(void) { return bbf_l10n_get() == BBF_LOCALE_FA ? "fa" : "en"; }
static int h_net(void) { const char *o = getenv("BBF_OFFLINE"); return !(o && *o == '1'); }

static int pkg_loaded_cb(void *u, const char *pkg) { return bbf_registry_is_loaded((bbf_registry *)u, pkg); }

bbf_registry *bbf_registry_new(bbf_pkgmgr *pm, bbf_jobs *jobs, const bbf_paths *paths) {
    bbf_registry *r = (bbf_registry *)calloc(1, sizeof *r);
    r->pm = pm; r->jobs = jobs; r->paths = paths;
    r->host.abi = BBF_MODULE_ABI; r->host.size = sizeof r->host; r->host.core_api = BBF_CORE_API_VERSION;
    r->host.log = h_log; r->host.require = h_require; r->host.path = h_path; r->host.locale = h_locale; r->host.network_available = h_net;
    if (pm) bbf_pkg_set_loaded_query(pm, pkg_loaded_cb, r);
    g_reg = r;
    return r;
}
void bbf_registry_free(bbf_registry *r) {
    int i, pass;
    if (!r) return;
    for (pass = 0; pass < 3; pass++)   /* dependents first */
        for (i = r->n - 1; i >= 0; i--) if (r->mods[i].inst && r->mods[i].dependents == 0) bbf_registry_unload(r, r->mods[i].info.id, 5000, NULL);
    for (i = r->n - 1; i >= 0; i--) if (r->mods[i].inst) { r->mods[i].dependents = 0; bbf_registry_unload(r, r->mods[i].info.id, 5000, NULL); }
    if (r->pm) bbf_pkg_set_loaded_query(r->pm, NULL, NULL);
    if (g_reg == r) g_reg = NULL;
    free(r);
}
int bbf_registry_declare(bbf_registry *r, const char *id, const char *package_id, const bbf_module_desc *builtin) {
    mod *m;
    if (r->n >= MAX_MODS || find(r, id)) return BBF_E_ARG;
    m = &r->mods[r->n++]; memset(m, 0, sizeof *m);
    bbf_strlcpy(m->info.id, id, sizeof m->info.id);
    bbf_strlcpy(m->info.package_id, package_id ? package_id : "", sizeof m->info.package_id);
    m->builtin = builtin; m->info.builtin = builtin != NULL;
    if (builtin) { bbf_strlcpy(m->info.provides, builtin->provides, sizeof m->info.provides); bbf_strlcpy(m->info.version, builtin->version, sizeof m->info.version); }
    bbf_registry_refresh(r);
    return BBF_OK;
}
void bbf_registry_refresh(bbf_registry *r) {
    int i;
    for (i = 0; i < r->n; i++) {
        mod *m = &r->mods[i];
        if (m->inst) {
            int act = m->desc->active_work ? m->desc->active_work(m->inst) : 0;
            m->info.jobs_active = bbf_jobs_active(r->jobs, m->info.id);
            if (m->desc->resources) { memset(&m->info.res, 0, sizeof m->info.res); m->info.res.abi = 1; m->info.res.size = sizeof m->info.res; m->desc->resources(m->inst, &m->info.res); }
            if (m->info.state != BBF_MOD_CANCELLING && m->info.state != BBF_MOD_UNLOADING)
                m->info.state = (act || m->info.jobs_active) ? BBF_MOD_BUSY : BBF_MOD_READY;
            continue;
        }
        if (m->info.state == BBF_MOD_FAILED) continue;
        if (m->builtin) { m->info.state = BBF_MOD_INSTALLED; continue; }
        if (r->pm && bbf_pkg_active(r->pm, m->info.package_id, m->info.version, sizeof m->info.version, m->pkg_dir, sizeof m->pkg_dir)) {
            char *mj = bbf_pkg_manifest(r->pm, m->info.package_id); cJSON *j = mj ? cJSON_Parse(mj) : NULL; const cJSON *p, *e; size_t u = 0;
            m->info.provides[0] = 0;
            p = j ? cJSON_GetObjectItemCaseSensitive(j, "provides") : NULL;
            cJSON_ArrayForEach(e, p) if (cJSON_IsString(e)) { u += (size_t)snprintf(m->info.provides + u, sizeof m->info.provides - u, "%s%s", u ? "," : "", e->valuestring); }
            cJSON_Delete(j); free(mj);
            m->info.state = BBF_MOD_INSTALLED;
        } else { m->info.state = BBF_MOD_UNAVAILABLE; m->info.version[0] = 0; }
    }
}
int bbf_registry_count(bbf_registry *r) { return r->n; }
int bbf_registry_info(bbf_registry *r, int i, bbf_mod_info *out) { if (i < 0 || i >= r->n) return BBF_E_ARG; *out = r->mods[i].info; return BBF_OK; }  /* snapshot; call refresh first */
int bbf_registry_info_by_id(bbf_registry *r, const char *id, bbf_mod_info *out) { mod *m = find(r, id); if (!m) return BBF_E_NOT_FOUND; bbf_registry_refresh(r); *out = m->info; return BBF_OK; }
int bbf_registry_is_loaded(bbf_registry *r, const char *pkg) {
    int i;
    for (i = 0; i < r->n; i++) if (r->mods[i].inst && !strcmp(r->mods[i].info.package_id, pkg)) return 1;
    return 0;
}

int bbf_registry_load(bbf_registry *r, const char *id, bbf_error *err) {
    mod *m = find(r, id); double t0; char e2[480] = ""; const bbf_module_desc *d; bbf_module_entry_fn entry; int rc;
    if (!m) return bbf_err(err, BBF_E_NOT_FOUND, "module", "unknown module %s", id);
    if (m->inst) return BBF_OK;
    if (m->info.state == BBF_MOD_LOADING) return bbf_err(err, BBF_E_STATE, "module", "%s is already loading (dependency cycle?)", id);
    bbf_registry_refresh(r);
    if (m->info.state == BBF_MOD_UNAVAILABLE)
        return bbf_err(err, BBF_E_NOT_FOUND, "module", "%s needs package %s, which is not installed", id, m->info.package_id);
    t0 = bbf_now();
    m->info.state = BBF_MOD_LOADING; m->info.message[0] = 0;
    if (m->builtin) d = m->builtin;
    else {
        bbf_error pe; char *mj = bbf_pkg_manifest(r->pm, m->info.package_id); cJSON *mjj = mj ? cJSON_Parse(mj) : NULL; const cJSON *kd = mjj ? cJSON_GetObjectItemCaseSensitive(mjj, "kind") : NULL;
        int placeholder = cJSON_IsString(kd) && !strcmp(kd->valuestring, "placeholder");
        cJSON_Delete(mjj); free(mj);
        if (placeholder) {
            m->info.state = BBF_MOD_INSTALLED;
            bbf_strlcpy(m->info.message, "capability declaration only: implementation is outside Phase 01R-E", sizeof m->info.message);
            return bbf_err(err, BBF_E_UNSUPPORTED, "module", "%s is a placeholder (declares %s); no implementation to load", id, m->info.provides);
        }
        if ((rc = bbf_pkg_native_entry(r->pm, m->info.package_id, m->dll, sizeof m->dll, &pe))) {
            m->info.state = BBF_MOD_FAILED; bbf_strlcpy(m->info.message, pe.message, sizeof m->info.message);
            if (err) *err = pe; return rc;
        }
        {   /* shared native runtimes this module's binary imports (manifest "native_search_dirs": package ids) */
            char *mj2 = bbf_pkg_manifest(r->pm, m->info.package_id); cJSON *j2 = mj2 ? cJSON_Parse(mj2) : NULL; const cJSON *sd;
            cJSON_ArrayForEach(sd, (j2 ? cJSON_GetObjectItemCaseSensitive(j2, "native_search_dirs") : (cJSON *)NULL)) {
                char ddir[1200];
                if (!cJSON_IsString(sd) || m->ndirs >= 4) continue;
                if (!bbf_pkg_active(r->pm, sd->valuestring, NULL, 0, ddir, sizeof ddir)) {
                    cJSON_Delete(j2); free(mj2); m->info.state = BBF_MOD_FAILED;
                    snprintf(m->info.message, sizeof m->info.message, "runtime package %s is missing", sd->valuestring);
                    return bbf_err(err, BBF_E_DEPENDENCY, "module", "%s needs runtime package %s, which is not installed", id, sd->valuestring);
                }
                m->dll_dirs[m->ndirs++] = bbf_dl_add_search_dir(ddir);
            }
            cJSON_Delete(j2); free(mj2);
        }
        m->lib = bbf_dl_open(m->dll, e2, sizeof e2);
        if (!m->lib) { m->info.state = BBF_MOD_FAILED; bbf_strlcpy(m->info.message, e2, sizeof m->info.message); return bbf_err(err, BBF_E_MODULE, "module", "%s", e2); }
        { const char *b = strrchr(m->dll, '/'), *b2 = strrchr(m->dll, '\\'); if (b2 > b) b = b2; bbf_strlcpy(m->dll_base, b ? b + 1 : m->dll, sizeof m->dll_base); }
        entry = (bbf_module_entry_fn)bbf_dl_sym(m->lib, BBF_MODULE_ENTRY_SYMBOL);
        d = entry ? entry(BBF_MODULE_ABI) : NULL;
        if (!d) { bbf_dl_close(m->lib); m->lib = NULL; m->info.state = BBF_MOD_FAILED;
            return bbf_err(err, BBF_E_MODULE, "module", "%s: %s", id, entry ? "module refused host ABI" : "entry symbol missing"); }
    }
    if (d->abi != BBF_MODULE_ABI || d->size < sizeof *d || d->core_api_min > BBF_CORE_API_VERSION || (d->core_api_max && d->core_api_max < BBF_CORE_API_VERSION)) {
        if (m->lib) { bbf_dl_close(m->lib); m->lib = NULL; }
        m->info.state = BBF_MOD_FAILED;
        return bbf_err(err, BBF_E_INCOMPATIBLE, "module", "%s: ABI %u / core API %u..%u incompatible with host ABI %d core %d", id, d->abi, d->core_api_min, d->core_api_max, BBF_MODULE_ABI, BBF_CORE_API_VERSION);
    }
    bbf_strlcpy(r->cur_loading, id, sizeof r->cur_loading);
    rc = d->create(&r->host, m->builtin ? "" : m->pkg_dir, &m->inst, e2, sizeof e2);
    r->cur_loading[0] = 0;
    if (rc || !m->inst) {
        int k;
        for (k = 0; k < m->ndeps; k++) { mod *dm = find(r, m->deps[k]); if (dm) dm->dependents--; }
        m->ndeps = 0;
        if (m->lib) { bbf_dl_close(m->lib); m->lib = NULL; }
        m->inst = NULL; m->info.state = BBF_MOD_FAILED; bbf_strlcpy(m->info.message, e2, sizeof m->info.message);
        return bbf_err(err, BBF_E_MODULE, "module", "%s create failed: %s", id, e2);
    }
    m->desc = d;
    bbf_strlcpy(m->info.provides, d->provides, sizeof m->info.provides);
    if (m->builtin) bbf_strlcpy(m->info.version, d->version, sizeof m->info.version);
    m->info.loads++;
    m->info.last_load_ms = (bbf_now() - t0) * 1000.0;
    m->info.state = BBF_MOD_READY;
    bbf_log(BBF_LOG_INFO, "registry", "loaded %s %s in %.1f ms (%s)", id, d->version, m->info.last_load_ms, m->builtin ? "builtin" : m->dll_base);
    return BBF_OK;
}
const void *bbf_registry_require(bbf_registry *r, const char *cap, bbf_module_inst **inst, bbf_error *err) {
    int i; mod *m = NULL;
    bbf_registry_refresh(r);
    for (i = 0; i < r->n; i++) if (caps_has(r->mods[i].info.provides, cap) && r->mods[i].info.state != BBF_MOD_UNAVAILABLE) { m = &r->mods[i]; break; }
    if (!m) {
        char pid[128];
        if (r->pm && bbf_pkg_provider(r->pm, cap, pid, sizeof pid)) for (i = 0; i < r->n; i++) if (!strcmp(r->mods[i].info.package_id, pid)) m = &r->mods[i];
    }
    if (!m) { bbf_err(err, BBF_E_NOT_FOUND, "module", "no installed module provides %s", cap); return NULL; }
    if (!m->inst && bbf_registry_load(r, m->info.id, err)) return NULL;
    if (inst) *inst = m->inst;
    return m->desc->query(m->inst, cap);
}
int bbf_registry_unload(bbf_registry *r, const char *id, int timeout_ms, bbf_error *err) {
    mod *m = find(r, id); double t0 = bbf_now(); int k;
    if (!m) return bbf_err(err, BBF_E_NOT_FOUND, "module", "unknown module %s", id);
    if (!m->inst) return BBF_OK;
    if (m->dependents > 0) return bbf_err(err, BBF_E_BUSY, "module", "%s is used by %d loaded module(s)", id, m->dependents);
    m->info.state = BBF_MOD_CANCELLING;
    bbf_jobs_cancel_owner(r->jobs, id);
    if (m->desc->cancel_all) m->desc->cancel_all(m->inst);
    while (bbf_jobs_active(r->jobs, id) > 0 || (m->desc->active_work && m->desc->active_work(m->inst) > 0)) {
        if ((bbf_now() - t0) * 1000.0 > timeout_ms) {
            m->info.state = BBF_MOD_BUSY;
            return bbf_err(err, BBF_E_BUSY, "module", "%s still has %d job(s) / module work after %d ms; not unloaded", id, bbf_jobs_active(r->jobs, id), timeout_ms);
        }
        bbf_sleep_ms(5);
    }
    m->info.state = BBF_MOD_UNLOADING;
    m->desc->destroy(m->inst);
    m->inst = NULL; m->desc = NULL;
    if (m->lib) {
        bbf_dl_close(m->lib); m->lib = NULL;
        while (m->ndirs > 0) bbf_dl_remove_search_dir(m->dll_dirs[--m->ndirs]);
        if (m->dll_base[0] && bbf_dl_is_loaded(m->dll_base)) {
            bbf_log(BBF_LOG_WARN, "registry", "%s: %s still mapped after FreeLibrary", id, m->dll_base);
            bbf_strlcpy(m->info.message, "binary still mapped after unload", sizeof m->info.message);
        }
    }
    for (k = 0; k < m->ndeps; k++) { mod *dm = find(r, m->deps[k]); if (dm && dm->dependents > 0) dm->dependents--; }
    m->ndeps = 0;
    memset(&m->info.res, 0, sizeof m->info.res);
    m->info.unloads++;
    m->info.last_unload_ms = (bbf_now() - t0) * 1000.0;
    m->info.state = BBF_MOD_INSTALLED;
    if (r->pm && m->info.package_id[0]) bbf_pkg_activate_pending(r->pm, m->info.package_id);
    bbf_registry_refresh(r);
    bbf_log(BBF_LOG_INFO, "registry", "unloaded %s in %.1f ms", id, m->info.last_unload_ms);
    return BBF_OK;
}
int bbf_registry_unload_check(bbf_registry *r, const char *id, int *jobs_active, int *module_work, int *dependents) {
    mod *m = find(r, id); int j = 0, w = 0, d = 0;
    if (!m) return BBF_E_NOT_FOUND;
    if (m->inst) {
        j = bbf_jobs_active(r->jobs, id);
        w = m->desc->active_work ? m->desc->active_work(m->inst) : 0;
        d = m->dependents;
    }
    if (jobs_active) *jobs_active = j;
    if (module_work) *module_work = w;
    if (dependents) *dependents = d;
    return (j || w || d) ? BBF_E_BUSY : BBF_OK;
}
int bbf_registry_unload_if_idle(bbf_registry *r, const char *id, bbf_error *err) {
    int j, w, d, rc = bbf_registry_unload_check(r, id, &j, &w, &d);
    if (rc == BBF_E_NOT_FOUND) return bbf_err(err, rc, "module", "unknown module %s", id);
    if (rc) return bbf_err(err, BBF_E_BUSY, "module", "%s is busy (%d job(s), %d module work item(s), %d dependent(s)); nothing cancelled", id, j, w, d);
    return bbf_registry_unload(r, id, 0, err);
}
bbf_job *bbf_registry_submit(bbf_registry *r, const char *mid, const char *title, bbf_job_fn fn, void *arg) {
    mod *m = find(r, mid);
    if (!m || !m->inst) return NULL;
    if (m->info.state == BBF_MOD_CANCELLING || m->info.state == BBF_MOD_UNLOADING) return NULL;
    m->info.state = BBF_MOD_BUSY;
    return bbf_job_submit(r->jobs, mid, title, fn, arg);
}
char *bbf_registry_diag_json(bbf_registry *r) {
    cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "modules"); int i; char *s; bbf_proc_stats ps; static char mods[65536];
    bbf_registry_refresh(r);
    for (i = 0; i < r->n; i++) {
        mod *m = &r->mods[i]; cJSON *x = cJSON_CreateObject();
        cJSON_AddStringToObject(x, "id", m->info.id); cJSON_AddStringToObject(x, "package", m->info.package_id);
        cJSON_AddStringToObject(x, "version", m->info.version); cJSON_AddStringToObject(x, "state", bbf_mod_state_name(m->info.state));
        cJSON_AddBoolToObject(x, "builtin", m->info.builtin); cJSON_AddStringToObject(x, "provides", m->info.provides);
        cJSON_AddNumberToObject(x, "loads", m->info.loads); cJSON_AddNumberToObject(x, "unloads", m->info.unloads);
        cJSON_AddNumberToObject(x, "last_load_ms", m->info.last_load_ms); cJSON_AddNumberToObject(x, "last_unload_ms", m->info.last_unload_ms);
        cJSON_AddNumberToObject(x, "jobs_active", m->info.jobs_active);
        cJSON_AddNumberToObject(x, "module_threads", m->info.res.worker_threads); cJSON_AddNumberToObject(x, "module_handles", m->info.res.open_handles);
        cJSON_AddNumberToObject(x, "module_bytes", (double)m->info.res.bytes_reserved); cJSON_AddBoolToObject(x, "rendering", m->info.res.rendering);
        cJSON_AddStringToObject(x, "dll", m->dll_base); cJSON_AddBoolToObject(x, "dll_mapped", m->dll_base[0] && bbf_dl_is_loaded(m->dll_base));
        if (m->info.message[0]) cJSON_AddStringToObject(x, "message", m->info.message);
        cJSON_AddItemToArray(a, x);
    }
    bbf_proc_stats_get(&ps);
    cJSON_AddNumberToObject(o, "working_set", (double)ps.working_set); cJSON_AddNumberToObject(o, "private_bytes", (double)ps.private_bytes);
    cJSON_AddNumberToObject(o, "peak_working_set", (double)ps.peak_working_set); cJSON_AddNumberToObject(o, "handles", ps.handles);
    cJSON_AddNumberToObject(o, "threads", ps.threads); cJSON_AddNumberToObject(o, "loaded_modules", ps.loaded_modules);
    cJSON_AddNumberToObject(o, "job_workers", bbf_jobs_workers(r->jobs)); cJSON_AddNumberToObject(o, "jobs_active", bbf_jobs_active(r->jobs, NULL));
    cJSON_AddNumberToObject(o, "cpu_user_s", ps.cpu_user_s); cJSON_AddNumberToObject(o, "cpu_kernel_s", ps.cpu_kernel_s);
    bbf_proc_modules(mods, sizeof mods);
    { cJSON *dl = cJSON_AddArrayToObject(o, "dlls"); char *p; for (p = strtok(mods, "\n"); p; p = strtok(NULL, "\n")) { const char *b = strrchr(p, '\\'), *b2 = strrchr(p, '/'); if (b2 > b) b = b2; cJSON_AddItemToArray(dl, cJSON_CreateString(b ? b + 1 : p)); } }
    s = cJSON_PrintUnformatted(o); cJSON_Delete(o);
    return s;
}
