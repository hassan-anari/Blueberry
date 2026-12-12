/* PH03-INT01 INT4: registry recovery controller through the composition root. Owner: A-CORE.
 * Disposable synthetic profiles only (under the build's test-work directory); the owner profile is never touched.
 * Covers: no action without an explicit confirmation of a shown diagnosis; fresh re-diagnosis before offering and
 * before acting (QA ΔO1: a changed state -> CONFLICT, nothing changed); BUSY from another packages.lock holder
 * (retry, then re-diagnose; ΔO8); STATE for states without a recovery; an interrupted set-aside (real child process
 * terminated at pkg.setaside.marked) offered only as explicit Complete / Roll back, both executed; original registry
 * bytes preserved (rolled back in place, or moved beside RECOVERY.json); user files untouched.
 * Configuration-aware (stubs: truthful NOT_IMPLEMENTED). Marker: app_recovery=checked */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf_app_recovery.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#ifndef BB_REAL_PACKAGES
#define BB_REAL_PACKAGES 0
#endif
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif

static const char *g_self;

/* child: the confirmed set-aside, terminated by the platform crash hook at `point` (exit 77) */
static int child_main(char **argv) {
    char *rep = NULL;
    bbf_error e;
    int rc;
#if defined(_WIN32)
    _putenv_s("BBF_CRASH_AT", argv[4]);
#else
    setenv("BBF_CRASH_AT", argv[4], 1);
#endif
    bbf_platform_init(&e);
    rc = bbf_pkg_set_aside_registry(argv[2], argv[3], &rep, &e);
    bbf_free(rep);
    return rc == BBF_OK ? 0 : 1;
}

static int run_child(const char *pk, const char *tok, const char *point) {
#if defined(_WIN32)
    char cmd[4096];
    wchar_t wcmd[4096];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD code = 99;
    snprintf(cmd, sizeof cmd, "\"%s\" --setaside \"%s\" \"%s\" \"%s\"", g_self, pk, tok, point);
    MultiByteToWideChar(CP_UTF8, 0, cmd, -1, wcmd, 4096);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(NULL, wcmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return -1;
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, 60000);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return (int)code;
#else
    pid_t p = fork();
    int st = 0;
    if (p == 0) {
        char *av[6];
        av[0] = (char *)g_self; av[1] = (char *)"--setaside"; av[2] = (char *)pk; av[3] = (char *)tok; av[4] = (char *)point; av[5] = NULL;
        execv(g_self, av);
        _exit(98);
    }
    if (p < 0 || waitpid(p, &st, 0) < 0) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
}

/* pure controller rules (every configuration) */
static void t_pure(void) {
    bb_rec_offer o;
    bbf_error e;
    CHECK(bb_rec_next_step(BBF_OK) == BB_REC_NEXT_DONE);
    CHECK(bb_rec_next_step(BBF_E_BUSY) == BB_REC_NEXT_RETRY_THEN_REDIAGNOSE);
    CHECK(bb_rec_next_step(BBF_E_CONFLICT) == BB_REC_NEXT_REDIAGNOSE);
    CHECK(bb_rec_next_step(BBF_E_STATE) == BB_REC_NEXT_NOT_APPLICABLE);
    CHECK(bb_rec_next_step(BBF_E_ARG) == BB_REC_NEXT_NEEDS_CONFIRMATION);
    CHECK(bb_rec_next_step(BBF_E_IO) == BB_REC_NEXT_FAILED);

    CHECK(bb_rec_offer_from_json(bbf_strdup("{\"schema\":\"blueberry.pkg_diagnosis.v1\",\"classification\":\"corrupt\",\"blocks_open\":true,"
                                            "\"action\":\"x\",\"set_aside_allowed\":true,\"confirmation\":\"corrupt:ab\",\"findings\":[]}"), &o, &e) == BBF_OK);
    CHECK(o.kind == BB_REC_SET_ASIDE && o.blocks_open && !strcmp(o.confirmation, "corrupt:ab"));
    CHECK(bb_rec_check_request(&o, BB_REC_ACT_SET_ASIDE, 0, &e) == BBF_E_ARG);      /* never without the user's confirmation */
    CHECK(bb_rec_check_request(&o, BB_REC_ACT_COMPLETE, 1, &e) == BBF_E_ARG);       /* action must fit the offer */
    CHECK(bb_rec_check_request(&o, BB_REC_ACT_SET_ASIDE, 1, &e) == BBF_OK);
    bb_rec_offer_clear(&o);
    /* a token of another class is not an offer */
    CHECK(bb_rec_offer_from_json(bbf_strdup("{\"schema\":\"blueberry.pkg_diagnosis.v1\",\"classification\":\"corrupt\",\"blocks_open\":true,"
                                            "\"set_aside_allowed\":true,\"confirmation\":\"unknown:ab\",\"findings\":[]}"), &o, &e) == BBF_OK);
    CHECK(o.kind == BB_REC_NONE && !o.confirmation[0]);
    CHECK(bb_rec_check_request(&o, BB_REC_ACT_SET_ASIDE, 1, &e) == BBF_E_ARG);
    bb_rec_offer_clear(&o);
    /* interrupted, resumable: only complete / roll back */
    CHECK(bb_rec_offer_from_json(bbf_strdup("{\"schema\":\"blueberry.pkg_diagnosis.v1\",\"classification\":\"interrupted_recovery\",\"blocks_open\":true,"
                                            "\"set_aside_allowed\":false,\"recovery\":{\"dir\":\"d\",\"classification\":\"corrupt\",\"moved\":0,\"pending\":1,"
                                            "\"resume_allowed\":true,\"confirmation\":\"interrupted_recovery:cd\"},\"findings\":[]}"), &o, &e) == BBF_OK);
    CHECK(o.kind == BB_REC_RESUME && o.resume_allowed && !strcmp(o.classification, "interrupted_recovery"));
    CHECK(bb_rec_check_request(&o, BB_REC_ACT_SET_ASIDE, 1, &e) == BBF_E_ARG);
    CHECK(bb_rec_check_request(&o, BB_REC_ACT_ROLLBACK, 1, &e) == BBF_OK && bb_rec_check_request(&o, BB_REC_ACT_COMPLETE, 1, &e) == BBF_OK);
    bb_rec_offer_clear(&o);
    /* interrupted, not resumable: nothing offered */
    CHECK(bb_rec_offer_from_json(bbf_strdup("{\"schema\":\"blueberry.pkg_diagnosis.v1\",\"classification\":\"interrupted_recovery\",\"blocks_open\":true,"
                                            "\"set_aside_allowed\":false,\"recovery\":{\"resume_allowed\":false,\"reason\":\"altered\"},\"findings\":[]}"), &o, &e) == BBF_OK);
    CHECK(o.kind == BB_REC_NONE);
    CHECK(bb_rec_check_request(&o, BB_REC_ACT_ROLLBACK, 1, &e) == BBF_E_ARG);
    bb_rec_offer_clear(&o);
    CHECK(bb_rec_offer_from_json(bbf_strdup("{\"classification\":\"corrupt\"}"), &o, &e) == BBF_E_FORMAT && o.kind == BB_REC_NONE);
    bb_rec_offer_clear(&o);
}

static const char BAD[] = "not a database: written by something else";

static void make_profile(const char *root, char *pk, size_t pcap, char *db, size_t dcap, char *userf, size_t ucap, char h0[65]) {
    char d[800];
    uint64_t n;
    snprintf(pk, pcap, "%s/packages", root);
    snprintf(db, dcap, "%s/packages.db", pk);
    snprintf(userf, ucap, "%s/user/keep.txt", root);
    bbf_mkdirs(pk);
    snprintf(d, sizeof d, "%s/user", root);
    bbf_mkdirs(d);
    CHECK(bbf_write_file_atomic(db, BAD, sizeof BAD - 1) == BBF_OK);
    CHECK(bbf_write_file_atomic(userf, "user", 4) == BBF_OK);
    CHECK(bbf_sha256_file(db, h0, &n) == BBF_OK);
}

static int same_hash(const char *path, const char *h0) {
    char h[65];
    uint64_t n;
    return bbf_sha256_file(path, h, &n) == BBF_OK && !strcmp(h, h0);
}

static void jfield(const char *json, const char *key, char *out, size_t cap) {
    char pat[64];
    const char *p, *q;
    out[0] = 0;
    snprintf(pat, sizeof pat, "\"%s\":\"", key);
    if (!json || !(p = strstr(json, pat))) return;
    p += strlen(pat);
    if (!(q = strchr(p, '"')) || (size_t)(q - p) >= cap) return;
    memcpy(out, p, (size_t)(q - p));
    out[q - p] = 0;
}

static int t_app(void) {
    char root[600], pk[700], db[800], userf[800], lockp[800], h0[65];
    bbf_app_config c;
    bbf_app *a;
    bbf_error e;
    bb_rec_offer o;
    char *rep = NULL;
    bbf_file_lock *lk = NULL;
    int rc;

    snprintf(root, sizeof root, "%s/app-recovery-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    make_profile(root, pk, sizeof pk, db, sizeof db, userf, sizeof userf, h0);
    snprintf(lockp, sizeof lockp, "%s/packages.lock", pk);
    BBF_STRUCT_INIT_HEADER(c, bbf_app_config, 1);
    c.data_root = root;
    c.headless = 1;
    c.locale = BBF_LOCALE_EN;
    a = bbf_app_init(&c, &e);
    CHECK(a != NULL);
    if (!a) return 0;
    rc = bbf_app__recovery_diagnose(a, &o, &e);
    if (!BB_REAL_PACKAGES) {
        CHECK(rc != BBF_OK && o.kind == BB_REC_NONE);
        CHECK(bbf_app__recovery_execute(a, &o, BB_REC_ACT_SET_ASIDE, 1, &rep, &e) != BBF_OK && !rep);
        bb_rec_offer_clear(&o);
        bbf_app_shutdown(a);
        printf("app_recovery=not_implemented (stub configuration)\n");
        return 0;
    }
    CHECK(rc == BBF_OK && o.kind == BB_REC_SET_ASIDE && !strcmp(o.classification, "corrupt") && o.blocks_open);
    CHECK(same_hash(db, h0));                                                       /* diagnosis is read-only */

    /* never without the explicit confirmation; never with an action the offer did not show */
    CHECK(bbf_app__recovery_execute(a, &o, BB_REC_ACT_SET_ASIDE, 0, &rep, &e) == BBF_E_ARG && !rep);
    CHECK(bbf_app__recovery_execute(a, &o, BB_REC_ACT_ROLLBACK, 1, &rep, &e) == BBF_E_ARG && !rep);
    CHECK(same_hash(db, h0));

    /* BUSY: another holder of packages.lock (a second window / process) -> retry, then re-diagnose (ΔO8) */
    CHECK(bbf_file_lock_acquire(lockp, 1, &lk, &e) == BBF_OK);
    rc = bbf_app__recovery_execute(a, &o, BB_REC_ACT_SET_ASIDE, 1, &rep, &e);
    CHECK(rc == BBF_E_BUSY && !rep && bb_rec_next_step(rc) == BB_REC_NEXT_RETRY_THEN_REDIAGNOSE);
    bbf_file_unlock(lk);
    lk = NULL;
    CHECK(same_hash(db, h0));

    /* CONFLICT: the files changed after the diagnosis was shown (ΔO1) -> nothing moved, diagnose again */
    CHECK(bbf_write_file_atomic(db, "not a database: rewritten by something else", 43) == BBF_OK);
    rc = bbf_app__recovery_execute(a, &o, BB_REC_ACT_SET_ASIDE, 1, &rep, &e);
    CHECK(rc == BBF_E_CONFLICT && !rep && bb_rec_next_step(rc) == BB_REC_NEXT_REDIAGNOSE && bbf_exists(db));
    CHECK(bbf_write_file_atomic(db, BAD, sizeof BAD - 1) == BBF_OK);                 /* back to the original bytes */
    CHECK(same_hash(db, h0));
    bb_rec_offer_clear(&o);

    /* an interrupted set-aside (child terminated at pkg.setaside.marked): offered only as Complete / Roll back */
    CHECK(bbf_app__recovery_diagnose(a, &o, &e) == BBF_OK && o.kind == BB_REC_SET_ASIDE);
    bbf_app_shutdown(a);                                                            /* the child takes the lock */
    rc = run_child(pk, o.confirmation, "pkg.setaside.marked");
    CHECK(rc == 77);
    a = bbf_app_init(&c, &e);
    CHECK(a != NULL);
    if (!a) { bb_rec_offer_clear(&o); return 0; }
    CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) == BBF_E_STATE);              /* every open refuses the marker */
    /* the old set-aside offer no longer matches what the registry is now */
    CHECK(bbf_app__recovery_execute(a, &o, BB_REC_ACT_SET_ASIDE, 1, &rep, &e) == BBF_E_CONFLICT && !rep);
    bb_rec_offer_clear(&o);
    CHECK(bbf_app__recovery_diagnose(a, &o, &e) == BBF_OK);
    CHECK(o.kind == BB_REC_RESUME && !strcmp(o.classification, "interrupted_recovery"));
    CHECK(bbf_app__recovery_execute(a, &o, BB_REC_ACT_SET_ASIDE, 1, &rep, &e) == BBF_E_ARG && !rep);
    CHECK(bbf_app__recovery_execute(a, &o, BB_REC_ACT_ROLLBACK, 0, &rep, &e) == BBF_E_ARG && !rep);
    /* explicit roll back: the original registry is back in place, byte-identical; Packages still reports it */
    rc = bbf_app__recovery_execute(a, &o, BB_REC_ACT_ROLLBACK, 1, &rep, &e);
    CHECK(rc == BBF_OK);
    bbf_free(rep);
    rep = NULL;
    bb_rec_offer_clear(&o);
    CHECK(same_hash(db, h0));
    CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) == BBF_E_FORMAT);
    CHECK(bbf_app__recovery_diagnose(a, &o, &e) == BBF_OK && o.kind == BB_REC_SET_ASIDE);

    /* interrupted again, then explicit completion: empty registry opens, original bytes kept beside RECOVERY.json */
    bbf_app_shutdown(a);
    CHECK(run_child(pk, o.confirmation, "pkg.setaside.marked") == 77);
    bb_rec_offer_clear(&o);
    a = bbf_app_init(&c, &e);
    CHECK(a != NULL);
    if (!a) return 0;
    CHECK(bbf_app__recovery_diagnose(a, &o, &e) == BBF_OK && o.kind == BB_REC_RESUME);
    rc = bbf_app__recovery_execute(a, &o, BB_REC_ACT_COMPLETE, 1, &rep, &e);
    CHECK(rc == BBF_OK && rep);
    if (rep) {
        char dir[300], moved[1200], evidence[1200];
        jfield(rep, "recovery_dir", dir, sizeof dir);
        if (!dir[0]) jfield(rep, "dir", dir, sizeof dir);
        printf("completion report: %s\n", rep);
        snprintf(moved, sizeof moved, "%s/packages.db", dir);
        snprintf(evidence, sizeof evidence, "%s/RECOVERY.json", dir);
        if (dir[0] && !bbf_exists(moved)) {   /* the report may name the folder relative to packages_root */
            snprintf(moved, sizeof moved, "%s/recovered/%s/packages.db", pk, dir);
            snprintf(evidence, sizeof evidence, "%s/recovered/%s/RECOVERY.json", pk, dir);
        }
        CHECK(same_hash(moved, h0));
        CHECK(bbf_exists(evidence));
        bbf_free(rep);
        rep = NULL;
    }
    bb_rec_offer_clear(&o);
    CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) == BBF_OK);
    /* STATE: nothing to recover now */
    CHECK(bbf_app__recovery_diagnose(a, &o, &e) == BBF_OK && o.kind == BB_REC_NONE);
    CHECK(bbf_app__recovery_execute(a, &o, BB_REC_ACT_SET_ASIDE, 1, &rep, &e) == BBF_E_ARG && !rep);
    o.kind = BB_REC_NONE;
    bbf_strlcpy(o.confirmation, "corrupt:00", sizeof o.confirmation);
    CHECK(bbf_app__recovery_execute(a, &o, BB_REC_ACT_SET_ASIDE, 1, &rep, &e) == BBF_E_STATE && !rep);
    bb_rec_offer_clear(&o);
    CHECK(bbf_exists(userf));
    bbf_app_shutdown(a);
    return 1;
}

int main(int argc, char **argv) {
    if (argc == 5 && !strcmp(argv[1], "--setaside")) return child_main(argv);
    g_self = argv[0];
    bbf_platform_init(NULL);
    t_pure();
    if (t_app()) printf("app_recovery=checked\n");
    return CHECK_DONE("test_app_recovery");
}
