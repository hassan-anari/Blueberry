/* Logging: levels, single-line sanitised records, in-memory ring for diagnostics, file logging with size rotation
 * (TB-006 / BB-CORE-014). Owner: A-CORE.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_util.c @ e078bf7 (line format, ring buffer for the
 * diagnostics tail). Phase 02 additions: rotation (blueberry.log -> blueberry.1.log ... .N.log), control characters
 * neutralised (no log-line injection), write failures never propagate to callers (DISK_FULL counted, not fatal).
 * Privacy: callers must not pass secrets; there is no upload path. Thread: any (one mutex, never held while calling
 * out of this file). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_core.h"
#include "bbf/bbf_platform.h"
#include "../platform/bbf_platform_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define RING_LINES 256
#define LINE_MAX_BYTES 1024

static struct {
    bbf_mutex *mu;
    FILE *f;
    char dir[1024], path[1100];
    uint64_t max_bytes, cur_bytes;
    int max_files, min_level, open;
    char ring[RING_LINES][LINE_MAX_BYTES];
    int ring_next, ring_count;
    unsigned long dropped;
} g_log = { NULL, NULL, "", "", 0, 0, 0, BBF_LOG_WARN, 0, { { 0 } }, 0, 0, 0 };

static const char *level_name(int lv) {
    static const char *n[] = { "DEBUG", "INFO", "WARN", "ERROR" };
    return n[lv & 3];
}

static void rotated_name(char *out, size_t cap, int i) {
    char name[32];
    snprintf(name, sizeof name, i ? "blueberry.%d.log" : "blueberry.log", i);
    bbf_path_join(out, cap, g_log.dir, name);
}

/* called with mu held */
static void rotate_locked(void) {
    char a[1100], b[1100];
    int i;
    if (g_log.f) { fclose(g_log.f); g_log.f = NULL; }
    rotated_name(a, sizeof a, g_log.max_files);
    bbf_remove(a);
    for (i = g_log.max_files - 1; i >= 0; i--) {
        rotated_name(a, sizeof a, i);
        rotated_name(b, sizeof b, i + 1);
        if (bbf_exists(a)) bbf_rename(a, b);
    }
    g_log.f = bbf__fopen_utf8(g_log.path, "ab");
    g_log.cur_bytes = 0;
}

int bbf_log_open(const bbf_log_config *cfg, bbf_error *err) {
    int r;
    if (!cfg || cfg->abi != 1 || cfg->size < (uint32_t)sizeof(bbf_log_config))
        return bbf_err(err, BBF_E_INCOMPATIBLE, "log", "bbf_log_config abi/size mismatch");
    if (cfg->min_level < BBF_LOG_DEBUG || cfg->min_level > BBF_LOG_ERROR) return bbf_err(err, BBF_E_ARG, "log", "bad min_level");
    if (cfg->max_files < 0 || cfg->max_files > 50) return bbf_err(err, BBF_E_ARG, "log", "max_files must be 0..50");
    bbf_log_close();
    if (!g_log.mu && !(g_log.mu = bbf_mutex_new())) return bbf_err(err, BBF_E_INTERNAL, "log", "no mutex");
    bbf_mutex_lock(g_log.mu);
    g_log.min_level = cfg->min_level;
    g_log.max_bytes = cfg->max_file_bytes ? cfg->max_file_bytes : (uint64_t)1 << 20;
    g_log.max_files = cfg->max_files ? cfg->max_files : 5;
    g_log.dir[0] = 0;
    if (cfg->dir && *cfg->dir) {
        if (bbf_strlcpy(g_log.dir, cfg->dir, sizeof g_log.dir) >= sizeof g_log.dir) {
            bbf_mutex_unlock(g_log.mu);
            return bbf_err(err, BBF_E_ARG, "log", "log dir too long");
        }
        if ((r = bbf_mkdirs(g_log.dir)) != BBF_OK) {
            bbf_mutex_unlock(g_log.mu);
            return bbf_err(err, r, "log", "cannot create log dir");
        }
        rotated_name(g_log.path, sizeof g_log.path, 0);
        g_log.f = bbf__fopen_utf8(g_log.path, "ab");
        if (!g_log.f) { bbf_mutex_unlock(g_log.mu); return bbf_err(err, BBF_E_IO, "log", "cannot open log file"); }
        fseek(g_log.f, 0, SEEK_END);
        g_log.cur_bytes = (uint64_t)ftell(g_log.f);
    }
    g_log.open = 1;
    bbf_mutex_unlock(g_log.mu);
    bbf_err_clear(err);
    return BBF_OK;
}

void bbf_log_close(void) {
    if (!g_log.mu) return;
    bbf_mutex_lock(g_log.mu);
    if (g_log.f) { fclose(g_log.f); g_log.f = NULL; }
    g_log.open = 0;
    g_log.min_level = BBF_LOG_WARN;
    bbf_mutex_unlock(g_log.mu);
}

void bbf_log(bbf_log_level lv, const char *domain, const char *fmt, ...) {
    char msg[LINE_MAX_BYTES - 64], line[LINE_MAX_BYTES + 128];   /* room for the header; ring copy truncates */
    va_list ap;
    int64_t ms;
    time_t t;
    struct tm tmv;
    size_t i, n;
    if ((int)lv < g_log.min_level || (int)lv > BBF_LOG_ERROR) return;
    va_start(ap, fmt);
    if (fmt) vsnprintf(msg, sizeof msg, fmt, ap); else msg[0] = 0;
    va_end(ap);
    for (i = 0; msg[i]; i++) if ((unsigned char)msg[i] < 0x20 || msg[i] == 0x7f) msg[i] = ' ';   /* one record = one line */
    ms = bbf_unix_ms();
    t = (time_t)(ms / 1000);
#if defined(_WIN32)
    gmtime_s(&tmv, &t);
#else
    gmtime_r(&t, &tmv);
#endif
    snprintf(line, sizeof line, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ %-5s [%.32s] %s\n", tmv.tm_year + 1900, tmv.tm_mon + 1,
             tmv.tm_mday, tmv.tm_hour, tmv.tm_min, tmv.tm_sec, (int)(ms % 1000), level_name(lv), domain ? domain : "-", msg);
    n = strlen(line);
    if (!g_log.mu) {                       /* before bbf_log_open: stderr only, WARN+ */
        fputs(line, stderr);
        return;
    }
    bbf_mutex_lock(g_log.mu);
    bbf_strlcpy(g_log.ring[g_log.ring_next], line, LINE_MAX_BYTES);
    g_log.ring_next = (g_log.ring_next + 1) % RING_LINES;
    if (g_log.ring_count < RING_LINES) g_log.ring_count++;
    if (g_log.f) {
        if (g_log.cur_bytes + n > g_log.max_bytes) rotate_locked();
        if (g_log.f && fwrite(line, 1, n, g_log.f) == n && fflush(g_log.f) == 0) g_log.cur_bytes += n;
        else g_log.dropped++;              /* disk full / IO error: never fatal for the caller */
    } else if (lv >= BBF_LOG_WARN) fputs(line, stderr);
    bbf_mutex_unlock(g_log.mu);
}

int bbf_log_tail(char *buf, size_t cap, int max_lines) {
    int count, start, i;
    size_t used = 0;
    if (!buf || !cap || max_lines < 0) return BBF_E_ARG;
    buf[0] = 0;
    if (!g_log.mu) return 0;
    bbf_mutex_lock(g_log.mu);
    count = g_log.ring_count < max_lines ? g_log.ring_count : max_lines;
    start = (g_log.ring_next - count + RING_LINES) % RING_LINES;
    for (i = 0; i < count; i++) {
        const char *l = g_log.ring[(start + i) % RING_LINES];
        size_t n = strlen(l);
        if (used + n + 1 > cap) { count = i; break; }
        memcpy(buf + used, l, n + 1);
        used += n;
    }
    bbf_mutex_unlock(g_log.mu);
    return count;
}

unsigned long bbf__log_dropped(void);
unsigned long bbf__log_dropped(void) { return g_log.dropped; }
