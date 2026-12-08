#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "stg_test_util.h"
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <direct.h>
#include <windows.h>
#include <shellapi.h>
#else
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#endif

typedef struct rm_ctx { const char *dir; } rm_ctx;
static void rm_one(const char *name, int is_dir, void *u) {
    rm_ctx *c = (rm_ctx *)u;
    char p[BB_STG_PATH_MAX];
    if (bb_stg_join(p, sizeof p, c->dir, name)) return;
    if (is_dir) stg_rmtree(p);
    else bb_stg_remove(p);
}
void stg_rmtree(const char *path) {
    rm_ctx c;
    if (bb_stg_exists(path) != 2) { bb_stg_remove(path); return; }
    c.dir = path;
    bb_stg_list_dir(path, rm_one, &c);
    bb_stg_rmdir(path);
}

static void fill(stg_env *e) {
    bb_stg_join(e->user, sizeof e->user, e->root, "user data");
    bb_stg_join(e->backups, sizeof e->backups, e->root, "backups");
    bb_stg_join(e->temp, sizeof e->temp, e->root, "temp");
    bb_stg_mkdirs(e->user);
    bb_stg_mkdirs(e->backups);
    bb_stg_mkdirs(e->temp);
    BBF_STRUCT_INIT_HEADER(e->cfg, bbf_store_config, 1);
    e->cfg.user_root = e->user;
    e->cfg.backups_root = e->backups;
    e->cfg.temp_root = e->temp;
}

void stg_env_init(stg_env *e, const char *name) {
    char cwd[700], leaf[200];
#if defined(_WIN32)
    if (!_getcwd(cwd, sizeof cwd)) strcpy(cwd, ".");
#else
    if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, ".");
#endif
    memset(e, 0, sizeof *e);
    snprintf(leaf, sizeof leaf, "stg \xd8\xaa\xd8\xb3\xd8\xaa %s", name);   /* "stg تست <name>" */
    bb_stg_join(e->root, sizeof e->root, cwd, leaf);
    stg_rmtree(e->root);
    bb_stg_mkdirs(e->root);
    fill(e);
}

void stg_env_reuse(stg_env *e, const char *root) {
    memset(e, 0, sizeof *e);
    bbf_strlcpy(e->root, root, sizeof e->root);
    fill(e);
}

int stg_child(const char *self, const char *mode, const char *root, const char *crash) {
    char cmd[2600];
    int rc;
#if defined(_WIN32)
    _putenv_s("BBF_CRASH_AT", crash ? crash : "");
    snprintf(cmd, sizeof cmd, "\"\"%s\" %s \"%s\"\"", self, mode, root);
    {   /* system() goes through the ANSI code page; use the wide API for the Unicode root */
        wchar_t wcmd[2600];
        if (MultiByteToWideChar(CP_UTF8, 0, cmd, -1, wcmd, 2600) <= 0) return -1;
        rc = _wsystem(wcmd);
    }
    _putenv_s("BBF_CRASH_AT", "");
    return rc;
#else
    if (crash) setenv("BBF_CRASH_AT", crash, 1); else unsetenv("BBF_CRASH_AT");
    snprintf(cmd, sizeof cmd, "'%s' %s '%s'", self, mode, root);
    rc = system(cmd);
    unsetenv("BBF_CRASH_AT");
    return WIFEXITED(rc) ? WEXITSTATUS(rc) : -1;
#endif
}

int stg_write_text(const char *path, const char *text) { return bb_stg_write_file_atomic(path, text, strlen(text)); }

long long stg_sql_int(bbf_store *s, const char *sql) {
    sqlite3_stmt *st = NULL;
    long long v = -1;
    if (sqlite3_prepare_v2((sqlite3 *)bb_stg_test_sqlite(s), sql, -1, &st, NULL) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW)
        v = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return v;
}
char *stg_sql_text(bbf_store *s, const char *sql) { return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, ""); }
int stg_sql_exec(bbf_store *s, const char *sql) { return sqlite3_exec((sqlite3 *)bb_stg_test_sqlite(s), sql, NULL, NULL, NULL); }

void stg_scope(bbf_store *s, const char *brand, bbf_scope *out) {
    bbf_error e;
    memset(out, 0, sizeof *out);
    if (bbf_scope_for(s, brand, out, &e) != BBF_OK) printf("scope_for failed: %s\n", e.message);
}

int stg_contains(const char *hay, const char *needle) { return hay && needle && strstr(hay, needle) != NULL; }

double stg_now(void) {
#if defined(_WIN32)
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
#endif
}

const char *stg_arg(int argc, char **argv, int i) {
#if defined(_WIN32)
    static char buf[8][2048];
    int wn = 0;
    LPWSTR *wv;
    if (i < 0 || i >= argc || i >= 8) return NULL;
    wv = CommandLineToArgvW(GetCommandLineW(), &wn);
    if (!wv || wn != argc || WideCharToMultiByte(CP_UTF8, 0, wv[i], -1, buf[i], (int)sizeof buf[i], NULL, NULL) <= 0) {
        if (wv) LocalFree(wv);
        fprintf(stderr, "stg_arg: cannot read UTF-16 command line (argc %d vs %d)\n", argc, wn);
        return NULL;
    }
    LocalFree(wv);
    return buf[i];
#else
    return (i >= 0 && i < argc) ? argv[i] : NULL;
#endif
}

intptr_t stg_spawn(const char *self, const char *mode, const char *root) {
#if defined(_WIN32)
    char cmd[2600];
    wchar_t wcmd[2600];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    snprintf(cmd, sizeof cmd, "\"%s\" %s \"%s\"", self, mode, root);
    if (MultiByteToWideChar(CP_UTF8, 0, cmd, -1, wcmd, 2600) <= 0) return -1;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(NULL, wcmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return -1;
    CloseHandle(pi.hThread);
    return (intptr_t)pi.hProcess;
#else
    pid_t p = fork();
    if (p == 0) { execl(self, self, mode, root, (char *)NULL); _exit(127); }
    return p > 0 ? (intptr_t)p : -1;
#endif
}
void stg_kill(intptr_t c) {
    if (c == -1) return;
#if defined(_WIN32)
    TerminateProcess((HANDLE)c, 9);
    WaitForSingleObject((HANDLE)c, 20000);
    CloseHandle((HANDLE)c);
#else
    kill((pid_t)c, SIGKILL);
    waitpid((pid_t)c, NULL, 0);
#endif
}
int stg_wait(intptr_t c) {
#if defined(_WIN32)
    DWORD code = 1;
    if (c == -1) return -1;
    WaitForSingleObject((HANDLE)c, 60000);
    GetExitCodeProcess((HANDLE)c, &code);
    CloseHandle((HANDLE)c);
    return (int)code;
#else
    int st = 0;
    if (c == -1) return -1;
    waitpid((pid_t)c, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
#endif
}
void stg_sleep_ms(int ms) {
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000; ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}
int stg_wait_file(const char *path, int ms) {
    for (; ms > 0; ms -= 20) { if (bb_stg_exists(path)) return 1; stg_sleep_ms(20); }
    return bb_stg_exists(path) != 0;
}
