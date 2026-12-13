/* PRV-R09 — child process for one preparation step (the app-owned interpreter running an unchanged repository script).
 * Windows: CreateProcessW, no console window, explicit inherited-handle list (only the output pipe and NUL), the child
 * in a kill-on-close job object so cancellation ends the whole tree. POSIX (CI fixtures): posix_spawn in its own
 * process group. Output is read line by line; nothing is interpreted here. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "prep_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_MAX_BYTES 4096

typedef struct linebuf { char b[LINE_MAX_BYTES]; size_t n; prep_line_fn fn; void *u; } linebuf;

static void lb_feed(linebuf *lb, const char *d, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        char c = d[i];
        if (c == '\r') continue;
        if (c == '\n' || lb->n == sizeof lb->b - 1) {
            lb->b[lb->n] = 0;
            if (lb->fn) lb->fn(lb->u, lb->b);
            lb->n = 0;
            if (c == '\n') continue;
        }
        lb->b[lb->n++] = c;
    }
}
static void lb_flush(linebuf *lb) {
    if (lb->n) { lb->b[lb->n] = 0; if (lb->fn) lb->fn(lb->u, lb->b); lb->n = 0; }
}

static int name_in(const char *entry, const char *const *names) {
    size_t i;
    if (!names) return 0;
    for (i = 0; names[i]; i++) {
        size_t l = strlen(names[i]);
#ifdef _WIN32
        if (!_strnicmp(entry, names[i], l) && entry[l] == '=') return 1;
#else
        if (!strncmp(entry, names[i], l) && entry[l] == '=') return 1;
#endif
    }
    return 0;
}
/* PRV-R09-D01 B: the child environment is an ALLOW-LIST, never "inherit minus a deny-list": credentials (tokens, cloud
 * keys), proxies, PYTHON* / VIRTUAL_ENV / CONDA*, PATH entries of the user and anything else the user's session carries
 * never reach a preparation step. Production (env_del != NULL): only the names below survive; the caller supplies PATH
 * (system directories only) and every PYTHON* setting. Test seam (env_del == NULL, host interpreter): PATH and the
 * BBPREP_FIXTURE_* switches also survive. This is an environment policy, not OS-level isolation: the step still runs
 * as the user with the user's file-system and network rights; "offline" is enforced by the HF/transformers offline
 * settings and by the service having downloaded every pinned byte beforehand. */
static const char *const k_env_keep[] = { "SYSTEMROOT", "SYSTEMDRIVE", "WINDIR", "TEMP", "TMP", "TMPDIR", "PATHEXT",
                                          "NUMBER_OF_PROCESSORS", "PROCESSOR_ARCHITECTURE", "PROCESSOR_IDENTIFIER", "OS",
                                          "LANG", "LC_ALL", "LC_CTYPE", "TZ", NULL };
static const char *const k_env_keep_test[] = { "PATH", NULL };
static int env_inherit(const char *entry, const char *const *env_del, const char *const *add) {
    if (!entry || entry[0] == '=') return entry != NULL;           /* Windows per-drive cwd entries ("=C:=C:\\x") */
    if (name_in(entry, add) || name_in(entry, env_del)) return 0;  /* replaced by env_add / explicitly removed */
    if (name_in(entry, k_env_keep)) return 1;
    if (!env_del) return name_in(entry, k_env_keep_test) || !strncmp(entry, "BBPREP_FIXTURE_", 15);
    return 0;
}
/* names of env_add entries ("A=b" -> "A") as a NULL-terminated list of owned strings */
static char **add_names(const char *const *env_add) {
    size_t n = 0, i;
    char **o;
    while (env_add && env_add[n]) n++;
    o = (char **)bbf_alloc(sizeof *o * (n + 1));
    if (!o) return NULL;
    for (i = 0; i < n; i++) {
        const char *eq = strchr(env_add[i], '=');
        size_t l = eq ? (size_t)(eq - env_add[i]) : strlen(env_add[i]);
        o[i] = (char *)bbf_alloc(l + 1);
        if (o[i]) { memcpy(o[i], env_add[i], l); o[i][l] = 0; }
    }
    o[n] = NULL;
    return o;
}
static void free_names(char **v) { size_t i; if (!v) return; for (i = 0; v[i]; i++) bbf_free(v[i]); bbf_free(v); }

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

static wchar_t *to_w(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)bbf_alloc(sizeof(wchar_t) * (size_t)n);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { bbf_free(w); w = NULL; }
    return w;
}
static char *from_w(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s;
    if (n <= 0) return NULL;
    s = (char *)bbf_alloc((size_t)n);
    if (s) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}
/* MSVCRT command-line quoting of one argument */
static void quote_arg(char **buf, size_t *len, size_t *cap, const char *a) {
    size_t need = strlen(a) * 2 + 4, i;
    const char *p;
    if (*len + need + 1 > *cap) {
        size_t nc = (*cap + need + 1) * 2;
        char *nb = (char *)bbf_alloc(nc);
        if (!nb) return;
        if (*buf) { memcpy(nb, *buf, *len); bbf_free(*buf); }
        *buf = nb; *cap = nc;
    }
    if (*len) (*buf)[(*len)++] = ' ';
    (*buf)[(*len)++] = '"';
    for (p = a; *p; p++) {
        size_t bs = 0;
        while (*p == '\\') { bs++; p++; }
        if (!*p) { for (i = 0; i < bs * 2; i++) (*buf)[(*len)++] = '\\'; break; }
        if (*p == '"') { for (i = 0; i < bs * 2 + 1; i++) (*buf)[(*len)++] = '\\'; }
        else for (i = 0; i < bs; i++) (*buf)[(*len)++] = '\\';
        (*buf)[(*len)++] = *p;
    }
    (*buf)[(*len)++] = '"';
    (*buf)[*len] = 0;
}
static wchar_t *env_block(const char *const *env_add, const char *const *env_del) {
    wchar_t *cur = GetEnvironmentStringsW(), *p;
    char **an = add_names(env_add);
    size_t cap = 1 << 16, len = 0, i;
    wchar_t *out = (wchar_t *)bbf_alloc(sizeof(wchar_t) * cap);
    if (!out || !an) { if (cur) FreeEnvironmentStringsW(cur); bbf_free(out); free_names(an); return NULL; }
#define PUSHW(ws) do { size_t _l = wcslen(ws) + 1; \
        if (len + _l + 1 > cap) { wchar_t *_n; cap = (len + _l + 1) * 2; _n = (wchar_t *)bbf_alloc(sizeof(wchar_t) * cap); \
            if (!_n) { bbf_free(out); out = NULL; goto fail; } memcpy(_n, out, sizeof(wchar_t) * len); bbf_free(out); out = _n; } \
        memcpy(out + len, ws, sizeof(wchar_t) * _l); len += _l; } while (0)
    for (p = cur; p && *p; p += wcslen(p) + 1) {
        char *s = from_w(p);
        int drop = !s || !env_inherit(s, env_del, (const char *const *)an);
        bbf_free(s);
        if (!drop) PUSHW(p);
    }
    for (i = 0; env_add && env_add[i]; i++) {
        wchar_t *w = to_w(env_add[i]);
        if (!w) continue;
        PUSHW(w);
        bbf_free(w);
    }
    out[len] = 0;
#undef PUSHW
fail:
    if (cur) FreeEnvironmentStringsW(cur);
    free_names(an);
    return out;
}

int prep_proc_run(const char *exe, const char *const *argv, const char *cwd, const char *const *env_add,
                  const char *const *env_del, volatile int *cancel, prep_line_fn on_line, void *user, int *exit_code,
                  bbf_error *err) {
    SECURITY_ATTRIBUTES sa;
    HANDLE rd = NULL, wr = NULL, nul = INVALID_HANDLE_VALUE, job = NULL;
    STARTUPINFOEXW si;
    PROCESS_INFORMATION pi;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jl;
    LPPROC_THREAD_ATTRIBUTE_LIST al = NULL;
    SIZE_T asz = 0;
    HANDLE inh[2];
    char *cmd = NULL;
    size_t clen = 0, ccap = 0, i;
    wchar_t *wexe = NULL, *wcmd = NULL, *wcwd = NULL, *wenv = NULL;
    linebuf lb;
    int rc = BBF_OK, cancelled = 0;
    DWORD code = 1;
    memset(&pi, 0, sizeof pi);
    if (exit_code) *exit_code = -1;
    if (!exe || !argv || !argv[0]) return bbf_err(err, BBF_E_ARG, "prep", "no command");
    for (i = 0; argv[i]; i++) quote_arg(&cmd, &clen, &ccap, argv[i]);
    wexe = to_w(exe); wcmd = cmd ? to_w(cmd) : NULL; wcwd = cwd ? to_w(cwd) : NULL; wenv = env_block(env_add, env_del);
    if (!wexe || !wcmd || (cwd && !wcwd) || !wenv) { rc = bbf_err(err, BBF_E_INTERNAL, "prep", "cannot build the command"); goto out; }
    memset(&sa, 0, sizeof sa); sa.nLength = sizeof sa; sa.bInheritHandle = TRUE;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 16) || !SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0)) {
        rc = bbf_err(err, BBF_E_IO, "prep", "cannot create the output pipe (%lu)", (unsigned long)GetLastError()); goto out;
    }
    nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    if (nul == INVALID_HANDLE_VALUE) { rc = bbf_err(err, BBF_E_IO, "prep", "cannot open NUL"); goto out; }
    InitializeProcThreadAttributeList(NULL, 1, 0, &asz);
    al = (LPPROC_THREAD_ATTRIBUTE_LIST)bbf_alloc(asz);
    inh[0] = wr; inh[1] = nul;
    if (!al || !InitializeProcThreadAttributeList(al, 1, 0, &asz) ||
        !UpdateProcThreadAttribute(al, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inh, sizeof inh, NULL, NULL)) {
        rc = bbf_err(err, BBF_E_INTERNAL, "prep", "cannot restrict inherited handles"); goto out;
    }
    job = CreateJobObjectW(NULL, NULL);
    memset(&jl, 0, sizeof jl);
    jl.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jl, sizeof jl)) {
        rc = bbf_err(err, BBF_E_INTERNAL, "prep", "cannot create the job object"); goto out;
    }
    memset(&si, 0, sizeof si);
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nul; si.StartupInfo.hStdOutput = wr; si.StartupInfo.hStdError = wr;
    si.lpAttributeList = al;
    if (!CreateProcessW(wexe, wcmd, NULL, NULL, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT |
                        EXTENDED_STARTUPINFO_PRESENT, wenv, wcwd, &si.StartupInfo, &pi)) {
        rc = bbf_err(err, BBF_E_UNAVAILABLE, "prep", "cannot start the preparation runtime (%lu)", (unsigned long)GetLastError());
        goto out;
    }
    if (!AssignProcessToJobObject(job, pi.hProcess)) {
        TerminateProcess(pi.hProcess, 1);
        rc = bbf_err(err, BBF_E_INTERNAL, "prep", "cannot contain the preparation process"); goto out;
    }
    ResumeThread(pi.hThread);
    CloseHandle(wr); wr = NULL;
    memset(&lb, 0, sizeof lb); lb.fn = on_line; lb.u = user;
    for (;;) {
        DWORD avail = 0, got = 0;
        char buf[4096];
        if (cancel && *cancel && !cancelled) { cancelled = 1; TerminateJobObject(job, 1); }
        if (PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && avail) {
            if (ReadFile(rd, buf, avail < sizeof buf ? avail : (DWORD)sizeof buf, &got, NULL) && got) lb_feed(&lb, buf, got);
            continue;
        }
        if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) {
            while (ReadFile(rd, buf, sizeof buf, &got, NULL) && got) lb_feed(&lb, buf, got);   /* drain (write end closed) */
            break;
        }
    }
    lb_flush(&lb);
    GetExitCodeProcess(pi.hProcess, &code);
    if (exit_code) *exit_code = (int)code;
    if (cancelled) rc = bbf_err(err, BBF_CANCELLED, "prep", "cancelled");
out:
    if (pi.hThread) CloseHandle(pi.hThread);
    if (pi.hProcess) CloseHandle(pi.hProcess);
    if (job) CloseHandle(job);   /* KILL_ON_JOB_CLOSE: nothing outlives the step */
    if (al) { DeleteProcThreadAttributeList(al); bbf_free(al); }
    if (rd) CloseHandle(rd);
    if (wr) CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    bbf_free(cmd); bbf_free(wexe); bbf_free(wcmd); bbf_free(wcwd); bbf_free(wenv);
    return rc;
}

#else   /* POSIX (CI fixtures) */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;

int prep_proc_run(const char *exe, const char *const *argv, const char *cwd, const char *const *env_add,
                  const char *const *env_del, volatile int *cancel, prep_line_fn on_line, void *user, int *exit_code,
                  bbf_error *err) {
    int fds[2] = { -1, -1 }, rc = BBF_OK, st = 0, cancelled = 0, devnull = -1;
    pid_t pid = -1;
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    char **env = NULL, **an = add_names(env_add);
    size_t n = 0, k = 0, i;
    linebuf lb;
    char *oldcwd = NULL;
    if (exit_code) *exit_code = -1;
    if (!exe || !argv || !argv[0] || !an) { free_names(an); return bbf_err(err, BBF_E_ARG, "prep", "no command"); }
    while (environ && environ[n]) n++;
    for (i = 0; env_add && env_add[i]; i++) n++;
    env = (char **)bbf_alloc(sizeof *env * (n + 1));
    if (!env) { free_names(an); return bbf_err(err, BBF_E_INTERNAL, "prep", "out of memory"); }
    for (i = 0; environ && environ[i]; i++)
        if (env_inherit(environ[i], env_del, (const char *const *)an)) env[k++] = environ[i];
    for (i = 0; env_add && env_add[i]; i++) env[k++] = (char *)env_add[i];
    env[k] = NULL;
    if (pipe(fds) != 0) { rc = bbf_err(err, BBF_E_IO, "prep", "pipe failed"); goto out; }
    devnull = open("/dev/null", O_RDONLY);
    posix_spawn_file_actions_init(&fa);
    posix_spawnattr_init(&at);
    posix_spawn_file_actions_adddup2(&fa, devnull, 0);
    posix_spawn_file_actions_adddup2(&fa, fds[1], 1);
    posix_spawn_file_actions_adddup2(&fa, fds[1], 2);
    posix_spawn_file_actions_addclose(&fa, fds[0]);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&at, 0);
    if (cwd) {   /* posix_spawn has no portable chdir action before POSIX 2024: change around the call (tests only) */
        oldcwd = getcwd(NULL, 0);
        if (chdir(cwd) != 0) { rc = bbf_err(err, BBF_E_IO, "prep", "cannot enter %s", cwd); goto spawned; }
    }
    if (posix_spawn(&pid, exe, &fa, &at, (char *const *)argv, env) != 0) {
        pid = -1;
        rc = bbf_err(err, BBF_E_UNAVAILABLE, "prep", "cannot start the preparation runtime");
    }
    if (oldcwd && chdir(oldcwd) != 0) { /* best effort */ }
spawned:
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    close(fds[1]); fds[1] = -1;
    if (rc != BBF_OK) goto out;
    memset(&lb, 0, sizeof lb); lb.fn = on_line; lb.u = user;
    for (;;) {
        struct pollfd p;
        char buf[4096];
        ssize_t got;
        if (cancel && *cancel && !cancelled) { cancelled = 1; kill(-pid, SIGKILL); }
        p.fd = fds[0]; p.events = POLLIN; p.revents = 0;
        if (poll(&p, 1, 50) > 0) {
            got = read(fds[0], buf, sizeof buf);
            if (got > 0) { lb_feed(&lb, buf, (size_t)got); continue; }
            if (got == 0) break;
            if (errno != EINTR) break;
        }
    }
    lb_flush(&lb);
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) { }
    if (exit_code) *exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    if (cancelled) rc = bbf_err(err, BBF_CANCELLED, "prep", "cancelled");
out:
    if (fds[0] >= 0) close(fds[0]);
    if (fds[1] >= 0) close(fds[1]);
    if (devnull >= 0) close(devnull);
    free(oldcwd);
    bbf_free(env);
    free_names(an);
    return rc;
}
#endif
