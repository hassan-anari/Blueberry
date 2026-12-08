/* Contract test: stubs never report success, delivered services never pretend to be stubs. Configuration-aware: the
 * build passes BB_REAL_STORAGE / BB_REAL_PACKAGES / BB_REAL_UI (1 when the owner's real implementation is compiled).
 * Stub configuration: every not-yet-implemented service returns exactly BBF_E_NOT_IMPLEMENTED (BBF_E_ARG for NULL,
 * BBF_E_UNAVAILABLE for an absent capability) and never a usable handle. Real configuration: NULL/argument contracts
 * still hold and the service must not answer NOT_IMPLEMENTED; behaviour is covered by the owner's and E's suites.
 * The composition root reports each service truthfully in both. Owner: A-CORE. */
#include "bbf/bbf_app.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_ui.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

#ifndef BB_REAL_STORAGE
#define BB_REAL_STORAGE 0
#endif
#ifndef BB_REAL_PACKAGES
#define BB_REAL_PACKAGES 0
#endif
#ifndef BB_REAL_UI
#define BB_REAL_UI 0
#endif

#define NOT_SUCCESS(x) ((x) != BBF_OK && (x) != BBF_CANCELLED)

int main(void) {
    bbf_error e;
    int i;
    /* jobs: implemented in A1 (tests/core/test_jobs.c); NULL-handle contract re-checked */
    {
        CHECK(bbf_job_submit(NULL, "core", "t", NULL, NULL, &e) == NULL && e.code == BBF_E_ARG);
        CHECK(bbf_job_done(NULL) == 0 && bbf_job_wait(NULL, 0) == 0 && bbf_job_result(NULL) == BBF_E_ARG);
        bbf_job_cancel(NULL); bbf_job_release(NULL); bbf_job_progress(NULL, 0.5, "x");   /* NULL-safe */
        CHECK(bbf_jobs_wait_change(NULL, 7, 0) == 7);
    }
    /* host + caps */
    {
        bbf_host_config hc;
        bbf_module_inst *mi = (bbf_module_inst *)&e;
        BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
        CHECK(bbf_host_new(&hc, &e) == NULL && e.code == BBF_E_ARG);   /* implemented in A1: no job pool -> ARG */
        CHECK(bbf_host_require(NULL, "media@1", &mi, &e) == NULL && mi == NULL && NOT_SUCCESS(e.code));
        CHECK(bbf_host_unload(NULL, "x", 10, &e) == BBF_E_ARG);
        CHECK(bbf_host_is_loaded(NULL, "x") == 0);
        CHECK(NOT_SUCCESS(bbf_caps_count(NULL)));
    }
    /* platform: implemented in A1 (tests/core/test_platform.c); only the network policy is re-checked here */
    {
        CHECK(bbf_net_url_policy("https://api.github.com/repos/x/y/releases", &e) == BBF_E_UNAVAILABLE);
        CHECK(bbf_net_url_policy("http://example.com/catalog.json", &e) == BBF_E_FORBIDDEN);
        CHECK(bbf_net_url_policy("http://127.0.0.1:8080/catalog.json", &e) == BBF_OK);
        CHECK(bbf_net_available() == 0);
    }
    /* crypto: no signature is ever valid before verification exists */
    CHECK(NOT_SUCCESS(bbf_ed25519_verify("00", "m", 1, "00")));
    /* storage + settings (C). Configuration-aware (B REQ-3 / C CR-C-03): BB_REAL_STORAGE is set by the build when C's
     * real SQLite store is compiled; otherwise the seed stub must answer NOT_IMPLEMENTED exactly. */
    {
        bbf_store_config sc;
        char id[37];
        bbf_appearance ap;
        int fell = 0, r;
        bbf_store *st;
        BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);   /* no roots configured: nothing may be created */
        st = bbf_store_open(&sc, "00000000-0000-4000-8000-000000000000", &e);
        CHECK(st == NULL && NOT_SUCCESS(e.code));
        r = bbf_store_create_workspace(&sc, "w", id, &e);
        CHECK(NOT_SUCCESS(r));
#if BB_REAL_STORAGE
        CHECK(e.code != BBF_E_NOT_IMPLEMENTED && r != BBF_E_NOT_IMPLEMENTED);   /* a delivered service is not a stub */
#else
        CHECK(r == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_settings_open("x", &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
#endif
        CHECK(bbf_tx_begin(NULL, &e) == BBF_E_ARG);
        BBF_STRUCT_INIT_HEADER(ap, bbf_appearance, 1);
        CHECK(bbf_settings_get_appearance(NULL, &ap, &fell, &e) == BBF_E_ARG);
    }
    /* packages (D): production trust is empty, nothing installs from a NULL manager */
    {
        bbf_pkg_config pc;
        BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
        CHECK(bbf_pkg_install(NULL, "runtime.ffmpeg-min", "*", NULL, &e) == BBF_E_ARG);
        CHECK(bbf_pkg_trust_count(NULL) == BBF_E_ARG);
        CHECK(NOT_SUCCESS(bbf_extract_zip_safe("a.zip", "d", NULL, 0, &e)));
        CHECK(bbf_path_component_safe("../escape") == 0);
        CHECK(bbf_pkg_active(NULL, "runtime.ffmpeg-min", NULL, 0, NULL, 0) == 0);
#if BB_REAL_PACKAGES
        CHECK(bbf_path_component_safe("fonts") == 1);
#else
        CHECK(bbf_pkg_open(&pc, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_path_component_safe("fonts/vazirmatn.ttf") == 0);   /* predicate stubs fail closed */
#endif
    }
    /* ui (B): a native backend must never be exercised here (it may open a window); NULL contract in both modes */
    {
        CHECK(bbf_ui_run(NULL, &e) == BBF_E_ARG);
#if !BB_REAL_UI
        {
            bbf_ui_services us;
            BBF_STRUCT_INIT_HEADER(us, bbf_ui_services, 1);
            CHECK(bbf_ui_new(&us, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
        }
#endif
    }
    /* composition root: every service status is truthful */
    {
        bbf_app_config cfg;
        bbf_app *a;
        BBF_STRUCT_INIT_HEADER(cfg, bbf_app_config, 1);
        cfg.headless = 1;
        a = bbf_app_init(&cfg, &e);
        CHECK(a != NULL);
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_PLATFORM), BBF_OK);
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_LOG), BBF_OK);    /* A1: log, jobs, host implemented */
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_JOBS), BBF_OK);
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_HOST), BBF_OK);
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_UI), BBF_E_UNAVAILABLE);   /* headless by request */
#if BB_REAL_STORAGE
        CHECK(bbf_app_service_status(a, BBF_SVC_STORAGE) != BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_app_service_status(a, BBF_SVC_SETTINGS) != BBF_E_NOT_IMPLEMENTED);
#else
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_STORAGE), BBF_E_NOT_IMPLEMENTED);
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_SETTINGS), BBF_E_NOT_IMPLEMENTED);
#endif
#if BB_REAL_PACKAGES
        CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) != BBF_E_NOT_IMPLEMENTED);
#else
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_PACKAGES), BBF_E_NOT_IMPLEMENTED);
#endif
        for (i = BBF_SVC_STORAGE; i < BBF_SVC_COUNT; i++) CHECK(bbf_app_service_status(a, i) != BBF_CANCELLED);
        CHECK(strstr(bbf_app_startup_report(a), "NOT A RELEASE") != NULL);
        CHECK(strstr(bbf_app_startup_report(a), "network access: none") != NULL);
#if !BB_REAL_UI
        CHECK(bbf_app_run(a, &e) == BBF_E_NOT_IMPLEMENTED);
#endif
        bbf_app_shutdown(a);
        cfg.size = 4;
        CHECK(bbf_app_init(&cfg, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);   /* struct size negotiation */
        CHECK(bbf_app_init(NULL, &e) == NULL);
    }
    printf("config real_storage=%d real_packages=%d real_ui=%d\n", BB_REAL_STORAGE, BB_REAL_PACKAGES, BB_REAL_UI);
    return CHECK_DONE("test_stubs");
}
