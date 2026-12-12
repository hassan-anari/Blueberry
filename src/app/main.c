/* blueberry entrypoint. Owner: A-CORE.
 *   blueberry --version        build identity (contract, core API, module ABI, source SHA)
 *   blueberry --status         startup report (probe mode: read-only, creates nothing, no recovery, no network)
 *   blueberry --diagnose-packages  read-only package registry diagnosis JSON (PH03 CR-D1; creates/locks/changes nothing)
 *   blueberry                  composes every service (CR-003 r2 §6) and runs the native UI
 * Launcher arguments (CR-002 D-08), accepted before the mode: --bb-version <v> [--bb-trial].
 * Exit codes: 0 ok, 2 usage, 3 not implemented (no native UI in this configuration), 4 startup/UI failure.
 * No network access, no installs. */
#include "bbf/bbf_app.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <string.h>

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
        printf("blueberry %s contract=%s core_api=%u module_abi=%u platform=%s channel=%s source=%s\n", b->core_version,
               b->contract_version, (unsigned)b->core_api, (unsigned)b->module_abi, b->platform, b->channel, b->source_sha);
        return 0;
    }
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
        fprintf(stderr, "usage: blueberry [--bb-version V [--bb-trial]] [--version | --status | --diagnose-packages]\n");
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
