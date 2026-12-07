/* Contract test: G0 stubs never report success. Every not-yet-implemented service returns BBF_E_NOT_IMPLEMENTED (or
 * BBF_E_ARG for a NULL handle / BBF_E_UNAVAILABLE for an absent capability) and never a usable handle; the composition
 * root reports each service truthfully. Owner: A-CORE. When an owner implements a service, the matching check here
 * is moved to that owner's real tests through a PH02-CR (A updates this file). */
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
#include <string.h>

#define NOT_SUCCESS(x) ((x) != BBF_OK && (x) != BBF_CANCELLED)

int main(void) {
    bbf_error e;
    int i;
    /* jobs */
    {
        bbf_jobs_config jc;
        BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
        jc.workers = 1;
        CHECK(bbf_jobs_new(&jc, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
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
        CHECK(bbf_host_new(&hc, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_host_require(NULL, "media@1", &mi, &e) == NULL && mi == NULL && NOT_SUCCESS(e.code));
        CHECK(bbf_host_unload(NULL, "x", 10, &e) == BBF_E_ARG);
        CHECK(bbf_host_is_loaded(NULL, "x") == 0);
        CHECK(NOT_SUCCESS(bbf_caps_count(NULL)));
    }
    /* platform */
    {
        bbf_paths p;
        uint64_t freeb = 1;
        CHECK(bbf_paths_init(&p, NULL, &e) == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_disk_free_bytes(".", &freeb) == BBF_E_NOT_IMPLEMENTED && freeb == 0);
        CHECK(bbf_write_file_atomic("x", "y", 1) == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_thread_start(NULL, NULL) == NULL && bbf_mutex_new() == NULL);
        CHECK(bbf_net_url_policy("https://api.github.com/repos/x/y/releases", &e) == BBF_E_UNAVAILABLE);
        CHECK(bbf_net_url_policy("http://example.com/catalog.json", &e) == BBF_E_FORBIDDEN);
        CHECK(bbf_net_url_policy("http://127.0.0.1:8080/catalog.json", &e) == BBF_OK);
        CHECK(bbf_net_url_policy("http://user@127.0.0.1/x", &e) == BBF_E_FORBIDDEN);
        CHECK(bbf_net_url_policy("ftp://127.0.0.1/x", &e) == BBF_E_UNSUPPORTED);
        CHECK(bbf_net_url_policy("C:/offline/import", &e) == BBF_OK);
        CHECK(bbf_net_available() == 0);
    }
    /* crypto: no signature is ever valid before verification exists */
    CHECK(NOT_SUCCESS(bbf_ed25519_verify("00", "m", 1, "00")));
    {
        unsigned char b[4];
        CHECK(bbf_random_bytes(b, sizeof b) == BBF_E_NOT_IMPLEMENTED);
    }
    /* storage + settings (C seed) */
    {
        bbf_store_config sc;
        char id[37];
        bbf_appearance ap;
        int fell = 0;
        BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
        CHECK(bbf_store_open(&sc, "00000000-0000-4000-8000-000000000000", &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_store_create_workspace(&sc, "w", id, &e) == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_tx_begin(NULL, &e) == BBF_E_ARG);
        CHECK(bbf_settings_open("x", &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
        BBF_STRUCT_INIT_HEADER(ap, bbf_appearance, 1);
        CHECK(bbf_settings_get_appearance(NULL, &ap, &fell, &e) == BBF_E_ARG);
    }
    /* packages (D seed): production trust is empty, nothing installs */
    {
        bbf_pkg_config pc;
        BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
        CHECK(bbf_pkg_open(&pc, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_pkg_install(NULL, "runtime.ffmpeg-min", "*", NULL, &e) == BBF_E_ARG);
        CHECK(bbf_pkg_trust_count(NULL) == BBF_E_ARG);
        CHECK(NOT_SUCCESS(bbf_extract_zip_safe("a.zip", "d", NULL, 0, &e)));
        CHECK(bbf_path_component_safe("fonts/vazirmatn.ttf") == 0);   /* predicate stubs fail closed */
        CHECK(bbf_path_component_safe("../escape") == 0);
        CHECK(bbf_pkg_active(NULL, "runtime.ffmpeg-min", NULL, 0, NULL, 0) == 0);
    }
    /* ui (B seed) */
    {
        bbf_ui_services us;
        BBF_STRUCT_INIT_HEADER(us, bbf_ui_services, 1);
        CHECK(bbf_ui_new(&us, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_ui_run(NULL, &e) == BBF_E_ARG);
    }
    /* composition root: every service status is truthful, none claims ready except platform */
    {
        bbf_app_config cfg;
        bbf_app *a;
        BBF_STRUCT_INIT_HEADER(cfg, bbf_app_config, 1);
        cfg.headless = 1;
        a = bbf_app_init(&cfg, &e);
        CHECK(a != NULL);
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_PLATFORM), BBF_OK);
        for (i = BBF_SVC_LOG; i < BBF_SVC_COUNT; i++) CHECK(NOT_SUCCESS(bbf_app_service_status(a, i)));
        CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_UI), BBF_E_UNAVAILABLE);   /* headless by request */
        CHECK(strstr(bbf_app_startup_report(a), "NOT A RELEASE") != NULL);
        CHECK(strstr(bbf_app_startup_report(a), "network access: none") != NULL);
        CHECK(bbf_app_run(a, &e) == BBF_E_NOT_IMPLEMENTED);
        bbf_app_shutdown(a);
        cfg.size = 4;
        CHECK(bbf_app_init(&cfg, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);   /* struct size negotiation */
        CHECK(bbf_app_init(NULL, &e) == NULL);
    }
    return CHECK_DONE("test_stubs");
}
