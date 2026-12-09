/* PH03-E03-DELTA independent targeted checks (QA-owned) of the PH03-A03 remediation, beyond the original suites:
 *   D-1  registry concurrency storm: N processes create (from an EMPTY root), open, CAS-commit and close the REAL storage
 *        registry concurrently while this process observes the live file set (bbf_sqlite_peek, bbf_pkg_diagnose_json):
 *        no supported open is refused (R6 pre-open check / 64ac9ed observer open / 3e276f2 bounded re-examination), the
 *        observer never obstructs a peer, every committed revision is accounted for.
 *   D-2  one long-lived writer (large documents: WAL growth, checkpoints, WAL restarts) vs repeated opens in another
 *        process: no refusal, bounded open latency.
 *   D-3  persisting bad states are still refused (bounded) and nothing is changed: invalid -wal header, truncated main
 *        file, hot rollback journal, orphan companions, pending set-aside marker.
 *   D-4  set-aside terminated at RANDOM times by the OS (TerminateProcess / SIGKILL; no product crash hooks), on a
 *        prototype registry whose content is in a real, large SQLite WAL; then the product's own recovery path
 *        (diagnose -> resume COMPLETE/ROLLBACK): every original byte exists exactly once, never in both places.
 * Generator: --make-profiles <dir> (A03 delta shapes for the exe / PowerShell 5.1 / 7 parity check).
 * Child modes: --storm <root> <iters> <tag> | --writer <root> <ms> <x> | --set-aside <pk> <token> <x> */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "qa_e03_common.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_crypto.h"
#include "cJSON.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#endif
#if BB_N13_SQLITE
#include <sqlite3.h>
#endif

#ifndef QA_HAVE_A03
#define QA_HAVE_A03 1   /* 0: baseline build (pre-A03 source, e.g. d51d406): only the D-1 storm without observer */
#endif
#if !QA_HAVE_A03 && defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
static char g_base[700];

static double now_ms(void) {
#if defined(_WIN32)
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
#endif
}

/* terminate a child after ms (simulated power loss / task kill, no product hook); returns its exit code or -9 */
static int kill_after(qa_child *c, int ms) {
#if defined(_WIN32)
    DWORD code = 99;
    if (WaitForSingleObject((HANDLE)c->h, (DWORD)ms) != WAIT_OBJECT_0) {
        TerminateProcess((HANDLE)c->h, 9);
        WaitForSingleObject((HANDLE)c->h, 10000);
        CloseHandle((HANDLE)c->h);
        c->ok = 0;
        return -9;
    }
    GetExitCodeProcess((HANDLE)c->h, &code);
    CloseHandle((HANDLE)c->h);
    c->ok = 0;
    return (int)code;
#else
    int st = 0;
    double end = now_ms() + ms;
    while (now_ms() < end) {
        pid_t r = waitpid((pid_t)c->pid, &st, WNOHANG);
        if (r == (pid_t)c->pid) { c->ok = 0; return WIFEXITED(st) ? WEXITSTATUS(st) : -1; }
        bbf_sleep_ms(1);
    }
    kill((pid_t)c->pid, SIGKILL);
    waitpid((pid_t)c->pid, &st, 0);
    c->ok = 0;
    return -9;
#endif
}

static bbf_pkgreg_commit_req req(int64_t rev, const char *doc) {
    bbf_pkgreg_commit_req q;
    memset(&q, 0, sizeof q);
    q.abi = 1;
    q.size = (uint32_t)sizeof q;
    q.expected_rev = rev;
    q.doc = doc;
    return q;
}

/* a refusal is any status other than OK/BUSY: the supported concurrent use must never be refused */
static int refused_code(int code) { return code != BBF_OK && code != BBF_E_BUSY; }

static void mk_registry(const char *root);
/* ------------------------------------------------------------------ child: storm */
static int child_storm(const char *root, int iters, const char *tag) {
    int i, ok = 0, busy = 0, conflict = 0, refused = 0, cbusy = 0;
    char doc[256];
    for (i = 0; i < iters; i++) {
        bbf_error e;
        bbf_pkgreg_info info;
        bbf_pkgreg *r;
        int64_t rev = 0, nr = 0;
        char *d;
        int rc;
        memset(&info, 0, sizeof info);
        info.abi = 1;
        info.size = (uint32_t)sizeof info;
        memset(&e, 0, sizeof e);
        r = bbf_pkgreg_open(root, &info, &e);
        if (!r) {
            if (refused_code(e.code)) { refused++; printf("STORM-REFUSED %s iter=%d code=%d msg=%s\n", tag, i, e.code, e.message); fflush(stdout); }
            else busy++;
            bbf_sleep_ms(2);
            continue;
        }
        d = bbf_pkgreg_get(r, &rev, &e);
        bbf_free(d);
        snprintf(doc, sizeof doc, "{\"writer\":\"%s\",\"i\":%d,\"pad\":\"%0128d\"}", tag, i, i);
        {
            bbf_pkgreg_commit_req q = req(rev, doc);
            rc = bbf_pkgreg_commit(r, &q, &nr, &e);
        }
        if (rc == BBF_OK) ok++;
        else if (rc == BBF_E_CONFLICT) conflict++;
        else if (rc == BBF_E_BUSY) cbusy++;
        else { refused++; printf("STORM-COMMIT-ERR %s iter=%d code=%d msg=%s\n", tag, i, rc, e.message); }
        bbf_pkgreg_close(r);
    }
    printf("STORM %s ok=%d conflict=%d busy_open=%d busy_commit=%d refused=%d\n", tag, ok, conflict, busy, cbusy, refused);
    fflush(stdout);
    return refused ? 3 : 0;
}

/* ------------------------------------------------------------------ child: writer */
static int child_writer(const char *root, int ms) {
    bbf_error e;
    bbf_pkgreg *r;
    char *doc = (char *)malloc(70000);
    double end;
    int n = 0, errs = 0;
    int64_t rev = 0, nr = 0;
    char *d;
    r = bbf_pkgreg_open(root, NULL, &e);
    if (!r) { printf("WRITER open failed code=%d %s\n", e.code, e.message); return 4; }
    d = bbf_pkgreg_get(r, &rev, &e);
    bbf_free(d);
    end = now_ms() + ms;
    while (now_ms() < end) {
        int rc;
        bbf_pkgreg_commit_req q;
        {
            int L = snprintf(doc, 70000, "{\"n\":%d,\"pad\":\"", n);
            memset(doc + L, 'a' + n % 26, 60000);
            memcpy(doc + L + 60000, "\"}", 3);
        }
        q = req(rev, doc);
        rc = bbf_pkgreg_commit(r, &q, &nr, &e);
        if (rc == BBF_OK) { rev = nr; n++; }
        else if (rc == BBF_E_CONFLICT) { d = bbf_pkgreg_get(r, &rev, &e); bbf_free(d); }
        else if (rc != BBF_E_BUSY) { errs++; printf("WRITER commit err %d %s\n", rc, e.message); }
    }
    bbf_pkgreg_close(r);
    free(doc);
    printf("WRITER commits=%d errs=%d\n", n, errs);
    fflush(stdout);
    return errs ? 5 : 0;
}

/* ------------------------------------------------------------------ D-1
 * Three phases, each with the same strict expectation (no supported open or commit refused, every child exits 0):
 *   create+observe : 4 peers start from an EMPTY root (first-creation race) while this process peeks/diagnoses
 *   steady        : registry pre-created, 4 peers, NO external observer (only the product's own pre-open checks)
 *   steady+observe: registry pre-created, 4 peers, this process peeks/diagnoses the live file set
 * The split isolates first-creation effects and the external observer's effect on peers (Windows sharing). */
static void storm_phase(const char *name, int precreate, int observe) {
    char root[800], ready[900];
    qa_child c[4];
    int i, rc[4] = {0, 0, 0, 0}, peeks = 0, peek_err = 0, diags = 0, diag_current = 0, diag_other = 0, rcount = 0;
    double end;
    char other[512] = "";
    snprintf(root, sizeof root, "%s/storm-%s", g_base, name);
    bbf_rmtree(root);
    bbf_mkdirs(root);
    if (precreate) mk_registry(root);
    snprintf(ready, sizeof ready, "%s/packages.db", root);
    printf("D-1 phase=%s start\n", name);
    fflush(stdout);
    for (i = 0; i < 4; i++) {
        char tag[48];
        snprintf(tag, sizeof tag, "%s/w%d", name, i);
        c[i] = qa_spawn("--storm", root, "60", tag);
        QA_CHECK(c[i].ok);
    }
    end = now_ms() + 30000;
    for (;;) {
        int done = 1;
#if QA_HAVE_A03
        if (observe && bbf_exists(ready)) {
            unsigned char pg[4096];
            size_t n = 0;
            bbf_sqlite_peek_info pi;
            bbf_error e;
            memset(&pi, 0, sizeof pi);
            if (bbf_sqlite_peek(ready, pg, sizeof pg, &n, &pi, &e) == BBF_OK) peeks++; else peek_err++;
            if ((peeks % 8) == 0) {
                char *j = bbf_pkg_diagnose_json(root, NULL, &e);
                cJSON *o = j ? cJSON_Parse(j) : NULL;
                const cJSON *cl = o ? cJSON_GetObjectItemCaseSensitive(o, "classification") : NULL;
                diags++;
                if (cJSON_IsString(cl) && !strcmp(cl->valuestring, "current")) diag_current++;
                else {
                    diag_other++;
                    if (strlen(other) < 400) { strcat(other, cJSON_IsString(cl) ? cl->valuestring : "(none)"); strcat(other, " "); }
                }
                cJSON_Delete(o);
                bbf_free(j);
            }
        } else
#endif
            bbf_sleep_ms(5);
        for (i = 0; i < 4; i++) {
#if defined(_WIN32)
            if (c[i].ok && WaitForSingleObject((HANDLE)c[i].h, 0) != WAIT_OBJECT_0) done = 0;
#else
            if (c[i].ok) {
                int st = 0;
                pid_t r = waitpid((pid_t)c[i].pid, &st, WNOHANG);
                if (r == 0) done = 0;
                else { c[i].ok = 0; rc[i] = r == (pid_t)c[i].pid && WIFEXITED(st) ? WEXITSTATUS(st) : -100; }
            }
#endif
        }
        if (done || now_ms() > end) break;
    }
    for (i = 0; i < 4; i++)
        if (c[i].ok) rc[i] = qa_wait(&c[i], 60000);
    /* children exit 0 only when no open/commit was refused (STORM lines carry the counts) */
    for (i = 0; i < 4; i++) { QA_CHECK(rc[i] == 0); if (rc[i] == 0) rcount++; }
    {
        bbf_error e;
        bbf_pkgreg *r = bbf_pkgreg_open(root, NULL, &e);
        int64_t rev = -1;
        char *d = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
        QA_CHECK(r != NULL);
        printf("D-1 phase=%s final rev=%lld\n", name, (long long)rev);
        bbf_free(d);
        bbf_pkgreg_close(r);
    }
    printf("D-1 phase=%s children_clean=%d/4 peeks=%d peek_errors=%d diagnoses=%d current=%d other=%d [%s]\n",
           name, rcount, peeks, peek_err, diags, diag_current, diag_other, other);
    QA_CHECK(peek_err == 0 || peek_err * 20 < peeks + 1);   /* recorded; an observer error is not a refusal of a peer */
    fflush(stdout);
}
static void t_storm(void) {
    storm_phase("create_observe", 0, 1);
    storm_phase("steady", 1, 0);
    storm_phase("steady_observe", 1, 1);
    printf("qa_d_storm=checked\n");
}

/* ------------------------------------------------------------------ D-2 */
static void t_writer(void) {
    char root[800];
    qa_child w;
    int opens = 0, refused = 0, busy = 0, rcw;
    double end, worst = 0;
    snprintf(root, sizeof root, "%s/writer", g_base);
    bbf_rmtree(root);
    bbf_mkdirs(root);
    {
        bbf_error e;
        bbf_pkgreg *r = bbf_pkgreg_open(root, NULL, &e);
        QA_CHECK(r != NULL);
        bbf_pkgreg_close(r);
    }
    w = qa_spawn("--writer", root, "6000", "x");
    QA_CHECK(w.ok);
    bbf_sleep_ms(300);
    end = now_ms() + 5000;
    while (now_ms() < end) {
        bbf_error e;
        double t0 = now_ms(), dt;
        bbf_pkgreg *r = bbf_pkgreg_open(root, NULL, &e);
        dt = now_ms() - t0;
        if (dt > worst) worst = dt;
        if (!r) {
            if (refused_code(e.code)) { refused++; printf("D-2 REFUSED code=%d msg=%s\n", e.code, e.message); }
            else busy++;
            continue;
        }
        {
            int64_t rev = 0;
            char *d = bbf_pkgreg_get(r, &rev, &e);
            QA_CHECK(d != NULL);
            bbf_free(d);
        }
        bbf_pkgreg_close(r);
        opens++;
    }
    rcw = qa_wait(&w, 30000);
    printf("D-2 writer_exit=%d opens=%d busy=%d refused=%d worst_open_ms=%.1f\n", rcw, opens, busy, refused, worst);
    QA_CHECK(rcw == 0);
    QA_CHECK(refused == 0);
    QA_CHECK(opens > 10);
    printf("qa_d_writer=checked\n");
}

/* ------------------------------------------------------------------ D-3 */
static void mk_registry(const char *root) {
    bbf_error e;
    bbf_pkgreg *r;
    int64_t nr = 0;
    bbf_rmtree(root);
    bbf_mkdirs(root);
    r = bbf_pkgreg_open(root, NULL, &e);
    QA_CHECK(r != NULL);
    if (r) {
        bbf_pkgreg_commit_req q = req(0, "{\"packages\":{}}");
        QA_CHECK(bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK);
        bbf_pkgreg_close(r);
    }
}
static void persist_case(const char *name, int expect, double max_ms, void (*mutate)(const char *root)) {
    char root[800];
    char *b, *a;
    bbf_error e;
    bbf_pkgreg *r;
    double t0, dt;
    snprintf(root, sizeof root, "%s/persist-%s", g_base, name);
    mk_registry(root);
    mutate(root);
    b = qa_snapshot(root);
    t0 = now_ms();
    memset(&e, 0, sizeof e);
    r = bbf_pkgreg_open(root, NULL, &e);
    dt = now_ms() - t0;
    if (r) bbf_pkgreg_close(r);
    a = qa_snapshot(root);
    printf("D-3 %-18s open=%s code=%d elapsed_ms=%.1f unchanged=%d msg=%s\n", name, r ? "OK" : "refused", r ? 0 : e.code, dt,
           !strcmp(a, b), r ? "" : e.message);
    QA_CHECK(r == NULL && e.code == expect);
    QA_CHECK(dt <= max_ms);
    QA_CHECK(!strcmp(a, b));
    free(a); free(b);
}
static void m_bad_wal(const char *root) {
    char p[900], buf[4096];
    int i;
    for (i = 0; i < (int)sizeof buf; i++) buf[i] = (char)(i * 37 + 11);
    snprintf(p, sizeof p, "%s/packages.db-wal", root);
    fx_write(p, buf, sizeof buf);
}
static void m_truncated(const char *root) {
    char p[900];
    size_t n = 0;
    char *t;
    snprintf(p, sizeof p, "%s/packages.db", root);
    t = fx_read(p, &n);
    if (t && n > 8192) fx_write(p, t, n / 2 + 100);
    free(t);
}
static void m_hot_journal(const char *root) {
    char p[900];
    snprintf(p, sizeof p, "%s/packages.db-journal", root);
    fx_write(p, "\xd9\xd5\x05\xf9\x20\xa1\x63\xd7 synthetic hot journal", 30);
}
static void m_orphans(const char *root) {
    char p[900], q[900];
    snprintf(p, sizeof p, "%s/packages.db", root);
    snprintf(q, sizeof q, "%s/moved-away.db", root);
    bbf_rename(p, q);
    snprintf(p, sizeof p, "%s/packages.db-wal", root);
    fx_write(p, "orphan wal", 10);
}
static void m_marker(const char *root) {
    char p[900];
    snprintf(p, sizeof p, "%s/set-aside.pending.json", root);
    fx_write(p, "{\"dir\":\"x\"}", 11);
}
static void t_persist(void) {
    persist_case("invalid_wal", BBF_E_FORMAT, 3000, m_bad_wal);
    persist_case("truncated_main", BBF_E_FORMAT, 3000, m_truncated);
    persist_case("hot_journal", BBF_E_STATE, 200, m_hot_journal);
    persist_case("orphan_companions", BBF_E_STATE, 200, m_orphans);
    persist_case("pending_marker", BBF_E_STATE, 200, m_marker);
    printf("qa_d_persist=checked\n");
}

/* ------------------------------------------------------------------ D-4 */
#if BB_N13_SQLITE
static char *slurp_sql(const char *name) {
    char f[1200], *t, *line;
    snprintf(f, sizeof f, "%s/%s", BB_N13_FIXTURES, name);
    t = fx_read(f, NULL);
    if (!t) return NULL;
    line = t;
    while (line[0] == '-' && line[1] == '-') { char *nl = strchr(line, '\n'); if (!nl) break; line = nl + 1; }
    memmove(t, line, strlen(line) + 1);
    return t;
}
/* prototype registry (exact Phase 01 schema) whose content lives in a real, large, un-checkpointed WAL */
static int mk_proto(const char *pk, int rows) {
    char p[900];
    sqlite3 *db = NULL;
    char *s = slurp_sql("spike_r1e_packages_schema.sql");
    int rc, one = 1, i;
    bbf_rmtree(pk);
    bbf_mkdirs(pk);
    snprintf(p, sizeof p, "%s/packages.db", pk);
    if (!s) return -1;
    rc = sqlite3_open(p, &db);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, "PRAGMA journal_mode=WAL; PRAGMA wal_autocheckpoint=0;", NULL, NULL, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_db_config(db, SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_file_control(db, "main", SQLITE_FCNTL_PERSIST_WAL, &one);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, s, NULL, NULL, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, "BEGIN", NULL, NULL, NULL);
    for (i = 0; rc == SQLITE_OK && i < rows; i++) {
        char q[2400], pad[2001];
        memset(pad, 'p', 2000);
        pad[2000] = 0;
        snprintf(q, sizeof q, "INSERT INTO installed(id,version,class,kind,state,dir) VALUES('bb.proto.p%d','0.1.0','native','native_module','installed','%s');", i, pad);
        rc = sqlite3_exec(db, q, NULL, NULL, NULL);
    }
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, "COMMIT", NULL, NULL, NULL);
    sqlite3_close(db);
    free(s);
    return rc;
}
static int mk_big_prototype(const char *pk) { return mk_proto(pk, 6000); }
#endif

#if QA_HAVE_A03
typedef struct { char rel[300]; char sha[65]; } ent;
/* registry files (packages.db*) anywhere under pk, with their location (root or recovered/...) and hash */
static int scan(const char *pk, ent *out, int cap) {
    char *s = qa_snapshot(pk), *cur = s, *l;
    int n = 0;
    while ((l = strtok(cur, "\n"))) {
        char *bar, *base;
        cur = NULL;
        bar = strchr(l, '|');
        if (!bar || strstr(l, "|dir")) continue;
        *bar = 0;
        base = strrchr(l, '/');
        base = base ? base + 1 : l;
        if (strncmp(base, "packages.db", 11) || n >= cap) continue;
        bbf_strlcpy(out[n].rel, l, sizeof out[n].rel);
        {
            char *p2 = strchr(bar + 1, '|'), *p3 = p2 ? strchr(p2 + 1, '|') : NULL;
            bbf_strlcpy(out[n].sha, p3 ? p3 + 1 : "", sizeof out[n].sha);
        }
        n++;
    }
    free(s);
    return n;
}
static void diag2(const char *pk, char *cls, size_t ccap, char *rtok, size_t tcap, char *tok, size_t kcap) {
    bbf_error e;
    char *j = bbf_pkg_diagnose_json(pk, NULL, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL, *rcv;
    const cJSON *x;
    cls[0] = rtok[0] = tok[0] = 0;
    if (o) {
        x = cJSON_GetObjectItemCaseSensitive(o, "classification");
        if (cJSON_IsString(x)) bbf_strlcpy(cls, x->valuestring, ccap);
        x = cJSON_GetObjectItemCaseSensitive(o, "confirmation");
        if (cJSON_IsString(x)) bbf_strlcpy(tok, x->valuestring, kcap);
        rcv = cJSON_GetObjectItemCaseSensitive(o, "recovery");
        x = rcv ? cJSON_GetObjectItemCaseSensitive(rcv, "confirmation") : NULL;
        if (cJSON_IsString(x)) bbf_strlcpy(rtok, x->valuestring, tcap);
    }
    cJSON_Delete(o);
    bbf_free(j);
}

static void t_random_kill(void) {
#if BB_N13_SQLITE
    char prof[700], pk[800], cls[64], tok[200], rtok[200];
    ent orig[8], now[16];
    int no, it, outcomes[6] = {0}, kills = 0;
    double t0, full_ms;
    snprintf(prof, sizeof prof, "%s/kill", g_base);
    snprintf(pk, sizeof pk, "%s/packages", prof);
    /* calibrate: how long one confirmed set-aside takes on this machine */
    QA_CHECK(mk_big_prototype(pk) == 0);
    no = scan(pk, orig, 8);
    diag2(pk, cls, sizeof cls, rtok, sizeof rtok, tok, sizeof tok);
    printf("D-4 prototype files=%d classification=%s\n", no, cls);
    QA_CHECK(!strcmp(cls, "foreign_prototype") && tok[0]);
    {
        qa_child c = qa_spawn("--set-aside", pk, tok, "x");
        t0 = now_ms();
        QA_CHECK(qa_wait(&c, 60000) == 0);
        full_ms = now_ms() - t0;
    }
    printf("D-4 full set-aside (child process) %.1f ms\n", full_ms);
    for (it = 0; it < 24; it++) {
        int delay = (int)((full_ms + 20) * ((it * 7919) % 97) / 96.0), rc, nn, i, j, ok = 1, in_root = 0, in_rec = 0;
        int action = it % 2 ? BBF_PKG_RESUME_ROLLBACK : BBF_PKG_RESUME_COMPLETE;
        qa_child c;
        QA_CHECK(mk_big_prototype(pk) == 0);
        no = scan(pk, orig, 8);
        diag2(pk, cls, sizeof cls, rtok, sizeof rtok, tok, sizeof tok);
        c = qa_spawn("--set-aside", pk, tok, "x");
        rc = kill_after(&c, delay);
        if (rc == -9) kills++;
        diag2(pk, cls, sizeof cls, rtok, sizeof rtok, tok, sizeof tok);
        if (!strcmp(cls, "interrupted_recovery")) {
            bbf_error e;
            char *rep = NULL;
            int rr;
            /* never a fresh registry over an unfinished recovery. fx_open() takes the PROFILE root and derives
             * <root>/packages itself (tests/packages/pkg_fixture.c); passing pk opened <pk>/packages instead
             * (harness defect fixed in PH03-E03-DELTA-CONT: a nested registry, a spurious open and file count). */
            {
                bbf_pkgmgr *pm = fx_open(prof, &e);
                QA_CHECK(pm == NULL);
                if (pm) bbf_pkg_close(pm);
            }
            QA_CHECK(rtok[0] != 0);
            rr = bbf_pkg_set_aside_resume(pk, rtok, action, &rep, &e);
            bbf_free(rep);
            QA_CHECK(rr == BBF_OK);
            outcomes[action == BBF_PKG_RESUME_COMPLETE ? 2 : 3]++;
            diag2(pk, cls, sizeof cls, rtok, sizeof rtok, tok, sizeof tok);
        } else if (!strcmp(cls, "foreign_prototype")) outcomes[0]++;   /* before the marker: nothing moved */
        else outcomes[1]++;                                              /* committed before the kill */
        /* every original file exists exactly once with its original hash; never in both places */
        nn = scan(pk, now, 16);
        for (i = 0; i < no; i++) {
            int cnt = 0, where_root = 0;
            const char *b = strrchr(orig[i].rel, '/');
            b = b ? b + 1 : orig[i].rel;
            for (j = 0; j < nn; j++) {
                const char *b2 = strrchr(now[j].rel, '/');
                b2 = b2 ? b2 + 1 : now[j].rel;
                if (!strcmp(b, b2) && !strcmp(orig[i].sha, now[j].sha)) { cnt++; where_root = strchr(now[j].rel, '/') == NULL; }
            }
            if (cnt != 1) { ok = 0; printf("D-4 iter=%d %s found %d times\n", it, b, cnt); }
            if (where_root) in_root++; else in_rec++;
        }
        if (nn != no) { ok = 0; printf("D-4 iter=%d registry files now=%d originally=%d\n", it, nn, no); }
        if (in_root && in_rec) { ok = 0; printf("D-4 iter=%d split set root=%d recovered=%d\n", it, in_root, in_rec); }
        printf("D-4 iter=%2d delay=%4d ms child=%d final=%s root=%d recovered=%d consistent=%d\n", it, delay, rc, cls[0] ? cls : "(none)",
               in_root, in_rec, ok);
        QA_CHECK(ok);
        QA_CHECK(!strcmp(cls, in_root ? "foreign_prototype" : "fresh") || (!in_root && cls[0]));
    }
    printf("D-4 summary kills=%d before_marker=%d committed=%d resumed_complete=%d resumed_rollback=%d\n", kills, outcomes[0],
           outcomes[1], outcomes[2], outcomes[3]);
    QA_CHECK(kills > 0 && outcomes[2] + outcomes[3] > 0);
    printf("qa_d_kill=checked\n");
#else
    printf("D-4 NOT RUN (no SQLite in this configuration)\n");
#endif
}

/* ------------------------------------------------------------------ parity profiles (QA-owned shapes of the A03 delta)
 * --make-profiles <dir>: <dir>/<case>/Blueberry/packages, as %LOCALAPPDATA% lays it out, plus <dir>/expected.txt
 * ("case class allowed"). The expected class is stated here by QA from the remediation's specification and must ALSO
 * be what the C diagnosis reports (else the generator fails); the workflow then requires blueberry.exe, Windows
 * PowerShell 5.1 and PowerShell 7 to report the same class without changing a byte. */
static int diag_allowed(const char *pk, char *cls, size_t ccap, char *al, size_t acap) {
    bbf_error e;
    char *j = bbf_pkg_diagnose_json(pk, NULL, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    const cJSON *x;
    cls[0] = 0;
    bbf_strlcpy(al, "-", acap);
    if (o) {
        x = cJSON_GetObjectItemCaseSensitive(o, "classification");
        if (cJSON_IsString(x)) bbf_strlcpy(cls, x->valuestring, ccap);
        x = cJSON_GetObjectItemCaseSensitive(o, "set_aside_allowed");
        if (cJSON_IsBool(x)) bbf_strlcpy(al, cJSON_IsTrue(x) ? "true" : "false", acap);
    }
    cJSON_Delete(o);
    bbf_free(j);
    return cls[0] ? 0 : -1;
}
static int make_profiles(const char *dir) {
#if BB_N13_SQLITE
    static const char *const K[] = { "d_wal_only_prototype", "d_large_wal_prototype", "d_orphan_companions", "d_invalid_wal_header",
                                     "d_interrupted_recovery" };
    static const char *const X[] = { "foreign_prototype", "foreign_prototype", "incomplete", "incomplete|unknown", "interrupted_recovery" };
    char list[4096] = "";
    int i, bad = 0;
    for (i = 0; i < 5; i++) {
        char root[1000], pk[1100], p[1200], q[1200], cls[64], al[16], line[300];
        snprintf(root, sizeof root, "%s/%s/Blueberry", dir, K[i]);
        snprintf(pk, sizeof pk, "%s/packages", root);
        bbf_rmtree(root);
        snprintf(p, sizeof p, "%s/user", root); bbf_mkdirs(p);
        snprintf(p, sizeof p, "%s/logs", root); bbf_mkdirs(p);
        if (i == 0) mk_proto(pk, 3);
        else if (i == 1 || i == 4) mk_proto(pk, 6000);
        else if (i == 2) {   /* the crash shape of the pre-A03 order: packages.db gone, companions left behind */
            mk_proto(pk, 50);
            snprintf(p, sizeof p, "%s/packages.db", pk);
            snprintf(q, sizeof q, "%s/../moved-packages.db", pk);
            bbf_rename(p, q);
        } else {             /* valid prototype main file + a -wal whose header is not a SQLite WAL header */
            char buf[4096];
            int k;
            mk_proto(pk, 50);
            for (k = 0; k < (int)sizeof buf; k++) buf[k] = (char)(k * 37 + 11);
            snprintf(p, sizeof p, "%s/packages.db-wal", pk);
            fx_write(p, buf, sizeof buf);
        }
        if (i == 4) {        /* OS-terminate the product's own set-aside until it is caught between marker and commit */
            char tok[200], rtok[200], c2[64];
            double t0, full = 1000;
            int a, got = 0;
            for (a = 0; a < 80 && !got; a++) {
                qa_child c;
                mk_proto(pk, 6000);
                diag2(pk, c2, sizeof c2, rtok, sizeof rtok, tok, sizeof tok);
                if (!tok[0]) break;
                c = qa_spawn("--set-aside", pk, tok, "x");
                t0 = now_ms();
                if (a == 0) { qa_wait(&c, 60000); full = now_ms() - t0; printf("profiles: set-aside %.1f ms\n", full); continue; }
                kill_after(&c, (int)(full * (0.2 + 0.8 * ((a * 37) % 61) / 60.0)));
                diag2(pk, c2, sizeof c2, rtok, sizeof rtok, tok, sizeof tok);
                got = !strcmp(c2, "interrupted_recovery");
            }
            printf("profiles: interrupted state %s after %d attempts\n", got ? "reached" : "NOT reached", a);
            if (!got) { bad++; continue; }
        }
        diag_allowed(pk, cls, sizeof cls, al, sizeof al);
        {
            char want[64];
            const char *w = X[i];
            int ok = 0;
            while (*w) {
                size_t n = strcspn(w, "|");
                snprintf(want, sizeof want, "%.*s", (int)n, w);
                if (!strcmp(want, cls)) ok = 1;
                w += n + (w[n] == '|');
            }
            if (!ok) { bad++; printf("profiles: %s classified %s, QA expects %s\n", K[i], cls, X[i]); }
        }
        snprintf(line, sizeof line, "%s %s %s\n", K[i], cls, al);
        strcat(list, line);
    }
    {
        char p[1200];
        snprintf(p, sizeof p, "%s/expected.txt", dir);
        fx_write(p, list, strlen(list));
    }
    printf("%s", list);
    return bad ? 1 : 0;
#else
    (void)dir;
    printf("profiles NOT RUN (no SQLite)\n");
    return 1;
#endif
}

#endif /* QA_HAVE_A03 */

int main(int argc, char **argv) {
    bbf_error pe;
    qa_self = argv[0];
    bbf_platform_init(&pe);
    if (argc >= 5 && !strcmp(argv[1], "--storm")) return child_storm(argv[2], atoi(argv[3]), argv[4]);
    if (argc >= 5 && !strcmp(argv[1], "--writer")) return child_writer(argv[2], atoi(argv[3]));
    if (argc >= 5 && !strcmp(argv[1], "--set-aside")) {
        bbf_error e;
        char *rep = NULL;
        int rc = bbf_pkg_set_aside_registry(argv[2], argv[3], &rep, &e);
        bbf_free(rep);
        return rc == BBF_OK ? 0 : 10 + (rc < 0 ? -rc : rc) % 50;
    }
#if QA_HAVE_A03
    if (argc >= 3 && !strcmp(argv[1], "--make-profiles")) return make_profiles(argv[2]);
#endif
    fx_root(g_base, sizeof g_base, "qa-e03-delta");
#if QA_HAVE_A03
    t_persist();
    t_storm();
    t_writer();
    t_random_kill();
#else
    printf("D-BASELINE pre-A03 source: D-1 storm phases without an external observer only (classification evidence)\n");
    storm_phase("create", 0, 0);
    storm_phase("steady", 1, 0);
#endif
    bbf_rmtree(g_base);
    return qa_done("qa_e03_delta");
}
