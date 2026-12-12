/* PH03-E03 independent acceptance helpers (QA-owned). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "qa_e03_common.h"
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

int qa_pass, qa_fail, qa_known, qa_unexpected_ok;
const char *qa_self;

int qa_done(const char *suite) {
    int bad = qa_fail || qa_unexpected_ok || !qa_pass;
    printf("QA-SUMMARY suite=%s pass=%d fail=%d known_defects=%d unexpected_ok=%d verdict=%s\n", suite, qa_pass, qa_fail,
           qa_known, qa_unexpected_ok, bad ? "FAIL" : "PASS");
    return bad ? 1 : 0;
}

int qa_sha(const char *path, char out[65]) { uint64_t n = 0; out[0] = 0; return bbf_sha256_file(path, out, &n); }

int qa_copy(const char *src, const char *dst) {
    size_t n = 0;
    char *d = fx_read(src, &n);
    int rc;
    if (!d) return BBF_E_IO;
    rc = fx_write(dst, d, n);
    free(d);
    return rc;
}

void qa_jfield(const char *json, const char *key, char *out, size_t cap) {
    char pat[64];
    const char *p, *q;
    out[0] = 0;
    snprintf(pat, sizeof pat, "\"%s\":", key);
    if (!json || !(p = strstr(json, pat))) return;
    p += strlen(pat);
    while (*p == ' ') p++;
    if (*p == '"') { p++; q = strchr(p, '"'); }
    else { q = p; while (*q && *q != ',' && *q != '}') q++; }
    if (!q || (size_t)(q - p) >= cap) return;
    memcpy(out, p, (size_t)(q - p));
    out[q - p] = 0;
}

/* ------------------------------------------------------------------ snapshot */
typedef struct sbuf { char **v; int n, cap; } sbuf;
static void sb_add(sbuf *s, const char *line) {
    if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 64; s->v = (char **)realloc(s->v, (size_t)s->cap * sizeof *s->v); }
    s->v[s->n] = (char *)malloc(strlen(line) + 1);
    strcpy(s->v[s->n++], line);
}
static int cmpstr(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void walk(sbuf *s, const char *root, const char *rel) {
    char dir[1200];
    snprintf(dir, sizeof dir, "%s%s%s", root, rel[0] ? "/" : "", rel);
#if defined(_WIN32)
    {
        wchar_t w[1300];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        char pat[1300];
        snprintf(pat, sizeof pat, "%s/*", dir);
        MultiByteToWideChar(CP_UTF8, 0, pat, -1, w, 1300);
        h = FindFirstFileW(w, &fd);
        if (h == INVALID_HANDLE_VALUE) return;
        do {
            char name[600], r2[1200], full[1300], line[1700], hx[65];
            ULARGE_INTEGER sz, mt;
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name, NULL, NULL);
            snprintf(r2, sizeof r2, "%s%s%s", rel, rel[0] ? "/" : "", name);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                snprintf(line, sizeof line, "%s/|dir", r2);
                sb_add(s, line);
                walk(s, root, r2);
                continue;
            }
            sz.LowPart = fd.nFileSizeLow; sz.HighPart = fd.nFileSizeHigh;
            mt.LowPart = fd.ftLastWriteTime.dwLowDateTime; mt.HighPart = fd.ftLastWriteTime.dwHighDateTime;
            snprintf(full, sizeof full, "%s/%s", dir, name);
            if (qa_sha(full, hx) != BBF_OK) strcpy(hx, "unreadable");
            snprintf(line, sizeof line, "%s|%llu|%llu|%s", r2, (unsigned long long)sz.QuadPart, (unsigned long long)mt.QuadPart, hx);
            sb_add(s, line);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
#else
    {
        DIR *d = opendir(dir);
        struct dirent *e;
        if (!d) return;
        while ((e = readdir(d))) {
            char r2[1200], full[1300], line[1700], hx[65];
            struct stat st;
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            snprintf(r2, sizeof r2, "%s%s%s", rel, rel[0] ? "/" : "", e->d_name);
            snprintf(full, sizeof full, "%s/%s", dir, e->d_name);
            if (lstat(full, &st) != 0) continue;
            if (S_ISDIR(st.st_mode)) { snprintf(line, sizeof line, "%s/|dir", r2); sb_add(s, line); walk(s, root, r2); continue; }
            if (qa_sha(full, hx) != BBF_OK) strcpy(hx, "unreadable");
            snprintf(line, sizeof line, "%s|%llu|%lld.%09ld|%s", r2, (unsigned long long)st.st_size, (long long)st.st_mtim.tv_sec,
                     (long)st.st_mtim.tv_nsec, hx);
            sb_add(s, line);
        }
        closedir(d);
    }
#endif
}

char *qa_snapshot(const char *root) {
    sbuf s = { NULL, 0, 0 };
    size_t len = 1;
    int i;
    char *out;
    walk(&s, root, "");
    if (s.n) qsort(s.v, (size_t)s.n, sizeof *s.v, cmpstr);
    for (i = 0; i < s.n; i++) len += strlen(s.v[i]) + 1;
    out = (char *)malloc(len);
    out[0] = 0;
    for (i = 0; i < s.n; i++) { strcat(out, s.v[i]); strcat(out, "\n"); free(s.v[i]); }
    free(s.v);
    return out;
}

/* ------------------------------------------------------------------ child processes */
qa_child qa_spawn(const char *a1, const char *a2, const char *a3, const char *a4) {
    qa_child c;
    memset(&c, 0, sizeof c);
#if defined(_WIN32)
    {
        char cmd[4096];
        wchar_t wcmd[4096];
        STARTUPINFOW si;
        PROCESS_INFORMATION pi;
        snprintf(cmd, sizeof cmd, "\"%s\" %s \"%s\" \"%s\" \"%s\"", qa_self, a1, a2 ? a2 : "", a3 ? a3 : "", a4 ? a4 : "");
        MultiByteToWideChar(CP_UTF8, 0, cmd, -1, wcmd, 4096);
        memset(&si, 0, sizeof si);
        si.cb = sizeof si;
        if (CreateProcessW(NULL, wcmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { CloseHandle(pi.hThread); c.h = pi.hProcess; c.ok = 1; }
    }
#else
    {
        pid_t p = fork();
        if (p == 0) {
            char *av[6];
            av[0] = (char *)qa_self; av[1] = (char *)a1; av[2] = (char *)(a2 ? a2 : ""); av[3] = (char *)(a3 ? a3 : "");
            av[4] = (char *)(a4 ? a4 : ""); av[5] = NULL;
            execv(qa_self, av);
            _exit(127);
        }
        c.pid = (long)p;
        c.ok = p > 0;
    }
#endif
    return c;
}

int qa_wait(qa_child *c, int timeout_ms) {
#if defined(_WIN32)
    DWORD code = 99;
    if (!c->ok) return -1;
    if (WaitForSingleObject((HANDLE)c->h, (DWORD)timeout_ms) != WAIT_OBJECT_0) { TerminateProcess((HANDLE)c->h, 98); WaitForSingleObject((HANDLE)c->h, 5000); }
    GetExitCodeProcess((HANDLE)c->h, &code);
    CloseHandle((HANDLE)c->h);
    c->ok = 0;
    return (int)code;
#else
    int st = 0;
    (void)timeout_ms;
    if (!c->ok) return -1;
    waitpid((pid_t)c->pid, &st, 0);
    c->ok = 0;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
}

int qa_hold_noshare(const char *path, const char *ready, int ms) {
#if defined(_WIN32)
    wchar_t w[1300];
    HANDLE h;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1300);
    /* like a foreign tool (an SQLite browser, an antivirus scan) holding the file without FILE_SHARE_DELETE: renames fail */
    h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 3;
    fx_write(ready, "ready", 5);
    Sleep((DWORD)ms);
    CloseHandle(h);
    return 0;
#else
    (void)path; (void)ready; (void)ms;
    return 4;   /* POSIX has no mandatory sharing modes: Windows-only scenario */
#endif
}
