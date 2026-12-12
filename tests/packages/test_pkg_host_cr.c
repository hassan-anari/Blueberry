/* PH03 host integration of the approved D proposals. Owner: A-CORE (lives here so it is built against both registry
 * backends like every D suite; uses D's fixtures unchanged).
 *   CR-D1 (N-13): public bbf_pkg_diagnose_json / bbf_pkg_set_aside_registry on an exact Phase 01 prototype registry
 *          (or a corrupt one without SQLite): confirmation bound to the diagnosed state, stale confirmation refused,
 *          exclusive recovery against a CROSS-PROCESS holder refused, data preserved, nothing historical trusted.
 *   CR-D2 (N-12): the REAL host (src/core/bbf_host.c) through the REAL gate (src/app/bbf_pkg_gate.c) loading REAL module
 *          DLLs: activation, descriptor mismatch, undeclared capability, undersized table (rollback), a table swapped
 *          after load, missing verification hooks (fail closed before LoadLibrary), legacy member refusal, version
 *          binding, rollback and re-activation, capability access.
 *   CR-D3: a busy package manager keeps an installed module INSTALLED (BBF_CAP_BUSY), host load reports BUSY.
 * Markers (CI): cr_d1=checked cr_d2=checked cr_d3=checked cross_process=checked */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "pkg_fixture.h"
#include "bbf_check.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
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

static fx_key g_native;
static char g_base[700];
static const char *g_self;

/* ------------------------------------------------------------------ child process (a second Blueberry process) */
static int child_main(int argc, char **argv) {
    bbf_file_lock *l = NULL;
    bbf_error e;
    if (argc >= 5 && !strcmp(argv[1], "--hold-shared")) {
        if (bbf_file_lock_acquire(argv[2], 1, &l, &e) != BBF_OK) return 3;
        fx_write(argv[3], "ready", 5);
        bbf_sleep_ms(atoi(argv[4]));
        bbf_file_unlock(l);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "--try-exclusive")) {
        int rc = bbf_file_lock_acquire(argv[2], 0, &l, &e);
        bbf_file_unlock(l);
        return rc == BBF_E_BUSY ? 10 : rc == BBF_OK ? 0 : 3;
    }
    return 2;
}

typedef struct child { int ok;
#if defined(_WIN32)
    HANDLE h;
#else
    pid_t pid;
#endif
} child;

static child spawn(const char *a1, const char *a2, const char *a3, const char *a4) {
    child c;
    memset(&c, 0, sizeof c);
#if defined(_WIN32)
    {
        char cmd[4096];
        wchar_t wcmd[4096];
        STARTUPINFOW si;
        PROCESS_INFORMATION pi;
        snprintf(cmd, sizeof cmd, "\"%s\" %s \"%s\" \"%s\" %s", g_self, a1, a2, a3 ? a3 : "", a4 ? a4 : "");
        MultiByteToWideChar(CP_UTF8, 0, cmd, -1, wcmd, 4096);
        memset(&si, 0, sizeof si);
        si.cb = sizeof si;
        if (CreateProcessW(NULL, wcmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { CloseHandle(pi.hThread); c.h = pi.hProcess; c.ok = 1; }
    }
#else
    c.pid = fork();
    if (c.pid == 0) {
        char *av[6];
        av[0] = (char *)g_self; av[1] = (char *)a1; av[2] = (char *)a2; av[3] = (char *)(a3 ? a3 : ""); av[4] = (char *)(a4 ? a4 : ""); av[5] = NULL;
        execv(g_self, av);
        _exit(127);
    }
    c.ok = c.pid > 0;
#endif
    return c;
}
static int wait_child(child *c) {
#if defined(_WIN32)
    DWORD code = 99;
    if (!c->ok) return -1;
    WaitForSingleObject(c->h, 30000);
    GetExitCodeProcess(c->h, &code);
    CloseHandle(c->h);
    return (int)code;
#else
    int st = 0;
    if (!c->ok) return -1;
    waitpid(c->pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
}

/* ------------------------------------------------------------------ helpers */
static int sha(const char *path, char out[65]) { uint64_t n = 0; out[0] = 0; return bbf_sha256_file(path, out, &n); }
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

/* a registry the open refuses: the exact Phase 01 prototype schema when SQLite is linked, else a non-SQLite file */
static const char *make_blocking_registry(const char *pk) {
    char p[1200];
    snprintf(p, sizeof p, "%s/packages.db", pk);
#if BB_N13_SQLITE
    {
        char f[1200], *t, *line;
        sqlite3 *db = NULL;
        snprintf(f, sizeof f, "%s/spike_r1e_packages_schema.sql", BB_N13_FIXTURES);
        t = fx_read(f, NULL);
        CHECK(t != NULL);
        if (t) {
            line = t;
            while (line[0] == '-' && line[1] == '-') { char *nl = strchr(line, '\n'); if (!nl) break; line = nl + 1; }
            CHECK(sqlite3_open(p, &db) == SQLITE_OK && sqlite3_exec(db, line, NULL, NULL, NULL) == SQLITE_OK);
            /* prototype content: rows that must never be trusted or activated after recovery */
            CHECK(sqlite3_exec(db, "INSERT INTO installed(id,version,class,kind,state,dir) VALUES('bb.proto.engine','0.1.0','native','native_module','installed','store/bb.proto.engine/0.1.0');"
                                  "INSERT INTO active(id,version) VALUES('bb.proto.engine','0.1.0');", NULL, NULL, NULL) == SQLITE_OK);
            sqlite3_close(db);
            free(t);
        }
        return "foreign_prototype";
    }
#else
    fx_write(p, "this is not an SQLite database, 4096 bytes would not help", 57);
    return "corrupt";
#endif
}

/* ------------------------------------------------------------------ CR-D1 */
static void t_cr_d1(void) {
    char root[800], pk[900], db[1000], wal[1000], lockp[1000], storef[1000], userf[1000], ready[1000];
    char h0[65], h1[65], hs[65], tok[160], tok2[160], cls[48], *diag, *rep = NULL;
    const char *want;
    bbf_error e;
    bbf_pkgmgr *pm;
    snprintf(root, sizeof root, "%s/d1", g_base);
    snprintf(pk, sizeof pk, "%s/packages", root);
    bbf_rmtree(root);
    bbf_mkdirs(pk);
    want = make_blocking_registry(pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    snprintf(wal, sizeof wal, "%s/packages.db-shm", pk);   /* a companion whose bytes are not interpreted (same class) */
    snprintf(lockp, sizeof lockp, "%s/packages.lock", pk);
    snprintf(storef, sizeof storef, "%s/store/bb.proto.engine/0.1.0/payload.bin", pk);
    snprintf(userf, sizeof userf, "%s/user/project.bbp", root);
    snprintf(ready, sizeof ready, "%s/child.ready", root);
    bbf_mkdirs(pk); { char d[1000]; snprintf(d, sizeof d, "%s/store/bb.proto.engine/0.1.0", pk); bbf_mkdirs(d); snprintf(d, sizeof d, "%s/user", root); bbf_mkdirs(d); }
    fx_write(storef, "MZ prototype payload", 20);
    fx_write(userf, "user data", 9);
    CHECK(sha(db, h0) == BBF_OK);
    CHECK(sha(storef, hs) == BBF_OK);

    /* diagnosis: read-only, names the class, carries a state-bound confirmation */
    diag = bbf_pkg_diagnose_json(pk, NULL, &e);
    CHECK(diag != NULL);
    jfield(diag, "classification", cls, sizeof cls);
    jfield(diag, "confirmation", tok, sizeof tok);
    printf("diagnosis classification=%s confirmation=%.24s...\n", cls, tok);
    CHECK(!strcmp(cls, want));
    CHECK(strstr(diag, "\"blocks_open\":true") && strstr(diag, "\"set_aside_allowed\":true"));
    CHECK(strlen(tok) == strlen(want) + 1 + 64 && !strncmp(tok, want, strlen(want)));
    bbf_free(diag);
    CHECK(!bbf_exists(lockp));                                  /* diagnosis locks/creates nothing */

    /* the open fails on the real registry backend (the _pkgreg_fx fixture never reads packages.db), nothing changes */
    pm = fx_open(root, &e);
#if BBF_PKG_TEST_REG_FIXTURE
    if (pm) bbf_pkg_close(pm);
#else
    CHECK(pm == NULL && e.code != BBF_OK && e.code != BBF_E_BUSY);
#endif
    CHECK(sha(db, h1) == BBF_OK && !strcmp(h0, h1));

    /* confirmation: class alone / garbage refused; stale (files changed after the diagnosis) refused */
    CHECK(bbf_pkg_set_aside_registry(pk, want, &rep, &e) == BBF_E_ARG && !rep);
    CHECK(bbf_pkg_set_aside_registry(pk, NULL, &rep, &e) == BBF_E_ARG);
    {
        char other[160];
        snprintf(other, sizeof other, "%s:%064d", want, 0);
        CHECK(bbf_pkg_set_aside_registry(pk, other, &rep, &e) == BBF_E_CONFLICT);
    }
    fx_write(wal, "late writer", 11);                            /* the profile changed after the user saw it */
    CHECK(bbf_pkg_set_aside_registry(pk, tok, &rep, &e) == BBF_E_CONFLICT && strstr(e.message, "stale"));
    CHECK(sha(db, h1) == BBF_OK && !strcmp(h0, h1) && bbf_exists(wal));
    diag = bbf_pkg_diagnose_json(pk, NULL, &e);                  /* re-diagnosed: a new token */
    jfield(diag, "confirmation", tok2, sizeof tok2);
    bbf_free(diag);
    CHECK(tok2[0] && strcmp(tok, tok2) != 0);

    /* exclusivity: another PROCESS holds the registry (as an open Blueberry / storage handle does) -> BUSY */
    {
        child c;
        int i;
        bbf_remove(ready);
        c = spawn("--hold-shared", lockp, ready, "1500");
        CHECK(c.ok);
        for (i = 0; i < 5000 && !bbf_exists(ready); i++) bbf_sleep_ms(1);
        CHECK(bbf_exists(ready));
        CHECK(bbf_pkg_set_aside_registry(pk, tok2, &rep, &e) == BBF_E_BUSY && strstr(e.message, "exclusive"));
        CHECK(sha(db, h1) == BBF_OK && !strcmp(h0, h1));
        CHECK_EQ_INT(wait_child(&c), 0);
        printf("cross_process=checked (set-aside refused while another process held the registry)\n");
    }
    {   /* and an in-process holder on another handle */
        bbf_file_lock *l = NULL;
        CHECK(bbf_file_lock_acquire(lockp, 1, &l, &e) == BBF_OK);
        CHECK(bbf_pkg_set_aside_registry(pk, tok2, &rep, &e) == BBF_E_BUSY);
        bbf_file_unlock(l);
    }

    /* the confirmed set-aside: renamed (hashes kept), RECOVERY.json, store/ and user data untouched */
    CHECK(bbf_pkg_set_aside_registry(pk, tok2, &rep, &e) == BBF_OK && rep);
    if (rep) {
        char dir[1100], moved[1200], h2[65];
        jfield(rep, "recovery_dir", dir, sizeof dir);
        snprintf(moved, sizeof moved, "%s/packages.db", dir);
        CHECK(sha(moved, h2) == BBF_OK && !strcmp(h0, h2));
        snprintf(moved, sizeof moved, "%s/packages.db-shm", dir);
        CHECK(bbf_exists(moved));
        snprintf(moved, sizeof moved, "%s/RECOVERY.json", dir);
        CHECK(bbf_exists(moved));
        bbf_free(rep);
        rep = NULL;
    }
    CHECK(!bbf_exists(db) && !bbf_exists(wal));
    CHECK(sha(storef, h1) == BBF_OK && !strcmp(hs, h1));
    CHECK(bbf_exists(userf));
    /* the same confirmation can never be used twice */
    CHECK(bbf_pkg_set_aside_registry(pk, tok2, &rep, &e) != BBF_OK);

    /* the next open starts empty: nothing from the prototype is trusted or activated */
    pm = fx_open(root, &e);
    CHECK(pm != NULL);
    if (pm) {
        char *l = bbf_pkg_list_json(pm, &e);
        char dll[512];
        uint32_t fl = 9;
        CHECK(l && !strstr(l, "bb.proto.engine"));
        CHECK(bbf_pkg_active(pm, "bb.proto.engine", NULL, 0, NULL, 0) == 0);
        CHECK(bbf_pkg_native_entry_ex(pm, "bb.proto.engine", dll, sizeof dll, &fl, &e) == BBF_E_UNAVAILABLE && fl == 0);
        bbf_free(l);
        /* while it is open, another process cannot take the registry exclusively */
        {
            child c = spawn("--try-exclusive", lockp, NULL, NULL);
            CHECK_EQ_INT(wait_child(&c), 10);
        }
        bbf_pkg_close(pm);
        {
            child c = spawn("--try-exclusive", lockp, NULL, NULL);
            CHECK_EQ_INT(wait_child(&c), 0);
        }
    }
    printf("cr_d1=checked class=%s\n", want);
}

/* ------------------------------------------------------------------ CR-D2 / CR-D3: real host + real gate + real DLLs */
static const char *const PROVIDES =
    "[{\"id\":\"echo@1\",\"table_abi\":1,\"table_min_size\":24,\"features\":[\"cancel\"],\"operations\":[\"echo\"]},"
    "{\"id\":\"bb.test.work@1\",\"table_abi\":1,\"table_min_size\":32,\"features\":[],\"operations\":[\"set_busy\",\"set_cooperative\",\"cancel_calls\"]}]";
typedef struct echo_v1 { uint32_t abi, size; char *(*echo)(bbf_module_inst *m, const char *s); void (*free_mem)(void *p); } echo_v1;

static void add_pkg(const char *repo, const char *id, const char *ver, const char *dll_path, const char *file) {
    char em[2048], extra[1024], ename[300], sha_[65];
    size_t n = 0;
    char *bin = fx_read(dll_path, &n);
    fx_entry f[2];
    CHECK(bin && n);
    fx_engine_manifest(em, sizeof em, id, ver, PROVIDES, "[]");
    snprintf(ename, sizeof ename, "bin/%s", file);
    f[0].name = ename; f[0].data = bin; f[0].len = n;
    f[1].name = "engine.manifest.json"; f[1].data = em; f[1].len = strlen(em);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"%s\",\"capabilities\":[\"echo@1\",\"bb.test.work@1\"],", ename);
    fx_package(repo, &g_native, id, ver, "native_module", extra, f, 2, sha_);
    free(bin);
}

typedef struct hold_arg { bbf_pkgmgr *pm; volatile int release, held; } hold_arg;
static void hold_thread(void *p) { hold_arg *a = (hold_arg *)p; bbf_pkg__test_hold_owner(a->pm, &a->release, &a->held); }

static bbf_host *mk_host(bbf_jobs *js, const bbf_trust_gate *g, bbf_error *e) {
    bbf_host_config hc;
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = js; hc.trust = g; hc.locale = "en";
    return bbf_host_new(&hc, e);
}

static int load_status(bbf_host *h, const char *id, char *msg, size_t cap) {
    bbf_error e;
    int r;
    memset(&e, 0, sizeof e);
    r = bbf_host_load(h, id, &e);
    if (msg) bbf_strlcpy(msg, e.message, cap);
    return r;
}

static void t_cr_d2_d3(void) {
    static const struct { const char *id, *path, *file; } P[] = {
        { "bb.test.echo", BB_TEST_MODULE_PATH, BB_TEST_MODULE_FILE },
        { "bb.test.echo", BB_TEST_MODULE_SMALL, BB_TEST_MODULE_SMALL_FILE },
        { "bb.test.echo", BB_TEST_MODULE_EXTRA, BB_TEST_MODULE_EXTRA_FILE },
        { "bb.test.echo", BB_TEST_MODULE_SWAP, BB_TEST_MODULE_SWAP_FILE },
    };
    static const char *const VERS[] = { "1.0.0", "1.1.0", "1.2.0", "1.3.0" };
    char root[800], repo[900], msg[512], v[64];
    bbf_pkgmgr *pm;
    bbf_error e;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bbf_trust_gate g;
    bbf_host *h;
    bbf_mod_info mi;
    bbf_module_inst *inst = NULL;
    const echo_v1 *ec;
    int i;
    if (sizeof(void *) != 8) return;   /* the signed minimum sizes are the x64 values */
    snprintf(root, sizeof root, "%s/d2", g_base);
    snprintf(repo, sizeof repo, "%s/repo", root);
    bbf_rmtree(root);
    bbf_mkdirs(repo);
    /* every variant is packaged as version 1.x.0 of the same package; the descriptor always says 1.0.0, so 1.1.0..1.3.0
     * would be refused by the version binding first: package them as 1.0.0 in separate roots instead (below) */
    (void)VERS;
    add_pkg(repo, P[0].id, "1.0.0", P[0].path, P[0].file);
    add_pkg(repo, P[0].id, "1.0.1", P[0].path, P[0].file);   /* same binary, descriptor 1.0.0: version binding */
    pm = fx_open(root, &e);
    CHECK(pm != NULL);
    if (!pm) return;
    bbf_pkg_trust_add(pm, g_native.id, g_native.pub, "native", &e);
    CHECK(bbf_pkg_import(pm, repo, "bb.test.echo", "1.0.0", NULL, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    js = bbf_jobs_new(&jc, &e);
    CHECK(bbf_pkg_trust_gate(pm, &g, &e) == BBF_OK);
    CHECK(g.size == sizeof g && g.verify_native_entry_ex && g.verify_descriptor && g.verify_table);

    /* 1. activation through the v1.4 gate; capability access; diagnostics name the verification */
    h = mk_host(js, &g, &e);
    CHECK(h != NULL);
    if (!h) { bbf_pkg_close(pm); return; }
    bbf_pkg_set_loaded_query(pm, NULL, NULL);
    CHECK(bbf_host_declare(h, "bb.test.echo", "bb.test.echo", NULL) == BBF_OK);
    CHECK_EQ_INT(load_status(h, "bb.test.echo", msg, sizeof msg), BBF_OK);
    ec = (const echo_v1 *)bbf_host_require(h, "echo@1", &inst, &e);
    CHECK(ec && inst);
    if (ec) { char *s = ec->echo(inst, "cr-d2"); CHECK(s && !strcmp(s, "echo:cr-d2")); ec->free_mem(s); }
    CHECK(bbf_host_require(h, "bb.test.work@1", &inst, &e) != NULL);
    {
        char *dj = bbf_host_diag_json(h);
        CHECK(dj && strstr(dj, "\"gate_verifies_descriptor\":true") && strstr(dj, "\"gate_verifies_tables\":true"));
        bbf_free(dj);
    }
    CHECK(bbf_host_unload(h, "bb.test.echo", 2000, &e) == BBF_OK);

    /* 2. CR-D3: the package manager is busy (a job owns it): the module stays INSTALLED, a load reports BUSY */
    {
        hold_arg ha;
        bbf_thread *th;
        memset(&ha, 0, sizeof ha);
        ha.pm = pm;
        th = bbf_thread_start(hold_thread, &ha);
        for (i = 0; i < 2000 && ha.held != 1; i++) bbf_sleep_ms(1);
        CHECK(ha.held == 1);
        CHECK(g.package_state(g.user, "bb.test.echo", v, sizeof v) == BBF_CAP_BUSY);
        CHECK(bbf_pkg_active_ex(pm, "bb.test.echo", v, sizeof v, NULL, 0, &e) == BBF_E_BUSY);
        bbf_host_refresh(h);
        BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
        CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_INSTALLED);
        CHECK_EQ_INT(load_status(h, "bb.test.echo", msg, sizeof msg), BBF_E_BUSY);
        ha.release = 1;
        bbf_thread_join(th);
        CHECK(bbf_pkg_active_ex(pm, "bb.test.echo", v, sizeof v, NULL, 0, &e) == 1 && !strcmp(v, "1.0.0"));
        bbf_host_refresh(h);
        CHECK_EQ_INT(load_status(h, "bb.test.echo", msg, sizeof msg), BBF_OK);   /* retry after the job */
        CHECK(bbf_host_unload(h, "bb.test.echo", 2000, &e) == BBF_OK);
        printf("cr_d3=checked\n");
    }

    /* 3. version binding: 1.0.1 carries a 1.0.0 descriptor -> refused before create(), nothing loaded; rollback works */
    CHECK(bbf_pkg_import(pm, repo, "bb.test.echo", "1.0.1", NULL, &e) == BBF_OK);
    bbf_host_refresh(h);
    CHECK(load_status(h, "bb.test.echo", msg, sizeof msg) == BBF_E_UNTRUSTED && strstr(msg, "version"));
    CHECK(!bbf_host_is_loaded(h, "bb.test.echo"));
    CHECK(bbf_pkg_rollback(pm, "bb.test.echo", &e) == BBF_OK);
    bbf_host_refresh(h);
    CHECK_EQ_INT(load_status(h, "bb.test.echo", msg, sizeof msg), BBF_OK);
    CHECK(bbf_host_unload(h, "bb.test.echo", 2000, &e) == BBF_OK);
    bbf_host_free(h);

    /* 4. missing verification hooks: fail closed BEFORE LoadLibrary for a signed engine package */
    {
        bbf_trust_gate g2 = g;
        g2.verify_descriptor = NULL;
        h = mk_host(js, &g2, &e);
        CHECK(h && bbf_host_declare(h, "bb.test.echo", "bb.test.echo", NULL) == BBF_OK);
        if (h) {
            CHECK(load_status(h, "bb.test.echo", msg, sizeof msg) == BBF_E_INCOMPATIBLE && strstr(msg, "CR-D2"));
            CHECK(!bbf_host_is_loaded(h, "bb.test.echo"));
            bbf_host_free(h);
        }
        g2 = g;
        g2.verify_table = NULL;
        h = mk_host(js, &g2, &e);
        if (h) {
            bbf_host_declare(h, "bb.test.echo", "bb.test.echo", NULL);
            CHECK(load_status(h, "bb.test.echo", msg, sizeof msg) == BBF_E_INCOMPATIBLE);
            bbf_host_free(h);
        }
        /* a legacy v1-size copy of the gate: accepted as a gate (compatibility), but it cannot obtain an engine */
        g2 = g;
        g2.size = (uint32_t)BBF_TRUST_GATE_V1_SIZE;
        h = mk_host(js, &g2, &e);
        CHECK(h != NULL);
        if (h) {
            bbf_host_declare(h, "bb.test.echo", "bb.test.echo", NULL);
            BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
            CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_INSTALLED);   /* state works */
            CHECK(load_status(h, "bb.test.echo", msg, sizeof msg) == BBF_E_INCOMPATIBLE && strstr(msg, "v1.4"));
            CHECK(!bbf_host_is_loaded(h, "bb.test.echo"));
            bbf_host_free(h);
        }
        printf("cr_d2_fail_closed=checked\n");
    }
    bbf_pkg_close(pm);

    /* 5. DLL variants, each as the signed 1.0.0 of its own registry: undersized table (rollback), undeclared
     * capability (refused before create), table swapped after load (refused at require) */
    for (i = 1; i < 4; i++) {
        char r2[900], rp2[1000];
        bbf_pkgmgr *pm2;
        bbf_trust_gate g3;
        snprintf(r2, sizeof r2, "%s/variant%d", root, i);
        snprintf(rp2, sizeof rp2, "%s/repo", r2);
        bbf_mkdirs(rp2);
        add_pkg(rp2, P[i].id, "1.0.0", P[i].path, P[i].file);
        pm2 = fx_open(r2, &e);
        CHECK(pm2 != NULL);
        if (!pm2) continue;
        bbf_pkg_trust_add(pm2, g_native.id, g_native.pub, "native", &e);
        CHECK(bbf_pkg_import(pm2, rp2, "bb.test.echo", "1.0.0", NULL, &e) == BBF_OK);
        bbf_pkg_trust_gate(pm2, &g3, &e);
        h = mk_host(js, &g3, &e);
        if (!h) { bbf_pkg_close(pm2); continue; }
        bbf_host_declare(h, "bb.test.echo", "bb.test.echo", NULL);
        if (i == 1) {
            CHECK(load_status(h, "bb.test.echo", msg, sizeof msg) == BBF_E_INCOMPATIBLE);
            printf("undersized table: %s\n", msg);
            BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
            CHECK(bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_FAILED && !mi.loads);
            CHECK(!bbf_host_is_loaded(h, "bb.test.echo"));
            CHECK(bbf_host_require(h, "echo@1", &inst, &e) == NULL);
        } else if (i == 2) {
            CHECK(load_status(h, "bb.test.echo", msg, sizeof msg) == BBF_E_UNTRUSTED && strstr(msg, "provides"));
            CHECK(!bbf_host_is_loaded(h, "bb.test.echo"));
        } else {
            CHECK_EQ_INT(load_status(h, "bb.test.echo", msg, sizeof msg), BBF_OK);
            CHECK(bbf_host_require(h, "echo@1", &inst, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);   /* swapped table */
            CHECK(bbf_host_unload(h, "bb.test.echo", 2000, &e) == BBF_OK);
        }
        bbf_host_free(h);
        bbf_pkg_close(pm2);
    }
    bbf_jobs_free(js);
    printf("cr_d2=checked\n");
}

int main(int argc, char **argv) {
    bbf_error e;
    if (argc > 1) return child_main(argc, argv);
    g_self = argv[0];
    bbf_platform_init(&e);
    fx_key_make(&g_native, "test-native", 12);
    fx_root(g_base, sizeof g_base, "hostcr");
    t_cr_d1();
    t_cr_d2_d3();
    return CHECK_DONE("test_pkg_host_cr");
}
