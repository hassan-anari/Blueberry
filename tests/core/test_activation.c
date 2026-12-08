/* Core unit test: versioned activation record, launcher and process spawn (PH02-CR-002 D-08). Owner: A-CORE.
 * Deterministic: a temporary app root with versions/<v>/BBF_ACTIVATION_ENTRY copies of the bb_test_child fixture. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_activation.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static char root[512], root2[512];
static bbf_error e;

static void native(char *p) {
#if defined(_WIN32)
    for (; *p; p++) if (*p == '/') *p = '\\';
#else
    (void)p;
#endif
}

static int install_version(const char *r, const char *v) {
    char dir[1200], ent[1300], *data = NULL;
    size_t n = 0;
    snprintf(dir, sizeof dir, "%s/versions/%s", r, v);
    if (bbf_mkdirs(dir) != BBF_OK) return 0;
    snprintf(ent, sizeof ent, "%s/%s", dir, BBF_ACTIVATION_ENTRY);
    if (bbf_read_file(BB_TEST_CHILD_PATH, &data, &n) != BBF_OK) return 0;
    if (bbf_write_file_atomic(ent, data, n) != BBF_OK) { bbf_free(data); return 0; }
    bbf_free(data);
#if !defined(_WIN32)
    chmod(ent, 0755);
#endif
    return 1;
}

static bbf_activation rd(const char *r) {
    bbf_activation a;
    memset(&a, 0, sizeof a);
    a.abi = 1;
    a.size = (uint32_t)sizeof a;
    CHECK_EQ_INT(bbf_activation_read(r, &a, &e), BBF_OK);
    return a;
}

static int sel(const char *r, char *v, int *trial) { return bbf_activation_select(r, v, 64, trial, &e); }

static int run_launcher(const char *r, const char *logp, int exit_code) {
    char ec[16], launcher[1024];
    const char *av[10];
    int code = -1, rc;
    snprintf(ec, sizeof ec, "%d", exit_code);
    snprintf(launcher, sizeof launcher, "%s", BB_TEST_LAUNCHER_PATH);
    native(launcher);
    av[0] = "--app-root"; av[1] = r; av[2] = "--wait-pid"; av[3] = "2147483000"; av[4] = "--wait-child";
    av[5] = "--"; av[6] = "--log"; av[7] = logp; av[8] = "--exit"; av[9] = ec;
    rc = bbf_process_spawn(launcher, av, 10, 30000, &code, &e);
    if (rc != BBF_OK) { printf("spawn launcher: %s %s\n", bbf_status_name(rc), e.message); return -1; }
    return code;
}

static int log_has(const char *logp, const char *line) {
    char *d = NULL;
    size_t n = 0;
    int r;
    if (bbf_read_file(logp, &d, &n) != BBF_OK) return 0;
    r = strstr(d, line) != NULL;
    bbf_free(d);
    return r;
}

int main(void) {
    char v[64], p[1300], logp[1200], recp[1200];
    int trial = 0;
    bbf_activation a;
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/act-%lu", BB_TEST_WORK_DIR, (unsigned long)bbf_process_id());
    snprintf(root2, sizeof root2, "%s/act2-%lu", BB_TEST_WORK_DIR, (unsigned long)bbf_process_id());
    native(root); native(root2);
    bbf_rmtree(root); bbf_rmtree(root2);
    CHECK(install_version(root, "1.0.0"));
    CHECK(install_version(root, "1.1.0"));
    CHECK(install_version(root, "1.2.0"));
    snprintf(recp, sizeof recp, "%s/activation.json", root);

    /* arguments, missing record */
    memset(&a, 0, sizeof a);
    CHECK_EQ_INT(bbf_activation_read(root, &a, &e), BBF_E_INCOMPATIBLE);          /* abi/size not set */
    a.abi = 1; a.size = (uint32_t)sizeof a;
    CHECK_EQ_INT(bbf_activation_read(root, &a, &e), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bbf_activation_read(NULL, &a, &e), BBF_E_ARG);
    CHECK_EQ_INT(sel(root, v, &trial), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bbf_activation_init(root, "v1.0.0", &e), BBF_E_ARG);
    CHECK_EQ_INT(bbf_activation_init(root, "1.0.0+build", &e), BBF_E_ARG);        /* package identity: no build metadata */
    CHECK_EQ_INT(bbf_activation_init(root, "9.9.9", &e), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bbf_activation_entry_path(root, "../1.0.0", p, sizeof p, &e), BBF_E_ARG);

    /* install + select current */
    CHECK_EQ_INT(bbf_activation_init(root, "1.0.0", &e), BBF_OK);
    CHECK_EQ_INT(bbf_activation_init(root, "1.0.0", &e), BBF_OK);
    CHECK_EQ_INT(bbf_activation_init(root, "1.1.0", &e), BBF_E_CONFLICT);
    a = rd(root);
    CHECK(!strcmp(a.current, "1.0.0"));
    CHECK_EQ_INT(a.last_event, BBF_ACT_INSTALLED);
    CHECK_EQ_INT(sel(root, v, &trial), BBF_OK);
    CHECK(!strcmp(v, "1.0.0"));
    CHECK_EQ_INT(trial, 0);

    /* pending trial: attempt counted before launch, exhausted -> rolled back, never retried */
    CHECK_EQ_INT(bbf_activation_set_pending(root, "1.0.0", 0, &e), BBF_E_CONFLICT);
    CHECK_EQ_INT(bbf_activation_set_pending(root, "1.1.0", 9, &e), BBF_E_ARG);
    CHECK_EQ_INT(bbf_activation_set_pending(root, "1.1.0", 2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_activation_set_pending(root, "1.2.0", 2, &e), BBF_E_STATE);
    CHECK_EQ_INT(bbf_activation_confirm(root, "1.1.0", &e), BBF_E_STATE);           /* never started */
    CHECK_EQ_INT(sel(root, v, &trial), BBF_OK);
    CHECK(!strcmp(v, "1.1.0"));
    CHECK_EQ_INT(trial, 1);
    a = rd(root);
    CHECK_EQ_INT(a.attempts, 1);
    CHECK_EQ_INT(a.last_event, BBF_ACT_TRIAL);
    CHECK_EQ_INT(sel(root, v, &trial), BBF_OK);
    CHECK_EQ_INT(trial, 1);
    CHECK_EQ_INT(rd(root).attempts, 2);
    CHECK_EQ_INT(sel(root, v, &trial), BBF_OK);                                     /* exhausted */
    CHECK(!strcmp(v, "1.0.0"));
    CHECK_EQ_INT(trial, 0);
    a = rd(root);
    CHECK(!a.pending[0]);
    CHECK_EQ_INT(a.last_event, BBF_ACT_ROLLED_BACK);
    CHECK(!strcmp(a.rolled_back_from, "1.1.0"));
    CHECK_EQ_INT(a.failed_count, 1);
    CHECK(!strcmp(a.failed[0], "1.1.0"));
    CHECK_EQ_INT(bbf_activation_set_pending(root, "1.1.0", 2, &e), BBF_E_CONFLICT);  /* never retried */

    /* confirmed trial; idempotent confirm; explicit recovery to previous */
    CHECK_EQ_INT(bbf_activation_set_pending(root, "1.2.0", 0, &e), BBF_OK);
    CHECK_EQ_INT(sel(root, v, &trial), BBF_OK);
    CHECK(!strcmp(v, "1.2.0") && trial == 1);
    CHECK_EQ_INT(bbf_activation_confirm(root, "1.1.0", &e), BBF_E_STATE);
    CHECK_EQ_INT(bbf_activation_confirm(root, "1.2.0", &e), BBF_OK);
    CHECK_EQ_INT(bbf_activation_confirm(root, "1.2.0", &e), BBF_OK);
    a = rd(root);
    CHECK(!strcmp(a.current, "1.2.0") && !strcmp(a.previous, "1.0.0") && !a.pending[0]);
    CHECK_EQ_INT(a.last_event, BBF_ACT_CONFIRMED);
    CHECK_EQ_INT(sel(root, v, &trial), BBF_OK);
    CHECK(!strcmp(v, "1.2.0") && trial == 0);
    CHECK_EQ_INT(bbf_activation_recover_previous(root, &e), BBF_OK);
    a = rd(root);
    CHECK(!strcmp(a.current, "1.0.0") && !a.previous[0] && !strcmp(a.rolled_back_from, "1.2.0"));
    CHECK_EQ_INT(a.last_event, BBF_ACT_RECOVERED);
    CHECK_EQ_INT(bbf_activation_recover_previous(root, &e), BBF_E_NOT_FOUND);

    /* a trial that reports failure is rolled back at once */
    CHECK_EQ_INT(bbf_activation_set_pending(root, "1.2.0", 0, &e), BBF_OK);
    CHECK_EQ_INT(sel(root, v, &trial), BBF_OK);
    CHECK_EQ_INT(bbf_activation_fail(root, "1.0.0", "x", &e), BBF_E_STATE);
    CHECK_EQ_INT(bbf_activation_fail(root, "1.2.0", "health check failed", &e), BBF_OK);
    a = rd(root);
    CHECK(!strcmp(a.current, "1.0.0") && !a.pending[0] && a.failed_count == 2);

    /* a pending version whose entry disappeared is rolled back by the launcher, current still starts */
    CHECK(install_version(root, "1.3.0"));
    CHECK_EQ_INT(bbf_activation_set_pending(root, "1.3.0", 0, &e), BBF_OK);
    snprintf(p, sizeof p, "%s/versions/1.3.0/%s", root, BBF_ACTIVATION_ENTRY);
    native(p);
    CHECK_EQ_INT(bbf_remove(p), BBF_OK);
    CHECK_EQ_INT(sel(root, v, &trial), BBF_OK);
    CHECK(!strcmp(v, "1.0.0") && trial == 0);
    CHECK_EQ_INT(rd(root).last_event, BBF_ACT_ROLLED_BACK);
    CHECK_EQ_INT(bbf_activation_set_pending(root, "9.0.0", 0, &e), BBF_E_NOT_FOUND);

    /* a version directory that is a link is refused */
    {
        char target[1200], lnk[1200];
        int made = 0;
        snprintf(target, sizeof target, "%s/versions/1.0.0", root);
        snprintf(lnk, sizeof lnk, "%s/versions/1.4.0", root);
        native(target); native(lnk);
#if defined(_WIN32)
        {
            char cmd[3000];
            snprintf(cmd, sizeof cmd, "cmd /c mklink /J \"%s\" \"%s\" >NUL 2>&1", lnk, target);
            made = system(cmd) == 0 && bbf_path_is_link(lnk) == 1;
        }
#else
        made = symlink(target, lnk) == 0;
#endif
        if (made) {
            CHECK_EQ_INT(bbf_activation_set_pending(root, "1.4.0", 0, &e), BBF_E_FORBIDDEN);
            CHECK_EQ_INT(bbf_activation_entry_path(root, "1.4.0", p, sizeof p, &e), BBF_E_FORBIDDEN);
            printf("version_dir_link=checked\n");
#if defined(_WIN32)
            { wchar_t w[1200]; MultiByteToWideChar(CP_UTF8, 0, lnk, -1, w, 1200); RemoveDirectoryW(w); }
#else
            unlink(lnk);
#endif
        } else printf("version_dir_link=NOT RUN\n");
    }

    /* malformed / tampered records fail closed: nothing is selected */
    {
        static const char *bad[] = {
            "garbage", "{}", "{\"schema\":2,\"current\":\"1.0.0\"}", "{\"schema\":1,\"current\":\"../x\"}",
            "{\"schema\":1,\"current\":\"1.0.0\",\"evil\":1}", "{\"schema\":1,\"current\":\"1.0.0\",\"max_attempts\":99}",
            "{\"schema\":1,\"current\":\"1.0.0\",\"pending\":\"v2\"}", "{\"schema\":1,\"current\":\"1.0.0\"} trailing",
            "{\"schema\":1,\"current\":\"1.0.\\u0030\"}",
            "{\"schema\":1,\"current\":\"1.0.0\",\"current\":\"1.1.0\"}",                 /* F-28 duplicate keys */
            "{\"schema\":1,\"schema\":1,\"current\":\"1.0.0\"}",
            "{\"schema\":1,\"current\":\"1.0.0\",\"failed\":[\"1.1.0\",\"1.1.0\"]}",
        };
        char *orig = NULL;
        size_t on = 0, k;
        CHECK_EQ_INT(bbf_read_file(recp, &orig, &on), BBF_OK);
        for (k = 0; k < sizeof bad / sizeof *bad; k++) {
            CHECK_EQ_INT(bbf_write_file_atomic(recp, bad[k], strlen(bad[k])), BBF_OK);
            CHECK_EQ_INT(sel(root, v, &trial), BBF_E_FORMAT);
            CHECK(!v[0]);
        }
        CHECK_EQ_INT(bbf_write_file_atomic(recp, orig, on), BBF_OK);
        bbf_free(orig);
        CHECK_EQ_INT(sel(root, v, &trial), BBF_OK);
    }

    /* processes */
    {
        const char *av[4];
        int code = -1;
        char child[1024];
        snprintf(child, sizeof child, "%s", BB_TEST_CHILD_PATH);
        native(child);
        av[0] = "--exit"; av[1] = "5";
        CHECK_EQ_INT(bbf_process_spawn("bb_test_child", av, 2, -1, &code, &e), BBF_E_ARG);   /* relative refused */
        CHECK_EQ_INT(bbf_process_spawn(child, av, 2, -1, &code, &e), BBF_OK);
        CHECK_EQ_INT(code, 5);
        av[0] = "--log"; av[1] = "x y \"quoted\" \\ end"; av[2] = "--exit"; av[3] = "0";
        CHECK_EQ_INT(bbf_process_spawn(child, av, 4, -1, &code, &e), BBF_OK);   /* argument quoting round-trips */
        CHECK_EQ_INT(code, 0);
        CHECK_EQ_INT(bbf_process_wait_exit(2147483000u, 1000), BBF_OK);        /* no such process: confirmed */
        CHECK_EQ_INT(bbf_process_wait_exit(bbf_process_id(), 50), BBF_E_TIMEOUT);   /* alive */
        CHECK_EQ_INT(bbf_process_wait_exit(0, 50), BBF_E_ARG);
        CHECK_EQ_INT(bbf_restart_via_launcher("relative-launcher", NULL, 0, &e), BBF_E_ARG);
    }

    /* launcher end to end: trial with attempt accounting, rollback, exit code passthrough, malformed record */
    CHECK(install_version(root2, "2.0.0"));
    CHECK(install_version(root2, "2.1.0"));
    CHECK_EQ_INT(bbf_activation_init(root2, "2.0.0", &e), BBF_OK);
    CHECK_EQ_INT(bbf_activation_set_pending(root2, "2.1.0", 1, &e), BBF_OK);
    snprintf(logp, sizeof logp, "%s/child.log", root2);
    native(logp);
    CHECK_EQ_INT(run_launcher(root2, logp, 0), 0);
    CHECK(log_has(logp, "version=2.1.0 trial=1"));
    CHECK_EQ_INT(run_launcher(root2, logp, 7), 7);                  /* attempts exhausted: current, exit code passes */
    CHECK(log_has(logp, "version=2.0.0 trial=0"));
    a = rd(root2);
    CHECK(!strcmp(a.rolled_back_from, "2.1.0") && a.failed_count == 1);
    snprintf(p, sizeof p, "%s/activation.json", root2);
    CHECK_EQ_INT(bbf_write_file_atomic(p, "{", 1), BBF_OK);
    CHECK_EQ_INT(run_launcher(root2, logp, 0), 3);
    printf("launcher=checked\n");

    bbf_rmtree(root);
    bbf_rmtree(root2);
    return CHECK_DONE("test_activation");
}
