/* blueberry entrypoint. Owner: A-CORE.
 *   blueberry --version        build identity (contract, core API, module ABI, source SHA; PH09: release version, build id)
 *   blueberry --build-info     the same identity as one JSON object (PH09-REL-I01; read-only, creates nothing)
 *   blueberry --status         startup report (probe mode: read-only, creates nothing, no recovery, no network)
 *   blueberry --diagnose-packages  read-only package registry diagnosis JSON (PH03 CR-D1; creates/locks/changes nothing)
 *   blueberry --provision ...  PRV-R03: plan / install / download / status of the accepted packages (bb_provision_cli.c)
 *   blueberry                  composes every service (CR-003 r2 §6) and runs the native UI
 * Launcher arguments (CR-002 D-08), accepted before the mode: --bb-version <v> [--bb-trial].
 * Exit codes: 0 ok, 2 usage, 3 not implemented (no native UI in this configuration), 4 startup/UI failure.
 * No network access, no installs. */
#include "bbf/bbf_app.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <string.h>

#ifndef BB_RELEASE_VERSION
#define BB_RELEASE_VERSION "0.0.0"
#endif
#ifndef BB_BUILD_ID
#define BB_BUILD_ID "unknown"
#endif
#ifndef BB_DIST_CHANNEL
#define BB_DIST_CHANNEL "engineering"
#endif
#ifndef BB_TRUST_MODE
#define BB_TRUST_MODE "engineering-unsigned"
#endif

#ifdef BB_HAVE_PROVISION
int bb_provision_main(int argc, char **argv);   /* src/provision/bb_provision_cli.c (PRV-R03) */
#endif

int main(int argc, char **argv) {
    bbf_app_config cfg;
    bbf_error err;
    bbf_app *app;
    int rc, i = 1, trial = 0;
    const char *launch_version = NULL, *mode;
    while (i < argc) {
        if (!strcmp(argv[i], "--bb-version") && i + 1 < argc) { launch_version = argv[i + 1]; i += 2; }
        else if (!strcmp(argv[i], "--bb-trial")) { trial = 1; i++; }
        else break;
    }
    mode = i < argc ? argv[i] : "";
    if (!strcmp(mode, "--version")) {
        const bbf_build_info *b = bbf_build();
        printf("blueberry %s contract=%s core_api=%u module_abi=%u platform=%s channel=%s source=%s release=%s build=%s trust=%s\n",
               b->core_version, b->contract_version, (unsigned)b->core_api, (unsigned)b->module_abi, b->platform, b->channel,
               b->source_sha, BB_RELEASE_VERSION, BB_BUILD_ID, BB_TRUST_MODE);
        return 0;
    }
    if (!strcmp(mode, "--build-info")) {   /* PH09-REL-I01: machine-readable identity (SET-05 About / support) */
        const bbf_build_info *b = bbf_build();
        printf("{\"product\":\"blueberry-core\",\"release_version\":\"%s\",\"launched_version\":\"%s\",\"build_id\":\"%s\","
               "\"source_sha\":\"%s\",\"core_version\":\"%s\",\"contract_version\":\"%s\",\"core_api\":%u,\"module_abi\":%u,"
               "\"platform\":\"%s\",\"channel\":\"%s\",\"dist_channel\":\"%s\",\"trust\":\"%s\",\"signed\":false,\"release\":false}\n",
               BB_RELEASE_VERSION, launch_version && bbf_version_package_valid(launch_version) ? launch_version : "", BB_BUILD_ID, b->source_sha, b->core_version,
               b->contract_version, (unsigned)b->core_api, (unsigned)b->module_abi, b->platform, b->channel, BB_DIST_CHANNEL, BB_TRUST_MODE);
        return 0;
    }
#ifdef BB_HAVE_PROVISION
    if (!strcmp(mode, "--provision")) return bb_provision_main(argc - i - 1, argv + i + 1);   /* PRV-R03 */
#endif
    if (!strcmp(mode, "--diagnose-packages")) {
        char *j;
        if (i + 1 < argc) { fprintf(stderr, "usage: blueberry --diagnose-packages\n"); return 2; }
        memset(&err, 0, sizeof err);
        bbf_platform_init(NULL);
        j = bbf_app_diagnose_packages(NULL, &err);
        if (!j) { fprintf(stderr, "diagnosis failed: %s (%s)\n", bbf_status_name(err.code), err.message); return 4; }
        printf("%s\n", j);
        bbf_free(j);
        return 0;
    }
    if ((*mode && strcmp(mode, "--status") != 0) || (i < argc && i + 1 < argc)) {
        fprintf(stderr, "usage: blueberry [--bb-version V [--bb-trial]] [--version | --build-info | --status | --diagnose-packages]\n");
        return 2;
    }
    BBF_STRUCT_INIT_HEADER(cfg, bbf_app_config, 1);
    cfg.headless = !strcmp(mode, "--status");
    cfg.locale = -1;
    cfg.launch_version = launch_version;
    cfg.trial = trial;
    app = bbf_app_init(&cfg, &err);
    if (!app) {
        fprintf(stderr, "startup failed: %s (%s)\n", bbf_status_name(err.code), err.message);
        return 4;
    }
    fputs(bbf_app_startup_report(app), stdout);
    fflush(stdout);
    rc = 0;
    if (!cfg.headless) {
        int r = bbf_app_run(app, &err);
        if (r == BBF_E_NOT_IMPLEMENTED) {
            fprintf(stderr, "%s: %s\n", bbf_status_name(r), err.message);
            rc = 3;
        } else if (r != BBF_OK) {
            fprintf(stderr, "UI failed: %s (%s)\n", bbf_status_name(r), err.message);
            rc = 4;
        }
    }
    bbf_app_shutdown(app);
    return rc;
}
