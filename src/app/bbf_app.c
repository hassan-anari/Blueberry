/* Composition root. Owner: A-CORE.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_app.c @ e078bf7 (single wiring point, offline startup
 * report). Phase 02 final composition: CR-003 r2 §6 wired in order, REQ-9 live UI context (contracts/CR-004.md).
 *
 * Modes (bbf_app.h):
 *   probe   headless without a data root (blueberry --status): the accepted read-only probes, nothing created or
 *           written, no recovery, no registry binding, network denied;
 *   compose a data root, or the GUI: §6 steps 0..8. Every step records its real status; a failed step leaves the
 *           earlier steps open and skips its dependants (never a weaker mode: no gate without a package manager, no
 *           removal without binding, no pin without registry binding).
 * Ownership: every handle below is owned here and closed in the reverse order by bbf_app_shutdown. The UI only
 * borrows them through the live bbf_ui_context, which is changed only on the main thread after bbf_ui_quiesce.
 * No network access, no install, no download at startup; bbf_net_authorize is never called with 1 here. */
#include "bbf/bbf_app.h"
#include "bbf/bbf_activation.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_ui.h"
#include "bbf/bbf_update.h"
#include "bbf_app_recovery.h"
#include "bbf_app_online.h"
#include "../ui/agent/bb_agent_host.h"
#include "../ui/bb_startup.h"
#ifdef BB_HAVE_PREP
#include "bb_prep.h"   /* PRV-R09-D02 A: composition-internal data-root binding (src/prep/api) */
#endif
#include "bbf/bbf_storage_sync.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#ifdef BB_HAVE_PROVISION
#include "bb_provision.h"   /* PRV-R03: in-app provisioning jobs use the roots this composition opened */
#endif

#define APP_DRAIN_MS 15000      /* bounded wait for jobs to observe cancellation (shutdown, restore) */
#define APP_QUIESCE_MS 10000

struct bbf_app {
    int status[BBF_SVC_COUNT];
    int headless, probe;
    double startup_ms;
    bbf_jobs *jobs;
    bbf_host *host;
    bbf_settings *settings;
    bbf_pkgmgr *pkg;
    bbf_update *upd;
    bbf_ui *ui;
    bbf_trust_gate gate;
    int have_gate;
    bbf_paths paths;
    int have_paths;
    int locale;
    /* §6 configuration copies (strings live in paths / below) */
    bbf_store_config scfg;
    bbf_pkg_config pcfg;
    bbf_update_config ucfg;
    bbf_update_hooks hooks;
    char app_root[1024], version[64];
    int launched, trial;
    /* §6 step 1/2 outcome */
    int recovery_status, resumed, quarantined, registry_bound;
    /* step 8 */
    int health_done, health_status;
    /* REQ-9 live context + workspace */
    bbf_ui_context ctx;
    bbf_store *ws;
    char *pin_report;
    char *pkg_diag;            /* CR-D1: diagnosis of a failed package open in this run (owned) */
    /* shutdown: 1 when jobs did not drain in time (handles then outlive the pool's join) */
    int undrained;
    /* 1.4.0 OD-6/OD-8/OD-9 context operations + INT3 online services */
    bbf_ui_workspace_ops wsops;
    bbf_ui_account_ops acops;
    bbf_ui_recovery_ops rcops;
    bb_online *online;
    bb_startup_host su_host;   /* PRV-R01: startup gate + workspace entry (composition-internal, no public ABI) */
    bb_agent_host agent_host;  /* PH04-AB-M1 R4: published to the Agent view (composition-internal, no public ABI) */
    char agent_rec_dir[1100];  /* PH04-AG-DRAFT-PERSIST: <user root>/agent-recovery (device-local, never synced) */
    char exports_dir[1100];
    char report[4096];
    size_t rlen;
};

static void install_ops(bbf_app *a);
static void install_startup_host(bbf_app *a);
static int su_health(void *user, bb_startup_health *o);

static int app_is_loaded(void *user, const char *id) { return bbf_host_is_loaded((bbf_host *)user, id) == 1; }

const char *bbf_app_service_name(int svc) {
    static const char *n[BBF_SVC_COUNT] = { "platform", "log", "jobs", "host", "storage", "settings", "packages", "ui",
                                            "update" };
    return (svc >= 0 && svc < BBF_SVC_COUNT) ? n[svc] : "unknown";
}

static void note(bbf_app *a, const char *fmt, ...) BBF_PRINTF(2, 3);
static void note(bbf_app *a, const char *fmt, ...) {
    va_list ap;
    int n;
    if (a->rlen >= sizeof a->report - 1) return;
    va_start(ap, fmt);
    n = vsnprintf(a->report + a->rlen, sizeof a->report - a->rlen, fmt, ap);
    va_end(ap);
    if (n > 0) a->rlen += (size_t)n < sizeof a->report - a->rlen ? (size_t)n : sizeof a->report - a->rlen - 1;
}

/* ------------------------------------------------------------------ update hooks (C storage, A jobs) */
static int hk_active_jobs(void *user) {
    bbf_app *a = (bbf_app *)user;
    return a->jobs ? bbf_jobs_active(a->jobs, NULL) : 0;
}
static int hk_save_work(void *user, bbf_error *err) {   /* Phase 02 holds no unsaved project state outside storage */
    (void)user;
    bbf_err_clear(err);
    return BBF_OK;
}
/* the workspace ids of the persistent set, from bbf_store_list_workspaces_json ([{"id":"<uuid>",...}]) */
static int ws_ids(const bbf_store_config *cfg, char ids[][37], int cap, bbf_error *err) {
    char *j = bbf_store_list_workspaces_json(cfg, err), *p;
    int n = 0;
    if (!j) return err && err->code < 0 ? err->code : BBF_E_INTERNAL;
    for (p = strstr(j, "\"id\":\""); p && n < cap; p = strstr(p, "\"id\":\"")) {
        p += 6;
        if (strlen(p) >= 37 && p[36] == '"') { memcpy(ids[n], p, 36); ids[n][36] = 0; n++; }
    }
    bbf_free(j);
    return n;
}
/* backup_id = "upd-<ms>": <backups>/upd-<ms>/<workspace>.db for every workspace + manifest.txt (one id per line) */
static int hk_backup(void *user, const char *from_ver, const char *to_ver, char *backup_id, size_t cap, bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    char ids[64][37], dir[1100], path[1200], man[64 * 38 + 1];
    int n, i, rc;
    size_t ml = 0;
    (void)from_ver; (void)to_ver;
    if (!backup_id || cap < 32) return bbf_err(err, BBF_E_ARG, "app", "backup id buffer");
    snprintf(backup_id, cap, "upd-%lld", (long long)bbf_unix_ms());
    if ((n = ws_ids(&a->scfg, ids, 64, err)) < 0) return n;
    if (bbf_path_join(dir, sizeof dir, a->scfg.backups_root, backup_id) != BBF_OK || bbf_mkdirs(dir) != BBF_OK)
        return bbf_err(err, BBF_E_IO, "app", "cannot create the update backup directory");
    man[0] = 0;
    for (i = 0; i < n; i++) {
        bbf_store *s;
        char f[48];
        size_t fl = strlen(ids[i]);
        if (fl > sizeof ids[i] - 1) fl = sizeof ids[i] - 1;   /* ids are 36-char uuids; bounded for GCC's checker */
        memcpy(f, ids[i], fl);
        memcpy(f + fl, ".db", 4);
        if (bbf_path_join(path, sizeof path, dir, f) != BBF_OK) return bbf_err(err, BBF_E_ARG, "app", "path too long");
        s = bbf_store_open(&a->scfg, ids[i], err);
        if (!s) return err && err->code ? err->code : BBF_E_IO;
        rc = bbf_store_backup(s, path, err);
        bbf_store_close(s);
        if (rc != BBF_OK) return rc;
        ml += (size_t)snprintf(man + ml, sizeof man - ml, "%s\n", ids[i]);
    }
    if (bbf_path_join(path, sizeof path, dir, "manifest.txt") != BBF_OK || bbf_write_file_atomic(path, man, ml) != BBF_OK)
        return bbf_err(err, BBF_E_IO, "app", "cannot record the update backup manifest");
    bbf_err_clear(err);
    return BBF_OK;
}
static int hk_restore(void *user, const char *backup_id, bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    char dir[1100], path[1200], *man = NULL, *p;
    size_t ml = 0;
    int rc = BBF_OK;
    if (!backup_id || strncmp(backup_id, "upd-", 4) != 0 || strpbrk(backup_id, "/\\:."))
        return bbf_err(err, BBF_E_ARG, "app", "unknown backup id");
    if (bbf_path_join(dir, sizeof dir, a->scfg.backups_root, backup_id) != BBF_OK ||
        bbf_path_join(path, sizeof path, dir, "manifest.txt") != BBF_OK || bbf_read_file(path, &man, &ml) != BBF_OK)
        return bbf_err(err, BBF_E_NOT_FOUND, "app", "update backup %s has no manifest", backup_id);
    for (p = man; p && *p && rc == BBF_OK;) {
        char id[37], f[48];
        char *nl = strchr(p, '\n');
        if (!nl || nl - p != 36) break;
        memcpy(id, p, 36);
        id[36] = 0;
        snprintf(f, sizeof f, "%s.db", id);
        if (bbf_path_join(path, sizeof path, dir, f) != BBF_OK) rc = bbf_err(err, BBF_E_ARG, "app", "path too long");
        else rc = bbf_store_restore(&a->scfg, id, path, err);   /* exclusive, never waits (BBF_E_BUSY) */
        p = nl + 1;
    }
    bbf_free(man);
    return rc;
}
static int hk_version_in_use(void *user, const char *version) {
    bbf_app *a = (bbf_app *)user;
    return version && !strcmp(version, a->version);
}

/* ------------------------------------------------------------------ §6 steps 3..5 (also reopened after a restore) */
static void ctx_sync(bbf_app *a) {
    a->ctx.pkgmgr = a->pkg;
    a->ctx.pkgmgr_status = a->status[BBF_SVC_PACKAGES];
    a->ctx.registry_quarantined = a->quarantined;
    a->ctx.registry_status = a->quarantined ? (a->recovery_status != BBF_OK ? a->recovery_status : a->status[BBF_SVC_PACKAGES]) : BBF_OK;
    a->ctx.update = a->upd;
    a->ctx.update_status = a->status[BBF_SVC_UPDATE];
    a->ctx.workspace = a->ws;
    if (!a->ws) { memset(&a->ctx.scope, 0, sizeof a->ctx.scope); a->ctx.project_id[0] = 0; }
    a->ctx.generation++;
}

/* the string value of "key" in a flat diagnosis JSON (no escapes are produced for these members) */
static void diag_field(const char *json, const char *key, char *out, size_t cap) {
    char pat[64];
    const char *p, *q;
    out[0] = 0;
    if (!json) return;
    snprintf(pat, sizeof pat, "\"%s\":", key);
    if (!(p = strstr(json, pat))) return;
    p += strlen(pat);
    if (*p == '"') {
        p++;
        q = strchr(p, '"');
        if (!q) return;
    } else {
        q = p;
        while (*q && *q != ',' && *q != '}') q++;
    }
    if ((size_t)(q - p) >= cap) return;
    memcpy(out, p, (size_t)(q - p));
    out[q - p] = 0;
}

/* CR-D1 / N-13: a package manager that failed to open (not BUSY) is diagnosed read-only; the report names the cause */
static void diagnose_failed_open(bbf_app *a, int code) {
    bbf_error e;
    char cls[48], blocks[8], allowed[8];
    bbf_free(a->pkg_diag);
    a->pkg_diag = NULL;
    if (code == BBF_OK || code == BBF_E_BUSY || !a->pcfg.packages_root) return;
    memset(&e, 0, sizeof e);
    a->pkg_diag = bbf_pkg_diagnose_json(a->pcfg.packages_root, a->app_root[0] ? a->app_root : NULL, &e);
    if (!a->pkg_diag) { note(a, "  packages  diagnosis unavailable (%s)\n", bbf_status_name(e.code)); return; }
    diag_field(a->pkg_diag, "classification", cls, sizeof cls);
    diag_field(a->pkg_diag, "blocks_open", blocks, sizeof blocks);
    diag_field(a->pkg_diag, "set_aside_allowed", allowed, sizeof allowed);
    note(a, "  packages  diagnosis: classification=%s blocks_open=%s set_aside_allowed=%s (existing files untouched; "
            "recovery needs explicit confirmation; blueberry --diagnose-packages prints the full report)\n", cls, blocks, allowed);
    bbf_log(BBF_LOG_WARN, "app", "package registry diagnosis: %s", a->pkg_diag);
}

static void open_packages(bbf_app *a) {
    bbf_error e;
    memset(&e, 0, sizeof e);
    a->pkg = NULL;
    a->upd = NULL;
    a->have_gate = 0;
    if (a->quarantined) {   /* step 1 failed: no package manager in this run (CR3-04) */
        a->status[BBF_SVC_PACKAGES] = a->recovery_status != BBF_OK ? a->recovery_status : BBF_E_STATE;
        a->status[BBF_SVC_UPDATE] = BBF_E_UNAVAILABLE;
        return;
    }
    /* step 3: open (D recovery, legacy migration, post-restore verification) -> bind the storage config */
    a->pkg = bbf_pkg_open(&a->pcfg, &e);
    a->status[BBF_SVC_PACKAGES] = a->pkg ? BBF_OK : e.code;
    diagnose_failed_open(a, a->pkg ? BBF_OK : e.code);
    if (!a->pkg && e.code == BBF_E_INCOMPATIBLE) {   /* packages.db of a newer schema: quarantined run (CR3-01/S19) */
        a->quarantined = 1;
        note(a, "  registry  quarantined: packages.db is not a compatible schema (%s)\n", e.message);
    }
    if (a->pkg && bbf_pkg_bind_storage(a->pkg, &a->scfg, &e) != BBF_OK) {
        /* removal must never run unbound and installs are not worth a half-bound manager: close it again */
        a->status[BBF_SVC_PACKAGES] = e.code;
        note(a, "  packages  storage binding failed (%s): package manager closed\n", bbf_status_name(e.code));
        bbf_pkg_close(a->pkg);
        a->pkg = NULL;
    }
    /* step 4: update manager, only with a package manager (opening never touches the network) */
    if (a->pkg) {
        a->upd = bbf_update_open(&a->ucfg, &a->hooks, a->pkg, &e);
        a->status[BBF_SVC_UPDATE] = a->upd ? BBF_OK : e.code;
    } else {
        a->status[BBF_SVC_UPDATE] = BBF_E_UNAVAILABLE;
    }
    /* step 5 (gate half): D-05, the host's trust gate is bound to the package manager; else fail closed */
    if (a->pkg && bbf_pkg_trust_gate(a->pkg, &a->gate, &e) == BBF_OK) a->have_gate = 1;
}

static void open_host(bbf_app *a) {
    bbf_host_config hc;
    bbf_error e;
    static const char *roots[BBF_ROOT_COUNT];
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = a->jobs;
    hc.trust = a->have_gate ? &a->gate : NULL;   /* fail-closed without a package manager */
    hc.locale = a->locale == BBF_LOCALE_FA ? "fa" : "en";
    if (a->have_paths) {
        int r;
        for (r = 0; r < BBF_ROOT_COUNT; r++) roots[r] = a->paths.root[r];
        hc.root_paths = roots;
    }
    a->host = bbf_host_new(&hc, &e);
    a->status[BBF_SVC_HOST] = a->host ? BBF_OK : e.code;
    if (a->pkg && a->host) bbf_pkg_set_loaded_query(a->pkg, app_is_loaded, a->host);
}

/* closes host, update manager and package manager in the accepted order (host first: its gate borrows pm) */
static void close_packages_and_host(bbf_app *a) {
    bbf_host_free(a->host);
    a->host = NULL;
    if (a->pkg) bbf_pkg_set_loaded_query(a->pkg, NULL, NULL);
    bbf_update_close(a->upd);
    a->upd = NULL;
    bbf_pkg_close(a->pkg);
    a->pkg = NULL;
    a->have_gate = 0;
}

/* cancels every job and waits (bounded) until none is active; 1 when drained */
static int drain_jobs(bbf_app *a, int timeout_ms) {
    double until = bbf_now() + timeout_ms / 1000.0;
    if (!a->jobs) return 1;
    {   /* every unfinished job, whoever owns it (bbf_jobs_cancel_owner needs an owner) */
        bbf_job_info ji[64];
        int n, i;
        for (i = 0; i < 64; i++) BBF_STRUCT_INIT_HEADER(ji[i], bbf_job_info, 1);
        n = bbf_jobs_list(a->jobs, ji, 64);
        for (i = 0; i < n && i < 64; i++) if (ji[i].state != BBF_JOB_DONE) bbf_jobs_cancel_id(a->jobs, ji[i].id);
    }
    while (bbf_jobs_active(a->jobs, NULL) > 0) {
        if (bbf_now() > until) return 0;
        bbf_jobs_wait_change(a->jobs, bbf_jobs_sequence(a->jobs), 100);
    }
    return 1;
}

static void first_idle(void *user) {
    bbf_app *a = (bbf_app *)user;
    bbf_error e;
    int required_ok, i;
    static const int req[] = { BBF_SVC_PLATFORM, BBF_SVC_LOG, BBF_SVC_JOBS, BBF_SVC_HOST, BBF_SVC_STORAGE,
                               BBF_SVC_SETTINGS, BBF_SVC_PACKAGES, BBF_SVC_UI, BBF_SVC_UPDATE };
    if (!a || a->health_done) return;
    a->health_done = 1;
    if (!a->trial) { a->health_status = BBF_OK; return; }   /* a normal start has nothing to confirm */
    required_ok = !a->quarantined;
    for (i = 0; i < (int)(sizeof req / sizeof req[0]); i++) if (a->status[req[i]] != BBF_OK) required_ok = 0;
    memset(&e, 0, sizeof e);
    if (required_ok && a->upd) {
        a->health_status = bbf_update_health_ok(a->upd, &e);   /* -> bbf_activation_confirm */
        bbf_log(a->health_status == BBF_OK ? BBF_LOG_INFO : BBF_LOG_ERROR, "app", "trial %s: health confirmation %s",
                a->version, bbf_status_name(a->health_status));
    } else {   /* never confirm a degraded trial (§6 step 8) */
        if (a->upd) a->health_status = bbf_update_health_failed(a->upd, "required startup step failed", &e);
        else a->health_status = bbf_activation_fail(a->app_root, a->version, "required startup step failed", &e);
        bbf_log(BBF_LOG_ERROR, "app", "trial %s degraded: not confirmed (%s); restart through the launcher to return to the known-good version",
                a->version, e.message);
    }
}

/* ------------------------------------------------------------------ init */
static void derive_app_root(bbf_app *a, const bbf_app_config *cfg, int v2) {
    const char *given = v2 ? cfg->app_root : NULL;
    a->app_root[0] = 0;
    if (given && *given) { bbf_strlcpy(a->app_root, given, sizeof a->app_root); return; }
    if (a->launched) {   /* launcher layout: <app_root>/versions/<v>/blueberry.exe */
        char d[1024];
        size_t n;
        bbf_strlcpy(d, bbf_exe_dir(), sizeof d);
        for (n = strlen(d); n && (d[n - 1] == '/' || d[n - 1] == '\\'); n--) d[n - 1] = 0;
        {
            char *s1 = strrchr(d, '/'), *b1 = strrchr(d, '\\');
            char *cut = s1 > b1 ? s1 : b1;
            if (cut && !strcmp(cut + 1, a->version)) {
                *cut = 0;
                s1 = strrchr(d, '/'); b1 = strrchr(d, '\\');
                cut = s1 > b1 ? s1 : b1;
                if (cut && !strcmp(cut + 1, "versions")) { *cut = 0; bbf_strlcpy(a->app_root, d, sizeof a->app_root); return; }
            }
        }
    }
    /* started directly (engineering ZIP, tests): a private app root under the data root; no activation record can
     * exist there, so nothing can be made pending (apply -> BBF_E_STATE), but the update state is real */
    if (a->have_paths) bbf_path_join(a->app_root, sizeof a->app_root, bbf_root(&a->paths, BBF_ROOT_BASE), "app");
}

bbf_app *bbf_app_init(const bbf_app_config *cfg, bbf_error *err) {
    bbf_app *a;
    bbf_error e;
    double t0 = bbf_now();
    int i, v2;
    if (!cfg || cfg->abi != 1 || cfg->size < BBF_APP_CONFIG_V1_SIZE) {
        bbf_err(err, BBF_E_INCOMPATIBLE, "app", "bbf_app_config abi/size mismatch");
        return NULL;
    }
    v2 = cfg->size >= (uint32_t)sizeof(bbf_app_config);   /* fields beyond the caller's size are never read */
    a = (bbf_app *)bbf_alloc(sizeof *a);
    if (!a) { bbf_err(err, BBF_E_INTERNAL, "app", "out of memory"); return NULL; }
    memset(a, 0, sizeof *a);
    memset(&e, 0, sizeof e);
    a->headless = cfg->headless;
    a->probe = cfg->headless && !(cfg->data_root && *cfg->data_root);
    a->locale = cfg->locale == BBF_LOCALE_FA ? BBF_LOCALE_FA : BBF_LOCALE_EN;
    a->launched = v2 && cfg->launch_version && *cfg->launch_version;
    a->trial = v2 && a->launched && cfg->trial;
    bbf_strlcpy(a->version, a->launched ? cfg->launch_version : bbf_build()->core_version, sizeof a->version);
    for (i = 0; i < BBF_SVC_COUNT; i++) a->status[i] = BBF_E_UNAVAILABLE;
    BBF_STRUCT_INIT_HEADER(a->ctx, bbf_ui_context, 1);
    a->ctx.user = a;
    a->ctx.first_idle = first_idle;

    note(a, "Blueberry %s (contract %s, core API %u, module ABI %u, %s, channel %s, source %s)\n"
            "ENGINEERING BUILD - NOT A RELEASE. Service status (NOT_IMPLEMENTED = contract only in this build):\n",
         bbf_build()->core_version, bbf_build()->contract_version, (unsigned)bbf_build()->core_api,
         (unsigned)bbf_build()->module_abi, bbf_build()->platform, bbf_build()->channel, bbf_build()->source_sha);

    /* step 0: platform, data roots, log; network DENIED (it starts denied; stated again, never granted here) */
    a->status[BBF_SVC_PLATFORM] = bbf_platform_init(&e);
    bbf_net_authorize(0, "startup: network denied by default");
    if (a->status[BBF_SVC_PLATFORM] == BBF_OK && !a->probe)
        a->have_paths = bbf_paths_init(&a->paths, cfg->data_root, &e) == BBF_OK;
#ifdef BB_HAVE_PROVISION
    if (a->have_paths) bb_prov_set_roots(bbf_root(&a->paths, BBF_ROOT_PACKAGES), bbf_root(&a->paths, BBF_ROOT_TEMP));
#endif
    {
        bbf_log_config lc;
        BBF_STRUCT_INIT_HEADER(lc, bbf_log_config, 1);
        lc.dir = a->have_paths ? bbf_root(&a->paths, BBF_ROOT_LOGS) : NULL;   /* probe: stderr only, no file */
        lc.min_level = BBF_LOG_INFO;
        a->status[BBF_SVC_LOG] = bbf_log_open(&lc, &e);
    }
    /* step 6 (pool first, accepted order): the only executor for long operations; startup schedules nothing */
    {
        bbf_jobs_config jc;
        BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
        jc.workers = 3;   /* INT3: sync/export trackers each hold a worker while running */
        a->jobs = bbf_jobs_new(&jc, &e);
        a->status[BBF_SVC_JOBS] = a->jobs ? BBF_OK : e.code;
    }

    if (a->probe) {
        /* accepted --status behaviour: read-only probes, nothing created, no recovery, no binding */
        bbf_store_config sc;
        BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
        {
            char *list = bbf_store_list_workspaces_json(&sc, &e);
            a->status[BBF_SVC_STORAGE] = list ? BBF_OK : e.code;
            bbf_free(list);
        }
        a->settings = bbf_settings_open(NULL, &e);
        a->status[BBF_SVC_SETTINGS] = a->settings ? BBF_OK : e.code;
        {
            bbf_pkg_config pc;
            BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
            pc.platform = bbf_platform_tag();
            pc.core_api = BBF_CORE_API_VERSION;
            a->pkg = bbf_pkg_open(&pc, &e);
            a->status[BBF_SVC_PACKAGES] = a->pkg ? BBF_OK : e.code;
        }
        if (a->pkg && bbf_pkg_trust_gate(a->pkg, &a->gate, &e) == BBF_OK) a->have_gate = 1;
        a->status[BBF_SVC_UPDATE] = BBF_E_UNAVAILABLE;   /* not opened by a probe (it would write update state) */
        open_host(a);
        a->status[BBF_SVC_UI] = BBF_E_UNAVAILABLE;      /* headless: no window by request */
        note(a, "  mode      probe (--status): read-only, no data root, no recovery, no registry binding\n");
    } else {
        /* configuration from the actual data roots */
        BBF_STRUCT_INIT_HEADER(a->scfg, bbf_store_config, 1);
        BBF_STRUCT_INIT_HEADER(a->pcfg, bbf_pkg_config, 1);
        BBF_STRUCT_INIT_HEADER(a->ucfg, bbf_update_config, 1);
        BBF_STRUCT_INIT_HEADER(a->hooks, bbf_update_hooks, 1);
        if (a->have_paths) {
            a->scfg.user_root = bbf_root(&a->paths, BBF_ROOT_USER);
            a->scfg.backups_root = bbf_root(&a->paths, BBF_ROOT_BACKUPS);
            a->scfg.temp_root = bbf_root(&a->paths, BBF_ROOT_TEMP);
            a->pcfg.packages_root = bbf_root(&a->paths, BBF_ROOT_PACKAGES);
            a->pcfg.temp_root = bbf_root(&a->paths, BBF_ROOT_TEMP);
        }
        a->pcfg.platform = bbf_platform_tag();
        a->pcfg.core_api = BBF_CORE_API_VERSION;
        derive_app_root(a, cfg, v2);
        a->ucfg.app_root = a->app_root;
        a->ucfg.temp_root = a->have_paths ? bbf_root(&a->paths, BBF_ROOT_TEMP) : NULL;
        a->ucfg.current_version = a->version;
        a->ucfg.platform = bbf_platform_tag();
        a->ucfg.core_api = BBF_CORE_API_VERSION;
        a->ucfg.releases_url = NULL;      /* no release source is configured in Phase 02 (owner decision, DEC-009) */
        a->ucfg.allow_prerelease = 0;
        a->hooks.user = a;
        a->hooks.active_jobs = hk_active_jobs;
        a->hooks.save_work = hk_save_work;
        a->hooks.backup_data = hk_backup;
        a->hooks.restore_data = hk_restore;
        a->hooks.version_in_use = hk_version_in_use;

        if (!a->have_paths) {
            a->recovery_status = e.code ? e.code : BBF_E_IO;
            a->quarantined = 1;
            note(a, "  paths     data roots unavailable (%s): storage, packages and update are not opened\n",
                 bbf_status_name(a->recovery_status));
        } else {
            /* step 1: pm-less update recovery before any registry or workspace handle */
            a->recovery_status = bbf_update_resume_restore(&a->ucfg, &a->hooks, &a->resumed, &e);
            if (a->recovery_status == BBF_E_NOT_IMPLEMENTED) {
                a->recovery_status = BBF_OK;   /* stub build: no plan can exist */
            } else if (a->recovery_status != BBF_OK) {
                a->quarantined = 1;
                note(a, "  registry  quarantined: update recovery did not complete (%s: %s)\n",
                     bbf_status_name(a->recovery_status), e.message);
                bbf_log(BBF_LOG_ERROR, "app", "registry quarantined: %s", e.message);
            } else if (a->resumed) {
                note(a, "  recovery  %d restore step(s) completed before startup\n", a->resumed);
            }
            /* step 2: registry binding only when recovery permits it (process-wide, before any pin) */
            if (!a->quarantined) {
                int rb = bbf_pkgreg_bind_storage(a->pcfg.packages_root, &e);
                a->registry_bound = rb == BBF_OK;
                if (rb != BBF_OK && rb != BBF_E_NOT_IMPLEMENTED)
                    note(a, "  registry  storage binding failed (%s): package pins refused\n", bbf_status_name(rb));
            }
        }
        /* step 2 (cont.): storage configuration + settings; workspaces are opened lazily by features, never here */
        if (a->have_paths) {
            char *list = bbf_store_list_workspaces_json(&a->scfg, &e);   /* read-only probe of the real store */
            a->status[BBF_SVC_STORAGE] = list ? BBF_OK : e.code;
            bbf_free(list);
            a->settings = bbf_settings_open(a->scfg.user_root, &e);
            a->status[BBF_SVC_SETTINGS] = a->settings ? BBF_OK : e.code;
        }
        /* steps 3-5 */
        if (a->have_paths) open_packages(a);
        else { a->status[BBF_SVC_PACKAGES] = BBF_E_UNAVAILABLE; a->status[BBF_SVC_UPDATE] = BBF_E_UNAVAILABLE; }
        open_host(a);
#ifdef BB_HAVE_PREP
        /* PRV-R09-D02 A (composition-internal, no ABI): model preparation works under the roots bound here, beside the
         * registry the package manager was just opened on; it never resolves a root of its own */
        if (a->have_paths) {
            const char *pr_roots[BBF_ROOT_COUNT];
            int ri;
            for (ri = 0; ri < BBF_ROOT_COUNT; ri++) pr_roots[ri] = a->paths.root[ri];
            bb_prep_publish_roots(pr_roots);
        }
#endif
        if (a->have_paths) install_ops(a);   /* OD-6/OD-8/OD-9: no network, nothing opened */
        ctx_sync(a);
        /* PRV-R01: the shell's startup gate and workspace entry (GUI runs only; headless callers keep their behaviour) */
        if (!a->headless) {
            bb_startup_health h;
            install_startup_host(a);
            bb_startup_host_publish(&a->su_host);
            if (!su_health(a, &h))
                note(a, "  gate      BLOCKED before workspace entry: %s %s (reason %d); the recovery screen is shown\n", h.service,
                     bbf_status_name(h.status), h.reason);
            else note(a, "  gate      critical services usable: workspace entry follows\n");
        }
        /* step 7: UI last, with the live context */
        if (!a->headless) {
            bbf_ui_services us;
            BBF_STRUCT_INIT_HEADER(us, bbf_ui_services, 1);
            us.host = a->host;
            us.settings = a->settings;
            us.jobs = a->jobs;
            us.context = &a->ctx;
            a->ui = bbf_ui_new(&us, &e);
            a->status[BBF_SVC_UI] = a->ui ? BBF_OK : e.code;
        } else {
            a->status[BBF_SVC_UI] = BBF_E_UNAVAILABLE;
        }
        note(a, "  mode      compose: data root %s, app root %s, version %s%s\n", bbf_root(&a->paths, BBF_ROOT_BASE),
             a->app_root[0] ? a->app_root : "-", a->version, a->trial ? " (trial)" : "");
        if (a->trial && a->headless) note(a, "  trial     not confirmed headless (needs the first idle UI frame)\n");
    }
    a->startup_ms = (bbf_now() - t0) * 1000.0;
    for (i = 0; i < BBF_SVC_COUNT; i++) note(a, "  %-9s %s\n", bbf_app_service_name(i), bbf_status_name(a->status[i]));
    note(a, "  registry  %s\n", a->probe ? "not bound (probe)" : a->quarantined
                                         ? (a->registry_bound
                                                ? "QUARANTINED (newer registry schema: storage binding kept, storage refuses pins; no package manager)"
                                                : "QUARANTINED (recovery: no binding, no package manager, no pins)")
                                         : a->registry_bound ? "bound" : "not bound (no storage implementation)");
    note(a, "  startup  %.3f ms, network access: none\n", a->startup_ms);
    bbf_err_clear(err);
    return a;
}

void bbf_app_shutdown(bbf_app *a) {
    if (!a) return;
    /* close (reverse, always): network revoked -> UI -> cancel and drain jobs -> host -> loaded query -> update -> pm
     * -> workspace -> settings -> jobs -> log.
     * N-7 (PH03): every grant is revoked FIRST, so a job blocked in a transfer aborts (BBF_E_FORBIDDEN, F-27) before the
     * UI waits for its operations and before an undrained pool is joined; nothing can re-authorise afterwards except an
     * explicit grant, and nothing on the shutdown path asks for one. */
    bbf_net_revoke_all("shutdown");
    bb_online_set_wakeup(a->online, NULL, NULL);   /* the UI's window may already be gone: no wake during teardown */
    if (bb_agent_host_get() == &a->agent_host) bb_agent_host_publish(NULL);
    if (bb_startup_host_get() == &a->su_host) bb_startup_host_publish(NULL);   /* PRV-R01 */   /* withdrawn before its client is freed */
    bb_online_free(a->online);   /* its Job Center trackers end (cancelled) before the pool drains; grants released */
    a->online = NULL;
    bbf_ui_free(a->ui);   /* cancels and waits for its own operations */
    a->ui = NULL;
#ifdef BB_HAVE_PREP
    bb_prep_publish_roots(NULL);   /* PRV-R09-D02 A: withdrawn with the UI that used it */
#endif
    if (!drain_jobs(a, APP_DRAIN_MS)) {
        /* a job did not observe cancellation in time: join the pool FIRST so no job can touch a freed handle */
        a->undrained = 1;
        bbf_log(BBF_LOG_WARN, "app", "jobs did not drain in %d ms: joining the pool before closing services", APP_DRAIN_MS);
        bbf_jobs_free(a->jobs);
        a->jobs = NULL;
    }
    close_packages_and_host(a);
    bbf_store_close(a->ws);
    a->ws = NULL;
    bbf_free(a->pin_report);
    bbf_free(a->pkg_diag);
    bbf_settings_close(a->settings);
    bbf_jobs_free(a->jobs);
    bbf_log_close();
    bbf_free(a);
}

int bbf_app_service_status(bbf_app *a, int svc) {
    if (!a) return BBF_E_ARG;
    if (svc < 0 || svc >= BBF_SVC_COUNT) return BBF_E_ARG;
    return a->status[svc];
}

const char *bbf_app_startup_report(bbf_app *a) { return a ? a->report : ""; }

int bbf_app_run(bbf_app *a, bbf_error *err) {
    if (!a) return bbf_err(err, BBF_E_ARG, "app", "NULL app");
    if (!a->ui) {   /* headless, or no native shell in this configuration: say so, never pretend (exit 3 in main) */
        int ui = a->status[BBF_SVC_UI];
        if (ui != BBF_OK && ui != BBF_E_UNAVAILABLE && ui != BBF_E_NOT_IMPLEMENTED)
            return bbf_err(err, ui, "app", "the native UI failed to start (%s)", bbf_status_name(ui));
        return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "app", "no native UI window in this run (%s)",
                       a->headless ? "headless" : "native window backend not in this build");
    }
    return bbf_ui_run(a->ui, err);
}

/* ------------------------------------------------------------------ workspace context, restore */
int bbf_app_registry_quarantined(bbf_app *a) { return a && !a->probe && a->quarantined ? 1 : 0; }
const char *bbf_app_pin_report(bbf_app *a) { return a ? a->pin_report : NULL; }

static int compose_only(bbf_app *a, bbf_error *err) {
    if (!a) return bbf_err(err, BBF_E_ARG, "app", "NULL app");
    if (a->probe || !a->have_paths) return bbf_err(err, BBF_E_STATE, "app", "not available in probe mode");
    return BBF_OK;
}

/* after a workspace open / restore / import: public pin reconciliation; the report is kept, nothing is released */
static void reconcile(bbf_app *a) {
    bbf_error e;
    char *pins;
    bbf_free(a->pin_report);
    a->pin_report = NULL;
    if (!a->ws || !a->pkg) return;
    pins = bbf_pin_list_json(a->ws, &a->ctx.scope, &e);
    if (pins && bbf_pkg_reconcile_pins(a->pkg, pins, &a->pin_report, &e) != BBF_OK) a->pin_report = NULL;
    bbf_free(pins);
}

int bbf_app_workspace_close(bbf_app *a) {
    bbf_error e;
    int rc;
    if ((rc = compose_only(a, &e)) != BBF_OK) return rc;
    if (!a->ws) return BBF_OK;
    if ((rc = bbf_ui_quiesce(a->ui, APP_QUIESCE_MS)) != BBF_OK) return rc;
    bb_online_workspace_closing(a->online);
    bbf_store_close(a->ws);
    a->ws = NULL;
    bbf_free(a->pin_report);
    a->pin_report = NULL;
    if (a->settings) bbf_settings_set(a->settings, "app.workspace", "", &e);
    ctx_sync(a);
    return BBF_OK;
}

static int su_pick_brand(bbf_store *s, const char *preferred, char out[37], bbf_error *err);

/* allow_default: 1 = the public bbf_app_workspace_open contract (a brandless workspace opened without a brand id gets a
 * brand named "Default", kept for the existing headless API callers); 0 = every product (UI) path (PRV-011): no brand is
 * ever named automatically; a workspace without a brand returns BBF_E_STATE and the shell asks for the initial Brand. */
static int ws_open_impl(bbf_app *a, const char *workspace_id, const char *brand_id, int allow_default, bbf_error *err);
int bbf_app_workspace_open(bbf_app *a, const char *workspace_id, const char *brand_id, bbf_error *err) {
    return ws_open_impl(a, workspace_id, brand_id, 1, err);
}
static int ws_open_impl(bbf_app *a, const char *workspace_id, const char *brand_id, int allow_default, bbf_error *err) {
    bbf_store *s;
    bbf_scope sc;
    char bid[37], sel[200];
    int rc;
    if ((rc = compose_only(a, err)) != BBF_OK) return rc;
    if (!workspace_id || strlen(workspace_id) != 36 || (brand_id && strlen(brand_id) != 36))
        return bbf_err(err, BBF_E_ARG, "app", "workspace id and brand id are 36-character ids");
    if ((rc = bbf_ui_quiesce(a->ui, APP_QUIESCE_MS)) != BBF_OK) return bbf_err(err, rc, "app", "a UI operation is still running");
    s = bbf_store_open(&a->scfg, workspace_id, err);
    if (!s) return err && err->code ? err->code : BBF_E_IO;
    if (brand_id) bbf_strlcpy(bid, brand_id, sizeof bid);
    else if (!allow_default) {
        if ((rc = su_pick_brand(s, NULL, bid, err)) != BBF_OK) { bbf_store_close(s); return rc; }
    } else {
        char *d = bbf_ws_setting_get(s, "app.default_brand", "");
        bbf_strlcpy(bid, d ? d : "", sizeof bid);
        bbf_free(d);
        if (strlen(bid) != 36) {
            if ((rc = bbf_brand_create(s, "Default", a->locale == BBF_LOCALE_FA ? "fa" : "en", bid, err)) != BBF_OK ||
                (rc = bbf_ws_setting_set(s, "app.default_brand", bid, err)) != BBF_OK) {
                bbf_store_close(s);
                return rc;
            }
        }
    }
    if ((rc = bbf_scope_for(s, bid, &sc, err)) != BBF_OK) { bbf_store_close(s); return rc; }
    if (a->ws) bb_online_workspace_closing(a->online);
    bbf_store_close(a->ws);   /* switching: the previous context ends before the new one is published */
    a->ws = s;
    a->ctx.scope = sc;
    bbf_strlcpy(a->ctx.project_id, workspace_id, sizeof a->ctx.project_id);   /* holder: the workspace */
    snprintf(sel, sizeof sel, "%s|%s", workspace_id, bid);
    if (a->settings) bbf_settings_set(a->settings, "app.workspace", sel, NULL);
    reconcile(a);
    ctx_sync(a);
    bb_online_workspace_opened(a->online);   /* BB-SYNC-I01: the switched-to workspace's evidence is re-read */
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_app_workspace_restore(bbf_app *a, const char *workspace_id, const char *backup_path, bbf_error *err) {
    char ws_id[37] = "", bid[37] = "";
    int was_open = 0, rc, rc2;
    if ((rc = compose_only(a, err)) != BBF_OK) return rc;
    if (!workspace_id || !backup_path) return bbf_err(err, BBF_E_ARG, "app", "workspace id and backup path required");
    if (a->ws && !strcmp(bbf_store_id(a->ws), workspace_id)) {
        was_open = 1;
        bbf_strlcpy(ws_id, workspace_id, sizeof ws_id);
        bbf_strlcpy(bid, a->ctx.scope.brand_id, sizeof bid);
        if ((rc = bbf_ui_quiesce(a->ui, APP_QUIESCE_MS)) != BBF_OK) return bbf_err(err, rc, "app", "a UI operation is still running");
        bb_online_workspace_closing(a->online);
        bbf_store_close(a->ws);
        a->ws = NULL;
        ctx_sync(a);
    }
    rc = bbf_store_restore(&a->scfg, workspace_id, backup_path, err);   /* exclusive; BBF_E_BUSY never waits */
    if (was_open) {
        bbf_error e2;
        rc2 = bbf_app_workspace_open(a, ws_id, bid, &e2);   /* reconciles the restored pins */
        if (rc == BBF_OK && rc2 != BBF_OK) { if (err) *err = e2; rc = rc2; }
    }
    return rc;
}

int bbf_app_registry_restore(bbf_app *a, const char *backup_path, bbf_error *err) {
    int rc;
    if ((rc = compose_only(a, err)) != BBF_OK) return rc;
    if (!backup_path || !*backup_path) return bbf_err(err, BBF_E_ARG, "app", "backup path required");
    if (a->quarantined) return bbf_err(err, BBF_E_STATE, "app", "registry quarantined in this run: restart after recovery");
    /* UI package views first: nothing of the UI may use pm / update while they close */
    if ((rc = bbf_ui_quiesce(a->ui, APP_QUIESCE_MS)) != BBF_OK) return bbf_err(err, rc, "app", "a UI operation is still running (nothing changed)");
    if (a->jobs && bbf_jobs_active(a->jobs, NULL) > 0) return bbf_err(err, BBF_E_BUSY, "app", "jobs are running (nothing changed)");
    a->ctx.pkgmgr = NULL;
    a->ctx.update = NULL;
    a->ctx.generation++;
    /* update manager -> host (native modules unloaded) -> package manager */
    close_packages_and_host(a);
    rc = bbf_pkg_registry_restore(&a->pcfg, backup_path, err);
    /* reopen steps 3-5 (the next open verifies the restored inventory; INDETERMINATE stays pending, CR3-02) */
    open_packages(a);
    open_host(a);
    reconcile(a);
    ctx_sync(a);
    return rc;
}

/* ------------------------------------------------------------------ PH03 CR-D1 (N-13): diagnosis and explicit recovery */
const char *bbf_app_packages_diagnosis(bbf_app *a) { return a && a->pkg_diag ? a->pkg_diag : ""; }

char *bbf_app_diagnose_packages(const char *data_root, bbf_error *err) {
    bbf_paths p;
    char app_root[1100];
    int rc;
    if ((rc = bbf_paths_resolve(&p, data_root, err)) != BBF_OK) return NULL;   /* creates nothing */
    app_root[0] = 0;
    if (bbf_path_join(app_root, sizeof app_root, bbf_root(&p, BBF_ROOT_BASE), "app") != BBF_OK || !bbf_exists(app_root)) app_root[0] = 0;
    return bbf_pkg_diagnose_json(bbf_root(&p, BBF_ROOT_PACKAGES), app_root[0] ? app_root : NULL, err);
}

int bbf_app_packages_set_aside(bbf_app *a, const char *confirmation, char **report_json, bbf_error *err) {
    int rc;
    if (report_json) *report_json = NULL;
    if ((rc = compose_only(a, err)) != BBF_OK) return rc;
    if (!confirmation || !*confirmation) return bbf_err(err, BBF_E_ARG, "app", "the confirmation shown to the user is required (nothing changed)");
    if (a->pkg) return bbf_err(err, BBF_E_STATE, "app", "the package registry opened in this run: nothing to recover");
    if (a->quarantined) return bbf_err(err, BBF_E_STATE, "app", "registry quarantined by a pending updater restore: not a set-aside case (nothing changed)");
    if ((rc = bbf_ui_quiesce(a->ui, APP_QUIESCE_MS)) != BBF_OK) return bbf_err(err, rc, "app", "a UI operation is still running (nothing changed)");
    if (a->jobs && bbf_jobs_active(a->jobs, NULL) > 0) return bbf_err(err, BBF_E_BUSY, "app", "jobs are running (nothing changed)");
    a->ctx.pkgmgr = NULL;
    a->ctx.update = NULL;
    a->ctx.generation++;
    close_packages_and_host(a);
    /* exclusive registry lock in every process, stale-confirmation check under it, rename-only, rollback */
    rc = bbf_pkg_set_aside_registry(a->pcfg.packages_root, confirmation, report_json, err);
    bbf_log(rc == BBF_OK ? BBF_LOG_INFO : BBF_LOG_WARN, "app", "registry set-aside: %s", bbf_status_name(rc));
    /* reopen steps 3-5 either way: a fresh, empty registry on success (nothing from the set-aside one is trusted or
     * activated), or the same failed state with its diagnosis */
    open_packages(a);
    open_host(a);
    reconcile(a);
    ctx_sync(a);
    return rc;
}

/* ------------------------------------------------------------------ PH03-INT01 INT4: recovery controller (internal) */
/* A04/A03 R4 + OD-9 (public, 1.4.0): complete or roll back an interrupted set-aside, with the same composition discipline
 * as the set-aside (UI quiesced, no job running, packages/update/host closed, exclusive lock taken by the package
 * manager, reopen either way). */
int bbf_app_packages_resume(bbf_app *a, const char *confirmation, int action, char **report_json, bbf_error *err) {
    int rc;
    if (report_json) *report_json = NULL;
    if ((rc = compose_only(a, err)) != BBF_OK) return rc;
    if (!confirmation || !*confirmation) return bbf_err(err, BBF_E_ARG, "app", "the confirmation shown to the user is required (nothing changed)");
    if (action != BBF_PKG_RESUME_COMPLETE && action != BBF_PKG_RESUME_ROLLBACK) return bbf_err(err, BBF_E_ARG, "app", "complete or roll back must be chosen explicitly (nothing changed)");
    if (a->pkg) return bbf_err(err, BBF_E_STATE, "app", "the package registry opened in this run: nothing to resume");
    if (a->quarantined) return bbf_err(err, BBF_E_STATE, "app", "registry quarantined by a pending updater restore (nothing changed)");
    if ((rc = bbf_ui_quiesce(a->ui, APP_QUIESCE_MS)) != BBF_OK) return bbf_err(err, rc, "app", "a UI operation is still running (nothing changed)");
    if (a->jobs && bbf_jobs_active(a->jobs, NULL) > 0) return bbf_err(err, BBF_E_BUSY, "app", "jobs are running (nothing changed)");
    a->ctx.pkgmgr = NULL;
    a->ctx.update = NULL;
    a->ctx.generation++;
    close_packages_and_host(a);
    rc = bbf_pkg_set_aside_resume(a->pcfg.packages_root, confirmation, action, report_json, err);
    bbf_log(rc == BBF_OK ? BBF_LOG_INFO : BBF_LOG_WARN, "app", "registry set-aside %s: %s",
            action == BBF_PKG_RESUME_COMPLETE ? "completion" : "rollback", bbf_status_name(rc));
    open_packages(a);
    open_host(a);
    reconcile(a);
    ctx_sync(a);
    return rc;
}

int bbf_app__recovery_diagnose(bbf_app *a, bb_rec_offer *out, bbf_error *err) {
    char *j;
    int rc;
    if (out) memset(out, 0, sizeof *out);
    if ((rc = compose_only(a, err)) != BBF_OK) return rc;
    /* always a fresh read-only diagnosis (QA ΔO1): never the startup copy in a->pkg_diag */
    j = bbf_pkg_diagnose_json(a->pcfg.packages_root, a->app_root[0] ? a->app_root : NULL, err);
    if (!j) return err && err->code ? err->code : BBF_E_INTERNAL;
    return bb_rec_offer_from_json(j, out, err);
}

int bbf_app__recovery_execute(bbf_app *a, const bb_rec_offer *shown, int action, int user_confirmed, char **report_json,
                              bbf_error *err) {
    bb_rec_offer now;
    int rc, same;
    if (report_json) *report_json = NULL;
    if ((rc = bb_rec_check_request(shown, action, user_confirmed, err)) != BBF_OK) return rc;
    /* re-diagnose immediately before acting; the package manager re-checks the token again under its exclusive lock */
    if ((rc = bbf_app__recovery_diagnose(a, &now, err)) != BBF_OK) { bb_rec_offer_clear(&now); return rc; }
    same = now.kind == shown->kind && !strcmp(now.confirmation, shown->confirmation);
    bb_rec_offer_clear(&now);
    if (!same) return bbf_err(err, BBF_E_CONFLICT, "app", "the registry changed since the diagnosis was shown: diagnose again (nothing changed)");
    if (action == BB_REC_ACT_SET_ASIDE) return bbf_app_packages_set_aside(a, shown->confirmation, report_json, err);
    return bbf_app_packages_resume(a, shown->confirmation, action, report_json, err);
}

/* ------------------------------------------------------------------ 1.4.0 context operations (OD-6, OD-8, OD-9) */
#include "../net/bbf_json.h"

/* OD-6 workspace operations */
static char *ws_list_json(void *user, bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    char *raw = bbf_store_list_workspaces_json(&a->scfg, err), *out;
    bj_doc *d;
    const bj_val *it;
    size_t cap, len = 1;
    if (!raw) return NULL;
    d = bj_parse(raw, strlen(raw), 16, err);
    if (!d || !bj_is(bj_root(d), BJ_ARR)) { bj_free(d); bbf_free(raw); bbf_err(err, BBF_E_FORMAT, "app", "workspace list"); return NULL; }
    cap = strlen(raw) * 2 + 256;
    out = (char *)bbf_alloc(cap);
    if (!out) { bj_free(d); bbf_free(raw); bbf_err(err, BBF_E_INTERNAL, "app", "out of memory"); return NULL; }
    out[0] = '[';
    for (it = bj_root(d)->child; it; it = it->next) {
        const char *id = bj_str(bj_get(it, "id"));
        char key[64], *acct = NULL, tail[160];
        if (!bj_is(it, BJ_OBJ) || it->rawlen < 2) continue;
        if (id && a->settings) { snprintf(key, sizeof key, "sync.ws.%s", id); acct = bbf_settings_get(a->settings, key, ""); }
        if (acct && bbf_uuid_is_canonical(acct)) snprintf(tail, sizeof tail, ",\"kind\":\"online\",\"account_id\":\"%s\"}", acct);
        else snprintf(tail, sizeof tail, ",\"kind\":\"local\",\"account_id\":null}");
        bbf_free(acct);
        if (len + it->rawlen + strlen(tail) + 2 >= cap) break;
        if (len > 1) out[len++] = ',';
        memcpy(out + len, it->raw, it->rawlen - 1);   /* the object without its closing brace */
        len += it->rawlen - 1;
        memcpy(out + len, tail, strlen(tail));
        len += strlen(tail);
    }
    out[len++] = ']';
    out[len] = 0;
    bj_free(d);
    bbf_free(raw);
    return out;
}
static int ws_create(void *user, const char *name, char out_id[37], bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    if (out_id) out_id[0] = 0;
    if (!name || !*name || !out_id) return bbf_err(err, BBF_E_ARG, "app", "a workspace name is required");
    return bbf_store_create_workspace(&a->scfg, name, out_id, err);   /* local only (linking is an explicit action) */
}
/* PRV-011: in the product GUI run (startup host published) no brand is ever named automatically; headless callers of the
 * 1.4.0 context operations keep the earlier contract (open(ws, NULL) on a brandless workspace names one "Default") */
static int ws_open(void *user, const char *ws, const char *brand, bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    return ws_open_impl(a, ws, brand, bb_startup_host_get() == &a->su_host ? 0 : 1, err);
}
static int ws_close(void *user, bbf_error *err) {
    int rc = bbf_app_workspace_close((bbf_app *)user);
    return rc == BBF_OK ? BBF_OK : bbf_err(err, rc, "app", "the workspace could not close (a UI operation is still running)");
}
static int ws_last_selection(void *user, char ws[37], char brand[37]) {
    bbf_app *a = (bbf_app *)user;
    char *v;
    if (ws) ws[0] = 0;
    if (brand) brand[0] = 0;
    if (!a->settings) return BBF_E_UNAVAILABLE;
    v = bbf_settings_get(a->settings, "app.workspace", "");
    if (v && strlen(v) == 73 && v[36] == '|') {
        if (ws) { memcpy(ws, v, 36); ws[36] = 0; }
        if (brand) { memcpy(brand, v + 37, 36); brand[36] = 0; }
    }
    bbf_free(v);
    return BBF_OK;
}
static char *ws_brands_json(void *user, bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    if (!a->ws) { bbf_err(err, BBF_E_STATE, "app", "no workspace is open"); return NULL; }
    return bbf_brand_list_json(a->ws, err);
}
static int ws_brand_create(void *user, const char *name, const char *locale, char out_id[37], bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    if (out_id) out_id[0] = 0;
    if (!a->ws) return bbf_err(err, BBF_E_STATE, "app", "no workspace is open");
    return bbf_brand_create(a->ws, name, locale, out_id, err);
}

/* OD-8 account operations: bb_online (offline until the user acts) */
static int ac_state(void *user) { return bb_online_state(((bbf_app *)user)->online); }
static char *ac_current(void *user, bbf_error *err) { return bb_online_current_json(((bbf_app *)user)->online, err); }
static int ac_sign_in(void *user, const char *email, const char *password, bbf_error *err) {
    return bb_online_sign_in(((bbf_app *)user)->online, email, password, err);
}
static int ac_register(void *user, const char *email, const char *password, const char *invite, bbf_error *err) {
    return bb_online_register(((bbf_app *)user)->online, email, password, invite, err);
}
static int ac_sign_out(void *user, int keep, bbf_error *err) { return bb_online_sign_out(((bbf_app *)user)->online, keep, err); }
static int ac_recover(void *user, const char *email, bbf_error *err) { return bb_online_recover(((bbf_app *)user)->online, email, err); }
static char *ac_sync(void *user, bbf_error *err) { return bb_online_sync_json(((bbf_app *)user)->online, err); }
/* OD-10 (proposal, PH03-INT02 R2): the existing composition operations, each only on the user's explicit action */
static int ac_verify(void *user, const char *code, bbf_error *err) { return bb_online_verify_email(((bbf_app *)user)->online, code, err); }
static int ac_link(void *user, bbf_error *err) { return bb_online_link(((bbf_app *)user)->online, err); }
static int ac_sync_now(void *user, bbf_error *err) { return bb_online_sync_now(((bbf_app *)user)->online, err); }
static int ac_set_live(void *user, int on, bbf_error *err) {
    bb_online *o = ((bbf_app *)user)->online;
    if (on) return bb_online_stream_start(o, err);
    bb_online_stream_stop(o);
    return BBF_OK;
}
static int ac_export_start(void *user, bbf_error *err) { return bb_online_export_start(((bbf_app *)user)->online, err); }
static char *ac_status(void *user, bbf_error *err) { return bb_online_status_json(((bbf_app *)user)->online, err); }

/* OD-9 recovery operations: always a fresh diagnosis; the confirmation must be the token of the diagnosis shown */
static char *rc_diagnose(void *user, bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    if (compose_only(a, err) != BBF_OK) return NULL;
    return bbf_pkg_diagnose_json(a->pcfg.packages_root, a->app_root[0] ? a->app_root : NULL, err);
}
static int rc_exec(bbf_app *a, const char *confirmation, int action, char **report, bbf_error *err) {
    bb_rec_offer shown;
    int rc;
    if (report) *report = NULL;
    if (!confirmation || !*confirmation) return bbf_err(err, BBF_E_ARG, "app", "the confirmation shown to the user is required (nothing changed)");
    memset(&shown, 0, sizeof shown);
    shown.kind = action == BB_REC_ACT_SET_ASIDE ? BB_REC_SET_ASIDE : BB_REC_RESUME;
    if (action == BB_REC_ACT_SET_ASIDE) shown.set_aside_allowed = 1; else shown.resume_allowed = 1;
    bbf_strlcpy(shown.confirmation, confirmation, sizeof shown.confirmation);
    rc = bbf_app__recovery_execute(a, &shown, action, 1, report, err);   /* re-diagnoses; mismatch = BBF_E_CONFLICT */
    return rc;
}
static int rc_set_aside(void *user, const char *confirmation, char **report, bbf_error *err) {
    return rc_exec((bbf_app *)user, confirmation, BB_REC_ACT_SET_ASIDE, report, err);
}
static int rc_resume(void *user, const char *confirmation, int action, char **report, bbf_error *err) {
    if (action != BBF_PKG_RESUME_COMPLETE && action != BBF_PKG_RESUME_ROLLBACK) {
        if (report) *report = NULL;
        return bbf_err(err, BBF_E_ARG, "app", "complete or roll back must be chosen explicitly (nothing changed)");
    }
    return rc_exec((bbf_app *)user, confirmation, action, report, err);
}

/* PH04-AB-M1 R4: Agent host over bb_online (IR-L-01/02). Main thread; the wake fn may run on any thread. */
static int ag_identity(void *user, char account_id[37], char device_id[37]) {
    return bb_online_device(((bbf_app *)user)->online, account_id, device_id);
}
static int ag_account_state(void *user) { return bb_online_state(((bbf_app *)user)->online); }
static int ag_pump(void *user) { return bb_online_pump(((bbf_app *)user)->online); }
static int ag_set_wakeup(void *user, void (*fn)(void *u), void *u) { return bb_online_set_wakeup(((bbf_app *)user)->online, fn, u); }

/* online host callbacks */
static bbf_store *host_ws(void *app, bbf_scope *scope) {
    bbf_app *a = (bbf_app *)app;
    if (scope) { if (a->ws) *scope = a->ctx.scope; else memset(scope, 0, sizeof *scope); }
    return a->ws;
}
static int host_close(void *app, bbf_error *err) {
    int rc = bbf_app_workspace_close((bbf_app *)app);
    return rc == BBF_OK ? BBF_OK : bbf_err(err, rc, "app", "workspace did not close");
}

/* ------------------------------------------------------------------ PRV-R01: startup gate + workspace entry (internal)
 * See src/ui/bb_startup.h. Critical: data roots, jobs, host, storage, settings and the package registry. The update
 * service, missing optional packages, offline operation and remote services are never startup blockers. */
static int su_health(void *user, bb_startup_health *o) {
    bbf_app *a = (bbf_app *)user;
    static const int crit[] = { BBF_SVC_JOBS, BBF_SVC_HOST, BBF_SVC_STORAGE, BBF_SVC_SETTINGS };
    size_t i;
    memset(o, 0, sizeof *o);
    if (!a->have_paths) {
        o->reason = BB_SU_DATA_ROOT;
        o->status = a->recovery_status != BBF_OK ? a->recovery_status : BBF_E_IO;
        bbf_strlcpy(o->service, "platform", sizeof o->service);
        return 0;
    }
    for (i = 0; i < sizeof crit / sizeof crit[0]; i++)
        if (a->status[crit[i]] != BBF_OK) {
            o->reason = BB_SU_SERVICE;
            o->status = a->status[crit[i]];
            bbf_strlcpy(o->service, bbf_app_service_name(crit[i]), sizeof o->service);
            return 0;
        }
    if (a->quarantined || !a->pkg) {
        int st = a->status[BBF_SVC_PACKAGES];
        bbf_strlcpy(o->service, "packages", sizeof o->service);
        o->status = st != BBF_OK ? st : BBF_E_STATE;
        if (a->quarantined) o->reason = a->recovery_status != BBF_OK ? BB_SU_REGISTRY_UPDATE : BB_SU_REGISTRY_INCOMPATIBLE;
        else o->reason = st == BBF_E_BUSY ? BB_SU_REGISTRY_BUSY : st == BBF_E_INCOMPATIBLE ? BB_SU_REGISTRY_INCOMPATIBLE : BB_SU_REGISTRY;
        return 0;
    }
    return 1;
}

/* reopen what this run can reopen, then the gate asks su_health again (never a weaker mode: same §6 steps 3-5) */
static int su_recheck(void *user, bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    int rc;
    if ((rc = compose_only(a, err)) != BBF_OK) return rc;
    if (a->status[BBF_SVC_STORAGE] != BBF_OK) {   /* a read-only probe of the real store again */
        char *list = bbf_store_list_workspaces_json(&a->scfg, err);
        a->status[BBF_SVC_STORAGE] = list ? BBF_OK : (err && err->code ? err->code : BBF_E_IO);
        bbf_free(list);
        if (a->status[BBF_SVC_STORAGE] == BBF_OK && a->wsops.abi == 1) { a->ctx.workspace_ops = &a->wsops; ctx_sync(a); }
    }
    if (a->pkg && !a->quarantined) { bbf_err_clear(err); return BBF_OK; }
    if (a->quarantined && a->recovery_status != BBF_OK)   /* an updater restore must complete first: nothing reopened */
        return bbf_err(err, BBF_E_STATE, "app", "an interrupted update restore keeps the registry quarantined in this run: restart Blueberry");
    if ((rc = bbf_ui_quiesce(a->ui, APP_QUIESCE_MS)) != BBF_OK) return bbf_err(err, rc, "app", "a UI operation is still running (nothing changed)");
    if (a->jobs && bbf_jobs_active(a->jobs, NULL) > 0) return bbf_err(err, BBF_E_BUSY, "app", "jobs are running (nothing changed)");
    a->ctx.pkgmgr = NULL;
    a->ctx.update = NULL;
    a->ctx.generation++;
    close_packages_and_host(a);
    a->quarantined = 0;   /* recovery_status is OK here: the quarantine was a newer schema seen by the last open */
    if (!a->registry_bound) {
        int rb = bbf_pkgreg_bind_storage(a->pcfg.packages_root, NULL);
        a->registry_bound = rb == BBF_OK;
    }
    open_packages(a);
    open_host(a);
    reconcile(a);
    ctx_sync(a);
    bbf_log(a->pkg ? BBF_LOG_INFO : BBF_LOG_WARN, "app", "startup recheck: package registry %s", bbf_status_name(a->status[BBF_SVC_PACKAGES]));
    if (!a->pkg) return bbf_err(err, a->status[BBF_SVC_PACKAGES] != BBF_OK ? a->status[BBF_SVC_PACKAGES] : BBF_E_STATE, "app",
                                "the package registry still does not open");
    bbf_err_clear(err);
    return BBF_OK;
}
static char *su_diagnose(void *user, bbf_error *err) { return rc_diagnose(user, err); }
static int su_set_aside(void *user, const char *confirmation, char **report, bbf_error *err) { return rc_set_aside(user, confirmation, report, err); }
static int su_resume(void *user, const char *confirmation, int action, char **report, bbf_error *err) {
    return rc_resume(user, confirmation, action, report, err);
}

/* live (not archived, not deleted) brands of an open store: ids (n returned, < 0 error; BBF_E_NOT_IMPLEMENTED stub) */
static int su_live_brands(bbf_store *s, char ids[][37], int cap, char **raw_out, bbf_error *err) {
    char *raw = bbf_brand_list_json(s, err);
    bj_doc *d;
    const bj_val *it;
    int n = 0;
    if (raw_out) *raw_out = NULL;
    if (!raw) return err && err->code ? err->code : BBF_E_IO;
    d = bj_parse(raw, strlen(raw), 16, err);
    if (!d || !bj_is(bj_root(d), BJ_ARR)) { bj_free(d); bbf_free(raw); return bbf_err(err, BBF_E_FORMAT, "app", "brand list"); }
    for (it = bj_root(d)->child; it && n < cap; it = it->next) {
        const char *id = bj_str(bj_get(it, "id"));
        if (!id || strlen(id) != 36 || bj_is(bj_get(it, "archived"), BJ_TRUE) || bj_is(bj_get(it, "deleted"), BJ_TRUE)) continue;
        bbf_strlcpy(ids[n++], id, 37);
    }
    bj_free(d);
    if (raw_out) *raw_out = raw; else bbf_free(raw);
    return n;
}

/* preferred (when live) -> the workspace default (when live) -> the only live brand; BBF_E_STATE none; BBF_E_CONFLICT a choice */
static int su_pick_brand(bbf_store *s, const char *preferred, char out[37], bbf_error *err) {
    char ids[64][37], *def;
    bbf_scope sc;
    int n, i;
    out[0] = 0;
    def = bbf_ws_setting_get(s, "app.default_brand", "");
    n = su_live_brands(s, ids, 64, NULL, err);
    if (n == BBF_E_NOT_IMPLEMENTED) {   /* storage without brand listing: the scope check alone decides */
        if (preferred && strlen(preferred) == 36 && bbf_scope_for(s, preferred, &sc, NULL) == BBF_OK) bbf_strlcpy(out, preferred, 37);
        else if (def && strlen(def) == 36 && bbf_scope_for(s, def, &sc, NULL) == BBF_OK) bbf_strlcpy(out, def, 37);
        bbf_free(def);
        return out[0] ? (bbf_err_clear(err), BBF_OK) : bbf_err(err, BBF_E_STATE, "app", "the workspace has no brand yet: an initial Brand is required");
    }
    if (n < 0) { bbf_free(def); return n; }
    for (i = 0; preferred && strlen(preferred) == 36 && i < n; i++) if (!strcmp(ids[i], preferred)) bbf_strlcpy(out, preferred, 37);
    for (i = 0; !out[0] && def && strlen(def) == 36 && i < n; i++) if (!strcmp(ids[i], def)) bbf_strlcpy(out, def, 37);
    bbf_free(def);
    if (!out[0] && n == 1) bbf_strlcpy(out, ids[0], 37);
    if (out[0]) { bbf_err_clear(err); return BBF_OK; }
    if (n == 0) return bbf_err(err, BBF_E_STATE, "app", "the workspace has no brand yet: an initial Brand is required");
    return bbf_err(err, BBF_E_CONFLICT, "app", "the workspace has several brands and none was last used or default: choose one");
}

static int su_resolve(void *user, const char *ws_id, const char *preferred, char brand_out[37], bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    bbf_store *s;
    int rc;
    if (brand_out) brand_out[0] = 0;
    if ((rc = compose_only(a, err)) != BBF_OK) return rc;
    if (!ws_id || strlen(ws_id) != 36 || !brand_out) return bbf_err(err, BBF_E_ARG, "app", "workspace id required");
    if (a->ws && !strcmp(bbf_store_id(a->ws), ws_id)) return su_pick_brand(a->ws, preferred, brand_out, err);
    if (!(s = bbf_store_open(&a->scfg, ws_id, err))) return err && err->code ? err->code : BBF_E_IO;
    rc = su_pick_brand(s, preferred, brand_out, err);
    bbf_store_close(s);
    return rc;
}

static char *su_brands_of(void *user, const char *ws_id, bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    bbf_store *s;
    char ids[64][37], *raw = NULL, *out;
    int n, i, own;
    size_t len = 1, cap;
    if (compose_only(a, err) != BBF_OK) return NULL;
    if (!ws_id || strlen(ws_id) != 36) { bbf_err(err, BBF_E_ARG, "app", "workspace id required"); return NULL; }
    own = !(a->ws && !strcmp(bbf_store_id(a->ws), ws_id));
    s = own ? bbf_store_open(&a->scfg, ws_id, err) : a->ws;
    if (!s) return NULL;
    n = su_live_brands(s, ids, 64, &raw, err);
    if (own) bbf_store_close(s);
    if (n < 0) return NULL;
    {   /* the live brands only, as the storage listed them */
        bj_doc *d = bj_parse(raw, strlen(raw), 16, err);
        const bj_val *it;
        cap = strlen(raw) + 4;
        out = d ? (char *)bbf_alloc(cap) : NULL;
        if (!out) { bj_free(d); bbf_free(raw); if (d) bbf_err(err, BBF_E_INTERNAL, "app", "out of memory"); return NULL; }
        out[0] = '[';
        for (it = bj_root(d)->child; it; it = it->next) {
            const char *id = bj_str(bj_get(it, "id"));
            int live = 0;
            for (i = 0; id && i < n; i++) if (!strcmp(ids[i], id)) live = 1;
            if (!live || len + it->rawlen + 2 >= cap) continue;
            if (len > 1) out[len++] = ',';
            memcpy(out + len, it->raw, it->rawlen);
            len += it->rawlen;
        }
        out[len++] = ']';
        out[len] = 0;
        bj_free(d);
    }
    bbf_free(raw);
    return out;
}

static int su_name_ok(const char *n) {
    if (!n) return 0;
    while (*n == ' ' || *n == '\t') n++;
    return *n != 0;
}

/* the initial Brand of an open store with no live brand: created, made the workspace default */
static int su_initial_brand(bbf_store *s, const char *name, const char *locale, char out[37], bbf_error *err) {
    char ids[4][37];
    int n, rc;
    n = su_live_brands(s, ids, 4, NULL, err);
    if (n > 0) return bbf_err(err, BBF_E_STATE, "app", "the workspace already has a brand (nothing changed)");
    if (n < 0 && n != BBF_E_NOT_IMPLEMENTED) return n;
    if ((rc = bbf_brand_create(s, name, locale, out, err)) != BBF_OK) return rc;
    return bbf_ws_setting_set(s, "app.default_brand", out, err);
}

static int su_create_initial(void *user, const char *ws_name, const char *brand_name, const char *locale, char ws_out[37],
                             char brand_out[37], bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    bbf_store *s;
    int rc;
    if (ws_out) ws_out[0] = 0;
    if (brand_out) brand_out[0] = 0;
    if ((rc = compose_only(a, err)) != BBF_OK) return rc;
    if (!ws_out || !brand_out || !su_name_ok(ws_name) || !su_name_ok(brand_name))
        return bbf_err(err, BBF_E_ARG, "app", "a workspace name and an initial Brand name are both required (nothing created)");
    if (!locale || (strcmp(locale, "fa") && strcmp(locale, "en"))) locale = a->locale == BBF_LOCALE_FA ? "fa" : "en";
    if ((rc = bbf_store_create_workspace(&a->scfg, ws_name, ws_out, err)) != BBF_OK) { ws_out[0] = 0; return rc; }
    /* from here the workspace exists: a failure leaves it brandless, which the entry offers for initial Brand setup */
    if (!(s = bbf_store_open(&a->scfg, ws_out, err))) return err && err->code ? err->code : BBF_E_IO;
    rc = su_initial_brand(s, brand_name, locale, brand_out, err);
    bbf_store_close(s);
    if (rc != BBF_OK) { brand_out[0] = 0; bbf_log(BBF_LOG_WARN, "app", "workspace created without its initial brand (recoverable): %s", bbf_status_name(rc)); return rc; }
    bbf_err_clear(err);
    return BBF_OK;   /* the shell opens it through the workspace operations (quiesced switch) */
}

static int su_add_initial_brand(void *user, const char *ws_id, const char *brand_name, const char *locale, char brand_out[37],
                                bbf_error *err) {
    bbf_app *a = (bbf_app *)user;
    bbf_store *s;
    int rc;
    if (brand_out) brand_out[0] = 0;
    if ((rc = compose_only(a, err)) != BBF_OK) return rc;
    if (!ws_id || strlen(ws_id) != 36 || !brand_out || !su_name_ok(brand_name))
        return bbf_err(err, BBF_E_ARG, "app", "an initial Brand name is required (nothing created)");
    if (!locale || (strcmp(locale, "fa") && strcmp(locale, "en"))) locale = a->locale == BBF_LOCALE_FA ? "fa" : "en";
    if (a->ws && !strcmp(bbf_store_id(a->ws), ws_id)) rc = su_initial_brand(a->ws, brand_name, locale, brand_out, err);
    else {
        if (!(s = bbf_store_open(&a->scfg, ws_id, err))) return err && err->code ? err->code : BBF_E_IO;
        rc = su_initial_brand(s, brand_name, locale, brand_out, err);
        bbf_store_close(s);
    }
    if (rc != BBF_OK) { brand_out[0] = 0; return rc; }
    bbf_err_clear(err);
    return BBF_OK;
}

static void install_startup_host(bbf_app *a) {
    memset(&a->su_host, 0, sizeof a->su_host);
    a->su_host.user = a;
    a->su_host.health = su_health;
    a->su_host.diagnose_json = su_diagnose;
    a->su_host.set_aside = su_set_aside;
    a->su_host.resume = su_resume;
    a->su_host.recheck = su_recheck;
    a->su_host.brands_json_of = su_brands_of;
    a->su_host.resolve_brand = su_resolve;
    a->su_host.create_initial = su_create_initial;
    a->su_host.add_initial_brand = su_add_initial_brand;
}

static void install_ops(bbf_app *a) {
    bb_online_host h;
    BBF_STRUCT_INIT_HEADER(a->wsops, bbf_ui_workspace_ops, 1);
    a->wsops.user = a;
    a->wsops.list_json = ws_list_json;
    a->wsops.create = ws_create;
    a->wsops.open = ws_open;
    a->wsops.close = ws_close;
    a->wsops.last_selection = ws_last_selection;
    a->wsops.brands_json = ws_brands_json;
    a->wsops.brand_create = ws_brand_create;
    a->ctx.workspace_ops = a->status[BBF_SVC_STORAGE] == BBF_OK ? &a->wsops : NULL;

    memset(&h, 0, sizeof h);
    h.app = a;
    h.settings = a->settings;
    h.jobs = a->jobs;
    bbf_path_join(a->exports_dir, sizeof a->exports_dir, bbf_root(&a->paths, BBF_ROOT_BASE), "exports");
    h.exports_dir = a->exports_dir;
    h.staging_dir = bbf_root(&a->paths, BBF_ROOT_TEMP);
    h.workspace = host_ws;
    h.close_workspace = host_close;
    a->online = a->settings ? bb_online_new(&h) : NULL;   /* offline: constructing it touches no network */
    BBF_STRUCT_INIT_HEADER(a->acops, bbf_ui_account_ops, 1);
    a->acops.user = a;
    a->acops.state = ac_state;
    a->acops.current_json = ac_current;
    a->acops.sign_in = ac_sign_in;
    a->acops.register_account = ac_register;
    a->acops.sign_out = ac_sign_out;
    a->acops.recover = ac_recover;
    a->acops.sync_json = ac_sync;
    a->acops.verify_email = ac_verify;      /* OD-10 proposal (size-gated) */
    a->acops.link_workspace = ac_link;
    a->acops.sync_now = ac_sync_now;
    a->acops.set_live = ac_set_live;
    a->acops.export_start = ac_export_start;
    a->acops.status_json = ac_status;
    a->ctx.account_ops = a->online ? &a->acops : NULL;
    if (a->online) {   /* offline-first: publishing opens no connection; the transport refuses until the user signs in */
        memset(&a->agent_host, 0, sizeof a->agent_host);
        a->agent_host.user = a;
        a->agent_host.transport = bb_online_agent_transport(a->online);
        a->agent_host.identity = ag_identity;
        a->agent_host.account_state = ag_account_state;
        a->agent_host.pump = ag_pump;
        a->agent_host.set_wakeup = ag_set_wakeup;
        if (a->scfg.user_root && bbf_path_join(a->agent_rec_dir, sizeof a->agent_rec_dir, a->scfg.user_root, "agent-recovery") == BBF_OK)
            a->agent_host.recovery_dir = a->agent_rec_dir;
        bb_agent_host_publish(&a->agent_host);
    }

    BBF_STRUCT_INIT_HEADER(a->rcops, bbf_ui_recovery_ops, 1);
    a->rcops.user = a;
    a->rcops.diagnose_json = rc_diagnose;
    a->rcops.set_aside = rc_set_aside;
    a->rcops.resume = rc_resume;
    a->ctx.recovery_ops = &a->rcops;
}

/* INT3 composition handle for headless callers and tests (internal header bbf_app_online.h) */
bb_online *bbf_app__online(bbf_app *a) { return a ? a->online : NULL; }
const bbf_ui_context *bbf_app__context(bbf_app *a) { return a ? &a->ctx : NULL; }
bbf_jobs *bbf_app__jobs(bbf_app *a) { return a ? a->jobs : NULL; }
bbf_settings *bbf_app__settings(bbf_app *a) { return a ? a->settings : NULL; }   /* PH03-INT02: UI-driven E2E binds the shell like bbf_ui_new */
const struct bb_startup_host *bbf_app__startup_host(bbf_app *a) {   /* PRV-R01 tests: the host a GUI run publishes */
    if (!a) return NULL;
    if (!a->su_host.health) install_startup_host(a);
    return &a->su_host;
}
