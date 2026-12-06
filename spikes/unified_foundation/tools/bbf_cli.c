/* bbf - Foundation Lab command line: diagnostics, package operations, the fixture HTTP source and the test suites.
 *   bbf selftest <fixtures> <workdir> <evidence.jsonl>
 *   bbf e2e <fixtures> <workdir> <evidence.jsonl> <inputs_dir> <base_url> [phase 1|2]
 *   bbf serve <dir> <port> [drop_after_bytes] [throttle_kbps]
 *   bbf pkg <data_root> catalog <url> | list | plan <id> | install <id> [constraint] | remove <id> [version] | rollback <id> | import <dir> <id> <ver>
 *   bbf diag <data_root>              core-only startup + diagnostics JSON (no network)
 *   bbf measure-idle <data_root> <seconds>
 *   bbf child ...                     crash-test helper (used by selftest) */
#include "bbf/bbf_app.h"
#include "../tests/bbf_test.h"
#include "miniz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int bbf_test_png(const char *path, const uint8_t *rgba, int w, int h) {
    size_t n = 0; void *png = tdefl_write_image_to_png_file_in_memory(rgba, w, h, 4, &n); int rc;
    if (!png) return -1;
    rc = bbf_write_file(path, png, n); mz_free(png); return rc;
}
static void prog(void *u, double f, const char *st) { (void)u; fprintf(stderr, "\r  %-12s %5.1f%%", st ? st : "", f * 100); }

static int pkg_cmd(int argc, char **argv) {
    bbf_app a; bbf_error e; int rc = 0; const char *c = argv[3];
    if (bbf_app_init(&a, argv[2], &e)) { fprintf(stderr, "%s\n", e.message); return 2; }
    if (!strcmp(c, "catalog") && argc > 4) rc = bbf_pkg_catalog_fetch(a.pm, argv[4], &e);
    else if (!strcmp(c, "list")) { char *l = bbf_pkg_list_json(a.pm); printf("%s\n", l); bbf_free(l); }
    else if (!strcmp(c, "plan") && argc > 4) { char *p = NULL; rc = bbf_pkg_plan(a.pm, argv[4], argc > 5 ? argv[5] : "", &p, &e); if (p) printf("%s\n", p); bbf_free(p); }
    else if (!strcmp(c, "install") && argc > 4) { bbf_progress pr; volatile int cancel = 0; pr.user = NULL; pr.report = prog; pr.cancel = &cancel; rc = bbf_pkg_install(a.pm, argv[4], argc > 5 ? argv[5] : "", &pr, &e); fprintf(stderr, "\n"); }
    else if (!strcmp(c, "remove") && argc > 4) { char imp[512]; rc = bbf_pkg_remove(a.pm, argv[4], argc > 5 ? argv[5] : NULL, 0, imp, sizeof imp, &e); if (!rc) printf("removed: %s\n", imp); }
    else if (!strcmp(c, "rollback") && argc > 4) rc = bbf_pkg_rollback(a.pm, argv[4], &e);
    else if (!strcmp(c, "import") && argc > 6) rc = bbf_pkg_import(a.pm, argv[4], argv[5], argv[6], NULL, &e);
    else { fprintf(stderr, "unknown pkg command\n"); rc = 2; }
    if (rc) fprintf(stderr, "%s: %s\n", bbf_status_name(rc), e.message);
    bbf_app_shutdown(&a);
    return rc ? 1 : 0;
}
static int diag(const char *root) {
    bbf_app a; bbf_error e; char *d; double t0 = bbf_now();
    if (bbf_app_init(&a, root, &e)) { fprintf(stderr, "%s\n", e.message); return 2; }
    bbf_app_open_default_workspace(&a, &e);
    d = bbf_registry_diag_json(a.reg);
    printf("{\"startup_ms\":%.2f,\"startup_incl_workspace_ms\":%.2f,\"core_api\":%d,\"module_abi\":%d,\"platform\":\"%s\",\"diag\":%s}\n",
           a.startup_ms, (bbf_now() - t0) * 1000, BBF_CORE_API_VERSION, BBF_MODULE_ABI, bbf_pkg_platform(), d);
    bbf_free(d);
    bbf_app_shutdown(&a);
    return 0;
}
static int measure_idle(const char *root, int secs) {
    bbf_app a; bbf_error e; bbf_proc_stats p0, p1;
    if (bbf_app_init(&a, root, &e)) return 2;
    bbf_app_open_default_workspace(&a, &e);
    bbf_proc_stats_get(&p0); bbf_sleep_ms(secs * 1000); bbf_proc_stats_get(&p1);
    printf("{\"idle_seconds\":%d,\"cpu_s\":%.4f,\"ws_mb\":%.2f,\"private_mb\":%.2f,\"threads\":%d,\"handles\":%d,\"dlls\":%d}\n", secs,
           (p1.cpu_user_s + p1.cpu_kernel_s) - (p0.cpu_user_s + p0.cpu_kernel_s), p1.working_set / 1048576.0, p1.private_bytes / 1048576.0, p1.threads, p1.handles, p1.loaded_modules);
    bbf_app_shutdown(&a);
    return 0;
}
int main(int argc, char **argv) {
    if (argc >= 3 && !strcmp(argv[1], "child")) return bbf_child_main(argc, argv);
    if (argc >= 5 && (!strcmp(argv[1], "selftest") || !strcmp(argv[1], "e2e"))) {
        bbf_tctx t; int rc; char exe[1100];
        memset(&t, 0, sizeof t);
        t.fixtures = argv[2]; t.work = argv[3];
#ifdef _WIN32
        bbf_path_join(exe, sizeof exe, bbf_exe_dir(), "bbf.exe");
#else
        bbf_path_join(exe, sizeof exe, bbf_exe_dir(), "bbf");
#endif
        t.exe = exe;
        bbf_mkdirs(t.work);
        t.json = fopen(argv[4], "ab");
        if (!strcmp(argv[1], "selftest")) rc = bbf_run_synthetic(&t);
        else {
            if (argc < 7) { fprintf(stderr, "e2e needs <inputs_dir> <base_url> [phase]\n"); return 2; }
            bbf_strlcpy(t.base_url, argv[6], sizeof t.base_url);
            rc = bbf_run_e2e(&t, argv[5], argc > 7 ? atoi(argv[7]) : 1);
        }
        printf("\nSUMMARY pass=%d fail=%d not_run=%d\n", t.pass, t.fail, t.notrun);
        if (t.json) { fprintf(t.json, "{\"summary\":\"%s\",\"pass\":%d,\"fail\":%d,\"not_run\":%d}\n", argv[1], t.pass, t.fail, t.notrun); fclose(t.json); }
        return rc ? 1 : 0;
    }
    if (argc >= 4 && !strcmp(argv[1], "serve")) return bbf_http_serve(argv[2], atoi(argv[3]), argc > 4 ? strtoull(argv[4], NULL, 10) : 0, argc > 5 ? atoi(argv[5]) : 0, NULL);
    if (argc >= 4 && !strcmp(argv[1], "pkg")) return pkg_cmd(argc, argv);
    if (argc >= 3 && !strcmp(argv[1], "diag")) return diag(argv[2]);
    if (argc >= 4 && !strcmp(argv[1], "measure-idle")) return measure_idle(argv[2], atoi(argv[3]));
    fprintf(stderr, "usage: see tools/bbf_cli.c header\n");
    return 2;
}
