/* Versioned activation record, cross-process lock, process spawn/restart (PH02-CR-002 D-08). Owner: A-CORE.
 * Policy (when to stage, what to restore) is D's; this file only keeps the record durable and the launcher honest. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#include "bbf/bbf_activation.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include "bbf_platform_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#endif

#define ACT_PATH_MAX 1024

const char *bbf_activation_event_name(int ev) {
    static const char *n[] = { "none", "installed", "pending", "trial", "confirmed", "rolled_back", "recovered" };
    return (ev >= 0 && ev <= BBF_ACT_RECOVERED) ? n[ev] : "unknown";
}
static int event_of(const char *s) {
    int i;
    for (i = 0; i <= BBF_ACT_RECOVERED; i++) if (!strcmp(s, bbf_activation_event_name(i))) return i;
    return -1;
}

static void sleep_ms(int ms) {
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}

#if defined(_WIN32)
static wchar_t *aw8(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); w = NULL; }
    return w;
}
#endif

/* ------------------------------------------------------------------ cross-process lock */
typedef struct act_lock {
#if defined(_WIN32)
    HANDLE h;
#else
    int fd;
#endif
} act_lock;

static int root_ok(const char *app_root, bbf_error *err) {
    int rc, l;
    if (!app_root || !*app_root) return bbf_err(err, BBF_E_ARG, "activation", "no app root");
    if (strlen(app_root) > ACT_PATH_MAX - 128) return bbf_err(err, BBF_E_ARG, "activation", "app root too long");
    if ((rc = bbf_path_is_local(app_root, err)) != BBF_OK) return rc;
    l = bbf_path_is_link(app_root);
    if (l != 0) return bbf_err(err, l == BBF_E_NOT_FOUND ? BBF_E_NOT_FOUND : BBF_E_FORBIDDEN, "activation",
                               "app root missing or a link: refused");
    return BBF_OK;
}

static int lock_take(const char *app_root, act_lock *lk, bbf_error *err) {
    char p[ACT_PATH_MAX];
    double until = bbf_now() + 5.0;
    if (bbf_path_join(p, sizeof p, app_root, "activation.lock") != BBF_OK) return bbf_err(err, BBF_E_ARG, "activation", "path");
    if (bbf_path_is_link(p) == 1) return bbf_err(err, BBF_E_FORBIDDEN, "activation", "lock file is a link: refused");
#if defined(_WIN32)
    {
        wchar_t *w = bbf__wpath(p);
        if (!w) return bbf_err(err, BBF_E_ARG, "activation", "path");
        for (;;) {
            lk->h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
            if (lk->h != INVALID_HANDLE_VALUE) break;
            if (GetLastError() != ERROR_SHARING_VIOLATION || bbf_now() > until) {
                DWORD e = GetLastError();
                free(w);
                return bbf_err(err, e == ERROR_SHARING_VIOLATION ? BBF_E_BUSY : BBF_E_IO, "activation", "activation lock unavailable (%lu)", (unsigned long)e);
            }
            sleep_ms(20);
        }
        free(w);
    }
#else
    lk->fd = open(p, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (lk->fd < 0) return bbf_err(err, BBF_E_IO, "activation", "cannot open lock file");
    while (flock(lk->fd, LOCK_EX | LOCK_NB) != 0) {
        if (bbf_now() > until) { close(lk->fd); return bbf_err(err, BBF_E_BUSY, "activation", "activation lock busy"); }
        sleep_ms(20);
    }
#endif
    return BBF_OK;
}
static void lock_drop(act_lock *lk) {
#if defined(_WIN32)
    CloseHandle(lk->h);
#else
    flock(lk->fd, LOCK_UN);
    close(lk->fd);
#endif
}

/* ------------------------------------------------------------------ record (de)serialisation: a strict flat JSON */
static void act_init(bbf_activation *a) {
    memset(a, 0, sizeof *a);
    a->abi = 1;
    a->size = (uint32_t)sizeof *a;
    a->max_attempts = BBF_ACTIVATION_DEFAULT_ATTEMPTS;
}
static int ver_ok_or_empty(const char *v) { return !v[0] || bbf_version_package_valid(v); }

typedef struct jp { const char *p; } jp;
static void ws(jp *j) { while (*j->p == ' ' || *j->p == '\n' || *j->p == '\r' || *j->p == '\t') j->p++; }
static int jstr(jp *j, char *out, size_t cap) {
    size_t n = 0;
    ws(j);
    if (*j->p != '"') return 0;
    j->p++;
    while (*j->p && *j->p != '"') {
        unsigned char c = (unsigned char)*j->p;
        if (c < 0x20 || c == '\\' || n + 1 >= cap) return 0;   /* no escapes in our own record */
        out[n++] = (char)c;
        j->p++;
    }
    if (*j->p != '"') return 0;
    j->p++;
    out[n] = 0;
    return 1;
}
static int jint(jp *j, int64_t *v) {
    int64_t r = 0;
    int neg = 0, d = 0;
    ws(j);
    if (*j->p == '-') { neg = 1; j->p++; }
    while (*j->p >= '0' && *j->p <= '9') {
        if (r > 900000000000000000LL) return 0;
        r = r * 10 + (*j->p - '0');
        j->p++;
        d++;
    }
    if (!d) return 0;
    *v = neg ? -r : r;
    return 1;
}
static int act_parse(const char *s, bbf_activation *a) {
    jp j;
    char key[32], sv[64];
    int64_t iv;
    int seen_schema = 0;
    unsigned seen = 0;                                    /* F-28: one bit per known key; a repeat is malformed */
    static const char *const keys[] = { "schema", "current", "pending", "previous", "rolled_back_from", "attempts",
                                        "max_attempts", "last_event", "updated_ms", "failed" };
    act_init(a);
    j.p = s;
    ws(&j);
    if (*j.p++ != '{') return 0;
    for (;;) {
        ws(&j);
        if (*j.p == '}') { j.p++; break; }
        if (!jstr(&j, key, sizeof key)) return 0;
        {
            unsigned k;
            for (k = 0; k < sizeof keys / sizeof *keys; k++)
                if (!strcmp(key, keys[k])) break;
            if (k == sizeof keys / sizeof *keys) return 0;     /* unknown key */
            if (seen & (1u << k)) return 0;                    /* duplicate key: no last-key-wins */
            seen |= 1u << k;
        }
        ws(&j);
        if (*j.p++ != ':') return 0;
        if (!strcmp(key, "failed")) {
            ws(&j);
            if (*j.p++ != '[') return 0;
            ws(&j);
            if (*j.p == ']') j.p++;
            else for (;;) {
                if (a->failed_count >= BBF_ACTIVATION_MAX_FAILED || !jstr(&j, a->failed[a->failed_count], 64)) return 0;
                if (!bbf_version_package_valid(a->failed[a->failed_count])) return 0;
                {
                    int q;
                    for (q = 0; q < a->failed_count; q++) if (!strcmp(a->failed[q], a->failed[a->failed_count])) return 0;
                }
                a->failed_count++;
                ws(&j);
                if (*j.p == ',') { j.p++; continue; }
                if (*j.p++ != ']') return 0;
                break;
            }
        } else if (!strcmp(key, "current") || !strcmp(key, "pending") || !strcmp(key, "previous") ||
                   !strcmp(key, "rolled_back_from") || !strcmp(key, "last_event")) {
            if (!jstr(&j, sv, sizeof sv)) return 0;
            if (!strcmp(key, "last_event")) { if ((a->last_event = event_of(sv)) < 0) return 0; }
            else {
                if (!ver_ok_or_empty(sv)) return 0;
                bbf_strlcpy(!strcmp(key, "current") ? a->current : !strcmp(key, "pending") ? a->pending :
                            !strcmp(key, "previous") ? a->previous : a->rolled_back_from, sv, 64);
            }
        } else if (!strcmp(key, "schema") || !strcmp(key, "attempts") || !strcmp(key, "max_attempts") || !strcmp(key, "updated_ms")) {
            if (!jint(&j, &iv)) return 0;
            if (!strcmp(key, "schema")) { if (iv != 1) return 0; seen_schema = 1; }
            else if (!strcmp(key, "attempts")) { if (iv < 0 || iv > 100) return 0; a->attempts = (int)iv; }
            else if (!strcmp(key, "max_attempts")) { if (iv < 1 || iv > BBF_ACTIVATION_MAX_ATTEMPTS) return 0; a->max_attempts = (int)iv; }
            else a->updated_ms = iv;
        } else return 0;                                      /* unknown key: fail closed */
        ws(&j);
        if (*j.p == ',') { j.p++; continue; }
        if (*j.p == '}') { j.p++; break; }
        return 0;
    }
    ws(&j);
    if (*j.p) return 0;
    return seen_schema && a->current[0];
}

static int act_load(const char *app_root, bbf_activation *a, bbf_error *err) {
    char p[ACT_PATH_MAX], *data = NULL;
    size_t len = 0;
    int rc;
    bbf_path_join(p, sizeof p, app_root, "activation.json");
    if (bbf_path_is_link(p) == 1) return bbf_err(err, BBF_E_FORBIDDEN, "activation", "activation record is a link: refused");
    if (!bbf_exists(p)) return bbf_err(err, BBF_E_NOT_FOUND, "activation", "no activation record");
    rc = bbf_read_file(p, &data, &len);
    if (rc != BBF_OK) return bbf_err(err, rc, "activation", "cannot read activation record");
    if (len > 64 * 1024 || strlen(data) != len || !act_parse(data, a)) {
        bbf_free(data);
        return bbf_err(err, BBF_E_FORMAT, "activation", "activation record is malformed: refusing to select a version");
    }
    bbf_free(data);
    return BBF_OK;
}

static int act_save(const char *app_root, bbf_activation *a, bbf_error *err) {
    char p[ACT_PATH_MAX], buf[2048];
    int n, i, rc;
    a->updated_ms = bbf_unix_ms();
    n = snprintf(buf, sizeof buf,
                 "{\n  \"schema\": 1,\n  \"current\": \"%s\",\n  \"pending\": \"%s\",\n  \"previous\": \"%s\",\n"
                 "  \"rolled_back_from\": \"%s\",\n  \"attempts\": %d,\n  \"max_attempts\": %d,\n  \"last_event\": \"%s\",\n"
                 "  \"updated_ms\": %lld,\n  \"failed\": [",
                 a->current, a->pending, a->previous, a->rolled_back_from, a->attempts, a->max_attempts,
                 bbf_activation_event_name(a->last_event), (long long)a->updated_ms);
    for (i = 0; i < a->failed_count && n > 0 && (size_t)n < sizeof buf; i++)
        n += snprintf(buf + n, sizeof buf - (size_t)n, "%s\"%s\"", i ? ", " : "", a->failed[i]);
    if (n > 0 && (size_t)n < sizeof buf) n += snprintf(buf + n, sizeof buf - (size_t)n, "]\n}\n");
    if (n <= 0 || (size_t)n >= sizeof buf) return bbf_err(err, BBF_E_INTERNAL, "activation", "record too large");
    bbf_path_join(p, sizeof p, app_root, "activation.json");
    rc = bbf_write_file_atomic(p, buf, (size_t)n);
    if (rc != BBF_OK) return bbf_err(err, rc, "activation", "cannot write activation record");
    return BBF_OK;
}

static int is_failed(const bbf_activation *a, const char *v) {
    int i;
    for (i = 0; i < a->failed_count; i++) if (bbf_version_identical(a->failed[i], v)) return 1;
    return 0;
}
static void add_failed(bbf_activation *a, const char *v) {
    if (is_failed(a, v)) return;
    if (a->failed_count == BBF_ACTIVATION_MAX_FAILED) {
        memmove(a->failed[0], a->failed[1], sizeof a->failed[0] * (BBF_ACTIVATION_MAX_FAILED - 1));
        a->failed_count--;
    }
    bbf_strlcpy(a->failed[a->failed_count++], v, 64);
}
static void rollback_pending(bbf_activation *a) {
    add_failed(a, a->pending);
    bbf_strlcpy(a->rolled_back_from, a->pending, sizeof a->rolled_back_from);
    a->pending[0] = 0;
    a->attempts = 0;
    a->last_event = BBF_ACT_ROLLED_BACK;
}

int bbf_activation_entry_path(const char *app_root, const char *version, char *out, size_t cap, bbf_error *err) {
    char vers[ACT_PATH_MAX], vdir[ACT_PATH_MAX], entry[ACT_PATH_MAX];
    bbf_file *f = NULL;
    int rc, l;
    if (out && cap) out[0] = 0;
    if (!out || !cap) return bbf_err(err, BBF_E_ARG, "activation", "no output buffer");
    if ((rc = root_ok(app_root, err)) != BBF_OK) return rc;
    if (!version || !bbf_version_package_valid(version)) return bbf_err(err, BBF_E_ARG, "activation", "invalid version");
    bbf_path_join(vers, sizeof vers, app_root, "versions");
    bbf_path_join(vdir, sizeof vdir, vers, version);
    bbf_path_join(entry, sizeof entry, vdir, BBF_ACTIVATION_ENTRY);
    if ((l = bbf_path_is_link(vers)) != 0 || (l = bbf_path_is_link(vdir)) != 0 || (l = bbf_path_is_link(entry)) != 0)
        return bbf_err(err, l == BBF_E_NOT_FOUND ? BBF_E_NOT_FOUND : BBF_E_FORBIDDEN, "activation",
                       "version %s: entry missing, or a link in versions/<version>/entry: refused", version);
    if ((rc = bbf_file_open(entry, BBF_FILE_READ, 0, &f, err)) != BBF_OK) return rc;
    bbf_file_close(f);
    if (strlen(entry) >= cap) return bbf_err(err, BBF_E_ARG, "activation", "buffer too small");
    strcpy(out, entry);
    return BBF_OK;
}

static int entry_ok(const char *app_root, const char *v) {
    char p[ACT_PATH_MAX];
    return v[0] && bbf_activation_entry_path(app_root, v, p, sizeof p, NULL) == BBF_OK;
}

int bbf_activation_read(const char *app_root, bbf_activation *out, bbf_error *err) {
    bbf_activation a;
    int rc;
    if (!out || out->abi != 1 || out->size < (uint32_t)sizeof(bbf_activation)) return bbf_err(err, BBF_E_INCOMPATIBLE, "activation", "bbf_activation abi/size");
    if ((rc = root_ok(app_root, err)) != BBF_OK) return rc;
    if ((rc = act_load(app_root, &a, err)) != BBF_OK) return rc;
    *out = a;
    return BBF_OK;
}

#define WITH_LOCK(body)                                                     \
    act_lock lk;                                                            \
    bbf_activation a;                                                       \
    int rc;                                                                 \
    if ((rc = root_ok(app_root, err)) != BBF_OK) return rc;                 \
    if ((rc = lock_take(app_root, &lk, err)) != BBF_OK) return rc;          \
    body                                                                    \
    lock_drop(&lk);                                                         \
    return rc;

int bbf_activation_init(const char *app_root, const char *version, bbf_error *err) {
    WITH_LOCK(
        if (!version || !bbf_version_package_valid(version)) rc = bbf_err(err, BBF_E_ARG, "activation", "invalid version");
        else if ((rc = act_load(app_root, &a, err)) == BBF_OK)
            rc = bbf_version_identical(a.current, version) ? BBF_OK : bbf_err(err, BBF_E_CONFLICT, "activation", "already initialised with %s", a.current);
        else if (rc == BBF_E_NOT_FOUND) {
            char ep[ACT_PATH_MAX];
            if ((rc = bbf_activation_entry_path(app_root, version, ep, sizeof ep, err)) == BBF_OK) {
                act_init(&a);
                bbf_strlcpy(a.current, version, sizeof a.current);
                a.last_event = BBF_ACT_INSTALLED;
                rc = act_save(app_root, &a, err);
            }
        }
    )
}

int bbf_activation_set_pending(const char *app_root, const char *version, int max_attempts, bbf_error *err) {
    WITH_LOCK(
        char ep[ACT_PATH_MAX];
        if (!version || !bbf_version_package_valid(version)) rc = bbf_err(err, BBF_E_ARG, "activation", "invalid version");
        else if (max_attempts < 0 || max_attempts > BBF_ACTIVATION_MAX_ATTEMPTS) rc = bbf_err(err, BBF_E_ARG, "activation", "max_attempts out of range");
        else if ((rc = act_load(app_root, &a, err)) != BBF_OK) {}
        else if (bbf_version_identical(a.current, version)) rc = bbf_err(err, BBF_E_CONFLICT, "activation", "%s is already current", version);
        else if (is_failed(&a, version)) rc = bbf_err(err, BBF_E_CONFLICT, "activation", "%s failed before: never retried automatically", version);
        else if (a.pending[0] && !bbf_version_identical(a.pending, version)) rc = bbf_err(err, BBF_E_STATE, "activation", "%s is already pending", a.pending);
        else if ((rc = bbf_activation_entry_path(app_root, version, ep, sizeof ep, err)) == BBF_OK) {
            bbf_strlcpy(a.pending, version, sizeof a.pending);
            a.attempts = 0;
            a.max_attempts = max_attempts ? max_attempts : BBF_ACTIVATION_DEFAULT_ATTEMPTS;
            a.last_event = BBF_ACT_PENDING;
            rc = act_save(app_root, &a, err);
        }
    )
}

int bbf_activation_select(const char *app_root, char *version, size_t cap, int *trial, bbf_error *err) {
    if (version && cap) version[0] = 0;
    if (trial) *trial = 0;
    if (!version || cap < 64) return bbf_err(err, BBF_E_ARG, "activation", "version buffer");
    {
        WITH_LOCK(
            if ((rc = act_load(app_root, &a, err)) == BBF_OK) {
                int dirty = 0;
                if (a.pending[0]) {
                    if (a.attempts >= a.max_attempts || !entry_ok(app_root, a.pending)) { rollback_pending(&a); dirty = 1; }
                    else {
                        a.attempts++;
                        a.last_event = BBF_ACT_TRIAL;
                        if ((rc = act_save(app_root, &a, err)) == BBF_OK) {   /* counted BEFORE the launch */
                            bbf_strlcpy(version, a.pending, cap);
                            if (trial) *trial = 1;
                        }
                        lock_drop(&lk);
                        return rc;
                    }
                }
                if (entry_ok(app_root, a.current)) {
                    bbf_strlcpy(version, a.current, cap);
                    rc = dirty ? act_save(app_root, &a, err) : BBF_OK;
                } else if (a.previous[0] && entry_ok(app_root, a.previous)) {
                    bbf_strlcpy(a.rolled_back_from, a.current, sizeof a.rolled_back_from);
                    bbf_strlcpy(a.current, a.previous, sizeof a.current);
                    a.previous[0] = 0;
                    a.last_event = BBF_ACT_RECOVERED;
                    if ((rc = act_save(app_root, &a, err)) == BBF_OK) bbf_strlcpy(version, a.current, cap);
                } else {
                    if (dirty) act_save(app_root, &a, NULL);
                    rc = bbf_err(err, BBF_E_NOT_FOUND, "activation", "no usable version (current %s)", a.current);
                }
            }
        )
    }
}

int bbf_activation_confirm(const char *app_root, const char *version, bbf_error *err) {
    WITH_LOCK(
        if (!version || !bbf_version_package_valid(version)) rc = bbf_err(err, BBF_E_ARG, "activation", "invalid version");
        else if ((rc = act_load(app_root, &a, err)) != BBF_OK) {}
        else if (!a.pending[0] && bbf_version_identical(a.current, version)) rc = BBF_OK;
        else if (!a.pending[0] || !bbf_version_identical(a.pending, version))
            rc = bbf_err(err, BBF_E_STATE, "activation", "%s is not the pending trial", version);
        else if (a.attempts == 0) rc = bbf_err(err, BBF_E_STATE, "activation", "%s was never started as a trial", version);
        else {
            bbf_strlcpy(a.previous, a.current, sizeof a.previous);
            bbf_strlcpy(a.current, a.pending, sizeof a.current);
            a.pending[0] = 0;
            a.attempts = 0;
            a.last_event = BBF_ACT_CONFIRMED;
            rc = act_save(app_root, &a, err);
        }
    )
}

int bbf_activation_fail(const char *app_root, const char *version, const char *reason, bbf_error *err) {
    WITH_LOCK(
        if (!version || !bbf_version_package_valid(version)) rc = bbf_err(err, BBF_E_ARG, "activation", "invalid version");
        else if ((rc = act_load(app_root, &a, err)) != BBF_OK) {}
        else if (!a.pending[0] || !bbf_version_identical(a.pending, version))
            rc = bbf_err(err, BBF_E_STATE, "activation", "%s is not the pending trial", version);
        else {
            rollback_pending(&a);
            rc = act_save(app_root, &a, err);
            bbf_log(BBF_LOG_WARN, "activation", "trial %s failed (%s): rolled back to %s", version, reason ? reason : "unspecified", a.current);
        }
    )
}

int bbf_activation_recover_previous(const char *app_root, bbf_error *err) {
    WITH_LOCK(
        if ((rc = act_load(app_root, &a, err)) != BBF_OK) {}
        else if (a.pending[0]) rc = bbf_err(err, BBF_E_STATE, "activation", "a trial is pending");
        else if (!a.previous[0] || !entry_ok(app_root, a.previous)) rc = bbf_err(err, BBF_E_NOT_FOUND, "activation", "no usable previous version");
        else {
            bbf_strlcpy(a.rolled_back_from, a.current, sizeof a.rolled_back_from);
            bbf_strlcpy(a.current, a.previous, sizeof a.current);
            a.previous[0] = 0;
            a.last_event = BBF_ACT_RECOVERED;
            rc = act_save(app_root, &a, err);
        }
    )
}

/* ------------------------------------------------------------------ processes */
uint32_t bbf_process_id(void) {
#if defined(_WIN32)
    return (uint32_t)GetCurrentProcessId();
#else
    return (uint32_t)getpid();
#endif
}

static int exe_ok(const char *exe, bbf_error *err) {
    int rc;
    if (!exe || !*exe) return bbf_err(err, BBF_E_ARG, "process", "no executable");
#if defined(_WIN32)
    if (!((exe[0] && exe[1] == ':' && (exe[2] == '\\' || exe[2] == '/')))) return bbf_err(err, BBF_E_ARG, "process", "executable path must be absolute");
#else
    if (exe[0] != '/') return bbf_err(err, BBF_E_ARG, "process", "executable path must be absolute");
#endif
    if ((rc = bbf_path_is_local(exe, err)) != BBF_OK) return rc;
    if (bbf_path_is_link(exe) != 0) return bbf_err(err, BBF_E_FORBIDDEN, "process", "executable missing or a link: refused");
    return BBF_OK;
}

#if defined(_WIN32)
/* CommandLineToArgvW-compatible quoting */
static int append_arg(wchar_t **cl, size_t *len, size_t *cap, const char *a8) {
    wchar_t *a = aw8(a8);
    size_t i, need, bs = 0;
    if (!a) return 0;
    need = *len + wcslen(a) * 2 + 4;
    if (need > *cap) {
        wchar_t *n = (wchar_t *)realloc(*cl, sizeof(wchar_t) * (need * 2));
        if (!n) { free(a); return 0; }
        *cl = n;
        *cap = need * 2;
    }
    if (*len) (*cl)[(*len)++] = L' ';
    (*cl)[(*len)++] = L'"';
    for (i = 0; a[i]; i++) {
        if (a[i] == L'\\') { bs++; (*cl)[(*len)++] = L'\\'; continue; }
        if (a[i] == L'"') { size_t k; for (k = 0; k < bs + 1; k++) (*cl)[(*len)++] = L'\\'; }
        bs = 0;
        (*cl)[(*len)++] = a[i];
    }
    { size_t k; for (k = 0; k < bs; k++) (*cl)[(*len)++] = L'\\'; }
    (*cl)[(*len)++] = L'"';
    (*cl)[*len] = 0;
    free(a);
    return 1;
}
#endif

int bbf_process_spawn(const char *exe, const char *const *args, int nargs, int wait_ms, int *exit_code, bbf_error *err) {
    int rc, i;
    if (exit_code) *exit_code = -1;
    if ((rc = exe_ok(exe, err)) != BBF_OK) return rc;
    if (nargs < 0 || (nargs > 0 && !args) || nargs > 64) return bbf_err(err, BBF_E_ARG, "process", "bad arguments");
#if defined(_WIN32)
    {
        wchar_t *cl = NULL, *wexe = aw8(exe);
        size_t len = 0, cap = 0;
        STARTUPINFOW si;
        PROCESS_INFORMATION pi;
        if (!wexe || !append_arg(&cl, &len, &cap, exe)) { free(wexe); free(cl); return bbf_err(err, BBF_E_ARG, "process", "argument encoding"); }
        for (i = 0; i < nargs; i++)
            if (!args[i] || !append_arg(&cl, &len, &cap, args[i])) { free(wexe); free(cl); return bbf_err(err, BBF_E_ARG, "process", "argument encoding"); }
        memset(&si, 0, sizeof si);
        si.cb = sizeof si;
        memset(&pi, 0, sizeof pi);
        if (!CreateProcessW(wexe, cl, NULL, NULL, FALSE, wait_ms == 0 ? (DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP) : 0,
                            NULL, NULL, &si, &pi)) {
            DWORD e = GetLastError();
            free(wexe); free(cl);
            return bbf_err(err, BBF_E_IO, "process", "CreateProcessW failed (%lu)", (unsigned long)e);
        }
        free(wexe); free(cl);
        CloseHandle(pi.hThread);
        if (wait_ms != 0) {
            DWORD w = WaitForSingleObject(pi.hProcess, wait_ms < 0 ? INFINITE : (DWORD)wait_ms), code = 0;
            if (w != WAIT_OBJECT_0) { CloseHandle(pi.hProcess); return bbf_err(err, BBF_E_TIMEOUT, "process", "child still running"); }
            GetExitCodeProcess(pi.hProcess, &code);
            if (exit_code) *exit_code = (int)code;
        }
        CloseHandle(pi.hProcess);
    }
#else
    {
        char **av = (char **)calloc((size_t)nargs + 2, sizeof(char *));
        pid_t pid;
        if (!av) return bbf_err(err, BBF_E_INTERNAL, "process", "out of memory");
        av[0] = (char *)exe;
        for (i = 0; i < nargs; i++) av[i + 1] = (char *)args[i];
        pid = fork();
        if (pid < 0) { free(av); return bbf_err(err, BBF_E_IO, "process", "fork failed"); }
        if (pid == 0) {
            if (wait_ms == 0) setsid();
            execv(exe, av);
            _exit(127);
        }
        free(av);
        if (wait_ms != 0) {
            int st = 0;
            double until = bbf_now() + (wait_ms > 0 ? wait_ms / 1000.0 : 1e12);
            for (;;) {
                pid_t r = waitpid(pid, &st, WNOHANG);
                if (r == pid) break;
                if (r < 0 && errno != EINTR) return bbf_err(err, BBF_E_IO, "process", "waitpid failed");
                if (bbf_now() > until) return bbf_err(err, BBF_E_TIMEOUT, "process", "child still running");
                sleep_ms(10);
            }
            if (exit_code) *exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : 128;
        }
    }
#endif
    return BBF_OK;
}

/* F-29: "exited" is reported only when the OS confirms that no such process exists (or its handle is signalled).
 * Windows: OpenProcess failing with ERROR_INVALID_PARAMETER means no process with that id; ERROR_ACCESS_DENIED or any
 * other failure means it may still run -> BBF_E_FORBIDDEN (never "exited"). WaitForSingleObject failing -> BBF_E_IO.
 * POSIX: kill(pid, 0) ESRCH = exited; EPERM = alive (wait); anything else -> BBF_E_IO. pid 0 -> BBF_E_ARG. */
int bbf_process_wait_exit(uint32_t pid, int timeout_ms) {
    if (pid == 0) return BBF_E_ARG;
#if defined(_WIN32)
    {
        HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)pid);
        DWORD w;
        if (!h) {
            DWORD e = GetLastError();
            if (e == ERROR_INVALID_PARAMETER) return BBF_OK;          /* no such process */
            return e == ERROR_ACCESS_DENIED ? BBF_E_FORBIDDEN : BBF_E_IO;
        }
        w = WaitForSingleObject(h, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms);
        CloseHandle(h);
        if (w == WAIT_OBJECT_0) return BBF_OK;
        return w == WAIT_TIMEOUT ? BBF_E_TIMEOUT : BBF_E_IO;
    }
#else
    {
        double until = bbf_now() + (timeout_ms < 0 ? 1e12 : timeout_ms / 1000.0);
        for (;;) {
            if (kill((pid_t)pid, 0) != 0) {
                if (errno == ESRCH) return BBF_OK;
                if (errno != EPERM) return BBF_E_IO;
            }
            if (bbf_now() > until) return BBF_E_TIMEOUT;
            sleep_ms(10);
        }
    }
#endif
}

int bbf_restart_via_launcher(const char *launcher_path, const char *const *args, int nargs, bbf_error *err) {
    const char *av[66];
    char pid[16];
    int i;
    if (nargs < 0 || nargs > 60 || (nargs && !args)) return bbf_err(err, BBF_E_ARG, "process", "bad arguments");
    snprintf(pid, sizeof pid, "%lu", (unsigned long)bbf_process_id());
    av[0] = "--wait-pid";
    av[1] = pid;
    for (i = 0; i < nargs; i++) av[2 + i] = args[i];
    return bbf_process_spawn(launcher_path, av, nargs + 2, 0, NULL, err);
}
