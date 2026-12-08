/* Composition root. Owner: A-CORE.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_app.c @ e078bf7 (single wiring point, offline startup
 * report). Wires every service through the real compile/link seam and records each service's actual initialisation
 * status (stubs report NOT_IMPLEMENTED, never success). No network access, no install, no download at startup.
 * Data roots are created only when a data root is given or the GUI runs; headless CLI probes (--status) write
 * nothing and log to stderr. */
#include "bbf/bbf_app.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_ui.h"
#include <stdio.h>
#include <string.h>

struct bbf_app {
    int status[BBF_SVC_COUNT];
    int headless;
    double startup_ms;
    bbf_jobs *jobs;
    bbf_host *host;
    bbf_settings *settings;
    bbf_pkgmgr *pkg;
    bbf_ui *ui;
    bbf_trust_gate gate;
    int have_gate;
    bbf_paths paths;
    int have_paths;
    char report[2048];
};

static int app_is_loaded(void *user, const char *id) { return bbf_host_is_loaded((bbf_host *)user, id) == 1; }

const char *bbf_app_service_name(int svc) {
    static const char *n[BBF_SVC_COUNT] = { "platform", "log", "jobs", "host", "storage", "settings", "packages", "ui" };
    return (svc >= 0 && svc < BBF_SVC_COUNT) ? n[svc] : "unknown";
}

bbf_app *bbf_app_init(const bbf_app_config *cfg, bbf_error *err) {
    bbf_app *a;
    bbf_error e;
    double t0 = bbf_now();
    size_t used;
    int i;
    if (!cfg || cfg->abi != 1 || cfg->size < (uint32_t)sizeof(bbf_app_config)) {
        bbf_err(err, BBF_E_INCOMPATIBLE, "app", "bbf_app_config abi/size mismatch");
        return NULL;
    }
    a = (bbf_app *)bbf_alloc(sizeof *a);
    if (!a) { bbf_err(err, BBF_E_INTERNAL, "app", "out of memory"); return NULL; }
    memset(a, 0, sizeof *a);
    a->headless = cfg->headless;

    a->status[BBF_SVC_PLATFORM] = bbf_platform_init(&e);
    if (a->status[BBF_SVC_PLATFORM] == BBF_OK && ((cfg->data_root && *cfg->data_root) || !cfg->headless))
        a->have_paths = bbf_paths_init(&a->paths, cfg->data_root, &e) == BBF_OK;
    {
        bbf_log_config lc;
        BBF_STRUCT_INIT_HEADER(lc, bbf_log_config, 1);
        lc.dir = a->have_paths ? bbf_root(&a->paths, BBF_ROOT_LOGS) : NULL;
        lc.min_level = BBF_LOG_INFO;
        a->status[BBF_SVC_LOG] = bbf_log_open(&lc, &e);
    }
    {
        bbf_jobs_config jc;
        BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
        jc.workers = 2;
        a->jobs = bbf_jobs_new(&jc, &e);
        a->status[BBF_SVC_JOBS] = a->jobs ? BBF_OK : e.code;
    }
    {
        bbf_store_config sc;
        BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
        /* storage is probed without side effects: listing workspaces under no root must not create anything */
        {
            char *list = bbf_store_list_workspaces_json(&sc, &e);
            a->status[BBF_SVC_STORAGE] = list ? BBF_OK : e.code;
            bbf_free(list);
        }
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
    /* D-05 (CR-002): the host's trust gate is bound to the package manager. No package manager -> trust = NULL and no
     * native module can load (fail-closed). The package manager learns which binaries the host holds loaded. */
    if (a->pkg && bbf_pkg_trust_gate(a->pkg, &a->gate, &e) == BBF_OK) a->have_gate = 1;
    {
        bbf_host_config hc;
        BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
        hc.jobs = a->jobs;
        hc.trust = a->have_gate ? &a->gate : NULL;   /* fail-closed without a package manager */
        hc.locale = cfg->locale == BBF_LOCALE_FA ? "fa" : "en";
        if (a->have_paths) {
            static const char *roots[BBF_ROOT_COUNT];
            int r;
            for (r = 0; r < BBF_ROOT_COUNT; r++) roots[r] = a->paths.root[r];
            hc.root_paths = roots;
        }
        a->host = bbf_host_new(&hc, &e);
        a->status[BBF_SVC_HOST] = a->host ? BBF_OK : e.code;
    }
    if (a->pkg && a->host) bbf_pkg_set_loaded_query(a->pkg, app_is_loaded, a->host);
    if (!a->headless) {
        bbf_ui_services us;
        BBF_STRUCT_INIT_HEADER(us, bbf_ui_services, 1);
        us.host = a->host;
        us.settings = a->settings;
        us.jobs = a->jobs;
        a->ui = bbf_ui_new(&us, &e);
        a->status[BBF_SVC_UI] = a->ui ? BBF_OK : e.code;
    } else {
        a->status[BBF_SVC_UI] = BBF_E_UNAVAILABLE;   /* headless: no window by request */
    }
    a->startup_ms = (bbf_now() - t0) * 1000.0;

    used = (size_t)snprintf(a->report, sizeof a->report,
                            "Blueberry %s (contract %s, core API %u, module ABI %u, %s, channel %s, source %s)\n"
                            "ENGINEERING BUILD - NOT A RELEASE. Service status (NOT_IMPLEMENTED = contract only in this build):\n",
                            bbf_build()->core_version, bbf_build()->contract_version, (unsigned)bbf_build()->core_api,
                            (unsigned)bbf_build()->module_abi, bbf_build()->platform, bbf_build()->channel,
                            bbf_build()->source_sha);
    for (i = 0; i < BBF_SVC_COUNT && used < sizeof a->report; i++)
        used += (size_t)snprintf(a->report + used, sizeof a->report - used, "  %-9s %s\n", bbf_app_service_name(i),
                                 bbf_status_name(a->status[i]));
    if (used < sizeof a->report)
        snprintf(a->report + used, sizeof a->report - used, "  startup  %.3f ms, network access: none\n", a->startup_ms);
    bbf_err_clear(err);
    return a;
}

void bbf_app_shutdown(bbf_app *a) {
    if (!a) return;
    bbf_ui_free(a->ui);
    bbf_host_free(a->host);          /* before the package manager: the host's trust gate borrows it */
    if (a->pkg) bbf_pkg_set_loaded_query(a->pkg, NULL, NULL);
    bbf_pkg_close(a->pkg);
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
    if (!a->ui) return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "app", "native UI shell is not implemented in G0 (B-UI, G1)");
    return bbf_ui_run(a->ui, err);
}
