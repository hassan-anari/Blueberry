#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "bb_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>

static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n); else w[0] = 0;
    return w;
}
static void narrow(const wchar_t *w, char *out, size_t cap) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL);
    if (n <= 0 && cap) out[0] = 0;
}

void *bb_dl_open(const char *path, char *err, size_t err_len) {
    wchar_t *w = wide(path);
    HMODULE h = LoadLibraryExW(w, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    free(w);
    if (!h && err) snprintf(err, err_len, "LoadLibrary(%s) failed: error %lu", path, (unsigned long)GetLastError());
    return (void *)h;
}
void *bb_dl_sym(void *lib, const char *name) { return lib ? (void *)GetProcAddress((HMODULE)lib, name) : NULL; }
void bb_dl_close(void *lib) { if (lib) FreeLibrary((HMODULE)lib); }

struct bb_thread { HANDLE h; void (*fn)(void *); void *arg; };
static DWORD WINAPI thr_main(LPVOID p) { struct bb_thread *t = (struct bb_thread *)p; t->fn(t->arg); return 0; }
bb_thread *bb_thread_start(void (*fn)(void *), void *arg) {
    struct bb_thread *t = (struct bb_thread *)calloc(1, sizeof *t);
    t->fn = fn; t->arg = arg;
    t->h = CreateThread(NULL, 8u << 20, thr_main, t, 0, NULL);
    if (!t->h) { free(t); return NULL; }
    return t;
}
void bb_thread_join(bb_thread *t) { if (!t) return; WaitForSingleObject(t->h, INFINITE); CloseHandle(t->h); free(t); }
struct bb_mutex { CRITICAL_SECTION cs; };
bb_mutex *bb_mutex_new(void) { bb_mutex *m = (bb_mutex *)calloc(1, sizeof *m); InitializeCriticalSection(&m->cs); return m; }
void bb_mutex_lock(bb_mutex *m) { EnterCriticalSection(&m->cs); }
void bb_mutex_unlock(bb_mutex *m) { LeaveCriticalSection(&m->cs); }
void bb_mutex_free(bb_mutex *m) { if (m) { DeleteCriticalSection(&m->cs); free(m); } }
void bb_sleep_ms(int ms) { Sleep((DWORD)ms); }

double bb_now(void) {
    static LARGE_INTEGER f; LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}
void bb_proc_memory(uint64_t *peak_ws, uint64_t *peak_private, uint64_t *cur_ws, uint64_t *cur_private) {
    PROCESS_MEMORY_COUNTERS_EX pmc; memset(&pmc, 0, sizeof pmc); pmc.cb = sizeof pmc;
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof pmc);
    if (peak_ws) *peak_ws = pmc.PeakWorkingSetSize;
    if (peak_private) *peak_private = pmc.PeakPagefileUsage; /* peak commit charge = peak private bytes */
    if (cur_ws) *cur_ws = pmc.WorkingSetSize;
    if (cur_private) *cur_private = pmc.PrivateUsage;
}

int bb_dir_list(const char *dir, void (*fn)(const char *, int, void *), void *user) {
    char pat[2048]; snprintf(pat, sizeof pat, "%s\\*", dir);
    wchar_t *w = wide(pat); WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(w, &fd); free(w);
    if (h == INVALID_HANDLE_VALUE) return -1;
    do {
        char name[1024]; narrow(fd.cFileName, name, sizeof name);
        if (strcmp(name, ".") && strcmp(name, "..")) fn(name, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, user);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return 0;
}
static int mkdir1(const char *p) { wchar_t *w = wide(p); BOOL ok = CreateDirectoryW(w, NULL); DWORD e = GetLastError(); free(w); return ok || e == ERROR_ALREADY_EXISTS ? 0 : -1; }
int bb_file_exists(const char *path) { wchar_t *w = wide(path); DWORD a = GetFileAttributesW(w); free(w); return a != INVALID_FILE_ATTRIBUTES; }
int bb_is_dir(const char *path) { wchar_t *w = wide(path); DWORD a = GetFileAttributesW(w); free(w); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
int64_t bb_file_size(const char *path) {
    WIN32_FILE_ATTRIBUTE_DATA d; wchar_t *w = wide(path); BOOL ok = GetFileAttributesExW(w, GetFileExInfoStandard, &d); free(w);
    if (!ok) return -1;
    return ((int64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow;
}
static int rm1(const char *p, int is_dir) { wchar_t *w = wide(p); BOOL ok = is_dir ? RemoveDirectoryW(w) : DeleteFileW(w); free(w); return ok ? 0 : -1; }
int bb_copy_file(const char *src, const char *dst) { wchar_t *a = wide(src), *b = wide(dst); BOOL ok = CopyFileW(a, b, FALSE); free(a); free(b); return ok ? 0 : -1; }
int bb_rename(const char *src, const char *dst) { wchar_t *a = wide(src), *b = wide(dst); BOOL ok = MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING); free(a); free(b); return ok ? 0 : -1; }
FILE *bb_fopen(const char *path, const char *mode);
FILE *bb_fopen(const char *path, const char *mode) { wchar_t *a = wide(path), *b = wide(mode); FILE *f = _wfopen(a, b); free(a); free(b); return f; }
const char *bb_exe_dir(void) {
    static char dir[2048];
    if (!dir[0]) {
        wchar_t w[2048]; GetModuleFileNameW(NULL, w, 2048); narrow(w, dir, sizeof dir);
        char *s = strrchr(dir, '\\'); if (s) *s = 0;
    }
    return dir;
}

struct bb_proc { PROCESS_INFORMATION pi; };
static void quote_arg(char *out, size_t cap, const char *a) {
    size_t o = strlen(out);
    if (o + 4 >= cap) return;
    out[o++] = '"';
    for (const char *p = a; *p && o + 3 < cap; p++) { if (*p == '"') out[o++] = '\\'; out[o++] = *p; }
    out[o++] = '"'; out[o++] = ' '; out[o] = 0;
}
bb_proc *bb_proc_spawn(const char *const *argv, const char *stdout_path) {
    char cmd[16384] = {0};
    for (int i = 0; argv[i]; i++) quote_arg(cmd, sizeof cmd, argv[i]);
    STARTUPINFOW si; memset(&si, 0, sizeof si); si.cb = sizeof si;
    HANDLE out = INVALID_HANDLE_VALUE;
    if (stdout_path) {
        SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
        wchar_t *w = wide(stdout_path);
        out = CreateFileW(w, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        free(w);
        si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = out; si.hStdError = out; si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    }
    bb_proc *p = (bb_proc *)calloc(1, sizeof *p);
    wchar_t *wc = wide(cmd);
    BOOL ok = CreateProcessW(NULL, wc, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &p->pi);
    free(wc);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (!ok) { free(p); return NULL; }
    return p;
}
int bb_proc_wait(bb_proc *p, int timeout_ms, int *exit_code) {
    DWORD r = WaitForSingleObject(p->pi.hProcess, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms);
    if (r != WAIT_OBJECT_0) return 0;
    DWORD c = 0; GetExitCodeProcess(p->pi.hProcess, &c); if (exit_code) *exit_code = (int)c;
    return 1;
}
void bb_proc_kill(bb_proc *p) { if (p) TerminateProcess(p->pi.hProcess, 99); }
void bb_proc_free(bb_proc *p) { if (!p) return; CloseHandle(p->pi.hProcess); CloseHandle(p->pi.hThread); free(p); }

#else /* POSIX */
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

void *bb_dl_open(const char *path, char *err, size_t err_len) {
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h && err) snprintf(err, err_len, "dlopen(%s): %s", path, dlerror());
    return h;
}
void *bb_dl_sym(void *lib, const char *name) { return lib ? dlsym(lib, name) : NULL; }
void bb_dl_close(void *lib) { if (lib) dlclose(lib); }

struct bb_thread { pthread_t t; void (*fn)(void *); void *arg; };
static void *thr_main(void *p) { struct bb_thread *t = (struct bb_thread *)p; t->fn(t->arg); return NULL; }
bb_thread *bb_thread_start(void (*fn)(void *), void *arg) {
    struct bb_thread *t = (struct bb_thread *)calloc(1, sizeof *t);
    pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 8u << 20);
    t->fn = fn; t->arg = arg;
    if (pthread_create(&t->t, &a, thr_main, t)) { free(t); t = NULL; }
    pthread_attr_destroy(&a);
    return t;
}
void bb_thread_join(bb_thread *t) { if (!t) return; pthread_join(t->t, NULL); free(t); }
struct bb_mutex { pthread_mutex_t m; };
bb_mutex *bb_mutex_new(void) { bb_mutex *m = (bb_mutex *)calloc(1, sizeof *m); pthread_mutex_init(&m->m, NULL); return m; }
void bb_mutex_lock(bb_mutex *m) { pthread_mutex_lock(&m->m); }
void bb_mutex_unlock(bb_mutex *m) { pthread_mutex_unlock(&m->m); }
void bb_mutex_free(bb_mutex *m) { if (m) { pthread_mutex_destroy(&m->m); free(m); } }
void bb_sleep_ms(int ms) { struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L}; nanosleep(&ts, NULL); }

double bb_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec + ts.tv_nsec * 1e-9; }
void bb_proc_memory(uint64_t *peak_ws, uint64_t *peak_private, uint64_t *cur_ws, uint64_t *cur_private) {
    struct rusage ru; getrusage(RUSAGE_SELF, &ru);
    uint64_t peak = (uint64_t)ru.ru_maxrss * 1024u, cur = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (f) { unsigned long a, b; if (fscanf(f, "%lu %lu", &a, &b) == 2) cur = (uint64_t)b * (uint64_t)sysconf(_SC_PAGESIZE); fclose(f); }
    if (peak_ws) *peak_ws = peak;
    if (peak_private) *peak_private = peak;
    if (cur_ws) *cur_ws = cur;
    if (cur_private) *cur_private = cur;
}

int bb_dir_list(const char *dir, void (*fn)(const char *, int, void *), void *user) {
    DIR *d = opendir(dir); if (!d) return -1;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[4096]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        fn(e->d_name, bb_is_dir(p), user);
    }
    closedir(d);
    return 0;
}
static int mkdir1(const char *p) { return mkdir(p, 0755) == 0 || errno == EEXIST ? 0 : -1; }
int bb_file_exists(const char *path) { struct stat st; return stat(path, &st) == 0; }
int bb_is_dir(const char *path) { struct stat st; return stat(path, &st) == 0 && S_ISDIR(st.st_mode); }
int64_t bb_file_size(const char *path) { struct stat st; return stat(path, &st) == 0 ? (int64_t)st.st_size : -1; }
static int rm1(const char *p, int is_dir) { return is_dir ? rmdir(p) : unlink(p); }
int bb_copy_file(const char *src, const char *dst) {
    FILE *a = fopen(src, "rb"); if (!a) return -1;
    FILE *b = fopen(dst, "wb"); if (!b) { fclose(a); return -1; }
    char buf[1 << 16]; size_t n; int rc = 0;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) { rc = -1; break; }
    fclose(a); if (fclose(b)) rc = -1;
    return rc;
}
int bb_rename(const char *src, const char *dst) { return rename(src, dst); }
FILE *bb_fopen(const char *path, const char *mode);
FILE *bb_fopen(const char *path, const char *mode) { return fopen(path, mode); }
const char *bb_exe_dir(void) {
    static char dir[4096];
    if (!dir[0]) {
        ssize_t n = readlink("/proc/self/exe", dir, sizeof dir - 1);
        if (n > 0) { dir[n] = 0; char *s = strrchr(dir, '/'); if (s) *s = 0; } else strcpy(dir, ".");
    }
    return dir;
}
struct bb_proc { pid_t pid; int done, code; };
bb_proc *bb_proc_spawn(const char *const *argv, const char *stdout_path) {
    pid_t pid = fork();
    if (pid < 0) return NULL;
    if (pid == 0) {
        if (stdout_path) { int fd = open(stdout_path, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); close(fd); } }
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    bb_proc *p = (bb_proc *)calloc(1, sizeof *p); p->pid = pid;
    return p;
}
int bb_proc_wait(bb_proc *p, int timeout_ms, int *exit_code) {
    double t0 = bb_now();
    for (;;) {
        int st; pid_t r = waitpid(p->pid, &st, WNOHANG);
        if (r == p->pid) { if (exit_code) *exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -1; return 1; }
        if (timeout_ms >= 0 && (bb_now() - t0) * 1000 >= timeout_ms) return 0;
        bb_sleep_ms(10);
    }
}
void bb_proc_kill(bb_proc *p) { if (p) kill(p->pid, SIGKILL); }
void bb_proc_free(bb_proc *p) { free(p); }
#endif

int bb_run(const char *const *argv, const char *stdout_path) {
    bb_proc *p = bb_proc_spawn(argv, stdout_path);
    if (!p) return -1;
    int c = -1; bb_proc_wait(p, -1, &c); bb_proc_free(p);
    return c;
}

int bb_mkdirs(const char *path) {
    char tmp[4096]; snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/' || *p == '\\') { char c = *p; *p = 0; if (!(p - tmp == 2 && tmp[1] == ':')) mkdir1(tmp); *p = c; }
    }
    return mkdir1(tmp);
}
struct rmctx { const char *dir; int rc; };
static void rm_cb(const char *name, int is_dir, void *u) {
    struct rmctx *c = (struct rmctx *)u; char p[4096]; bb_path_join(p, sizeof p, c->dir, name);
    if (is_dir) { if (bb_rmtree(p)) c->rc = -1; } else if (rm1(p, 0)) c->rc = -1;
}
int bb_rmtree(const char *path) {
    if (!bb_is_dir(path)) return bb_file_exists(path) ? rm1(path, 0) : 0;
    struct rmctx c = {path, 0};
    bb_dir_list(path, rm_cb, &c);
    if (rm1(path, 1)) c.rc = -1;
    return c.rc;
}
struct szctx { const char *dir; uint64_t n; };
static void sz_cb(const char *name, int is_dir, void *u) {
    struct szctx *c = (struct szctx *)u; char p[4096]; bb_path_join(p, sizeof p, c->dir, name);
    if (is_dir) c->n += bb_tree_bytes(p); else { int64_t s = bb_file_size(p); if (s > 0) c->n += (uint64_t)s; }
}
uint64_t bb_tree_bytes(const char *dir) {
    if (!bb_is_dir(dir)) { int64_t s = bb_file_size(dir); return s > 0 ? (uint64_t)s : 0; }
    struct szctx c = {dir, 0}; bb_dir_list(dir, sz_cb, &c); return c.n;
}
char *bb_read_file(const char *path, size_t *len) {
    FILE *f = bb_fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    char *b = (char *)malloc((size_t)n + 1);
    size_t got = fread(b, 1, (size_t)n, f); fclose(f);
    b[got] = 0; if (len) *len = got;
    return b;
}
int bb_write_file_atomic(const char *path, const void *data, size_t len) {
    char tmp[4096]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = bb_fopen(tmp, "wb"); if (!f) return -1;
    int ok = fwrite(data, 1, len, f) == len;
    if (fclose(f)) ok = 0;
    if (!ok) return -1;
    return bb_rename(tmp, path);
}
void bb_path_join(char *out, size_t cap, const char *a, const char *b) {
    size_t n = strlen(a);
    if (n && (a[n - 1] == '/' || a[n - 1] == '\\')) snprintf(out, cap, "%s%s", a, b);
    else snprintf(out, cap, "%s%c%s", a, BB_SEP, b);
}
