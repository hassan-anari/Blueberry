/* Network policy layer over the platform backend (PH02-CR-002 D-01). Owner: A-CORE.
 * Authorization gate, URL policy on every hop, core-driven redirect policy, response bounds, deadlines, cancellation,
 * status mapping and response metadata. The backend (bbf_net_winhttp.c / bbf_net_posix.c) performs single hops. */
#include "bbf/bbf_net.h"
#include "bbf/bbf_file.h"
#include "bbf_net_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Authorization state (F-27, PH03 N-11). The network is authorised while at least one grant is held. Grants are
 * reference-counted and identified by never-reused 64-bit ids (bbf_net_grant_acquire/release). The process-wide token
 * g_auth is the epoch of the current authorised period: it is set when the grant count goes 0 -> 1 and cleared when it
 * returns to 0 or on bbf_net_revoke_all. A bbf_net request captures the epoch at start and stays valid only while the
 * same period lasts (any grant held without interruption); a bbf_api request additionally stays valid only while its own
 * grant is held (bbf__net_grant_valid). bbf_net_authorize(1/0) acquires/releases ONE implicit legacy grant, so a legacy
 * caller releasing never cuts off another caller's grant (the N-11 race: concurrent Check + Install), and revocation
 * is still prompt: releasing the last grant or revoke_all aborts every in-flight request (F-27 watchdog/poll path).
 * Lock: a tiny spin lock (no allocation, no init order); every critical section is a bounded scan of GRANT_MAX slots. */
#define GRANT_MAX 256
static uint64_t g_grants[GRANT_MAX];      /* 0 = free slot */
static uint64_t g_grant_next;             /* last id issued */
static uint64_t g_legacy;                 /* the implicit bbf_net_authorize grant, 0 = not held */
static int g_grant_count;
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
static volatile LONG g_auth, g_auth_gen, g_glock;
static void glock(void) { while (InterlockedCompareExchange(&g_glock, 1, 0) != 0) SwitchToThread(); }
static void gunlock(void) { InterlockedExchange(&g_glock, 0); }
static uint32_t auth_load_tok(void) { return (uint32_t)InterlockedCompareExchange(&g_auth, 0, 0); }
static void auth_set_new_epoch(void) {
    LONG g = InterlockedIncrement(&g_auth_gen);
    if (g == 0) g = InterlockedIncrement(&g_auth_gen);
    InterlockedExchange(&g_auth, g);
}
static void auth_revoke(void) { InterlockedExchange(&g_auth, 0); }
#else
#include <sched.h>
static volatile uint32_t g_auth, g_auth_gen, g_glock;
static void glock(void) { uint32_t z; for (;;) { z = 0; if (__atomic_compare_exchange_n(&g_glock, &z, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return; sched_yield(); } }
static void gunlock(void) { __atomic_store_n(&g_glock, 0, __ATOMIC_RELEASE); }
static uint32_t auth_load_tok(void) { return __atomic_load_n(&g_auth, __ATOMIC_SEQ_CST); }
static void auth_set_new_epoch(void) {
    uint32_t g = __atomic_add_fetch(&g_auth_gen, 1, __ATOMIC_SEQ_CST);
    if (g == 0) g = __atomic_add_fetch(&g_auth_gen, 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&g_auth, g, __ATOMIC_SEQ_CST);
}
static void auth_revoke(void) { __atomic_store_n(&g_auth, 0, __ATOMIC_SEQ_CST); }
#endif
static int auth_load(void) { return auth_load_tok() != 0; }
uint32_t bbf__net_auth_token(void) { return auth_load_tok(); }
int bbf__net_auth_valid(uint32_t tok) { return tok != 0 && auth_load_tok() == tok; }
int bbf__net_grant_valid(uint64_t grant) {
    int i, ok = 0;
    if (!grant) return 0;
    glock();
    for (i = 0; i < GRANT_MAX && !ok; i++) ok = g_grants[i] == grant;
    gunlock();
    return ok;
}
int bbf__net_hop_valid(uint32_t tok, uint64_t grant) {
    return bbf__net_auth_valid(tok) && (grant == 0 || bbf__net_grant_valid(grant));
}

/* F-24: caller-controlled header values. Printable ASCII and HTAB only (no CR, LF, NUL, other C0 controls or DEL),
 * no leading/trailing whitespace, bounded length. A refused value never reaches a backend (BBF_E_ARG). */
int bbf__net_header_value_ok(const char *v, size_t max) {
    size_t i, n;
    if (!v) return 1;
    n = strlen(v);
    if (n == 0 || n > max) return 0;
    if (v[0] == ' ' || v[0] == '\t' || v[n - 1] == ' ' || v[n - 1] == '\t') return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)v[i];
        if (c == '\t') continue;
        if (c < 0x20 || c > 0x7e) return 0;
    }
    return 1;
}

#define NET_DEFAULT_CONNECT_MS 15000u
#define NET_DEFAULT_TOTAL_MS 60000u
#define NET_DEFAULT_REDIRECTS 5
#define NET_URL_MAX 2048

static int tr_get_small(void *user, const char *url, size_t max_bytes, char **data, size_t *len, bbf_error *err);
static int tr_download(void *user, const char *url, const char *dst_part, int resume, volatile int *cancel,
                       void (*progress)(void *pu, uint64_t done, uint64_t total), void *pu, bbf_error *err);
static const bbf_transport g_adapter = { 1, (uint32_t)sizeof(bbf_transport), "bbf_net (WinHTTP)", tr_download, tr_get_small, NULL };

const bbf_transport *bbf_net_transport(void) { return &g_adapter; }
int bbf_net_backend_available(void) { return bbf__net_backend_production(); }
int bbf_net_authorized(void) { return auth_load(); }

/* both called with the grant lock held: the adapter is registered for exactly the authorised periods */
static void period_begin(void) {
    const bbf_transport *cur = bbf__net_registered_transport();
    auth_set_new_epoch();
    if (!cur && bbf__net_backend_production()) bbf_net_set_transport(&g_adapter);
}
static void period_end(void) {
    auth_revoke();                                   /* in-flight requests abort (F-27) */
    if (bbf__net_registered_transport() == &g_adapter) bbf_net_set_transport(NULL);
}

int bbf_net_grant_acquire(const char *reason, uint64_t *out_grant) {
    int i, slot = -1;
    uint64_t id;
    if (!out_grant) return BBF_E_ARG;
    *out_grant = 0;
    glock();
    for (i = 0; i < GRANT_MAX; i++) if (!g_grants[i]) { slot = i; break; }
    if (slot < 0) { gunlock(); return BBF_E_BUSY; }
    id = ++g_grant_next;
    g_grants[slot] = id;
    if (++g_grant_count == 1) period_begin();
    gunlock();
    *out_grant = id;
    bbf_log(BBF_LOG_INFO, "net", "network grant %llu acquired (%s)", (unsigned long long)id, reason ? reason : "no reason given");
    return BBF_OK;
}

static int grant_release_locked(uint64_t grant) {
    int i;
    if (!grant) return BBF_E_ARG;
    for (i = 0; i < GRANT_MAX; i++) {
        if (g_grants[i] == grant) {
            g_grants[i] = 0;
            if (--g_grant_count == 0) period_end();
            return BBF_OK;
        }
    }
    return BBF_E_ARG;                                /* unknown, already released or revoked: never double-counted */
}

int bbf_net_grant_release(uint64_t grant) {
    int rc;
    glock();
    rc = grant_release_locked(grant);
    if (rc == BBF_OK && grant == g_legacy) g_legacy = 0;
    gunlock();
    if (rc == BBF_OK) bbf_log(BBF_LOG_INFO, "net", "network grant %llu released", (unsigned long long)grant);
    return rc;
}

int bbf_net_revoke_all(const char *reason) {
    int i, had;
    glock();
    had = g_grant_count;
    for (i = 0; i < GRANT_MAX; i++) g_grants[i] = 0;
    g_grant_count = 0;
    g_legacy = 0;
    period_end();
    gunlock();
    bbf_log(BBF_LOG_INFO, "net", "network access REVOKED for all grants (%d held) (%s)", had, reason ? reason : "no reason given");
    return BBF_OK;
}

int bbf_net_authorize(int allowed, const char *reason) {
    /* compatibility: one implicit legacy grant (PH03-CR-001, N-11) */
    if (allowed) {
        int i, slot = -1;
        glock();
        if (!g_legacy) {
            for (i = 0; i < GRANT_MAX; i++) if (!g_grants[i]) { slot = i; break; }
            if (slot < 0) { gunlock(); return BBF_E_BUSY; }
            g_legacy = g_grants[slot] = ++g_grant_next;
            if (++g_grant_count == 1) period_begin();
        }
        gunlock();
    } else {
        glock();
        if (g_legacy) { grant_release_locked(g_legacy); g_legacy = 0; }
        gunlock();
    }
    bbf_log(BBF_LOG_INFO, "net", "network access %s (%s)", allowed ? "AUTHORIZED" : "legacy grant released", reason ? reason : "no reason given");
    return BBF_OK;
}

/* ------------------------------------------------------------------ header parsing helpers (portable) */
void bbf__net_head_init(bbf__net_head *h) {
    memset(h, 0, sizeof *h);
    h->content_length = h->range_start = h->retry_after = h->rl_remaining = h->rl_reset = -1;
    h->event_seq = h->sync_seq = -1;
}
int bbf__net_method_ok(const char *m) {
    size_t i;
    if (!m || !*m) return 0;
    for (i = 0; m[i]; i++) if (m[i] < 'A' || m[i] > 'Z' || i >= 16) return 0;
    return 1;
}
static int ieq(const char *a, size_t an, const char *b) {
    size_t i, bn = strlen(b);
    if (an != bn) return 0;
    for (i = 0; i < an; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return 1;
}
static int64_t parse_i64(const char *v, size_t n) {
    int64_t r = 0;
    size_t i = 0;
    while (i < n && (v[i] == ' ' || v[i] == '\t')) i++;
    if (i == n || v[i] < '0' || v[i] > '9') return -1;
    for (; i < n && v[i] >= '0' && v[i] <= '9'; i++) {
        if (r > (INT64_MAX - 9) / 10) return -1;
        r = r * 10 + (v[i] - '0');
    }
    while (i < n && (v[i] == ' ' || v[i] == '\t')) i++;
    return i == n ? r : -1;
}
static void copy_val(char *dst, size_t cap, const char *v, size_t n) {
    size_t i;
    while (n && (*v == ' ' || *v == '\t')) { v++; n--; }
    while (n && (v[n - 1] == ' ' || v[n - 1] == '\t' || v[n - 1] == '\r')) n--;
    if (n >= cap) { dst[0] = 0; return; }          /* oversized header value: dropped, never truncated */
    for (i = 0; i < n; i++) if ((unsigned char)v[i] < 0x20) { dst[0] = 0; return; }
    memcpy(dst, v, n);
    dst[n] = 0;
}
void bbf__net_head_field(bbf__net_head *h, const char *name, size_t nl, const char *val, size_t vl) {
    if (ieq(name, nl, "content-length")) h->content_length = parse_i64(val, vl);
    else if (ieq(name, nl, "location")) copy_val(h->location, sizeof h->location, val, vl);
    else if (ieq(name, nl, "etag")) copy_val(h->etag, sizeof h->etag, val, vl);
    else if (ieq(name, nl, "last-modified")) copy_val(h->last_modified, sizeof h->last_modified, val, vl);
    else if (ieq(name, nl, "content-type")) copy_val(h->content_type, sizeof h->content_type, val, vl);
    else if (ieq(name, nl, "retry-after")) h->retry_after = parse_i64(val, vl);
    else if (ieq(name, nl, "x-ratelimit-remaining")) h->rl_remaining = parse_i64(val, vl);
    else if (ieq(name, nl, "x-ratelimit-reset")) h->rl_reset = parse_i64(val, vl);
    else if (ieq(name, nl, "blueberry-event-seq")) h->event_seq = parse_i64(val, vl);
    else if (ieq(name, nl, "blueberry-sync-seq")) h->sync_seq = parse_i64(val, vl);
    else if (ieq(name, nl, "content-range")) {            /* "bytes START-END/TOTAL" */
        size_t i = 0, s;
        while (i < vl && val[i] == ' ') i++;
        if (vl - i > 6 && ieq(val + i, 6, "bytes ")) {
            i += 6;
            s = i;
            while (i < vl && val[i] >= '0' && val[i] <= '9') i++;
            if (i > s && i < vl && val[i] == '-') h->range_start = parse_i64(val + s, i - s);
        }
    }
}

/* ------------------------------------------------------------------ redirect target resolution */
static size_t origin_len(const char *url) {     /* "scheme://authority" */
    const char *p = strstr(url, "://");
    size_t n;
    if (!p) return 0;
    n = (size_t)(p - url) + 3;
    while (url[n] && url[n] != '/' && url[n] != '?' && url[n] != '#') n++;
    return n;
}
static int is_https(const char *u) { return u && (u[0] | 32) == 'h' && (u[1] | 32) == 't' && (u[2] | 32) == 't' && (u[3] | 32) == 'p' && (u[4] | 32) == 's' && u[5] == ':'; }

static int resolve_location(const char *cur, const char *loc, char *out, size_t cap, bbf_error *err) {
    if (!loc[0]) return bbf_err(err, BBF_E_FORBIDDEN, "net", "redirect without Location");
    if (strstr(loc, "://")) {
        if (strlen(loc) >= cap) return bbf_err(err, BBF_E_FORBIDDEN, "net", "redirect URL too long");
        strcpy(out, loc);
    } else if (loc[0] == '/' && loc[1] != '/' && loc[1] != '\\') {
        size_t o = origin_len(cur);
        if (!o || o + strlen(loc) >= cap) return bbf_err(err, BBF_E_FORBIDDEN, "net", "redirect URL cannot be resolved");
        memcpy(out, cur, o);
        strcpy(out + o, loc);
    } else {
        return bbf_err(err, BBF_E_FORBIDDEN, "net", "relative or scheme-relative redirect refused");
    }
    if (is_https(cur) && !is_https(out)) return bbf_err(err, BBF_E_FORBIDDEN, "net", "https -> http redirect downgrade refused");
    return BBF_OK;
}

static int url_ok(const char *url, bbf_error *err) {
    int rc;
    if (!url || !strstr(url, "://")) return bbf_err(err, BBF_E_ARG, "net", "not a network URL");
    if (strlen(url) >= NET_URL_MAX) return bbf_err(err, BBF_E_ARG, "net", "URL too long");
    rc = bbf_net_url_policy(url, err);
    return rc;
}

/* ------------------------------------------------------------------ the request loop */
typedef struct net_sink {
    int to_file;
    char *buf; size_t len, cap;          /* memory */
    bbf_file *f; const char *path;       /* file */
    uint64_t base;                       /* bytes already present (resume) */
} net_sink;

static void fill_resp(bbf_net_response *rs, const bbf__net_head *h, const char *url, int redirects, uint64_t bytes) {
    if (!rs || rs->size < (uint32_t)sizeof(bbf_net_response)) return;
    rs->http_status = h->status;
    rs->redirects = redirects;
    rs->content_length = h->content_length;
    rs->bytes = bytes;
    rs->retry_after_s = h->retry_after;
    rs->ratelimit_remaining = h->rl_remaining;
    rs->ratelimit_reset_unix = h->rl_reset;
    rs->not_modified = h->status == 304;
    bbf_strlcpy(rs->final_url, url, sizeof rs->final_url);
    bbf_strlcpy(rs->etag, h->etag, sizeof rs->etag);
    bbf_strlcpy(rs->last_modified, h->last_modified, sizeof rs->last_modified);
    bbf_strlcpy(rs->content_type, h->content_type, sizeof rs->content_type);
}

/* F-35 (v1.3.0): every caller-supplied request field that can be refused is validated here, before ANY side effect:
 * no destination file is opened, created, truncated or appended to, and nothing reaches a backend. Used by run() (every
 * entry point) and by bbf_net_download BEFORE it opens the partial file, so an invalid request leaves an existing
 * partial download byte-for-byte unchanged. Order of refusals is unchanged from v1.2.0 r2 (F-24): structure, url and
 * max_bytes, header values, then (in the callers) authorization and URL policy. */
static int validate_request(const bbf_net_request *rq, const bbf_net_response *rs, bbf_error *err) {
    if (rs && (rs->abi != 1 || rs->size < (uint32_t)sizeof(bbf_net_response))) return bbf_err(err, BBF_E_INCOMPATIBLE, "net", "bbf_net_response abi/size");
    if (!rq || rq->abi != 1 || rq->size < (uint32_t)sizeof(bbf_net_request)) return bbf_err(err, BBF_E_INCOMPATIBLE, "net", "bbf_net_request abi/size");
    if (!rq->url || !rq->max_bytes) return bbf_err(err, BBF_E_ARG, "net", "url and max_bytes are required");
    if (!bbf__net_header_value_ok(rq->accept, BBF_NET_HEADER_VALUE_MAX))
        return bbf_err(err, BBF_E_ARG, "net", "Accept value refused (control characters, CR/LF, surrounding space or over %d bytes)", BBF_NET_HEADER_VALUE_MAX);
    if (!bbf__net_header_value_ok(rq->if_none_match, BBF_NET_HEADER_VALUE_MAX))
        return bbf_err(err, BBF_E_ARG, "net", "If-None-Match value refused (control characters, CR/LF, surrounding space or over %d bytes)", BBF_NET_HEADER_VALUE_MAX);
    return BBF_OK;
}

static int run(const bbf_net_request *rq, net_sink *sk, int resume, bbf_net_response *rs, bbf_error *err) {
    char url[NET_URL_MAX], next[NET_URL_MAX];
    int redirects = 0, maxr, rc;
    uint32_t tok;
    double deadline;
    bbf__net_head h;
    bbf__net_conn *c = NULL;
    bbf__net_head_init(&h);
    if (rs) {
        if (rs->abi != 1 || rs->size < (uint32_t)sizeof(bbf_net_response)) return bbf_err(err, BBF_E_INCOMPATIBLE, "net", "bbf_net_response abi/size");
        { uint32_t a = rs->abi, s = rs->size; memset(rs, 0, sizeof *rs); rs->abi = a; rs->size = s; }
        rs->content_length = rs->retry_after_s = rs->ratelimit_remaining = rs->ratelimit_reset_unix = -1;
    }
    if ((rc = validate_request(rq, NULL, err)) != BBF_OK) return rc;
    if ((tok = auth_load_tok()) == 0) return bbf_err(err, BBF_E_FORBIDDEN, "net", "network access is not authorized (explicit user action required)");
    if ((rc = url_ok(rq->url, err)) != BBF_OK) return rc;
    maxr = rq->max_redirects < 0 ? 0 : rq->max_redirects == 0 ? NET_DEFAULT_REDIRECTS : rq->max_redirects;
    if (maxr > BBF_NET_MAX_REDIRECTS_CAP) maxr = BBF_NET_MAX_REDIRECTS_CAP;
    deadline = bbf_now() + (rq->total_timeout_ms ? rq->total_timeout_ms : NET_DEFAULT_TOTAL_MS) / 1000.0;
    bbf_strlcpy(url, rq->url, sizeof url);
    for (;;) {
        bbf__net_hop hop;
        memset(&hop, 0, sizeof hop);
        hop.url = url;
        hop.use_range = resume && sk->base > 0;
        hop.range_from = sk->base;
        hop.if_none_match = rq->if_none_match;
        hop.accept = rq->accept;
        hop.connect_timeout_ms = rq->connect_timeout_ms ? rq->connect_timeout_ms : NET_DEFAULT_CONNECT_MS;
        hop.deadline = deadline;
        hop.cancel = rq->cancel;
        hop.auth_token = tok;
        if (rq->cancel && *rq->cancel) return bbf_err(err, BBF_CANCELLED, "net", "cancelled");
        if (!bbf__net_auth_valid(tok)) {                  /* F-27: every hop, including redirect hops */
            fill_resp(rs, &h, url, redirects, 0);
            return bbf_err(err, BBF_E_FORBIDDEN, "net", "network authorization was revoked: no further request is made");
        }
        bbf__net_head_init(&h);
        rc = bbf__net_backend_open(&hop, &h, &c, err);
        if (rc != BBF_OK) { fill_resp(rs, &h, url, redirects, 0); return rc; }
        if (h.status == 301 || h.status == 302 || h.status == 303 || h.status == 307 || h.status == 308) {
            bbf__net_backend_close(c);
            c = NULL;
            if (redirects >= maxr) { fill_resp(rs, &h, url, redirects, 0); return bbf_err(err, BBF_E_FORBIDDEN, "net", "too many redirects (limit %d)", maxr); }
            if ((rc = resolve_location(url, h.location, next, sizeof next, err)) != BBF_OK) { fill_resp(rs, &h, url, redirects, 0); return rc; }
            if ((rc = url_ok(next, err)) != BBF_OK) { fill_resp(rs, &h, url, redirects, 0); return rc; }
            redirects++;
            bbf_strlcpy(url, next, sizeof url);
            continue;
        }
        break;
    }
    fill_resp(rs, &h, url, redirects, 0);
    if (h.status == 304 && rq->if_none_match) { bbf__net_backend_close(c); bbf_err_clear(err); return BBF_OK; }
    if (h.status == 429 || (h.status == 403 && (h.rl_remaining == 0 || h.retry_after >= 0))) {
        bbf__net_backend_close(c);
        return bbf_err(err, BBF_E_BUSY, "net", "rate limited (HTTP %d)", h.status);
    }
    if (h.status < 200 || h.status > 299) {
        bbf__net_backend_close(c);
        return bbf_err(err, BBF_E_NETWORK, "net", "HTTP %d", h.status);
    }
    if (sk->to_file) {
        if (sk->base > 0 && !(h.status == 206 && h.range_start == (int64_t)sk->base)) {
            if (h.status == 206) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_NETWORK, "net", "unexpected Content-Range"); }
            bbf_file_close(sk->f);                       /* server ignored Range: restart from zero */
            sk->f = NULL;
            sk->base = 0;
            if ((rc = bbf_file_open(sk->path, BBF_FILE_TRUNCATE, rq->max_bytes, &sk->f, err)) != BBF_OK) { bbf__net_backend_close(c); return rc; }
        }
    }
    if (h.content_length >= 0 && (uint64_t)h.content_length > rq->max_bytes - (sk->to_file ? sk->base : 0)) {
        bbf__net_backend_close(c);
        return bbf_err(err, BBF_E_UNSAFE, "net", "response (%lld bytes) exceeds the bound (%llu)", (long long)h.content_length,
                       (unsigned long long)rq->max_bytes);
    }
    {
        unsigned char chunk[16384];
        uint64_t got_total = 0, total = h.content_length >= 0 ? (uint64_t)h.content_length + (sk->to_file ? sk->base : 0) : 0;
        for (;;) {
            size_t got = 0;
            if (rq->cancel && *rq->cancel) { bbf__net_backend_close(c); return bbf_err(err, BBF_CANCELLED, "net", "cancelled"); }
            if (!bbf__net_auth_valid(tok)) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_FORBIDDEN, "net", "network authorization was revoked during the transfer"); }
            if (bbf_now() > deadline) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_TIMEOUT, "net", "total timeout"); }
            rc = bbf__net_backend_read(c, chunk, sizeof chunk, &got, err);
            if (rc != BBF_OK) {
                bbf__net_backend_close(c);
                if (rc == BBF_E_NETWORK && sk->to_file) return bbf_err(err, BBF_E_INTERRUPTED, "net", "transfer interrupted (resumable)");
                return rc;
            }
            if (got == 0) break;
            if ((uint64_t)got > rq->max_bytes - (sk->to_file ? sk->base : 0) - got_total) {
                bbf__net_backend_close(c);
                return bbf_err(err, BBF_E_UNSAFE, "net", "response exceeds the bound (%llu bytes)", (unsigned long long)rq->max_bytes);
            }
            if (sk->to_file) {
                if ((rc = bbf_file_write(sk->f, chunk, got, err)) != BBF_OK) { bbf__net_backend_close(c); return rc; }
            } else {
                if (sk->len + got + 1 > sk->cap) {
                    size_t nc = sk->cap ? sk->cap : 16384;
                    char *nb;
                    while (nc < sk->len + got + 1) nc *= 2;
                    nb = (char *)bbf_alloc(nc);
                    if (!nb) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_INTERNAL, "net", "out of memory"); }
                    if (sk->len) memcpy(nb, sk->buf, sk->len);
                    bbf_free(sk->buf);
                    sk->buf = nb;
                    sk->cap = nc;
                }
                memcpy(sk->buf + sk->len, chunk, got);
                sk->len += got;
            }
            got_total += got;
            if (rq->progress) rq->progress(rq->progress_user, (sk->to_file ? sk->base : 0) + got_total, total);
        }
        bbf__net_backend_close(c);
        if (h.content_length >= 0 && got_total != (uint64_t)h.content_length)
            return bbf_err(err, sk->to_file ? BBF_E_INTERRUPTED : BBF_E_NETWORK, "net", "body shorter than Content-Length");
        if (rs && rs->size >= (uint32_t)sizeof(bbf_net_response)) rs->bytes = got_total;
    }
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_net_get(const bbf_net_request *rq, bbf_net_response *rs, char **data, size_t *len, bbf_error *err) {
    net_sink sk;
    int rc;
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!data || !len) return bbf_err(err, BBF_E_ARG, "net", "NULL data/len");
    if (rq && rq->max_bytes > BBF_NET_GET_MAX) return bbf_err(err, BBF_E_ARG, "net", "bbf_net_get is for small bodies (<= %u bytes); stream larger bodies with bbf_net_download", (unsigned)BBF_NET_GET_MAX);
    memset(&sk, 0, sizeof sk);
    rc = run(rq, &sk, 0, rs, err);
    if (rc != BBF_OK) { bbf_free(sk.buf); return rc; }
    if (!sk.buf) { sk.buf = (char *)bbf_alloc(1); if (!sk.buf) return bbf_err(err, BBF_E_INTERNAL, "net", "out of memory"); }
    sk.buf[sk.len] = 0;
    *data = sk.buf;
    *len = sk.len;
    return BBF_OK;
}

int bbf_net_download(const bbf_net_request *rq, const char *dst_part, int resume, bbf_net_response *rs, bbf_error *err) {
    net_sink sk;
    int rc, rc2;
    if (!dst_part || !*dst_part) return bbf_err(err, BBF_E_ARG, "net", "no destination");
    /* F-35: validate the whole request (and the response struct) before the partial file is opened, created or
     * truncated; then authorization; then URL policy. Any refusal leaves dst_part untouched. */
    if ((rc = validate_request(rq, rs, err)) != BBF_OK) return rc;
    if (!auth_load()) return bbf_err(err, BBF_E_FORBIDDEN, "net", "network access is not authorized (explicit user action required)");
    if ((rc = url_ok(rq->url, err)) != BBF_OK) return rc;
    memset(&sk, 0, sizeof sk);
    sk.to_file = 1;
    sk.path = dst_part;
    rc = bbf_file_open(dst_part, resume ? BBF_FILE_APPEND : BBF_FILE_TRUNCATE, rq->max_bytes, &sk.f, err);
    if (rc != BBF_OK) return rc;
    bbf_file_size(sk.f, &sk.base);
    rc = run(rq, &sk, resume, rs, err);
    if (sk.f) {
        if (rc == BBF_OK && (rc2 = bbf_file_flush(sk.f, err)) != BBF_OK) rc = rc2;
        bbf_file_close(sk.f);
    }
    return rc;
}

/* ------------------------------------------------------------------ bbf_transport v1 adapter */
static int tr_get_small(void *user, const char *url, size_t max_bytes, char **data, size_t *len, bbf_error *err) {
    bbf_net_request rq;
    (void)user;
    BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
    rq.url = url;
    rq.max_bytes = max_bytes;                      /* the caller's bound; above BBF_NET_GET_MAX -> BBF_E_ARG */
    return bbf_net_get(&rq, NULL, data, len, err);
}
typedef struct tr_prog { void (*fn)(void *, uint64_t, uint64_t); void *u; } tr_prog;
static void tr_progress(void *u, uint64_t d, uint64_t t) { tr_prog *p = (tr_prog *)u; if (p->fn) p->fn(p->u, d, t); }
static int tr_download(void *user, const char *url, const char *dst_part, int resume, volatile int *cancel,
                       void (*progress)(void *pu, uint64_t done, uint64_t total), void *pu, bbf_error *err) {
    bbf_net_request rq;
    tr_prog p;
    (void)user;
    p.fn = progress;
    p.u = pu;
    BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
    rq.url = url;
    /* F-31: the v1 seam carries no bound, so the adapter applies a fixed operation ceiling (streamed to disk, never
     * held in memory). Consumers that know the size (D: manifest archive_bytes) call bbf_net_download with that exact
     * bound instead; anything larger than the ceiling must do so. */
    rq.max_bytes = BBF_NET_ADAPTER_DOWNLOAD_MAX;
    rq.total_timeout_ms = BBF_NET_ADAPTER_TIMEOUT_MS;
    rq.cancel = cancel;
    rq.progress = tr_progress;
    rq.progress_user = &p;
    return bbf_net_download(&rq, dst_part, resume, NULL, err);
}
