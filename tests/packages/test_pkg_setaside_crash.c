/* PH03-A03 R4/R5/R6: crash-safe registry set-aside with REAL subprocess termination at every journal/rename checkpoint,
 * on a Phase 01 prototype registry whose content is held in a REAL SQLite WAL (packages.db = header page only).
 * Owner: A-CORE (lives beside D's suites; built against both registry backends).
 * For every checkpoint a child process runs the confirmed set-aside (or a resume) with BBF_CRASH_AT=<point> and is
 * terminated there (_Exit(77)). The parent then checks, without any SQLite access:
 *   - every original byte exists exactly once (root or recovery folder) with its original SHA-256, nothing deleted;
 *   - the package manager refuses to open the root (no fresh registry over an unfinished recovery), files unchanged;
 *   - diagnosis names interrupted_recovery with a state-bound token (or the original class before the marker exists);
 *   - a stale / foreign token is refused (CONFLICT/ARG), an ambiguous or altered state is refused (STATE);
 *   - explicit completion -> empty registry opens, nothing from the prototype trusted or active;
 *     explicit rollback   -> original layout byte-identical, original class and token again.
 * Markers: setaside_crash=checked points=<n> wal_diag=checked refused_open_unchanged=checked */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "pkg_fixture.h"
#include "bbf_check.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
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
#if BB_N13_SQLITE
#include <sqlite3.h>
#endif

static const char *g_self;
static char g_base[700];
static const char *const FILES[] = { "packages.db", "packages.db-wal", "packages.db-shm" };
#define NF 3

/* ------------------------------------------------------------------ child */
static int child_main(int argc, char **argv) {
    char *rep = NULL;
    bbf_error e;
    int rc;
#if defined(_WIN32)
    if (argc >= 5 && argv[4][0]) _putenv_s("BBF_CRASH_AT", argv[4]);
#else
    if (argc >= 5 && argv[4][0]) setenv("BBF_CRASH_AT", argv[4], 1);
#endif
    bbf_platform_init(&e);
    if (argc >= 5 && !strcmp(argv[1], "--setaside")) rc = bbf_pkg_set_aside_registry(argv[2], argv[3], &rep, &e);
    else if (argc >= 6 && !strcmp(argv[1], "--resume")) rc = bbf_pkg_set_aside_resume(argv[2], argv[3], atoi(argv[5]), &rep, &e);
    else return 2;
    bbf_free(rep);
    if (rc) printf("child: %s\n", e.message);
    return rc == BBF_OK ? 0 : 1;
}

static int run_child(const char *a1, const char *a2, const char *a3, const char *a4, const char *a5) {
#if defined(_WIN32)
    char cmd[4096];
    wchar_t wcmd[4096];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD code = 99;
    snprintf(cmd, sizeof cmd, "\"%s\" %s \"%s\" \"%s\" \"%s\" %s", g_self, a1, a2, a3, a4, a5 ? a5 : "0");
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
        char *av[7];
        av[0] = (char *)g_self; av[1] = (char *)a1; av[2] = (char *)a2; av[3] = (char *)a3; av[4] = (char *)a4;
        av[5] = (char *)(a5 ? a5 : "0"); av[6] = NULL;
        execv(g_self, av);
        _exit(127);
    }
    if (p < 0) return -1;
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
}

/* ------------------------------------------------------------------ helpers */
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
static void diag(const char *pk, char *cls, char *tok, char *rtok) {
    bbf_error e;
    char *j = bbf_pkg_diagnose_json(pk, NULL, &e), *r;
    cls[0] = tok[0] = rtok[0] = 0;
    jfield(j, "classification", cls, 48);
    r = j ? strstr(j, "\"recovery\":") : NULL;
    if (r) jfield(r, "confirmation", rtok, 160);
    else jfield(j, "confirmation", tok, 160);
    bbf_free(j);
}
static int sha(const char *p, char out[65]) { uint64_t n = 0; out[0] = 0; return bbf_exists(p) ? bbf_sha256_file(p, out, &n) : BBF_E_NOT_FOUND; }

/* the one recovery folder (or "") */
static void recovery_dir(const char *pk, char *out, size_t cap) {
    char r[1000], m[1100], *t = NULL;
    size_t n = 0;
    out[0] = 0;
    snprintf(m, sizeof m, "%s/set-aside.pending.json", pk);
    if (bbf_read_file(m, &t, &n) == BBF_OK && t) {
        char d[200];
        char *z = (char *)bbf_alloc(n + 1);
        memcpy(z, t, n); z[n] = 0;
        {   /* the marker is pretty-printed JSON: "dir":<ws>"<tag>" */
            const char *q = strstr(z, "\"dir\":"), *e2;
            d[0] = 0;
            if (q) { q += 6; while (*q == ' ' || *q == '\t') q++; if (*q == '"' && (e2 = strchr(q + 1, '"')) && (size_t)(e2 - q - 1) < sizeof d) { memcpy(d, q + 1, (size_t)(e2 - q - 1)); d[e2 - q - 1] = 0; } }
        }
        snprintf(r, sizeof r, "%s/recovered/%s", pk, d);
        bbf_strlcpy(out, r, cap);
        bbf_free(z);
    }
    bbf_free(t);
}

/* every original file exists exactly once with its original hash; returns how many are in the recovery folder */
static int check_bytes(const char *pk, const char *rdir, char h0[NF][65], int *ok) {
    int i, moved = 0;
    *ok = 1;
    for (i = 0; i < NF; i++) {
        char a[1100], b[1200], ha[65], hb[65];
        int ia, ib;
        snprintf(a, sizeof a, "%s/%s", pk, FILES[i]);
        snprintf(b, sizeof b, "%s/%s", rdir, FILES[i]);
        ia = sha(a, ha) == BBF_OK;
        ib = rdir[0] && sha(b, hb) == BBF_OK;
        if (ia == ib) { *ok = 0; printf("  %s present in root=%d recovery=%d\n", FILES[i], ia, ib); continue; }
        if (strcmp(ia ? ha : hb, h0[i])) { *ok = 0; printf("  %s altered\n", FILES[i]); }
        moved += ib;
    }
    return moved;
}

static char *snap_files(const char *pk, const char *rdir) {   /* names + hashes of the registry file set, both places */
    char *s = (char *)calloc(1, 4096);
    int i;
    for (i = 0; i < NF; i++) {
        char a[1100], h[65];
        snprintf(a, sizeof a, "%s/%s", pk, FILES[i]);
        if (sha(a, h) == BBF_OK) { strcat(s, "root:"); strcat(s, FILES[i]); strcat(s, h); strcat(s, "\n"); }
        if (rdir && rdir[0]) {
            snprintf(a, sizeof a, "%s/%s", rdir, FILES[i]);
            if (sha(a, h) == BBF_OK) { strcat(s, "rec:"); strcat(s, FILES[i]); strcat(s, h); strcat(s, "\n"); }
        }
    }
    return s;
}

static bbf_pkgmgr *try_open(const char *root, bbf_error *e) { return fx_open(root, e); }

#if BB_N13_SQLITE
/* prototype schema + rows held in a REAL WAL: copy db/-wal/-shm while the writer is still open (no checkpoint) */
static void make_wal_profile(const char *root, char h0[NF][65]) {
    char work[900], wdb[1000], pk[900], f[1200], *t, *line;
    sqlite3 *db = NULL;
    int i;
    snprintf(work, sizeof work, "%s.work", root);
    snprintf(pk, sizeof pk, "%s/packages", root);
    bbf_rmtree(root);
    bbf_rmtree(work);
    bbf_mkdirs(work);
    bbf_mkdirs(pk);
    snprintf(wdb, sizeof wdb, "%s/packages.db", work);
    snprintf(f, sizeof f, "%s/spike_r1e_packages_schema.sql", BB_N13_FIXTURES);
    t = fx_read(f, NULL);
    CHECK(t != NULL);
    if (!t) return;
    line = t;
    while (line[0] == '-' && line[1] == '-') { char *nl = strchr(line, '\n'); if (!nl) break; line = nl + 1; }
    CHECK(sqlite3_open(wdb, &db) == SQLITE_OK);
    CHECK(sqlite3_exec(db, "PRAGMA wal_autocheckpoint=0;", NULL, NULL, NULL) == SQLITE_OK);
    CHECK(sqlite3_exec(db, line, NULL, NULL, NULL) == SQLITE_OK);
    CHECK(sqlite3_exec(db, "INSERT INTO installed(id,version,class,kind,state,dir) VALUES('bb.proto.engine','0.1.0','native','native_module','installed','x');"
                           "INSERT INTO active(id,version) VALUES('bb.proto.engine','0.1.0');", NULL, NULL, NULL) == SQLITE_OK);
    for (i = 0; i < NF; i++) {   /* a crash image of the prototype: the log holds the committed state */
        char src[1100], dst[1100];
        size_t n = 0;
        char *b;
        snprintf(src, sizeof src, "%s/%s", work, FILES[i]);
        snprintf(dst, sizeof dst, "%s/%s", pk, FILES[i]);
        b = fx_read(src, &n);
        CHECK(b != NULL);
        if (b) { CHECK(fx_write(dst, b, n) == BBF_OK); free(b); }
        CHECK(sha(dst, h0[i]) == BBF_OK);
    }
    sqlite3_close(db);
    free(t);
    { char u[1000]; snprintf(u, sizeof u, "%s/user", root); bbf_mkdirs(u); snprintf(u, sizeof u, "%s/user/keep.txt", root); fx_write(u, "user", 4); }
}
#endif

/* ------------------------------------------------------------------ R5 + R6 on the WAL-held prototype */
static void t_wal_diag_and_refused_open(void) {
#if BB_N13_SQLITE
    char root[800], pk[900], cls[48], tok[160], rt[160], h0[NF][65], *b, *a;
    bbf_error e;
    bbf_pkgmgr *pm;
    snprintf(root, sizeof root, "%s/waldiag", g_base);
    snprintf(pk, sizeof pk, "%s/packages", root);
    make_wal_profile(root, h0);
    {
        char p[1000];
        uint64_t n = 0;
        snprintf(p, sizeof p, "%s/packages.db-wal", pk);
        CHECK(bbf_exists(p));
        snprintf(p, sizeof p, "%s/packages.db", pk);
        { char hh[65]; bbf_sha256_file(p, hh, &n); }
        printf("main file %llu bytes (schema lives in the WAL)\n", (unsigned long long)n);
    }
    b = snap_files(pk, NULL);
    diag(pk, cls, tok, rt);
    printf("WAL-held prototype: classification=%s\n", cls);
    CHECK(!strcmp(cls, "foreign_prototype") && tok[0]);
    pm = try_open(root, &e);
    printf("refused open: %s \"%s\"\n", bbf_status_name(e.code), e.message);
    CHECK(pm == NULL && e.code == BBF_E_FORMAT);
    a = snap_files(pk, NULL);
    CHECK(!strcmp(a, b));                       /* db, -wal and -shm byte-identical: nothing checkpointed or deleted */
    free(a); free(b);
    if (pm) bbf_pkg_close(pm);
    /* a torn WAL tail (half a frame) does not change the committed state */
    {
        char p[1000], *w;
        size_t n = 0;
        snprintf(p, sizeof p, "%s/packages.db-wal", pk);
        w = fx_read(p, &n);
        if (w && n > 4096) {
            char *w2 = (char *)malloc(n + 100);
            memcpy(w2, w, n);
            memset(w2 + n, 0x5a, 100);
            fx_write(p, w2, n + 100);
            diag(pk, cls, tok, rt);
            CHECK(!strcmp(cls, "foreign_prototype"));
            fx_write(p, w, n);
            free(w2);
        }
        free(w);
    }
    /* orphan companions without packages.db: blocking, never adopted, never deleted (negative control: nothing opened) */
    {
        char p[1000], q[1000], h[65];
        snprintf(p, sizeof p, "%s/packages.db", pk);
        snprintf(q, sizeof q, "%s.aside", g_base);
        CHECK(bbf_rename(p, q) == BBF_OK);
        diag(pk, cls, tok, rt);
        CHECK(!strcmp(cls, "incomplete"));
        pm = try_open(root, &e);
        CHECK(pm == NULL);
        if (pm) bbf_pkg_close(pm);
        snprintf(p, sizeof p, "%s/packages.db-wal", pk);
        CHECK(sha(p, h) == BBF_OK && !strcmp(h, h0[1]));
        snprintf(p, sizeof p, "%s/packages.db", pk);
        CHECK(!bbf_exists(p));                   /* no fresh registry created */
        CHECK(bbf_rename(q, p) == BBF_OK);
    }
    printf("wal_diag=checked refused_open_unchanged=checked\n");
#endif
}

/* ------------------------------------------------------------------ R4: crash at every checkpoint */
static void t_crash_points(void) {
#if BB_N13_SQLITE
    static const char *const SET[] = { "pkg.setaside.prepared", "pkg.setaside.marked", "pkg.setaside.moved.0", "pkg.setaside.journal.0",
                                       "pkg.setaside.moved.1", "pkg.setaside.journal.1", "pkg.setaside.moved.2", "pkg.setaside.journal.2",
                                       "pkg.setaside.completed", "pkg.setaside.unmarked" };
    const int NSET = (int)(sizeof SET / sizeof SET[0]);
    int i, points = 0;
    for (i = 0; i < NSET; i++) {
        int action;
        for (action = BBF_PKG_RESUME_COMPLETE; action <= BBF_PKG_RESUME_ROLLBACK; action++) {
            char root[800], pk[900], cls[48], tok[160], rt[160], rdir[1100], h0[NF][65], *before;
            int rc, ok, moved;
            bbf_error e;
            bbf_pkgmgr *pm;
            snprintf(root, sizeof root, "%s/crash-%d-%d", g_base, i, action);
            snprintf(pk, sizeof pk, "%s/packages", root);
            make_wal_profile(root, h0);
            before = snap_files(pk, NULL);
            diag(pk, cls, tok, rt);
            CHECK(!strcmp(cls, "foreign_prototype") && tok[0]);
            rc = run_child("--setaside", pk, tok, SET[i], NULL);
            recovery_dir(pk, rdir, sizeof rdir);
            diag(pk, cls, tok, rt);
            printf("crash at %-26s exit=%d classification=%s\n", SET[i], rc, cls);
            CHECK_EQ_INT(rc, 77);
            points++;
            if (!strcmp(SET[i], "pkg.setaside.prepared")) {
                /* before the marker: nothing moved, the registry is as it was (the empty recovery record is inert) */
                CHECK(!strcmp(cls, "foreign_prototype"));
                { char *a = snap_files(pk, NULL); CHECK(!strcmp(a, before)); free(a); }
                free(before);
                break;
            }
            if (!strcmp(SET[i], "pkg.setaside.unmarked")) {
                CHECK(!strcmp(cls, "fresh"));    /* the commit point passed: finished */
                pm = try_open(root, &e);
                CHECK(pm != NULL);
                if (pm) { CHECK(bbf_pkg_active(pm, "bb.proto.engine", NULL, 0, NULL, 0) == 0); bbf_pkg_close(pm); }
                free(before);
                break;
            }
            CHECK(!strcmp(cls, "interrupted_recovery") && rt[0] && rdir[0]);
            moved = check_bytes(pk, rdir, h0, &ok);
            CHECK(ok);                              /* every byte preserved exactly once */
            pm = try_open(root, &e);                 /* never a fresh registry over the unfinished recovery */
            CHECK(pm == NULL && e.code == BBF_E_STATE);
            if (pm) bbf_pkg_close(pm);
            { int ok2; CHECK(check_bytes(pk, rdir, h0, &ok2) == moved && ok2); }
            /* refusals first: wrong kind of token, a normal set-aside, a stale token */
            {
                char *rep = NULL, bad[200];
                CHECK(bbf_pkg_set_aside_resume(pk, tok[0] ? tok : "foreign_prototype:00", action, &rep, &e) == BBF_E_ARG);
                CHECK(bbf_pkg_set_aside_registry(pk, rt, &rep, &e) != BBF_OK);
                snprintf(bad, sizeof bad, "interrupted_recovery:%064d", 0);
                CHECK(bbf_pkg_set_aside_resume(pk, bad, action, &rep, &e) == BBF_E_CONFLICT);
                CHECK(bbf_pkg_set_aside_resume(pk, rt, 9, &rep, &e) == BBF_E_ARG);
            }
            /* resume, itself crashed once at its first move, then finished */
            {
                char pt[64], rt2[160], tok2[160], cls2[48];
                int rc2;
                snprintf(pt, sizeof pt, action == BBF_PKG_RESUME_COMPLETE ? "pkg.resume.moved.%d" : "pkg.resume.back.%d", action == BBF_PKG_RESUME_COMPLETE ? moved : NF - 1);
                rc2 = run_child("--resume", pk, rt, pt, action == BBF_PKG_RESUME_COMPLETE ? "1" : "2");
                diag(pk, cls2, tok2, rt2);
                printf("  resume %s crash at %s exit=%d classification=%s\n", action == BBF_PKG_RESUME_COMPLETE ? "complete" : "rollback", pt, rc2, cls2);
                if (rc2 == 77) { int ok3; CHECK(!strcmp(cls2, "interrupted_recovery")); check_bytes(pk, rdir, h0, &ok3); CHECK(ok3); }
                if (rt2[0]) bbf_strlcpy(rt, rt2, sizeof rt);
                if (!strcmp(cls2, "interrupted_recovery")) {
                    CHECK_EQ_INT(run_child("--resume", pk, rt, "", action == BBF_PKG_RESUME_COMPLETE ? "1" : "2"), 0);
                }
            }
            diag(pk, cls, tok, rt);
            if (action == BBF_PKG_RESUME_COMPLETE) {
                char p[1200], h[65];
                int k;
                CHECK(!strcmp(cls, "fresh"));
                for (k = 0; k < NF; k++) { snprintf(p, sizeof p, "%s/%s", rdir, FILES[k]); CHECK(sha(p, h) == BBF_OK && !strcmp(h, h0[k])); }
                snprintf(p, sizeof p, "%s/RECOVERY.json", rdir);
                { char *t = fx_read(p, NULL); CHECK(t && strstr(t, "\"complete\"")); free(t); }
                pm = try_open(root, &e);
                CHECK(pm != NULL);
                if (pm) {
                    char *l = bbf_pkg_list_json(pm, &e);
                    CHECK(l && !strstr(l, "bb.proto.engine"));
                    CHECK(bbf_pkg_active(pm, "bb.proto.engine", NULL, 0, NULL, 0) == 0);
                    bbf_free(l);
                    bbf_pkg_close(pm);
                }
            } else {
                char *a = snap_files(pk, NULL), p[1200];
                CHECK(!strcmp(cls, "foreign_prototype") && tok[0]);
                CHECK(!strcmp(a, before));          /* original layout byte-identical */
                free(a);
                snprintf(p, sizeof p, "%s/RECOVERY.json", rdir);
                { char *t = fx_read(p, NULL); CHECK(t && strstr(t, "\"rolled_back\"")); free(t); }   /* O1 */
                pm = try_open(root, &e);
                CHECK(pm == NULL && e.code == BBF_E_FORMAT);
                if (pm) bbf_pkg_close(pm);
            }
            { char u[1000]; snprintf(u, sizeof u, "%s/user/keep.txt", root); CHECK(bbf_exists(u)); }
            free(before);
        }
    }
    printf("setaside_crash=checked points=%d\n", points);
#endif
}

/* ------------------------------------------------------------------ ambiguous / altered states are refused */
static void t_ambiguous(void) {
#if BB_N13_SQLITE
    char root[800], pk[900], cls[48], tok[160], rt[160], rdir[1100], h0[NF][65], a[1100], b[1200];
    char *rep = NULL;
    bbf_error e;
    snprintf(root, sizeof root, "%s/ambig", g_base);
    snprintf(pk, sizeof pk, "%s/packages", root);
    make_wal_profile(root, h0);
    diag(pk, cls, tok, rt);
    CHECK_EQ_INT(run_child("--setaside", pk, tok, "pkg.setaside.moved.1", NULL), 77);
    recovery_dir(pk, rdir, sizeof rdir);
    /* a moved file copied back: present twice */
    snprintf(a, sizeof a, "%s/packages.db-wal", pk);
    snprintf(b, sizeof b, "%s/packages.db-wal", rdir);
    { size_t n = 0; char *d = fx_read(b, &n); CHECK(d && fx_write(a, d, n) == BBF_OK); free(d); }
    diag(pk, cls, tok, rt);
    CHECK(!strcmp(cls, "interrupted_recovery") && !rt[0]);   /* no token: not resumable */
    CHECK(bbf_pkg_set_aside_resume(pk, "interrupted_recovery:0000000000000000000000000000000000000000000000000000000000000000", 1, &rep, &e) == BBF_E_STATE);
    bbf_remove(a);
    diag(pk, cls, tok, rt);
    CHECK(rt[0]);
    /* altered bytes of a pending file: refused */
    snprintf(a, sizeof a, "%s/packages.db", pk);
    { size_t n = 0; char *d = fx_read(a, &n); if (d && n) { d[n - 1] ^= 1; fx_write(a, d, n); d[n - 1] ^= 1; } diag(pk, cls, tok, rt); CHECK(!rt[0]);
      CHECK(bbf_pkg_set_aside_resume(pk, "interrupted_recovery:0000000000000000000000000000000000000000000000000000000000000000", 2, &rep, &e) == BBF_E_STATE);
      if (d) fx_write(a, d, n);
      free(d); }
    diag(pk, cls, tok, rt);
    CHECK(rt[0] && bbf_pkg_set_aside_resume(pk, rt, BBF_PKG_RESUME_ROLLBACK, &rep, &e) == BBF_OK);
    bbf_free(rep);
    diag(pk, cls, tok, rt);
    CHECK(!strcmp(cls, "foreign_prototype"));
    printf("ambiguous=checked\n");
#endif
}

/* --make-profiles <dir>: <dir>/<case>/Blueberry/packages + <dir>/expected.txt ("case class allowed") for the
 * exe / PowerShell 5.1 / PowerShell 7 parity check (synthetic data only) */
static int make_profiles(const char *dir) {
#if BB_N13_SQLITE
    char root[900], pk[1000], cls[48], tok[160], rt[160], h0[NF][65], ex[1000], line[256], *all = (char *)calloc(1, 4096);
    static const char *const C[] = { "wal_prototype", "orphan_companions", "interrupted_recovery", "wal_invalid_header" };
    int i;
    for (i = 0; i < 4; i++) {
        snprintf(root, sizeof root, "%s/%s/Blueberry", dir, C[i]);
        snprintf(pk, sizeof pk, "%s/packages", root);
        make_wal_profile(root, h0);
        if (i == 1) { char p[1100]; snprintf(p, sizeof p, "%s/packages.db", pk); bbf_remove(p); }
        if (i == 2) { diag(pk, cls, tok, rt); run_child("--setaside", pk, tok, "pkg.setaside.moved.1", NULL); }
        if (i == 3) { char p[1100]; snprintf(p, sizeof p, "%s/packages.db-wal", pk); fx_write(p, "synthetic invalid wal header bytes", 34); }
        { char w[1000]; snprintf(w, sizeof w, "%s.work", root); bbf_rmtree(w); }
        diag(pk, cls, tok, rt);
        snprintf(line, sizeof line, "%s %s %s\n", C[i], cls, (tok[0] || rt[0]) ? "true" : "false");
        strcat(all, line);
        printf("%s", line);
    }
    snprintf(ex, sizeof ex, "%s/expected.txt", dir);
    fx_write(ex, all, strlen(all));
    free(all);
    return 0;
#else
    (void)dir;
    return 2;
#endif
}

int main(int argc, char **argv) {
    bbf_error e;
    if (argc == 3 && !strcmp(argv[1], "--make-profiles")) { g_self = argv[0]; bbf_platform_init(&e); return make_profiles(argv[2]); }
    if (argc > 1) return child_main(argc, argv);
    g_self = argv[0];
    bbf_platform_init(&e);
    fx_root(g_base, sizeof g_base, "sacrash");
    t_wal_diag_and_refused_open();
    t_crash_points();
    t_ambiguous();
    return CHECK_DONE("test_pkg_setaside_crash");
}
