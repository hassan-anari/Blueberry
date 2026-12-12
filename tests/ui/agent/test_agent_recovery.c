/* PH04-AG-DRAFT-PERSIST: durable local recovery of Agent drafts, Not-sent / Not-confirmed records and uncertain-create
 * identities (owner: L-AGENT-UI). Portable (no UI toolkit): the model (bb_agent.c) + the device-local store
 * (bb_agent_recovery.c) + the labelled fixture backend. Each "process" below is a fresh bb_agent and a fresh store on the
 * same directory: the in-memory state of the previous one is gone, only the store's file remains (as after a restart).
 * Real process death: the test re-executes itself as a child that is ended by bbf_crash_point (exit 77, no cleanup) or
 * killed (SIGKILL / TerminateProcess) while a send is in flight.
 *
 * Covered: restart after normal shutdown; process death before and after a send / create reached the server; duplicate
 * submission prevention (nothing is POSTed because of a restart; a replayed create is deduplicated); uncertain remote
 * outcomes kept as Not confirmed and reconciled only by the server's own messages; stale revisions (two writers);
 * account switching; workspace / brand switching; corrupted, foreign, newer and partially invalid records; authority
 * changes (blocked capability, refused create, conversation gone); purge; the existing BB_AG_DRAFTS capacity policy;
 * no secret in the state. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_agent.h"
#include "bb_agent_fixture.h"
#include "bb_agent_recovery.h"
#include "bb_agent_recsess.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#endif

#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define ACC_A "acc-A"
#define ACC_B "acc-B"

static const char *g_self;
static double T = 0;
static void pump(bb_agent *a, int n) { int i; for (i = 0; i < n; i++) { T += 0.05; bb_agent_tick(a, T); } }
static void pump_until_idle(bb_agent *a, fx_server *s) {
    int i;
    for (i = 0; i < 400; i++) {
        fx_advance(s, 1);
        pump(a, 2);
        if (bb_agent_stream_phase(a) == BB_AGS_TERMINAL && !bb_agent_busy(a)) break;
        if (bb_agent_stream_phase(a) == BB_AGS_WAIT || bb_agent_stream_phase(a) == BB_AGS_DEGRADED) T += 70;
    }
    pump(a, 4);
}
static const char *conv_at(bb_agent *a, int k) { return k < bb_agent_conv_count(a) ? bb_agent_conv(a, k)->id : ""; }
static int count_pending(const bb_agent *a, int state, const char *needle) {
    int i, n = 0;
    for (i = 0; i < bb_agent_msg_count(a); i++) {
        const bb_ag_message *m = bb_agent_msg(a, i);
        if (m->local_pending == state && (!needle || (m->nblocks && m->blocks[0].text && strstr(m->blocks[0].text, needle)))) n++;
    }
    return n;
}
static int any_msg_contains(const bb_agent *a, const char *needle) {
    int i;
    for (i = 0; i < bb_agent_msg_count(a); i++) {
        const bb_ag_message *m = bb_agent_msg(a, i);
        if (m->nblocks && m->blocks[0].text && strstr(m->blocks[0].text, needle)) return 1;
    }
    return 0;
}
static int server_msgs_with(const bb_agent *a, const char *needle) {   /* server messages (not local echoes / records) */
    int i, n = 0;
    for (i = 0; i < bb_agent_msg_count(a); i++) {
        const bb_ag_message *m = bb_agent_msg(a, i);
        if (!m->local_pending && m->role == BB_AGR_USER && m->nblocks && m->blocks[0].text && strstr(m->blocks[0].text, needle)) n++;
    }
    return n;
}

/* ------------------------------------------------------------------ one "process": model + recovery session
 * PH04-AG-DRAFT-PERSIST-I02: the glue is the product's own recovery session (bb_agent_recsess.c), the code the shell
 * runs, so these checks exercise the product path and not a copy of it. */
typedef struct proc {
    bb_agent *a;
    bb_agrs *rs;
    bb_agent_transport t;
    bb_agrec_status st;
    int import_rc;
    bb_ag_recovery_stats stats;
} proc;
static char g_dir[700];
static const char *acc_path(const char *acc);
static char *slurp(const char *path, size_t *n);

static void p_snap(proc *p) {
    p->st = bb_agrs_last_status(p->rs);
    p->import_rc = bb_agrs_last_import_rc(p->rs);
    p->stats = *bb_agrs_last_stats(p->rs);
}
static int p_save(proc *p) { return bb_agrs_save_now(p->rs); }   /* the shell's periodic write, now */
static void p_start_with(proc *p, fx_server *s, const char *acc, const char *ws, const char *brand, const bb_agrec_protector *pr) {
    memset(p, 0, sizeof *p);
    p->a = bb_agent_new();
    bb_agent_set_account(p->a, acc);
    p->rs = bb_agrs_new(p->a, g_dir, pr);
    CHECK(p->rs != NULL);
    p_snap(p);
    if (s) {
        p->t = fx_transport(s);
        bb_agent_set_transport(p->a, &p->t);
    }
    bb_agent_set_scope(p->a, ws, brand);
    pump(p->a, 6);
}
static void p_start(proc *p, fx_server *s, const char *acc, const char *ws, const char *brand) {
    p_start_with(p, s, acc, ws, brand, bb_agrec_test_protector());
}
/* normal shutdown: the final state is written (work in flight as it would settle), ownership released */
static void p_shutdown(proc *p) {
    CHECK(bb_agrs_available(p->rs));
    bb_agrs_free(p->rs);
    bb_agent_free(p->a);
    memset(p, 0, sizeof *p);
}
/* in-process stand-in for a crash: nothing more is written (the write-ahead points already ran); the OS releases locks */
static void p_die(proc *p) {
    bb_agrs_abandon(p->rs);
    bb_agent_free(p->a);
    memset(p, 0, sizeof *p);
}
static void p_switch_account(proc *p, const char *acc) {   /* the shell's order: settle under old, write old, load new */
    char old[40];
    snprintf(old, sizeof old, "%s", bb_agent_account(p->a));
    bb_agent_set_transport(p->a, NULL);
    bb_agent_set_account(p->a, acc);
    bb_agrs_account_changed(p->rs, old);
    p_snap(p);
    bb_agent_set_transport(p->a, &p->t);
    pump(p->a, 6);
}
static int read_records(const char *acc) {   /* records in the file, read by a fresh owner (no other owner alive) */
    proc q;
    int n;
    p_start(&q, NULL, acc, FX_WS, FX_BRAND);
    n = bb_agrs_available(q.rs) ? bb_agent_unsent_count(q.a) : -1;
    p_die(&q);
    return n;
}

static void fresh_dir(const char *name) {
    snprintf(g_dir, sizeof g_dir, "%s/%s", BB_TEST_WORK_DIR, name);
    bbf_mkdirs(g_dir);
    {   /* empty it: purge every account this test uses (set-aside copies are removed by name below) */
        bbf_error e;
        bb_agrec *r = bb_agrec_open(g_dir, bb_agrec_test_protector(), &e);
        const char *accs[] = { ACC_A, ACC_B, "" };
        size_t i;
        for (i = 0; r && i < sizeof accs / sizeof accs[0]; i++)
            if (accs[i][0] && bb_agrec_acquire(r, accs[i]) == BBF_OK) bb_agrec_purge(r, accs[i]);
        bb_agrec_close(r);
    }
}
static char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    long l;
    char *p;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    l = ftell(f);
    fseek(f, 0, SEEK_SET);
    p = (char *)malloc((size_t)l + 1);
    if (p && fread(p, 1, (size_t)l, f) != (size_t)l) { free(p); p = NULL; }
    if (p) p[l] = 0;
    fclose(f);
    if (n) *n = (size_t)l;
    return p;
}
static void spit(const char *path, const char *data, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite(data, 1, n, f);
    fclose(f);
}
static int exists(const char *path) { FILE *f = fopen(path, "rb"); if (f) fclose(f); return f != NULL; }
/* set-aside copies in g_dir (corrupt / foreign files are renamed beside themselves, never deleted) */
static int count_set_aside(void) {
    int n = 0;
#if defined(_WIN32)
    char pat[800];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s\\*.set-aside-*", g_dir);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do n++; while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(g_dir);
    struct dirent *e;
    if (!d) return 0;
    while ((e = readdir(d)) != NULL) if (strstr(e->d_name, ".set-aside-")) n++;
    closedir(d);
#endif
    return n;
}
static char g_path[1100];
static const char *acc_path(const char *acc) {
    bbf_error e;
    bb_agrec *r = bb_agrec_open(g_dir, bb_agrec_test_protector(), &e);
    g_path[0] = 0;
    if (r) bb_agrec_path(r, acc, g_path, sizeof g_path);
    bb_agrec_close(r);
    return g_path;
}

/* ------------------------------------------------------------------ 1. restart after normal shutdown */
static void t_restart_drafts(void) {
    fx_server *s = fx_new();
    proc p;
    char x[BB_AG_ID];
    fresh_dir("rec-restart");
    fx_seed(s);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    snprintf(x, sizeof x, "%s", conv_at(p.a, 0));
    CHECK(x[0]);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "A new-chat draft \xd8\xb3\xd9\x84\xd8\xa7\xd9\x85");
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 6);
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "A draft in X");
    bb_agent_set_scope(p.a, "", "");
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "A scope-less draft");
    bb_agent_set_scope(p.a, FX_WS, FX_BRAND2);
    pump(p.a, 6);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "A draft in brand 2");
    p_shutdown(&p);
    {   /* the file holds no plaintext of the drafts */
        char *raw = slurp(acc_path(ACC_A), NULL);
        CHECK(raw != NULL);
        CHECK(raw && !strstr(raw, "draft in X") && !strstr(raw, "acc-A"));
        CHECK(raw && strstr(raw, "\"format\":\"blueberry.agent.recovery.v1\""));
        free(raw);
    }
    /* restart: exact identity restored */
    p_start(&p, s, ACC_A, "", "");
    CHECK(p.st == BB_AGREC_LOADED && p.import_rc == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(p.a), "A scope-less draft"));
    bb_agent_set_scope(p.a, FX_WS, FX_BRAND);
    pump(p.a, 6);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(p.a), "A new-chat draft \xd8\xb3\xd9\x84\xd8\xa7\xd9\x85"));
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 6);
    CHECK(!strcmp(bb_agent_draft(p.a), "A draft in X"));
    /* workspace / brand switch: brand 2's draft only in brand 2; another workspace sees none */
    bb_agent_set_scope(p.a, FX_WS, FX_BRAND2);
    pump(p.a, 6);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(p.a), "A draft in brand 2"));
    bb_agent_set_scope(p.a, "0f0f0f0f-0000-4000-8000-000000000001", FX_BRAND);
    CHECK(bb_agent_draft(p.a)[0] == 0);
    bb_agent_set_scope(p.a, FX_WS, FX_BRAND);
    pump(p.a, 6);
    /* account switch: B sees nothing of A; A's state comes back */
    p_switch_account(&p, ACC_B);
    CHECK(p.st == BB_AGREC_NONE);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    CHECK(bb_agent_draft(p.a)[0] == 0);
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 6);
    CHECK(bb_agent_draft(p.a)[0] == 0);
    CHECK(!any_msg_contains(p.a, "A draft") && !any_msg_contains(p.a, "A new-chat"));
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "B draft in X");
    p_shutdown(&p);
    /* B restarts: B's only; A restarts: A's only */
    p_start(&p, s, ACC_B, FX_WS, FX_BRAND);
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 6);
    CHECK(!strcmp(bb_agent_draft(p.a), "B draft in X"));
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    CHECK(bb_agent_draft(p.a)[0] == 0);
    p_die(&p);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 6);
    CHECK(!strcmp(bb_agent_draft(p.a), "A draft in X"));
    p_die(&p);
    fx_free(s);
}

/* ------------------------------------------------------------------ 2. uncertain send: applied, process died */
static void t_send_applied_then_death(void) {
    fx_server *s = fx_new();
    proc p;
    char x[BB_AG_ID];
    int sends0;
    fresh_dir("rec-send-applied");
    fx_seed(s);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    snprintf(x, sizeof x, "%s", conv_at(p.a, 0));
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 6);
    fx_set_script(s, FX_SCRIPT_SHORT);
    sends0 = fx_get_stats(s)->sends;
    CHECK(bb_agent_send(p.a, "R1 applied before the crash", NULL) == BBF_OK);
    CHECK(fx_get_stats(s)->sends == sends0 + 1);   /* reached the server; its answer never comes back */
    p_die(&p);
    /* restart: Not confirmed in X only, never re-sent; reconciled by the server's own message */
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(p.stats.records == 1);
    CHECK(bb_agent_unsent_count(p.a) == 1);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    CHECK(count_pending(p.a, 3, NULL) == 0);       /* not shown outside its conversation */
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 8);
    CHECK(fx_get_stats(s)->sends == sends0 + 1);   /* no POST because of the restart */
    CHECK(server_msgs_with(p.a, "R1 applied") == 1);
    CHECK(count_pending(p.a, 3, "R1 applied") == 0);   /* reconciled: the server applied it */
    CHECK(bb_agent_unsent_count(p.a) == 0);
    p_shutdown(&p);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_unsent_count(p.a) == 0);         /* the reconciliation itself was made durable */
    p_die(&p);
    fx_free(s);
}

/* ------------------------------------------------------------------ 3. uncertain create: identity survives, deduplicated */
static void t_uncertain_create(void) {
    fx_server *s = fx_new();
    proc p;
    int posts0, created0, created1;
    fresh_dir("rec-create");
    fx_seed(s);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    fx_lose_next_create_reply(s);
    created0 = fx_get_stats(s)->convs_created;
    CHECK(bb_agent_send(p.a, "R3 create whose answer is lost", NULL) == BBF_OK);
    pump(p.a, 6);
    created1 = fx_get_stats(s)->convs_created;
    CHECK(created1 == created0 + 1);                 /* applied on the server */
    CHECK(!strcmp(bb_agent_draft(p.a), "R3 create whose answer is lost"));   /* text back in the new-chat draft */
    p_die(&p);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(p.stats.create_keys == 1);
    posts0 = fx_get_stats(s)->conv_posts;
    pump(p.a, 20);
    CHECK(fx_get_stats(s)->conv_posts == posts0);   /* restart alone POSTs nothing */
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(p.a), "R3 create whose answer is lost"));
    fx_set_script(s, FX_SCRIPT_SHORT);
    CHECK(bb_agent_send(p.a, bb_agent_draft(p.a), NULL) == BBF_OK);   /* the user sends again */
    pump_until_idle(p.a, s);
    CHECK(fx_get_stats(s)->conv_posts == posts0 + 1);
    CHECK(fx_get_stats(s)->convs_created == created1);   /* deduplicated by client_request_id: no second conversation */
    CHECK(server_msgs_with(p.a, "R3 create whose answer") == 1);
    p_shutdown(&p);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(p.stats.create_keys == 0);                 /* settled: the identity is forgotten durably */
    p_die(&p);
    fx_free(s);
}

/* ------------------------------------------------------------------ 4. real process death (child processes) */
static int run_child(const char *scenario, const char *point, int hard_kill, const char *marker) {
#if defined(_WIN32)
    char cmd[4096];
    wchar_t wcmd[4096];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD code = 99;
    int i;
    snprintf(cmd, sizeof cmd, "\"%s\" --child \"%s\" \"%s\" \"%s\" \"%s\"", g_self, g_dir, scenario, point, marker);
    MultiByteToWideChar(CP_UTF8, 0, cmd, -1, wcmd, 4096);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(NULL, wcmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return -1;
    CloseHandle(pi.hThread);
    if (hard_kill) {
        for (i = 0; i < 600 && !exists(marker); i++) Sleep(50);
        TerminateProcess(pi.hProcess, 137);   /* no cleanup of any kind */
    }
    WaitForSingleObject(pi.hProcess, 60000);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return (int)code;
#else
    pid_t pid = fork();
    int st = 0, i;
    if (pid == 0) {
        char *av[7];
        av[0] = (char *)g_self; av[1] = (char *)"--child"; av[2] = g_dir; av[3] = (char *)scenario; av[4] = (char *)point;
        av[5] = (char *)marker; av[6] = NULL;
        execv(g_self, av);
        _exit(98);
    }
    if (pid < 0) return -1;
    if (hard_kill) {
        struct timespec ts = { 0, 50000000 };
        for (i = 0; i < 600 && !exists(marker); i++) nanosleep(&ts, NULL);
        kill(pid, SIGKILL);
    }
    if (waitpid(pid, &st, 0) < 0) return -1;
    if (WIFSIGNALED(st)) return 128 + WTERMSIG(st);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
}

static int child_main(char **argv) {
    fx_server *s;
    proc p;
    const char *scenario = argv[3], *point = argv[4], *marker = argv[5];
    bbf_error e;
    bbf_platform_init(&e);
    snprintf(g_dir, sizeof g_dir, "%s", argv[2]);
#if defined(_WIN32)
    if (strcmp(point, "-")) _putenv_s("BBF_CRASH_AT", point);
#else
    if (strcmp(point, "-")) setenv("BBF_CRASH_AT", point, 1);
#endif
    s = fx_new();
    fx_seed(s);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    if (!strcmp(scenario, "send") || !strcmp(scenario, "hang")) {
        CHECK(bb_agent_select(p.a, conv_at(p.a, 0)) == BBF_OK);
        pump(p.a, 6);
        snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "child send text");
        bb_agent_send(p.a, bb_agent_draft(p.a), NULL);   /* "send": ends inside at agent.send.after_persist */
        if (!strcmp(scenario, "hang")) {
            spit(marker, "x", 1);
            for (;;) {
#if defined(_WIN32)
                Sleep(100);
#else
                struct timespec ts = { 0, 100000000 };
                nanosleep(&ts, NULL);
#endif
            }
        }
    } else if (!strcmp(scenario, "create")) {
        bb_agent_new_chat(p.a);
        snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "child new chat text");
        bb_agent_send(p.a, bb_agent_draft(p.a), NULL);   /* ends inside at agent.create.after_persist */
    } else if (!strcmp(scenario, "draft")) {
        CHECK(bb_agent_select(p.a, conv_at(p.a, 0)) == BBF_OK);
        pump(p.a, 6);
        snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "child typed draft");
        bb_agrs_check(p.rs);                             /* the shell's periodic write; ends at agent.recovery.after_write */
    }
    return 0;   /* reached only when the crash point did not fire */
}

static void t_process_death(void) {
    fx_server *s;
    proc p;
    char marker[800];
    int rc;
    /* (a) ended right after the write-ahead, BEFORE the POST: the server never saw it. Truthfully Not confirmed. */
    fresh_dir("rec-death-send");
    rc = run_child("send", "agent.send.after_persist", 0, "-");
    CHECK(rc == 77);
    s = fx_new();
    fx_seed(s);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(p.st == BB_AGREC_LOADED && p.stats.records == 1);
    CHECK(bb_agent_select(p.a, conv_at(p.a, 0)) == BBF_OK);
    pump(p.a, 8);
    CHECK(count_pending(p.a, 3, "child send text") == 1);   /* shown as Not confirmed, never as sent or failed */
    CHECK(bb_agent_draft(p.a)[0] == 0);                       /* not put back as a draft: Send cannot repeat it by accident */
    pump(p.a, 20);
    CHECK(fx_get_stats(s)->sends == 0);                       /* nothing replayed */
    p_die(&p);
    fx_free(s);
    /* (b) ended after the create identity was made durable, before the create was submitted */
    fresh_dir("rec-death-create");
    rc = run_child("create", "agent.create.after_persist", 0, "-");
    CHECK(rc == 77);
    s = fx_new();
    fx_seed(s);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(p.stats.create_keys == 1);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(p.a), "child new chat text"));   /* the unsent text is a draft again (never sent) */
    pump(p.a, 20);
    CHECK(fx_get_stats(s)->conv_posts == 0);
    p_die(&p);
    fx_free(s);
    /* (c) hard kill (SIGKILL / TerminateProcess) while the send is in flight */
    fresh_dir("rec-death-kill");
    snprintf(marker, sizeof marker, "%s/child-ready", g_dir);
    remove(marker);
    rc = run_child("hang", "-", 1, marker);
#if defined(_WIN32)
    CHECK(rc == 137);
#else
    CHECK(rc == 128 + SIGKILL);
#endif
    s = fx_new();
    fx_seed(s);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(p.st == BB_AGREC_LOADED);
    CHECK(bb_agent_select(p.a, conv_at(p.a, 0)) == BBF_OK);
    pump(p.a, 8);
    CHECK(count_pending(p.a, 3, "child send text") == 1);
    CHECK(fx_get_stats(s)->sends == 0);
    p_die(&p);
    fx_free(s);
    /* (d) a draft written, then the process ended right after the write */
    fresh_dir("rec-death-draft");
    rc = run_child("draft", "agent.recovery.after_write", 0, "-");
    CHECK(rc == 77);
    s = fx_new();
    fx_seed(s);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_select(p.a, conv_at(p.a, 0)) == BBF_OK);
    pump(p.a, 6);
    CHECK(!strcmp(bb_agent_draft(p.a), "child typed draft"));
    p_die(&p);
    fx_free(s);
}

/* ------------------------------------------------------------------ 5. single writer (I02 B-1: P1, P2, P3) */
static const char *k_plant =
    "{\"schema\":\"blueberry.agent.recovery.v1\",\"account_id\":\"acc-A\",\"drafts\":[],"
    "\"records\":[{\"ws\":\"%s\",\"brand\":\"%s\",\"conv\":\"\",\"client_id\":\"cid-R1\",\"state\":\"not_confirmed\",\"text\":\"R1 text\"}],\"create_keys\":[]}";
static void plant_record(proc *p) {
    char j[1024];
    snprintf(j, sizeof j, k_plant, FX_WS, FX_BRAND);
    CHECK(bb_agent_recovery_import(p->a, ACC_A, j, strlen(j), NULL) == BBF_OK);
    CHECK(p_save(p) == BBF_OK);
}
static void t_single_writer(void) {
    fx_server *s = fx_new();
    proc p1, p2;
    char x[BB_AG_ID], y[BB_AG_ID], *before, *after;
    int s0, i;
    fx_seed(s);
    /* P1: the owner dismisses record R; a second writer (another window on the same account) types and saves: it never
     * read R, it cannot write, R is not resurrected */
    fresh_dir("rec-p1");
    p_start(&p1, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agrs_reason_now(p1.rs) == BB_AGRS_OK);
    plant_record(&p1);
    p_start(&p2, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agrs_reason_now(p2.rs) == BB_AGRS_BUSY);   /* owned by p1: nothing read, nothing writable */
    CHECK(!bb_agrs_available(p2.rs));
    CHECK(bb_agent_unsent_count(p2.a) == 0);
    CHECK(bb_agent_unsent_resolve(p1.a, "cid-R1") == BBF_OK);
    before = slurp(acc_path(ACC_A), NULL);
    CHECK(bb_agent_new_chat(p2.a) == BBF_OK);
    snprintf(bb_agent_draft(p2.a), BB_AG_TEXT_MAX + 1, "%s", "unrelated typing in writer 2");
    CHECK(p_save(&p2) == BBF_E_UNAVAILABLE);
    CHECK(bb_agrs_check(p2.rs) != BBF_OK);
    after = slurp(acc_path(ACC_A), NULL);
    CHECK(before && after && !strcmp(before, after));   /* the second writer wrote nothing */
    free(before);
    free(after);
    p_die(&p2);
    snprintf(bb_agent_draft(p1.a), BB_AG_TEXT_MAX + 1, "%s", "owner keeps typing");
    CHECK(p_save(&p1) == BBF_OK);
    p_die(&p1);
    CHECK(read_records(ACC_A) == 0);                     /* P1: no resurrection */
    /* P2: a second writer exists while the owner dismisses: the dismissal holds in memory and on disk */
    fresh_dir("rec-p2");
    p_start(&p1, s, ACC_A, FX_WS, FX_BRAND);
    plant_record(&p1);
    p_start(&p2, s, ACC_A, FX_WS, FX_BRAND);
    snprintf(bb_agent_draft(p2.a), BB_AG_TEXT_MAX + 1, "%s", "writer 2 typing");
    CHECK(p_save(&p2) == BBF_E_UNAVAILABLE);
    CHECK(bb_agent_unsent_resolve(p1.a, "cid-R1") == BBF_OK);
    CHECK(bb_agent_unsent_count(p1.a) == 0);
    CHECK(p_save(&p1) == BBF_OK);
    CHECK(bb_agent_unsent_count(p1.a) == 0);             /* P2: not undone by any merge */
    p_die(&p2);
    p_die(&p1);
    CHECK(read_records(ACC_A) == 0);
    /* P3: a sent draft never comes back into the composer */
    fresh_dir("rec-p3");
    p_start(&p1, s, ACC_A, FX_WS, FX_BRAND);
    snprintf(x, sizeof x, "%s", conv_at(p1.a, 0));
    snprintf(y, sizeof y, "%s", conv_at(p1.a, 1));
    CHECK(bb_agent_select(p1.a, x) == BBF_OK);
    pump(p1.a, 6);
    snprintf(bb_agent_draft(p1.a), BB_AG_TEXT_MAX + 1, "%s", "send me once");
    CHECK(p_save(&p1) == BBF_OK);
    p_start(&p2, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_select(p2.a, y) == BBF_OK);
    pump(p2.a, 6);
    snprintf(bb_agent_draft(p2.a), BB_AG_TEXT_MAX + 1, "%s", "writer 2 in Y");
    CHECK(p_save(&p2) == BBF_E_UNAVAILABLE);
    fx_set_script(s, FX_SCRIPT_SHORT);
    s0 = fx_get_stats(s)->sends;
    CHECK(bb_agent_send(p1.a, "send me once", NULL) == BBF_OK);
    pump_until_idle(p1.a, s);
    CHECK(fx_get_stats(s)->sends == s0 + 1);
    CHECK(server_msgs_with(p1.a, "send me once") == 1);
    CHECK(bb_agent_draft(p1.a)[0] == 0);                  /* P3: the composer stays empty */
    CHECK(bb_agrs_check(p1.rs) == BBF_OK);
    CHECK(bb_agent_draft(p1.a)[0] == 0);
    /* ownership hand-over: the owner ends; the second window retries and restores the owner's final state additively
     * (its own unsaved typing is kept, nothing the owner removed comes back) */
    p_shutdown(&p1);
    CHECK(bb_agrs_retry(p2.rs) == BBF_OK);
    CHECK(bb_agrs_reason_now(p2.rs) == BB_AGRS_OK);
    CHECK(!strcmp(bb_agent_draft(p2.a), "writer 2 in Y"));
    CHECK(bb_agent_select(p2.a, x) == BBF_OK);
    pump(p2.a, 6);
    CHECK(bb_agent_draft(p2.a)[0] == 0);                  /* the sent text is not a draft anywhere */
    CHECK(bb_agent_unsent_count(p2.a) == 0);
    CHECK(fx_get_stats(s)->sends == s0 + 1);              /* nothing re-sent by the hand-over */
    p_shutdown(&p2);
    p_start(&p1, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_select(p1.a, x) == BBF_OK);
    pump(p1.a, 6);
    CHECK(bb_agent_draft(p1.a)[0] == 0);
    CHECK(bb_agent_select(p1.a, y) == BBF_OK);
    pump(p1.a, 6);
    CHECK(!strcmp(bb_agent_draft(p1.a), "writer 2 in Y"));
    p_die(&p1);
    /* more than 16 accounts in one process: ownership is never evicted, no conflict, a dismissal stays dismissed */
    fresh_dir("rec-many");
    p_start(&p1, s, ACC_A, FX_WS, FX_BRAND);
    plant_record(&p1);
    for (i = 0; i < 20; i++) {
        char acc[40];
        snprintf(acc, sizeof acc, "acc-%02d", i);
        p_switch_account(&p1, acc);
        CHECK(bb_agrs_reason_now(p1.rs) == BB_AGRS_OK);
        CHECK(bb_agent_new_chat(p1.a) == BBF_OK);
        snprintf(bb_agent_draft(p1.a), BB_AG_TEXT_MAX + 1, "draft of %s", acc);
        CHECK(p_save(&p1) == BBF_OK);
    }
    p_switch_account(&p1, ACC_A);
    CHECK(bb_agrs_reason_now(p1.rs) == BB_AGRS_OK);
    CHECK(bb_agrec_owns(bb_agrs_store(p1.rs), ACC_A) && bb_agrec_owns(bb_agrs_store(p1.rs), "acc-00"));
    CHECK(bb_agent_unsent_count(p1.a) == 1);
    CHECK(bb_agent_unsent_resolve(p1.a, "cid-R1") == BBF_OK);
    for (i = 0; i < 20; i++) {
        char acc[40];
        snprintf(acc, sizeof acc, "acc-%02d", i);
        p_switch_account(&p1, acc);
        CHECK(bb_agrs_reason_now(p1.rs) == BB_AGRS_OK);   /* drafts follow BB_AG_DRAFTS (16, shared): not checked here */
    }
    p_switch_account(&p1, ACC_A);
    CHECK(bb_agent_unsent_count(p1.a) == 0);
    p_shutdown(&p1);
    CHECK(read_records(ACC_A) == 0);
    p_start(&p1, s, "acc-17", FX_WS, FX_BRAND);
    CHECK(bb_agent_new_chat(p1.a) == BBF_OK);
    CHECK(!strcmp(bb_agent_draft(p1.a), "draft of acc-17"));
    p_die(&p1);
    fx_free(s);
}

/* ------------------------------------------------------------------ 6. failed write-ahead (I02 B-2: P4, P5) */
static int user_msg_with(const bb_agent *a, const char *needle, char *id, size_t cap) {
    int i;
    for (i = 0; i < bb_agent_msg_count(a); i++) {
        const bb_ag_message *m = bb_agent_msg(a, i);
        int k;
        if (m->role != BB_AGR_USER || m->local_pending) continue;
        for (k = 0; k < m->nblocks; k++)
            if (m->blocks[k].text && strstr(m->blocks[k].text, needle)) { snprintf(id, cap, "%s", m->id); return 1; }
    }
    return 0;
}
/* every external submission is refused with nothing POSTed, the text kept and the reason shown */
static void expect_blocked(proc *p, fx_server *s, const char *x, bb_agrs_reason why, const char *edit_id) {
    int sends0 = fx_get_stats(s)->sends, posts0 = fx_get_stats(s)->conv_posts;
    CHECK(!bb_agrs_available(p->rs));
    CHECK(bb_agrs_reason_now(p->rs) == why);
    CHECK(bb_agent_select(p->a, x) == BBF_OK);
    pump(p->a, 6);
    CHECK(bb_agent_send(p->a, "WA send must persist", NULL) == BBF_E_UNAVAILABLE);
    CHECK(fx_get_stats(s)->sends == sends0);                           /* zero POSTs */
    CHECK(!strcmp(bb_agent_draft(p->a), "WA send must persist"));      /* the text stays with the user... */
    CHECK(bb_agent_notice(p->a, NULL) == BB_AGN_RECOVERY_UNAVAILABLE);  /* ...and the reason is said */
    CHECK(count_pending(p->a, 1, "WA send") == 0 && !any_msg_contains(p->a, "WA send"));   /* never shown as sending */
    CHECK(!bb_agent_busy(p->a));
    if (edit_id) {
        CHECK(bb_agent_edit(p->a, edit_id, "WA edit must persist") == BBF_E_UNAVAILABLE);
        CHECK(fx_get_stats(s)->sends == sends0);
        CHECK(!bb_agent_busy(p->a));
    }
    CHECK(bb_agent_new_chat(p->a) == BBF_OK);
    CHECK(bb_agent_send(p->a, "WA create must persist", NULL) == BBF_E_UNAVAILABLE);
    CHECK(fx_get_stats(s)->conv_posts == posts0);                      /* no conversation create */
    CHECK(!strcmp(bb_agent_draft(p->a), "WA create must persist"));
    CHECK(bb_agent_notice(p->a, NULL) == BB_AGN_RECOVERY_UNAVAILABLE);
    snprintf(bb_agent_draft(p->a), BB_AG_TEXT_MAX + 1, "%s", "");
    CHECK(bb_agent_select(p->a, x) == BBF_OK);
    pump(p->a, 6);
    snprintf(bb_agent_draft(p->a), BB_AG_TEXT_MAX + 1, "%s", "");
}
static void expect_sends(proc *p, fx_server *s, const char *x, const char *text) {
    int sends0 = fx_get_stats(s)->sends;
    CHECK(bb_agrs_available(p->rs));
    CHECK(bb_agent_select(p->a, x) == BBF_OK);
    pump(p->a, 6);
    fx_set_script(s, FX_SCRIPT_SHORT);
    CHECK(bb_agent_send(p->a, text, NULL) == BBF_OK);
    pump_until_idle(p->a, s);
    CHECK(fx_get_stats(s)->sends == sends0 + 1);
}
static void t_write_ahead_failure(void) {
    fx_server *s = fx_new();
    proc p, q;
    char x[BB_AG_ID], mid[BB_AG_ID] = "", keep[700];
    const char *nf = "{\"format\":\"blueberry.agent.recovery.v2\",\"rev\":9}";
    char *raw;
    fx_seed(s);
    /* P5: a newer-format file: saves refused, the file untouched, nothing submitted; removing it (the user's action)
     * and retrying makes recovery available again */
    fresh_dir("rec-p5");
    spit(acc_path(ACC_A), nf, strlen(nf));
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    snprintf(x, sizeof x, "%s", conv_at(p.a, 0));
    expect_blocked(&p, s, x, BB_AGRS_NEWER, NULL);
    raw = slurp(acc_path(ACC_A), NULL);
    CHECK(raw && !strcmp(raw, nf));
    free(raw);
    CHECK(bb_agrs_retry(p.rs) == BBF_E_UNAVAILABLE);   /* still newer: still unavailable */
    remove(acc_path(ACC_A));
    CHECK(bb_agrs_retry(p.rs) == BBF_OK);
    expect_sends(&p, s, x, "after the newer file was removed");
    CHECK(user_msg_with(p.a, "after the newer file", mid, sizeof mid));
    p_shutdown(&p);
    /* another window owns the account: nothing submitted until it ends and the user retries */
    p_start(&q, s, ACC_A, FX_WS, FX_BRAND);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    expect_blocked(&p, s, x, BB_AGRS_BUSY, mid);
    p_shutdown(&q);
    CHECK(bb_agrs_retry(p.rs) == BBF_OK);
    expect_sends(&p, s, x, "after the other window closed");
    /* changed outside the ownership protocol (an older copy put back): not overwritten, nothing submitted */
    raw = slurp(acc_path(ACC_A), NULL);
    CHECK(p_save(&p) == BBF_OK);
    bb_agent_new_chat(p.a);
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "newer typing");
    CHECK(p_save(&p) == BBF_OK);
    spit(acc_path(ACC_A), raw, strlen(raw));
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "newer typing 2");
    CHECK(p_save(&p) == BBF_E_CONFLICT);
    {
        char *now = slurp(acc_path(ACC_A), NULL);
        CHECK(now && !strcmp(now, raw));                  /* refused, never clobbered */
        free(now);
    }
    free(raw);
    expect_blocked(&p, s, x, BB_AGRS_CHANGED, mid);
    CHECK(bb_agrs_retry(p.rs) == BBF_OK);
    expect_sends(&p, s, x, "after setting the changed file aside");
    p_die(&p);
    /* P4: the atomic write fails at send time (fault injection builds), then the process dies: the send was never
     * POSTed, so nothing is lost and nothing is unrecoverable */
    if (bbf_fault_set(BBF_FAULT_IO, NULL, 0) == BBF_OK) {
        bbf_fault_clear_all();
        fresh_dir("rec-p4");
        p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
        expect_sends(&p, s, x, "edit target p4");
        CHECK(user_msg_with(p.a, "edit target p4", mid, sizeof mid));
        CHECK(bb_agrs_check(p.rs) == BBF_OK);
        bbf_fault_set(BBF_FAULT_IO, NULL, 0);
        CHECK(bb_agrs_check(p.rs) == BBF_OK);              /* nothing changed: nothing written */
        {
            int sends0 = fx_get_stats(s)->sends;
            CHECK(bb_agent_send(p.a, "P4 must not go", NULL) == BBF_E_UNAVAILABLE);
            CHECK(fx_get_stats(s)->sends == sends0);
            CHECK(bb_agrs_reason_now(p.rs) == BB_AGRS_WRITE_FAILED);
            snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "");
        }
        expect_blocked(&p, s, x, BB_AGRS_WRITE_FAILED, mid);
        p_die(&p);
        bbf_fault_clear_all();
        p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
        CHECK(bb_agent_unsent_count(p.a) == 0);
        pump(p.a, 20);
        CHECK(server_msgs_with(p.a, "P4 must not go") == 0 && server_msgs_with(p.a, "WA send") == 0);
        p_die(&p);
        /* write fails, then recovers: retry */
        p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
        bbf_fault_set(BBF_FAULT_IO, NULL, 0);
        CHECK(bb_agent_send(p.a, "P4b must not go", NULL) == BBF_E_UNAVAILABLE);
        bbf_fault_clear_all();
        CHECK(bb_agrs_retry(p.rs) == BBF_OK);
        expect_sends(&p, s, x, "P4b after the disk recovered");
        p_die(&p);
        /* a dismissal whose writes failed across account switches is never undone by reading the file again:
         * ownership is kept, the file is read once per process, the retried write carries the dismissal */
        fresh_dir("rec-p4-switch");
        p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
        plant_record(&p);
        bbf_fault_set(BBF_FAULT_IO, NULL, 0);
        CHECK(bb_agent_unsent_resolve(p.a, "cid-R1") == BBF_OK);   /* its write fails: the file still holds R */
        p_switch_account(&p, ACC_B);                                /* A's final write fails too (kept for retry) */
        p_switch_account(&p, ACC_A);                                /* back: A is not read again */
        CHECK(bb_agent_unsent_count(p.a) == 0);
        bbf_fault_clear_all();
        CHECK(bb_agrs_check(p.rs) == BBF_OK);
        CHECK(bb_agent_unsent_count(p.a) == 0);
        p_shutdown(&p);
        CHECK(read_records(ACC_A) == 0);
    } else {
        printf("INFO P4 atomic-write fault: not a fault-injection build (covered by the unwritable directory below)\n");
    }
    /* P4 (portable): the recovery directory cannot be created (a file is in its place) */
    fresh_dir("rec-p4-unwritable");
    snprintf(keep, sizeof keep, "%s", g_dir);
    {
        size_t L = strlen(g_dir);
        if (L + 12 < sizeof g_dir) memcpy(g_dir + L, "/not-a-dir", 11);
        spit(g_dir, "x", 1);
    }
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    expect_blocked(&p, s, x, BB_AGRS_UNWRITABLE, NULL);
    p_die(&p);
    snprintf(g_dir, sizeof g_dir, "%s", keep);
    /* no protected storage on this host (no DPAPI): memory only, nothing submitted, no plaintext fallback */
    if (!bb_agrec_platform_protector()) {
        fresh_dir("rec-no-protector");
        p_start_with(&p, s, ACC_A, FX_WS, FX_BRAND, NULL);
        expect_blocked(&p, s, x, BB_AGRS_NO_PROTECTION, NULL);
        CHECK(!exists(acc_path(ACC_A)));
        p_die(&p);
    }
    fx_free(s);
}

/* ------------------------------------------------------------------ 6b. Retry on an externally replaced file (I03 B-3,
 * QA02 R1 / R2): an owner that already holds the account's state never imports a replaced file into its live model */
static void t_retry_replaced_file(void) {
    fx_server *s = fx_new();
    proc p;
    char x[BB_AG_ID], *old, *now;
    const char *nf = "{\"format\":\"blueberry.agent.recovery.v2\",\"rev\":9}";
    int asides0, s0, i;
    fx_seed(s);
    for (i = 0; i < 2; i++) {   /* the shell's Retry button and its automatic retry both call bb_agrs_retry; 1: a periodic check first */
        /* R1: CHANGED after an out-of-protocol replacement by an older copy that still holds a dismissed record */
        fresh_dir(i ? "rec-b3-r1-auto" : "rec-b3-r1");
        p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
        snprintf(x, sizeof x, "%s", conv_at(p.a, 0));
        plant_record(&p);
        old = slurp(acc_path(ACC_A), NULL);
        CHECK(bb_agent_unsent_resolve(p.a, "cid-R1") == BBF_OK);
        CHECK(bb_agent_unsent_count(p.a) == 0);
        spit(acc_path(ACC_A), old, strlen(old));            /* backup/restore-type replacement while owned */
        snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "typing after the replacement");
        CHECK(p_save(&p) == BBF_E_CONFLICT);
        CHECK(bb_agrs_reason_now(p.rs) == BB_AGRS_CHANGED);
        snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "");
        expect_blocked(&p, s, x, BB_AGRS_CHANGED, NULL);    /* fail closed until Retry */
        asides0 = count_set_aside();
        if (i) {   /* the periodic check alone neither imports nor writes over the replaced file */
            CHECK(bb_agrs_check(p.rs) != BBF_OK);
            CHECK(bb_agrs_reason_now(p.rs) == BB_AGRS_CHANGED && bb_agent_unsent_count(p.a) == 0);
        }
        CHECK(bb_agrs_retry(p.rs) == BBF_OK);
        CHECK(bb_agrs_reason_now(p.rs) == BB_AGRS_OK);
        CHECK(bb_agent_unsent_count(p.a) == 0);              /* R1: the dismissed record is not back in memory */
        CHECK(count_set_aside() == asides0 + 1);             /* the replaced file is kept beside, never deleted */
        now = slurp(acc_path(ACC_A), NULL);
        CHECK(now && strcmp(now, old));                      /* the owner's state was written in its place */
        free(now);
        free(old);
        p_shutdown(&p);
        CHECK(read_records(ACC_A) == 0);                     /* ...nor after restart */
    }
    /* R2: the same after a send: the sent text never comes back into the composer, no further POST */
    fresh_dir("rec-b3-r2");
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 6);
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "send me once");
    CHECK(p_save(&p) == BBF_OK);
    old = slurp(acc_path(ACC_A), NULL);
    fx_set_script(s, FX_SCRIPT_SHORT);
    s0 = fx_get_stats(s)->sends;
    CHECK(bb_agent_send(p.a, "send me once", NULL) == BBF_OK);
    pump_until_idle(p.a, s);
    CHECK(fx_get_stats(s)->sends == s0 + 1);
    spit(acc_path(ACC_A), old, strlen(old));
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "x");
    CHECK(p_save(&p) == BBF_E_CONFLICT);
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "");
    CHECK(bb_agrs_retry(p.rs) == BBF_OK);
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 6);
    CHECK(bb_agent_draft(p.a)[0] == 0);                      /* R2: not restored into the composer */
    pump(p.a, 20);
    CHECK(fx_get_stats(s)->sends == s0 + 1);                 /* no additional POST, no replay */
    CHECK(server_msgs_with(p.a, "send me once") == 1);
    free(old);
    p_shutdown(&p);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 6);
    CHECK(bb_agent_draft(p.a)[0] == 0);                      /* nor after restart */
    CHECK(fx_get_stats(s)->sends == s0 + 1);
    p_die(&p);
    /* NEWER while owned, then replaced by an older supported copy holding the dismissed record */
    fresh_dir("rec-b3-newer");
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    plant_record(&p);
    old = slurp(acc_path(ACC_A), NULL);
    CHECK(bb_agent_unsent_resolve(p.a, "cid-R1") == BBF_OK);
    spit(acc_path(ACC_A), nf, strlen(nf));
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "typing under a newer file");
    CHECK(p_save(&p) == BBF_E_INCOMPATIBLE);
    CHECK(bb_agrs_reason_now(p.rs) == BB_AGRS_NEWER);
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "");
    expect_blocked(&p, s, x, BB_AGRS_NEWER, NULL);
    CHECK(bb_agrs_retry(p.rs) == BBF_E_UNAVAILABLE);         /* still newer: unavailable... */
    now = slurp(acc_path(ACC_A), NULL);
    CHECK(now && !strcmp(now, nf));                          /* ...and byte-identical, never overwritten or moved */
    free(now);
    spit(acc_path(ACC_A), old, strlen(old));                 /* replaced by an older supported copy */
    asides0 = count_set_aside();
    CHECK(bb_agrs_retry(p.rs) == BBF_OK);
    CHECK(bb_agent_unsent_count(p.a) == 0);                  /* not imported */
    CHECK(count_set_aside() == asides0 + 1);
    free(old);
    p_shutdown(&p);
    CHECK(read_records(ACC_A) == 0);
    /* a session that never loaded the account still restores it on its first read (hand-over is unchanged) */
    fresh_dir("rec-b3-handover");
    {
        proc q;
        p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
        plant_record(&p);
        p_start(&q, s, ACC_A, FX_WS, FX_BRAND);
        CHECK(bb_agrs_reason_now(q.rs) == BB_AGRS_BUSY);
        p_shutdown(&p);
        CHECK(bb_agrs_retry(q.rs) == BBF_OK);
        CHECK(bb_agent_unsent_count(q.a) == 1);              /* the owner's record arrives in the new owner */
        p_shutdown(&q);
    }
    fx_free(s);
}

/* ------------------------------------------------------------------ 7. corrupted, foreign, newer, partially invalid */
static void t_corrupt(void) {
    fx_server *s = fx_new();
    proc p;
    char path[1100], aside[1200];
    int asides0;
    char *good;
    size_t gn = 0;
    fresh_dir("rec-corrupt");
    fx_seed(s);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "good draft");
    p_shutdown(&p);
    snprintf(path, sizeof path, "%s", acc_path(ACC_A));
    good = slurp(path, &gn);
    CHECK(good != NULL);
    /* (a) truncated: set aside (kept, not deleted), nothing restored, the next save starts over */
    spit(path, good, gn / 2);
    asides0 = count_set_aside();
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(p.st == BB_AGREC_CORRUPT);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    CHECK(bb_agent_draft(p.a)[0] == 0);
    CHECK(!exists(path));
    CHECK(count_set_aside() == asides0 + 1);   /* kept beside it for diagnosis, not deleted */
    p_die(&p);
    /* (b) one flipped byte in the protected payload: digest refuses it */
    {
        char *c = (char *)malloc(gn + 1);
        char *q;
        memcpy(c, good, gn + 1);
        q = strstr(c, "\"payload\":\"");
        if (q) { q += 15; *q = *q == 'A' ? 'B' : 'A'; }
        spit(path, c, gn);
        free(c);
    }
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(p.st == BB_AGREC_CORRUPT);
    p_die(&p);
    /* (c) A's file under B's name (moved / copied): FOREIGN, set aside; never restored into B */
    spit(acc_path(ACC_B), good, gn);
    p_start(&p, s, ACC_B, FX_WS, FX_BRAND);
    CHECK(p.st == BB_AGREC_FOREIGN);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    CHECK(bb_agent_draft(p.a)[0] == 0);
    p_die(&p);
    /* (d) a newer format: left byte-identical, never overwritten by this build */
    {
        const char *nf = "{\"format\":\"blueberry.agent.recovery.v2\",\"rev\":9,\"future\":true}\n";
        size_t n2 = 0;
        char *after;
        spit(path, nf, strlen(nf));
        p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
        CHECK(p.st == BB_AGREC_NEWER);
        CHECK(bb_agent_new_chat(p.a) == BBF_OK);
        snprintf(bb_agent_draft(p.a), BB_AG_TEXT_MAX + 1, "%s", "typed under a newer file");
        CHECK(p_save(&p) == BBF_E_UNAVAILABLE);
        CHECK(bb_agrs_reason_now(p.rs) == BB_AGRS_NEWER);
        p_die(&p);
        after = slurp(path, &n2);
        CHECK(after && n2 == strlen(nf) && !memcmp(after, nf, n2));
        free(after);
    }
    /* (e) verified bytes, but not a v1 state of this account (import refuses): set aside by the owner */
    {
        bbf_error e;
        bb_agrec *r;
        const char *bogus = "{\"schema\":\"blueberry.agent.recovery.v1\",\"account_id\":\"acc-B\",\"drafts\":[],\"records\":[],\"create_keys\":[]}";
        remove(path);
        r = bb_agrec_open(g_dir, bb_agrec_test_protector(), &e);
        CHECK(bb_agrec_acquire(r, ACC_A) == BBF_OK);
        { char *j = NULL; size_t n = 0; bb_agrec_load(r, ACC_A, &j, &n, NULL); free(j); }
        CHECK(bb_agrec_save(r, ACC_A, bogus, strlen(bogus)) == BBF_OK);   /* the store does not judge content */
        bb_agrec_close(r);
        p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
        CHECK(p.import_rc == BBF_E_FORBIDDEN);
        CHECK(!exists(path));
        p_die(&p);
    }
    /* (f) partially invalid entries: each skipped, the valid ones restored */
    {
        bb_agent *a = bb_agent_new();
        bb_ag_recovery_stats st;
        char big[BB_AG_TEXT_MAX + 64];
        char *doc = (char *)malloc(BB_AG_TEXT_MAX + 4096);
        memset(big, 'x', sizeof big - 1);
        big[sizeof big - 1] = 0;
        bb_agent_set_account(a, ACC_A);
        snprintf(doc, BB_AG_TEXT_MAX + 4096,
                 "{\"schema\":\"blueberry.agent.recovery.v1\",\"account_id\":\"acc-A\",\"drafts\":["
                 "{\"ws\":\"%s\",\"brand\":\"%s\",\"conv\":\"\",\"text\":\"valid\"},"
                 "{\"ws\":\"%s\",\"brand\":\"\",\"conv\":\"\",\"text\":\"workspace without brand\"},"
                 "{\"ws\":\"\",\"brand\":\"\",\"conv\":\"c-1\",\"text\":\"conversation without scope\"},"
                 "{\"ws\":\"../../evil\",\"brand\":\"%s\",\"conv\":\"\",\"text\":\"path id\"},"
                 "{\"ws\":\"%s\",\"brand\":\"%s\",\"conv\":\"c-2\",\"text\":\"\"},"
                 "{\"ws\":\"%s\",\"brand\":\"%s\",\"conv\":\"c-3\",\"text\":\"%s\"}],"
                 "\"records\":[{\"ws\":\"%s\",\"brand\":\"%s\",\"conv\":\"\",\"client_id\":\"r-1\",\"state\":\"sent\",\"text\":\"bad state\"},"
                 "{\"ws\":\"%s\",\"brand\":\"%s\",\"conv\":\"\",\"client_id\":\"\",\"state\":\"not_sent\",\"text\":\"no id\"},"
                 "{\"ws\":\"%s\",\"brand\":\"%s\",\"conv\":\"\",\"client_id\":\"r-3\",\"state\":\"not_sent\",\"text\":\"kept \\u0000 nul\"},"
                 "{\"ws\":\"%s\",\"brand\":\"%s\",\"conv\":\"\",\"client_id\":\"r-4\",\"state\":\"not_confirmed\",\"text\":\"valid record\"}],"
                 "\"create_keys\":[{\"ws\":\"%s\",\"brand\":\"\",\"key\":\"k-1\"},{\"ws\":\"%s\",\"brand\":\"%s\",\"key\":\"k-2\"}]}",
                 FX_WS, FX_BRAND, FX_WS, FX_BRAND, FX_WS, FX_BRAND, FX_WS, FX_BRAND, "TOO-LONG-PLACEHOLDER",
                 FX_WS, FX_BRAND, FX_WS, FX_BRAND, FX_WS, FX_BRAND, FX_WS, FX_BRAND, FX_WS, FX_WS, FX_BRAND);
        {   /* splice the over-long text in place of its placeholder */
            char *ph = strstr(doc, "TOO-LONG-PLACEHOLDER");
            size_t tail = strlen(ph + 20);
            char *nd = (char *)malloc(strlen(doc) + strlen(big) + 1);
            memcpy(nd, doc, (size_t)(ph - doc));
            memcpy(nd + (ph - doc), big, strlen(big));
            memcpy(nd + (ph - doc) + strlen(big), ph + 20, tail + 1);
            free(doc);
            doc = nd;
        }
        CHECK(bb_agent_recovery_import(a, ACC_A, doc, strlen(doc), &st) == BBF_OK);
        CHECK(st.drafts == 1 && st.records == 1 && st.create_keys == 1);
        CHECK(st.rejected == 9);
        CHECK(bb_agent_unsent_count(a) == 1);
        /* the same state twice: nothing duplicated */
        CHECK(bb_agent_recovery_import(a, ACC_A, doc, strlen(doc), &st) == BBF_OK);
        CHECK(st.records == 0 && st.drafts == 0 && st.create_keys == 0 && st.kept == 3);
        CHECK(bb_agent_unsent_count(a) == 1);
        /* whole-document refusals */
        CHECK(bb_agent_recovery_import(a, ACC_B, doc, strlen(doc), NULL) == BBF_E_FORBIDDEN);   /* not the current account */
        CHECK(bb_agent_recovery_import(a, ACC_A, "{\"schema\":\"x\"}", 14, NULL) == BBF_E_FORMAT);
        CHECK(bb_agent_recovery_import(a, ACC_A, "not json", 8, NULL) == BBF_E_FORMAT);
        free(doc);
        bb_agent_free(a);
    }
    free(good);
    (void)aside;
    fx_free(s);
}

/* ------------------------------------------------------------------ 7. authority changes */
static void t_authority(void) {
    fx_server *s = fx_new();
    proc p;
    char x[BB_AG_ID];
    int sends0;
    fresh_dir("rec-authority");
    fx_seed(s);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    snprintf(x, sizeof x, "%s", conv_at(p.a, 0));
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 6);
    sends0 = fx_get_stats(s)->sends;
    fx_set_faults(s, FX_F_OFFLINE);          /* the POST never reaches the server... */
    CHECK(bb_agent_send(p.a, "R7 under changing authority", NULL) == BBF_OK);
    p_die(&p);                                /* ...and the process dies before learning that */
    /* (a) the Agent is blocked for the account after restart: the record stays retained, never sent, never moved */
    fx_set_caps_state(s, "blocked");
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_avail(p.a) == BB_AGA_BLOCKED);
    CHECK(bb_agent_unsent_count(p.a) == 1);
    CHECK(bb_agent_send(p.a, "must not go", NULL) != BBF_OK);
    pump(p.a, 20);
    CHECK(fx_get_stats(s)->sends == sends0);
    p_shutdown(&p);
    fx_set_caps_state(s, "enabled");
    /* (b) the conversation is gone for this account (deleted elsewhere): the record is still shown only there, kept
     * truthfully as Not confirmed until the user copies or dismisses it; dismissing it is durable */
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_unsent_count(p.a) == 1);
    CHECK(bb_agent_delete(p.a, x) == BBF_OK);
    pump(p.a, 8);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    CHECK(count_pending(p.a, 3, NULL) == 0);
    CHECK(bb_agent_unsent_count(p.a) == 1);
    CHECK(bb_agent_select(p.a, x) == BBF_OK);
    pump(p.a, 8);
    CHECK(count_pending(p.a, 3, "R7 under") == 1);
    {
        int i;
        const char *cid = NULL;
        for (i = 0; i < bb_agent_msg_count(p.a); i++) if (bb_agent_msg(p.a, i)->local_pending == 3) cid = bb_agent_msg(p.a, i)->client_id;
        CHECK(cid && bb_agent_unsent_resolve(p.a, cid) == BBF_OK);
    }
    CHECK(fx_get_stats(s)->sends == sends0);
    p_die(&p);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(bb_agent_unsent_count(p.a) == 0);    /* the dismissal was written at once */
    /* (c) a restored create identity refused definitively (403 forbidden): forgotten, durably */
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    fx_lose_next_create_reply(s);
    CHECK(bb_agent_send(p.a, "R7 create", NULL) == BBF_OK);
    pump(p.a, 6);
    p_die(&p);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(p.stats.create_keys == 1);
    CHECK(bb_agent_new_chat(p.a) == BBF_OK);
    fx_fail_next_create(s, "forbidden", 403);
    CHECK(bb_agent_send(p.a, bb_agent_draft(p.a), NULL) == BBF_OK);
    pump(p.a, 6);
    CHECK(!strcmp(bb_agent_draft(p.a), "R7 create"));   /* the text is back, nothing lost */
    p_die(&p);
    p_start(&p, s, ACC_A, FX_WS, FX_BRAND);
    CHECK(p.stats.create_keys == 0);
    p_die(&p);
    fx_free(s);
}

/* ------------------------------------------------------------------ 8. capacity policy, secrets, purge */
static void t_capacity_secrets_purge(void) {
    bb_agent *a = bb_agent_new();
    char *j;
    size_t n = 0;
    int i;
    char doc[16384], one[256];
    size_t off;
    bb_ag_recovery_stats st;
    bb_agent_set_account(a, ACC_A);
    off = (size_t)snprintf(doc, sizeof doc, "{\"schema\":\"blueberry.agent.recovery.v1\",\"account_id\":\"acc-A\",\"drafts\":[");
    for (i = 0; i < 20; i++) {
        snprintf(one, sizeof one, "%s{\"ws\":\"%s\",\"brand\":\"%s\",\"conv\":\"c-%02d\",\"text\":\"draft %02d\"}", i ? "," : "", FX_WS, FX_BRAND, i, i);
        off += (size_t)snprintf(doc + off, sizeof doc - off, "%s", one);
    }
    snprintf(doc + off, sizeof doc - off, "],\"records\":[],\"create_keys\":[]}");
    CHECK(bb_agent_recovery_import(a, ACC_A, doc, strlen(doc), &st) == BBF_OK);
    CHECK(st.drafts == 20);
    j = bb_agent_recovery_export(a, ACC_A, &n);
    {   /* BB_AG_DRAFTS (16) holds: the four oldest were evicted, exactly as in memory */
        int kept = 0;
        for (i = 0; i < 20; i++) { snprintf(one, sizeof one, "\"draft %02d\"", i); if (j && strstr(j, one)) kept++; }
        CHECK(kept == BB_AG_DRAFTS);
        CHECK(j && !strstr(j, "\"draft 00\"") && strstr(j, "\"draft 19\""));
        /* exactly the documented members; no token / credential field exists */
        CHECK(j && !strstr(j, "token") && !strstr(j, "secret") && !strstr(j, "password") && !strstr(j, "Bearer"));
        CHECK(j && !strncmp(j, "{\"schema\":\"blueberry.agent.recovery.v1\",\"account_id\":\"acc-A\",\"drafts\":[", 70));
    }
    free(j);
    bb_agent_free(a);
    /* purge on account removal removes only that account's file */
    {
        bbf_error e;
        bb_agrec *r;
        fresh_dir("rec-purge");
        r = bb_agrec_open(g_dir, bb_agrec_test_protector(), &e);
        CHECK(bb_agrec_save(r, ACC_A, "{}", 2) == BBF_E_BUSY);   /* not the owner: nothing written */
        CHECK(bb_agrec_acquire(r, ACC_A) == BBF_OK && bb_agrec_acquire(r, ACC_B) == BBF_OK);
        CHECK(bb_agrec_save(r, ACC_A, "{}", 2) == BBF_E_STATE);  /* owner, but never written before it was read */
        { char *x = NULL; bb_agrec_load(r, ACC_A, &x, NULL, NULL); free(x); bb_agrec_load(r, ACC_B, &x, NULL, NULL); free(x); }
        CHECK(bb_agrec_save(r, ACC_A, "{}", 2) == BBF_OK);
        CHECK(bb_agrec_save(r, ACC_B, "{}", 2) == BBF_OK);
        CHECK(bb_agrec_purge(r, ACC_A) == BBF_OK);
        CHECK(!exists(acc_path(ACC_A)) && exists(acc_path(ACC_B)));
        CHECK(bb_agrec_purge(r, ACC_A) == BBF_OK);
        bb_agrec_close(r);
    }
    /* platform protector: Windows DPAPI round trip, account-bound; other hosts have none (memory only) */
    {
        const bb_agrec_protector *pp = bb_agrec_platform_protector();
#if defined(_WIN32)
        unsigned char *o = NULL, *b = NULL;
        size_t on = 0, bn = 0;
        CHECK(pp != NULL && !strcmp(pp->name, "dpapi"));
        CHECK(pp && pp->protect(pp->user, ACC_A, (const unsigned char *)"dpapi secret draft", 18, &o, &on) == BBF_OK);
        CHECK(o && on > 18 && !memchr(o, 's', 0));
        CHECK(pp && pp->unprotect(pp->user, ACC_A, o, on, &b, &bn) == BBF_OK && bn == 18 && !memcmp(b, "dpapi secret draft", 18));
        free(b);
        b = NULL;
        CHECK(pp && pp->unprotect(pp->user, ACC_B, o, on, &b, &bn) != BBF_OK);   /* another account's entropy */
        free(b);
        free(o);
        {   /* the product store end to end with DPAPI */
            bbf_error e;
            bb_agrec *r;
            char *x = NULL, *raw;
            size_t xn = 0;
            fresh_dir("rec-dpapi");
            r = bb_agrec_open(g_dir, NULL, &e);
            CHECK(r != NULL);
            if (r) {
                CHECK(bb_agrec_acquire(r, ACC_A) == BBF_OK);
                bb_agrec_load(r, ACC_A, &x, NULL, NULL);
                free(x);
                x = NULL;
                CHECK(bb_agrec_save(r, ACC_A, "{\"dpapi\":\"plain words\"}", 23) == BBF_OK);
                raw = slurp(acc_path(ACC_A), NULL);
                CHECK(raw && strstr(raw, "\"protection\":\"dpapi\"") && !strstr(raw, "plain words"));
                free(raw);
                CHECK(bb_agrec_load(r, ACC_A, &x, &xn, NULL) == BBF_OK && xn == 23 && !memcmp(x, "{\"dpapi\":\"plain words\"}", 23));
                free(x);
                bb_agrec_close(r);
            }
        }
#else
        bbf_error e;
        CHECK(pp == NULL);
        CHECK(bb_agrec_open(BB_TEST_WORK_DIR, NULL, &e) == NULL);   /* no protector: refuses, nothing written */
#endif
    }
}

int main(int argc, char **argv) {
    bbf_error e;
    g_self = argv[0];
    if (argc == 6 && !strcmp(argv[1], "--child")) return child_main(argv);
    bbf_platform_init(&e);
    bbf_mkdirs(BB_TEST_WORK_DIR);
    t_restart_drafts();
    t_send_applied_then_death();
    t_uncertain_create();
    t_process_death();
    t_single_writer();
    t_write_ahead_failure();
    t_retry_replaced_file();
    t_corrupt();
    t_authority();
    t_capacity_secrets_purge();
    printf("test_agent_recovery: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
