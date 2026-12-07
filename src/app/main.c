/* blueberry entrypoint — G0 console skeleton. Owner: A-CORE.
 *   blueberry --version        build identity (contract, core API, module ABI, source SHA)
 *   blueberry --status         startup report: every service with its real status (stubs report NOT_IMPLEMENTED)
 *   blueberry                  tries to run the native UI; exits 3 with an explicit message while it is not implemented
 * Exit codes: 0 ok, 2 usage, 3 not implemented, 4 startup failure. No network access, no installs. */
#include "bbf/bbf_app.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    bbf_app_config cfg;
    bbf_error err;
    bbf_app *app;
    int rc;
    const char *mode = argc > 1 ? argv[1] : "";
    if (!strcmp(mode, "--version")) {
        const bbf_build_info *b = bbf_build();
        printf("blueberry %s contract=%s core_api=%u module_abi=%u platform=%s channel=%s source=%s\n", b->core_version,
               b->contract_version, (unsigned)b->core_api, (unsigned)b->module_abi, b->platform, b->channel, b->source_sha);
        return 0;
    }
    if (*mode && strcmp(mode, "--status") != 0) {
        fprintf(stderr, "usage: blueberry [--version | --status]\n");
        return 2;
    }
    BBF_STRUCT_INIT_HEADER(cfg, bbf_app_config, 1);
    cfg.headless = !strcmp(mode, "--status");
    cfg.locale = -1;
    app = bbf_app_init(&cfg, &err);
    if (!app) {
        fprintf(stderr, "startup failed: %s (%s)\n", bbf_status_name(err.code), err.message);
        return 4;
    }
    fputs(bbf_app_startup_report(app), stdout);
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
