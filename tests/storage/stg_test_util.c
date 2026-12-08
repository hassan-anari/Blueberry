#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "stg_test_util.h"
#include "bbf/bbf_pkgreg.h"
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

int stg_bind_registry(const stg_env *e, char *out, size_t cap) {
    char dir[BB_STG_PATH_MAX];
    bbf_error er;
    bbf_pkgreg *r;
    int rc;
    if (bb_stg_join(dir, sizeof dir, e->root, "packages")) return BBF_E_ARG;
    r = bbf_pkgreg_open(dir, NULL, &er);
    if (!r) return er.code ? er.code : BBF_E_INTERNAL;
    bbf_pkgreg_close(r);
    bb_stg_test_unbind_pkgreg();
    rc = bbf_pkgreg_bind_storage(dir, &er);
    if (!rc && out) bbf_strlcpy(out, dir, cap);
    return rc;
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
unsigned long stg_child_pid(intptr_t c) {
    if (c == -1) return 0;
#if defined(_WIN32)
    return (unsigned long)GetProcessId((HANDLE)c);
#else
    return (unsigned long)c;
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

/* ---------------------------------------------------------------- fault VFS "bbfault_util" (a copy of test_storage_faults.c's):
 * forwards to the default VFS; while armed every write / sync reports SQLITE_FULL */
static volatile int g_stg_full;
void stg_fault_vfs_full(int on) { g_stg_full = on; }
typedef struct ffile { sqlite3_file base; sqlite3_file *real; } ffile;
static sqlite3_vfs g_fvfs, *g_real;
static sqlite3_io_methods g_fio;
#define R(f) (((ffile *)(f))->real)
static int f_close(sqlite3_file *f) { int rc = R(f)->pMethods ? R(f)->pMethods->xClose(R(f)) : SQLITE_OK; sqlite3_free(R(f)); return rc; }
static int f_read(sqlite3_file *f, void *b, int n, sqlite3_int64 o) { return R(f)->pMethods->xRead(R(f), b, n, o); }
static int f_write(sqlite3_file *f, const void *b, int n, sqlite3_int64 o) { return g_stg_full ? SQLITE_FULL : R(f)->pMethods->xWrite(R(f), b, n, o); }
static int f_trunc(sqlite3_file *f, sqlite3_int64 n) { return R(f)->pMethods->xTruncate(R(f), n); }
static int f_sync(sqlite3_file *f, int fl) { return g_stg_full ? SQLITE_FULL : R(f)->pMethods->xSync(R(f), fl); }
static int f_size(sqlite3_file *f, sqlite3_int64 *n) { return R(f)->pMethods->xFileSize(R(f), n); }
static int f_lock(sqlite3_file *f, int l) { return R(f)->pMethods->xLock(R(f), l); }
static int f_unlock(sqlite3_file *f, int l) { return R(f)->pMethods->xUnlock(R(f), l); }
static int f_rlock(sqlite3_file *f, int *o) { return R(f)->pMethods->xCheckReservedLock(R(f), o); }
static int f_fctl(sqlite3_file *f, int op, void *a) { return R(f)->pMethods->xFileControl(R(f), op, a); }
static int f_sector(sqlite3_file *f) { return R(f)->pMethods->xSectorSize(R(f)); }
static int f_dev(sqlite3_file *f) { return R(f)->pMethods->xDeviceCharacteristics(R(f)); }
static int f_shmmap(sqlite3_file *f, int i, int sz, int e, void volatile **p) { return R(f)->pMethods->xShmMap(R(f), i, sz, e, p); }
static int f_shmlock(sqlite3_file *f, int o, int n, int fl) { return R(f)->pMethods->xShmLock(R(f), o, n, fl); }
static void f_shmbar(sqlite3_file *f) { R(f)->pMethods->xShmBarrier(R(f)); }
static int f_shmunmap(sqlite3_file *f, int d) { return R(f)->pMethods->xShmUnmap(R(f), d); }
static int f_fetch(sqlite3_file *f, sqlite3_int64 o, int n, void **p) { *p = 0; (void)f; (void)o; (void)n; return SQLITE_OK; }
static int f_unfetch(sqlite3_file *f, sqlite3_int64 o, void *p) { (void)f; (void)o; (void)p; return SQLITE_OK; }
static int f_open(sqlite3_vfs *v, sqlite3_filename name, sqlite3_file *f, int flags, int *out) {
    ffile *ff = (ffile *)f;
    int rc;
    (void)v;
    ff->real = (sqlite3_file *)sqlite3_malloc(g_real->szOsFile);
    if (!ff->real) return SQLITE_NOMEM;
    memset(ff->real, 0, (size_t)g_real->szOsFile);
    rc = g_real->xOpen(g_real, name, ff->real, flags, out);
    ff->base.pMethods = ff->real->pMethods ? &g_fio : NULL;
    if (!ff->base.pMethods) sqlite3_free(ff->real);
    return rc;
}
static int f_delete(sqlite3_vfs *v, const char *n, int s) { (void)v; return g_real->xDelete(g_real, n, s); }
static int f_access(sqlite3_vfs *v, const char *n, int fl, int *o) { (void)v; return g_real->xAccess(g_real, n, fl, o); }
static int f_full(sqlite3_vfs *v, const char *n, int c, char *o) { (void)v; return g_real->xFullPathname(g_real, n, c, o); }
static int f_rand(sqlite3_vfs *v, int n, char *o) { (void)v; return g_real->xRandomness(g_real, n, o); }
static int f_sleep(sqlite3_vfs *v, int us) { (void)v; return g_real->xSleep(g_real, us); }
static int f_time(sqlite3_vfs *v, double *t) { (void)v; return g_real->xCurrentTime(g_real, t); }
static int f_err(sqlite3_vfs *v, int n, char *o) { (void)v; return g_real->xGetLastError(g_real, n, o); }
static int f_time64(sqlite3_vfs *v, sqlite3_int64 *t) { (void)v; return g_real->xCurrentTimeInt64(g_real, t); }
void stg_fault_vfs_register(void) {
    sqlite3_initialize();
    g_real = sqlite3_vfs_find(NULL);
    memset(&g_fvfs, 0, sizeof g_fvfs);
    g_fvfs.iVersion = 2;
    g_fvfs.szOsFile = (int)sizeof(ffile);
    g_fvfs.mxPathname = g_real->mxPathname;
    g_fvfs.zName = "bbfault_util";
    g_fvfs.xOpen = f_open; g_fvfs.xDelete = f_delete; g_fvfs.xAccess = f_access; g_fvfs.xFullPathname = f_full;
    g_fvfs.xRandomness = f_rand; g_fvfs.xSleep = f_sleep; g_fvfs.xCurrentTime = f_time; g_fvfs.xGetLastError = f_err;
    g_fvfs.xCurrentTimeInt64 = f_time64;
    memset(&g_fio, 0, sizeof g_fio);
    g_fio.iVersion = 3;
    g_fio.xClose = f_close; g_fio.xRead = f_read; g_fio.xWrite = f_write; g_fio.xTruncate = f_trunc; g_fio.xSync = f_sync;
    g_fio.xFileSize = f_size; g_fio.xLock = f_lock; g_fio.xUnlock = f_unlock; g_fio.xCheckReservedLock = f_rlock;
    g_fio.xFileControl = f_fctl; g_fio.xSectorSize = f_sector; g_fio.xDeviceCharacteristics = f_dev;
    g_fio.xShmMap = f_shmmap; g_fio.xShmLock = f_shmlock; g_fio.xShmBarrier = f_shmbar; g_fio.xShmUnmap = f_shmunmap;
    g_fio.xFetch = f_fetch; g_fio.xUnfetch = f_unfetch;
    sqlite3_vfs_register(&g_fvfs, 0);
}

