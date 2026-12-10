#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb3d_proc.h"
#include "bb3d_sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#endif

#ifdef _WIN32
static void append_quoted(char *cmd, size_t cap, const char *arg) {
    /* CommandLineToArgvW-compatible quoting */
    size_t n = strlen(cmd); const char *p; int bs = 0;
    if (n + 3 >= cap) return;
    if (n) cmd[n++] = ' ';
    cmd[n++] = '"';
    for (p = arg; *p && n + 4 < cap; p++) {
        if (*p == '\\') { bs++; cmd[n++] = '\\'; continue; }
        if (*p == '"') { int i; for (i = 0; i < bs + 1 && n + 2 < cap; i++) cmd[n++] = '\\'; }
        bs = 0; cmd[n++] = *p;
    }
    { int i; for (i = 0; i < bs && n + 2 < cap; i++) cmd[n++] = '\\'; }
    cmd[n++] = '"'; cmd[n] = 0;
}
static HANDLE open_inherit(const char *path, int write) {   /* PH05-M02 F1: UTF-8 path -> CreateFileW */
    SECURITY_ATTRIBUTES sa; wchar_t *wp = bb3d_utf8_to_wide(path); HANDLE h;
    if (!wp) return INVALID_HANDLE_VALUE;
    sa.nLength = sizeof sa; sa.lpSecurityDescriptor = NULL; sa.bInheritHandle = TRUE;
    h = CreateFileW(wp, write ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, write ? CREATE_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wp);
    return h;
}
int bb3d_proc_run(const char *const *argv, const char *cwd, const char *in, const char *out, const char *errf, int timeout_ms, bb3d_proc_result *r) {
    char cmd[8192] = ""; STARTUPINFOW si; PROCESS_INFORMATION pi; HANDLE hin = NULL, hout = NULL, herr = NULL, nul = NULL; DWORD code = 1, w; double t0;
    int i, ok; wchar_t *wexe, *wcmd, *wcwd = NULL;
    memset(r, 0, sizeof *r); r->exit_code = -1;
    for (i = 0; argv[i]; i++) append_quoted(cmd, sizeof cmd, argv[i]);
    memset(&si, 0, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES;
    nul = open_inherit("NUL", 0);
    hin = in ? open_inherit(in, 0) : nul; hout = out ? open_inherit(out, 1) : NULL; herr = errf ? open_inherit(errf, 1) : NULL;
    si.hStdInput = hin; si.hStdOutput = hout ? hout : GetStdHandle(STD_OUTPUT_HANDLE); si.hStdError = herr ? herr : GetStdHandle(STD_ERROR_HANDLE);
    t0 = bb3d_now_ms();
    /* PH05-M02 F1: UTF-8 executable, command line and working directory -> CreateProcessW */
    wexe = bb3d_utf8_to_wide(argv[0]); wcmd = bb3d_utf8_to_wide(cmd); if (cwd) wcwd = bb3d_utf8_to_wide(cwd);
    ok = wexe && wcmd && (!cwd || wcwd) && CreateProcessW(wexe, wcmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, wcwd, &si, &pi);
    free(wexe); free(wcmd); free(wcwd);
    if (!ok) {
        if (hin && hin != nul) CloseHandle(hin); if (hout) CloseHandle(hout); if (herr) CloseHandle(herr); if (nul) CloseHandle(nul);
        return -1;
    }
    r->started = 1;
    w = WaitForSingleObject(pi.hProcess, timeout_ms > 0 ? (DWORD)timeout_ms : INFINITE);
    if (w == WAIT_TIMEOUT) { TerminateProcess(pi.hProcess, 124); WaitForSingleObject(pi.hProcess, 5000); r->timed_out = 1; }
    GetExitCodeProcess(pi.hProcess, &code);
    r->elapsed_ms = bb3d_now_ms() - t0; r->exit_code = (int)code;
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    if (hin && hin != nul) CloseHandle(hin); if (hout) CloseHandle(hout); if (herr) CloseHandle(herr); if (nul) CloseHandle(nul);
    return 0;
}
#else
int bb3d_proc_run(const char *const *argv, const char *cwd, const char *in, const char *out, const char *errf, int timeout_ms, bb3d_proc_result *r) {
    pid_t pid; int st = 0; double t0;
    memset(r, 0, sizeof *r); r->exit_code = -1;
    t0 = bb3d_now_ms();
    pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int fd;
        if (cwd && chdir(cwd)) _exit(127);
        fd = open(in ? in : "/dev/null", O_RDONLY); if (fd >= 0) { dup2(fd, 0); close(fd); }
        if (out) { fd = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (fd >= 0) { dup2(fd, 1); close(fd); } }
        if (errf) { fd = open(errf, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (fd >= 0) { dup2(fd, 2); close(fd); } }
        execv(argv[0], (char *const *)argv);
        _exit(127);
    }
    r->started = 1;
    for (;;) {
        pid_t w = waitpid(pid, &st, WNOHANG);
        if (w == pid) break;
        if (w < 0) { st = 0; break; }
        if (timeout_ms > 0 && bb3d_now_ms() - t0 > timeout_ms) { kill(pid, SIGKILL); waitpid(pid, &st, 0); r->timed_out = 1; break; }
        { struct timespec ts = {0, 2000000}; nanosleep(&ts, NULL); }
    }
    r->elapsed_ms = bb3d_now_ms() - t0;
    r->exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    return 0;
}
#endif
