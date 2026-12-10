/* Blueberry desktop API client over the shared bbf_net backend. Owner: A-CORE. PH03-CR-001 (SPEC §8, §5, §7).
 *
 * One worker thread per in-flight request (bounded by max_in_flight). Every hop goes through the single platform
 * backend (WinHTTP on Windows; loopback fixture backend elsewhere) with: the client's grant (N-11; release or
 * revoke_all aborts it), a cancel flag, a deadline (total for JSON/transfers, inactivity for SSE), bbf_net_url_policy on
 * the URL, no redirects (3xx refused), no cookies, no automatic authentication. The bearer token is attached ONLY to
 * the exact API origin; transfers to storage origins carry their signed URL and TransferTarget headers only.
 * Results are queued and drained on the UI thread by bbf_api_poll; the wakeup callback only signals.
 * Secrets: tokens never reach the log, a Problem, an error text or an event; buffers holding them are wiped. */
#include "bbf/bbf_api.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include "bbf_api_internal.h"
#include "bbf_json.h"
#include "bbf_sse.h"
#include "../platform/bbf_net_internal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define API_ORIGIN_MAX 256
#define API_URL_MAX 2048
#define API_STORAGE_MAX 8
#define API_TOKEN_MAX 192
#define API_HV_MAX 4096                 /* limits http.header_value_max_bytes default */
#define API_XFER_HEADERS_MAX 16

typedef struct qev {
    struct qev *next;
    bbf_api_event ev;
    char *buf;                           /* owned: SSE data or DONE body */
    struct areq *rq;                     /* SSE: backpressure accounting */
} qev;

typedef struct areq {
    struct areq *next;
    struct bbf_api *api;
    uint64_t id;
    int method, mode, auth;
    char *path, *query, *url;            /* url: transfer URL (UPLOAD/DOWNLOAD) */
    char *headers;                       /* validated extra headers (no Authorization) */
    char *body;
    size_t body_len;
    char *local_path, *sse_stream;
    char exp_sha[65];
    uint64_t exp_size, max_bytes;
    uint32_t timeout_ms;
    int64_t last_event;                  /* -1: none */
    int replayable, has_ikey;
    volatile int cancel;
    int queued;                          /* SSE events of this request waiting in the queue */
    int finished;
    uint64_t grant;                      /* captured at start */
    bbf_thread *th;
} areq;

struct bbf_api {
    char origin[API_ORIGIN_MAX], base[128], device[37];
    char storage[API_STORAGE_MAX][API_ORIGIN_MAX];
    int nstorage;
    uint32_t json_max, line_max, event_max, queue_max, inact_ms, conn_ms, req_ms;
    int max_in_flight;
    bbf_mutex *mu;
    bbf_cond *cv;
    areq *reqs;
    int in_flight;
    uint64_t next_id;
    qev *qhead, *qtail, *delivered;
    void (*wake)(void *);
    void *wake_user;
    uint64_t grant;
    char access[API_TOKEN_MAX], refresh[API_TOKEN_MAX], account[37];
    uint64_t tok_gen;
    int refreshing, closing;
    volatile int private_cancel;         /* refresh requests: cancelled only by free/forget */
};

/* ------------------------------------------------------------------ small helpers */
int bbf__api_token_ok(const char *t, const char *prefix) {
    size_t n, p, i;
    if (!t || !prefix) return 0;
    n = strlen(t);
    p = strlen(prefix);
    if (n < p + 43 || n > p + 128 || strncmp(t, prefix, p)) return 0;
    for (i = p; i < n; i++) {
        char c = t[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return 0;
    }
    return 1;
}

static const struct { const char *code; int st; } k_problems[] = {
    { "invalid_request", BBF_E_ARG }, { "validation_failed", BBF_E_FORMAT }, { "unsupported_api_version", BBF_E_INCOMPATIBLE },
    { "unauthenticated", BBF_E_FORBIDDEN }, { "token_expired", BBF_E_FORBIDDEN }, { "session_revoked", BBF_E_FORBIDDEN },
    { "email_unverified", BBF_E_FORBIDDEN }, { "invite_required", BBF_E_FORBIDDEN }, { "invite_invalid", BBF_E_FORMAT },
    { "credentials_invalid", BBF_E_FORBIDDEN }, { "recovery_token_invalid", BBF_E_FORMAT }, { "forbidden", BBF_E_FORBIDDEN },
    { "not_found", BBF_E_NOT_FOUND }, { "entity_deleted", BBF_E_STATE }, { "revision_conflict", BBF_E_CONFLICT },
    { "precondition_required", BBF_E_ARG }, { "idempotency_key_reused", BBF_E_CONFLICT }, { "idempotency_in_progress", BBF_E_BUSY },
    { "id_collision", BBF_E_CONFLICT }, { "active_run", BBF_E_BUSY }, { "snapshot_required", BBF_E_STATE },
    { "consent_required", BBF_E_FORBIDDEN }, { "checksum_mismatch", BBF_E_VERIFY }, { "object_not_ready", BBF_E_STATE },
    { "intent_expired", BBF_E_STATE }, { "payload_too_large", BBF_E_UNSAFE }, { "unsupported_media_type", BBF_E_UNSUPPORTED },
    { "rate_limited", BBF_E_BUSY }, { "quota_exceeded", BBF_E_BUSY }, { "capability_unavailable", BBF_E_UNAVAILABLE },
    { "provider_error", BBF_E_NETWORK }, { "service_unavailable", BBF_E_NETWORK }, { "internal_error", BBF_E_INTERNAL }
};

int bbf__api_problem_status(const char *code, int http) {
    size_t i;
    if (code) for (i = 0; i < sizeof k_problems / sizeof k_problems[0]; i++) if (!strcmp(code, k_problems[i].code)) return k_problems[i].st;
    /* unknown code: classified by status (SPEC §5.1) */
    switch (http) {
        case 400: case 428: return BBF_E_ARG;
        case 401: case 403: return BBF_E_FORBIDDEN;
        case 404: return BBF_E_NOT_FOUND;
        case 409: return BBF_E_CONFLICT;
        case 410: return BBF_E_STATE;
        case 413: return BBF_E_UNSAFE;
        case 415: return BBF_E_UNSUPPORTED;
        case 422: return BBF_E_FORMAT;
        case 429: return BBF_E_BUSY;
        case 500: return BBF_E_INTERNAL;
        case 503: return BBF_E_NETWORK;
        default: return http >= 500 ? BBF_E_NETWORK : BBF_E_ARG;
    }
}

/* QA-PH03-02: canonical authority check. "https://host[:port]" or, for plaintext, "http://" followed by EXACTLY
 * 127.0.0.1, localhost or [::1] (optionally ":port"), with nothing after. port: 1..65535, decimal, no leading zero. */
static int port_ok(const char *p) {
    unsigned long v = 0;
    size_t i;
    if (!p[0] || p[0] == '0') return 0;
    for (i = 0; p[i]; i++) {
        if (i >= 5 || p[i] < '0' || p[i] > '9') return 0;
        v = v * 10 + (unsigned long)(p[i] - '0');
    }
    return v >= 1 && v <= 65535;
}

static int origin_ok(const char *o) {
    const char *h, *rest;
    size_t i, n, hl;
    int tls;
    if (!o) return 0;
    if (!strncmp(o, "https://", 8)) { h = o + 8; tls = 1; }
    else if (!strncmp(o, "http://", 7)) { h = o + 7; tls = 0; }
    else return 0;
    n = strlen(h);
    if (n == 0 || n >= API_ORIGIN_MAX - 8) return 0;
    if (h[0] == '[') {                                  /* bracketed IPv6 literal */
        const char *e = strchr(h, ']');
        if (!e || e == h + 1) return 0;
        hl = (size_t)(e - h) + 1;
        for (i = 1; i + 1 < hl; i++) {
            char c = h[i];
            if (!((c >= 'a' && c <= 'f') || (c >= '0' && c <= '9') || c == ':' || c == '.')) return 0;
        }
    } else {
        hl = strcspn(h, ":");
        if (hl == 0) return 0;
        for (i = 0; i < hl; i++) {
            char c = h[i];
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) return 0;
        }
        if (h[0] == '.' || h[0] == '-' || h[hl - 1] == '.' || h[hl - 1] == '-') return 0;
    }
    rest = h + hl;
    if (*rest) {
        if (*rest != ':' || !port_ok(rest + 1)) return 0;
    }
    if (!tls) {                                         /* plaintext only to an exact loopback host */
        if (!((hl == 9 && !strncmp(h, "127.0.0.1", 9)) || (hl == 9 && !strncmp(h, "localhost", 9)) || (hl == 5 && !strncmp(h, "[::1]", 5))))
            return 0;
    }
    return 1;
}

static size_t origin_prefix(const char *url) {          /* length of "scheme://authority" */
    const char *p = strstr(url, "://");
    size_t n;
    if (!p) return 0;
    n = (size_t)(p - url) + 3;
    while (url[n] && url[n] != '/' && url[n] != '?' && url[n] != '#') n++;
    return n;
}

static int path_ok(const char *p, int query) {
    size_t i;
    if (!p) return query;
    if (!query && (p[0] != '/' || strstr(p, "//") || strstr(p, "/../") || strstr(p, "/./"))) return 0;
    if (!query) { size_t n = strlen(p); if (n >= 3 && !strcmp(p + n - 3, "/..")) return 0; }
    for (i = 0; p[i]; i++) {
        unsigned char c = (unsigned char)p[i];
        if (c <= 0x20 || c >= 0x7f || c == '#' || c == '\\' || c == '"' || c == '<' || c == '>' || c == '{' || c == '}' || c == '|' || c == '^' || c == '`') return 0;
        if (!query && c == '?') return 0;
    }
    return 1;
}

static int hname_ok(const char *n, size_t len) {
    size_t i;
    if (len == 0 || len > 64) return 0;
    for (i = 0; i < len; i++) {
        char c = n[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return 0;
    }
    return 1;
}
static int ieqn(const char *a, size_t n, const char *b) {
    size_t i;
    if (strlen(b) != n) return 0;
    for (i = 0; i < n; i++) { char x = a[i], y = b[i]; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; if (x != y) return 0; }
    return 1;
}

typedef struct sbuf { char *p; size_t n, cap; int bad; } sbuf;
static void sb_add(sbuf *b, const char *s) {
    size_t l = strlen(s);
    if (b->bad) return;
    if (b->n + l + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 512;
        char *np;
        while (nc < b->n + l + 1) nc *= 2;
        if (!(np = (char *)realloc(b->p, nc))) { b->bad = 1; return; }
        b->p = np;
        b->cap = nc;
    }
    memcpy(b->p + b->n, s, l + 1);
    b->n += l;
}
static int sb_header(sbuf *b, const char *name, const char *value) {
    if (!value) return 1;
    if (!bbf__net_header_value_ok(value, API_HV_MAX)) return 0;
    sb_add(b, name); sb_add(b, ": "); sb_add(b, value); sb_add(b, "\r\n");
    return !b->bad;
}

static const char *method_name(int m) {
    switch (m) {
        case BBF_API_GET: return "GET"; case BBF_API_POST: return "POST"; case BBF_API_PUT: return "PUT";
        case BBF_API_PATCH: return "PATCH"; case BBF_API_DELETE: return "DELETE"; case BBF_API_HEAD: return "HEAD";
        default: return NULL;
    }
}

static char *dup0(const char *s) { return s ? bbf_strdup(s) : NULL; }

/* ------------------------------------------------------------------ event queue */
static void wake(bbf_api *a) { if (a->wake) a->wake(a->wake_user); }

/* takes ownership of buf */
static void push(bbf_api *a, areq *r, const bbf_api_event *ev, char *buf) {
    qev *q = (qev *)calloc(1, sizeof *q);
    if (!q) { bbf_free(buf); return; }     /* out of memory: the event is lost; DONE is retried by the worker */
    q->ev = *ev;
    q->buf = buf;
    if (ev->kind == BBF_API_EV_SSE) q->rq = r;
    bbf_mutex_lock(a->mu);
    if (q->rq) r->queued++;
    if (a->qtail) a->qtail->next = q; else a->qhead = q;
    a->qtail = q;
    bbf_mutex_unlock(a->mu);
    wake(a);
}

static void ev_init(bbf_api_event *e, uint64_t id, int kind) {
    memset(e, 0, sizeof *e);
    e->abi = BBF_API_CLIENT_ABI;
    e->size = (uint32_t)sizeof *e;
    e->request_id = id;
    e->kind = kind;
    e->response.abi = BBF_API_CLIENT_ABI;
    e->response.size = (uint32_t)sizeof e->response;
    e->response.retry_after_s = e->response.event_seq = e->response.sync_seq = -1;
}

static void auth_changed(bbf_api *a) {
    bbf_api_event e;
    ev_init(&e, 0, BBF_API_EV_AUTH_CHANGED);
    push(a, NULL, &e, NULL);
}

/* called with mu held: erase tokens in memory, cancel every authorised request (bearer, SSE) */
static void erase_tokens_locked(bbf_api *a, int delete_cred) {
    areq *r;
    if (delete_cred && a->account[0]) bbf__cred_delete(a->origin, a->account);
    bbf__wipe(a->access, sizeof a->access);
    bbf__wipe(a->refresh, sizeof a->refresh);
    a->account[0] = 0;
    a->tok_gen++;
    for (r = a->reqs; r; r = r->next)
        if (!r->finished && (r->auth == BBF_API_AUTH_BEARER || r->auth == BBF_API_AUTH_LOGOUT)) r->cancel = 2;
    bbf_cond_broadcast(a->cv);
}

/* ------------------------------------------------------------------ one HTTP exchange */
typedef struct xfer {
    bbf_api *a;
    areq *r;
    bbf__net_head head;
    bbf__net_conn *conn;
    /* upload */
    bbf_file *f;
    bbf_sha256_ctx sha;
    uint64_t done, size;
    double last_prog;
    int verify_failed;
} xfer;

static int body_mem(void *u, void *buf, size_t cap, size_t *got, bbf_error *err) {
    xfer *x = (xfer *)u;
    size_t left = x->r->body_len - (size_t)x->done;
    (void)err;
    *got = left < cap ? left : cap;
    memcpy(buf, x->r->body + x->done, *got);
    x->done += *got;
    return BBF_OK;
}

static void progress(xfer *x, int force) {
    double now = bbf_now();
    bbf_api_event e;
    if (!force && now - x->last_prog < 0.1) return;
    x->last_prog = now;
    ev_init(&e, x->r->id, BBF_API_EV_PROGRESS);
    e.done = x->done;
    e.total = x->size;
    push(x->a, x->r, &e, NULL);
}

static int body_file(void *u, void *buf, size_t cap, size_t *got, bbf_error *err) {
    xfer *x = (xfer *)u;
    int rc = bbf_file_read(x->f, buf, cap, got, err);
    if (rc != BBF_OK) return rc;
    if (*got == 0 || x->done + *got > x->size) { x->verify_failed = 1; return bbf_err(err, BBF_E_VERIFY, "api", "upload source changed size while sending"); }
    bbf_sha256_update(&x->sha, buf, *got);
    x->done += *got;
    if (x->done == x->size) {
        /* last chunk: verify BEFORE it is handed to the transport, so a mismatching file never completes the body */
        uint8_t d[32];
        char hex[65];
        bbf_sha256_final(&x->sha, d);
        bbf_hex_encode(d, 32, hex);
        if (strcmp(hex, x->r->exp_sha)) { x->verify_failed = 1; return bbf_err(err, BBF_E_VERIFY, "api", "upload source does not match the declared SHA-256"); }
    }
    progress(x, x->done == x->size);
    return BBF_OK;
}

/* open one hop; url fully built; returns status, fills x->head/x->conn */
static int open_hop(xfer *x, const char *url, const char *method, const char *headers, uint64_t body_len,
                    int (*rd)(void *, void *, size_t, size_t *, bbf_error *), int incremental, double deadline, bbf_error *err) {
    bbf__net_hop hop;
    int rc;
    uint32_t tok = bbf__net_auth_token();
    if (x->r->grant == 0 || !bbf__net_grant_valid(x->r->grant) || tok == 0)
        return bbf_err(err, BBF_E_FORBIDDEN, "api", "network access is not granted to this client");
    if ((rc = bbf_net_url_policy(url, err)) != BBF_OK) return rc;
    memset(&hop, 0, sizeof hop);
    hop.url = url;
    hop.connect_timeout_ms = x->a->conn_ms;
    hop.deadline = deadline;
    hop.cancel = &x->r->cancel;
    hop.auth_token = tok;
    hop.grant = x->r->grant;
    hop.method = method;
    hop.headers = headers;
    hop.body_len = body_len;
    hop.body_read = rd;
    hop.body_user = x;
    hop.incremental = incremental;
    bbf__net_head_init(&x->head);
    x->conn = NULL;
    x->done = 0;
    return bbf__net_backend_open(&hop, &x->head, &x->conn, err);
}

/* reads the whole (bounded) body into *out (NUL-terminated, bbf_alloc) */
static int read_body(xfer *x, uint64_t bound, double deadline, char **out, size_t *len, bbf_error *err) {
    size_t n = 0, cap = 0;
    char *b = NULL;
    *out = NULL;
    *len = 0;
    if (x->head.content_length >= 0 && (uint64_t)x->head.content_length > bound)
        return bbf_err(err, BBF_E_UNSAFE, "api", "response (%lld bytes) exceeds the bound (%llu)", (long long)x->head.content_length, (unsigned long long)bound);
    for (;;) {
        size_t got = 0;
        int rc;
        if (n + 16384 + 1 > cap) {
            size_t nc = cap ? cap * 2 : 16384 + 1;
            char *nb;
            if (nc > bound + 16384 + 1) nc = (size_t)bound + 16384 + 1;
            if (!(nb = (char *)realloc(b, nc))) { free(b); return bbf_err(err, BBF_E_INTERNAL, "api", "out of memory"); }
            b = nb;
            cap = nc;
        }
        if (bbf_now() > deadline) { free(b); return bbf_err(err, BBF_E_TIMEOUT, "api", "total timeout"); }
        rc = bbf__net_backend_read(x->conn, b + n, cap - n - 1 < 16384 ? cap - n - 1 : 16384, &got, err);
        if (rc != BBF_OK) { free(b); return rc; }
        if (got == 0) break;
        n += got;
        if (n > bound) { free(b); return bbf_err(err, BBF_E_UNSAFE, "api", "response exceeds the bound (%llu bytes)", (unsigned long long)bound); }
    }
    if (x->head.content_length >= 0 && (uint64_t)x->head.content_length != n) { free(b); return bbf_err(err, BBF_E_NETWORK, "api", "body shorter than Content-Length"); }
    {
        char *o = (char *)bbf_alloc(n + 1);
        if (!o) { free(b); return bbf_err(err, BBF_E_INTERNAL, "api", "out of memory"); }
        if (n) memcpy(o, b, n);
        o[n] = 0;
        free(b);
        *out = o;
        *len = n;
    }
    return BBF_OK;
}

static void fill_problem(bbf_api_response *rs, const char *body, size_t len) {
    bj_doc *d = bj_parse(body, len, 16, NULL);
    const bj_val *r = bj_root(d), *v;
    if (bj_is(r, BJ_OBJ)) {
        const char *code = bj_str(bj_get(r, "code")), *tr = bj_str(bj_get(r, "trace_id"));
        size_t i, ok = code != NULL;
        if (code) for (i = 0; code[i] && ok; i++) ok = (code[i] >= 'a' && code[i] <= 'z') || (code[i] >= '0' && code[i] <= '9') || code[i] == '_' || code[i] == '.';
        if (ok && strlen(code) < sizeof rs->problem_code) bbf_strlcpy(rs->problem_code, code, sizeof rs->problem_code);
        if (tr && strlen(tr) < sizeof rs->trace_id) {
            for (i = 0; tr[i] && ((tr[i] >= '0' && tr[i] <= '9') || (tr[i] >= 'a' && tr[i] <= 'f')); i++) {}
            if (!tr[i]) bbf_strlcpy(rs->trace_id, tr, sizeof rs->trace_id);
        }
        v = bj_get(r, "retryable");
        rs->retryable = bj_is(v, BJ_TRUE);
    }
    bj_free(d);
}

static void head_to_response(bbf_api_response *rs, const bbf__net_head *h) {
    rs->http_status = h->status;
    rs->retry_after_s = h->retry_after;
    rs->event_seq = h->event_seq;
    rs->sync_seq = h->sync_seq;
    if (strlen(h->etag) < sizeof rs->etag) bbf_strlcpy(rs->etag, h->etag, sizeof rs->etag);
}

static void abort_reason(int st, char *out, size_t cap, volatile int *cancel) {
    if (st == BBF_CANCELLED) bbf_strlcpy(out, cancel && *cancel == 2 ? "signed_out" : "cancelled", cap);
    else if (st == BBF_E_FORBIDDEN) bbf_strlcpy(out, "revoked", cap);
    else if (st == BBF_E_TIMEOUT) bbf_strlcpy(out, "inactivity", cap);
    else bbf_strlcpy(out, "closed", cap);
}

/* ------------------------------------------------------------------ auth */
/* parses a TokenPair; on success stores it (under mu) and returns the account id via acct */
static int store_tokens(bbf_api *a, const bj_val *r, char *acct) {
    const char *at = bj_str(bj_get(r, "access_token")), *rt = bj_str(bj_get(r, "refresh_token")),
               *sid = bj_str(bj_get(r, "session_id"));
    const bj_val *account = bj_get(r, "account");
    const char *id = bj_str(bj_get(account, "id"));
    if (!bbf__api_token_ok(at, "bbat_") || !bbf__api_token_ok(rt, "bbrt_") || !bj_is_uuid(sid) || !bj_is_uuid(id) ||
        strlen(at) >= API_TOKEN_MAX || strlen(rt) >= API_TOKEN_MAX)
        return BBF_E_FORMAT;
    bbf_mutex_lock(a->mu);
    if (a->account[0] && strcmp(a->account, id)) bbf__cred_delete(a->origin, a->account);
    bbf_strlcpy(a->access, at, sizeof a->access);
    bbf_strlcpy(a->refresh, rt, sizeof a->refresh);
    bbf_strlcpy(a->account, id, sizeof a->account);
    a->tok_gen++;
    if (bbf__cred_save(a->origin, id, rt) != BBF_OK) bbf_log(BBF_LOG_WARN, "api", "refresh token could not be stored (session lasts for this run only)");
    bbf_cond_broadcast(a->cv);
    bbf_mutex_unlock(a->mu);
    bbf_strlcpy(acct, id, 37);
    return BBF_OK;
}

/* copies obj without the token members (raw member spans, byte-for-byte) */
static char *strip_tokens(const bj_val *obj, size_t *len) {
    sbuf b;
    const bj_val *c;
    int first = 1;
    memset(&b, 0, sizeof b);
    sb_add(&b, "{");
    for (c = obj->child; c; c = c->next) {
        char *m;
        if ((c->keylen == 12 && !memcmp(c->key, "access_token", 12)) || (c->keylen == 13 && !memcmp(c->key, "refresh_token", 13))) continue;
        if (!first) sb_add(&b, ",");
        first = 0;
        m = (char *)malloc(c->member_rawlen + 1);
        if (!m) { b.bad = 1; break; }
        memcpy(m, c->member_raw, c->member_rawlen);
        m[c->member_rawlen] = 0;
        sb_add(&b, m);
        free(m);
    }
    sb_add(&b, "}");
    if (b.bad) { free(b.p); return NULL; }
    {
        char *o = bbf_strdup(b.p);
        *len = b.n;
        free(b.p);
        return o;
    }
}

static int build_api_url(bbf_api *a, const areq *r, const char *path, char *url) {
    int n = snprintf(url, API_URL_MAX, "%s%s%s%s%s", a->origin, a->base, path, r && r->query ? "?" : "", r && r->query ? r->query : "");
    return n > 0 && n < API_URL_MAX;
}

/* single-flight refresh. seen_gen: token generation the failed request used. BBF_OK: a newer access token exists. */
static int refresh_tokens(bbf_api *a, areq *r, uint64_t seen_gen, bbf_error *err) {
    char rt[API_TOKEN_MAX], body[512], esc[API_TOKEN_MAX + 8], url[API_URL_MAX];
    xfer x;
    areq tmp;
    int rc;
    char *resp = NULL;
    size_t rl = 0;
    bbf_mutex_lock(a->mu);
    while (a->refreshing && !a->closing && !r->cancel) bbf_cond_wait(a->cv, a->mu, 100);
    /* QA-PH03-01: a request cancelled while it waits (or before it would claim the refresh) never starts a refresh of its
     * own: the in-flight owner keeps `refreshing` and rotates the token once; re-presenting the same refresh token would
     * trip SPEC §3 reuse detection and revoke the session family. Shutdown (closing) keeps its existing outcome below. */
    if (r->cancel && !a->closing) { bbf_mutex_unlock(a->mu); return bbf_err(err, BBF_CANCELLED, "api", "cancelled while waiting for the token refresh"); }
    if (a->tok_gen != seen_gen && a->access[0]) { bbf_mutex_unlock(a->mu); return BBF_OK; }     /* someone refreshed */
    if (!a->refresh[0] || a->closing) { bbf_mutex_unlock(a->mu); return bbf_err(err, BBF_E_FORBIDDEN, "api", "not signed in"); }
    a->refreshing = 1;
    bbf_strlcpy(rt, a->refresh, sizeof rt);
    bbf_mutex_unlock(a->mu);

    bj_escape(esc, sizeof esc, rt);
    snprintf(body, sizeof body, "{\"refresh_token\":%s,\"device_id\":\"%s\"}", esc, a->device);
    bbf__wipe(rt, sizeof rt);
    bbf__wipe(esc, sizeof esc);
    memset(&tmp, 0, sizeof tmp);
    tmp.api = a;
    tmp.id = r->id;
    tmp.body = body;
    tmp.body_len = strlen(body);
    tmp.grant = r->grant;
    tmp.cancel = 0;
    memset(&x, 0, sizeof x);
    x.a = a;
    x.r = &tmp;
    rc = build_api_url(a, NULL, "/auth/refresh", url) ? BBF_OK : bbf_err(err, BBF_E_ARG, "api", "URL too long");
    if (rc == BBF_OK) {
        double dl = bbf_now() + a->req_ms / 1000.0;
        rc = open_hop(&x, url, "POST", "Accept: application/json\r\nContent-Type: application/json\r\n", tmp.body_len, body_mem, 0, dl, err);
        if (rc == BBF_OK) {
            rc = read_body(&x, a->json_max, dl, &resp, &rl, err);
            bbf__net_backend_close(x.conn);
        }
    }
    bbf__wipe(body, sizeof body);
    if (rc != BBF_OK) {                 /* transport failure: tokens kept (the rotation may or may not have happened) */
        bbf_mutex_lock(a->mu);
        a->refreshing = 0;
        bbf_cond_broadcast(a->cv);
        bbf_mutex_unlock(a->mu);
        return rc;
    }
    if (x.head.status == 200) {
        bj_doc *d = bj_parse(resp, rl, 16, NULL);
        char acct[37];
        rc = bj_is(bj_root(d), BJ_OBJ) ? store_tokens(a, bj_root(d), acct) : BBF_E_FORMAT;
        bj_free(d);
        bbf__wipe(resp, rl);
        bbf_free(resp);
        bbf_mutex_lock(a->mu);
        a->refreshing = 0;
        bbf_cond_broadcast(a->cv);
        bbf_mutex_unlock(a->mu);
        if (rc != BBF_OK) return bbf_err(err, BBF_E_FORMAT, "api", "refresh response is not a valid TokenPair");
        auth_changed(a);
        return BBF_OK;
    }
    bbf_free(resp);
    bbf_mutex_lock(a->mu);
    a->refreshing = 0;
    if (x.head.status == 401 || x.head.status == 403) erase_tokens_locked(a, 1);   /* session_revoked / reuse detected */
    bbf_cond_broadcast(a->cv);
    bbf_mutex_unlock(a->mu);
    if (x.head.status == 401 || x.head.status == 403) {
        auth_changed(a);
        return bbf_err(err, BBF_E_FORBIDDEN, "api", "session revoked: sign in again");
    }
    return bbf_err(err, bbf__api_problem_status(NULL, x.head.status), "api", "refresh failed (HTTP %d)", x.head.status);
}

/* ------------------------------------------------------------------ JSON requests */
static int run_json(bbf_api *a, areq *r, bbf_api_response *rs, char **body_out, bbf_error *err) {
    char url[API_URL_MAX];
    int attempt, rc = BBF_OK;
    const char *m = method_name(r->method);
    if (!build_api_url(a, r, r->path, url)) return bbf_err(err, BBF_E_ARG, "api", "URL too long");
    for (attempt = 0; attempt < 2; attempt++) {
        sbuf h;
        xfer x;
        uint64_t gen = 0;
        double dl = bbf_now() + (r->timeout_ms ? r->timeout_ms : a->req_ms) / 1000.0;
        char *resp = NULL;
        size_t rl = 0;
        memset(&h, 0, sizeof h);
        memset(&x, 0, sizeof x);
        x.a = a;
        x.r = r;
        if (r->auth == BBF_API_AUTH_BEARER || r->auth == BBF_API_AUTH_LOGOUT) {
            char auth[API_TOKEN_MAX + 16];
            bbf_mutex_lock(a->mu);
            gen = a->tok_gen;
            if (a->access[0]) snprintf(auth, sizeof auth, "Bearer %s", a->access); else auth[0] = 0;
            bbf_mutex_unlock(a->mu);
            if (!auth[0]) {
                if ((rc = refresh_tokens(a, r, gen, err)) != BBF_OK) {
                    rs->http_status = 0;
                    bbf_strlcpy(rs->problem_code, "unauthenticated", sizeof rs->problem_code);
                    return rc;
                }
                bbf_mutex_lock(a->mu);
                gen = a->tok_gen;
                snprintf(auth, sizeof auth, "Bearer %s", a->access);
                bbf_mutex_unlock(a->mu);
            }
            sb_header(&h, "Authorization", auth);           /* API origin only: url was built from a->origin */
            bbf__wipe(auth, sizeof auth);
        }
        sb_add(&h, r->headers ? r->headers : "");
        if (h.bad) { free(h.p); return bbf_err(err, BBF_E_INTERNAL, "api", "out of memory"); }
        rc = open_hop(&x, url, m, h.p, r->body_len, r->body_len ? body_mem : NULL, 0, dl, err);
        bbf__wipe(h.p, h.n);
        free(h.p);
        if (rc != BBF_OK) {
            head_to_response(rs, &x.head);
            rs->outcome_unknown = x.head.request_sent && r->method != BBF_API_GET && r->method != BBF_API_HEAD && rc != BBF_E_ARG;
            return rc;
        }
        head_to_response(rs, &x.head);
        if (x.head.status >= 300 && x.head.status < 400) {
            bbf__net_backend_close(x.conn);
            bbf_strlcpy(rs->problem_code, "invalid_request", sizeof rs->problem_code);
            return bbf_err(err, BBF_E_FORBIDDEN, "api", "API redirect refused (HTTP %d)", x.head.status);
        }
        rc = r->method == BBF_API_HEAD ? BBF_OK : read_body(&x, r->max_bytes < a->json_max ? r->max_bytes : a->json_max, dl, &resp, &rl, err);
        bbf__net_backend_close(x.conn);
        if (rc != BBF_OK) {
            rs->outcome_unknown = x.head.status >= 200 && x.head.status < 300 && r->method != BBF_API_GET && r->method != BBF_API_HEAD;
            return rc;
        }
        if (x.head.status >= 200 && x.head.status < 300) {
            if (r->auth == BBF_API_AUTH_LOGIN && x.head.status == 200) {
                bj_doc *d = bj_parse(resp, rl, 16, NULL);
                char acct[37];
                size_t sl = 0;
                char *stripped = NULL;
                if (!bj_is(bj_root(d), BJ_OBJ) || store_tokens(a, bj_root(d), acct) != BBF_OK || !(stripped = strip_tokens(bj_root(d), &sl))) {
                    bj_free(d);
                    bbf__wipe(resp, rl);
                    bbf_free(resp);
                    return bbf_err(err, BBF_E_FORMAT, "api", "login response is not a valid TokenPair");
                }
                bj_free(d);
                bbf__wipe(resp, rl);
                bbf_free(resp);
                resp = stripped;
                rl = sl;
                auth_changed(a);
            }
            *body_out = resp;
            rs->body_len = rl;
            bbf_err_clear(err);
            return BBF_OK;
        }
        fill_problem(rs, resp, rl);
        rc = bbf__api_problem_status(rs->problem_code[0] ? rs->problem_code : NULL, x.head.status);
        if (x.head.status == 401 && r->auth == BBF_API_AUTH_BEARER && attempt == 0 &&
            (!strcmp(rs->problem_code, "token_expired") || !strcmp(rs->problem_code, "unauthenticated") || !rs->problem_code[0])) {
            int rrc = refresh_tokens(a, r, gen, err);
            if (rrc == BBF_CANCELLED) {                    /* cancelled waiter: no refresh of its own, no replay */
                bbf_free(resp);
                abort_reason(rrc, rs->stop_reason, sizeof rs->stop_reason, &r->cancel);
                return rrc;
            }
            if (rrc == BBF_OK && r->replayable) {          /* replay only idempotent or keyed requests */
                bbf_free(resp);
                memset(rs->problem_code, 0, sizeof rs->problem_code);
                continue;
            }
        } else if (x.head.status == 401 && !strcmp(rs->problem_code, "session_revoked")) {
            bbf_mutex_lock(a->mu);
            erase_tokens_locked(a, 1);
            bbf_mutex_unlock(a->mu);
            auth_changed(a);
        }
        *body_out = resp;
        rs->body_len = rl;
        return bbf_err(err, rc, "api", "HTTP %d %s", x.head.status, rs->problem_code);
    }
    return rc;
}

/* ------------------------------------------------------------------ SSE */
typedef struct sse_ctx {
    bbf_api *a;
    areq *r;
    xfer *x;
    int64_t last;
    char reason[24];
} sse_ctx;

static int on_frame(void *u, const char *id, const char *event, const char *data, size_t len) {
    sse_ctx *s = (sse_ctx *)u;
    bbf_api *a = s->a;
    areq *r = s->r;
    bbf_api_frame_info fi;
    bbf_api_event e;
    int res = bbf_api_sse_frame(r->sse_stream, &s->last, id, event, data, len, &fi);
    char *copy;
    switch (res) {
        case BBF_API_FRAME_DUPLICATE: case BBF_API_FRAME_IGNORED: return 0;
        case BBF_API_FRAME_GAP: bbf_strlcpy(s->reason, "gap", sizeof s->reason); break;
        case BBF_API_FRAME_MALFORMED: bbf_strlcpy(s->reason, "malformed", sizeof s->reason); break;
        case BBF_API_FRAME_UNSUPPORTED: bbf_strlcpy(s->reason, "unsupported", sizeof s->reason); break;
        default: break;
    }
    if (res != BBF_API_FRAME_APPLY && res != BBF_API_FRAME_RESET) return 1;
    /* backpressure: stop reading the socket while this stream's queue is full (bounded memory) */
    bbf_mutex_lock(a->mu);
    if (r->queued >= (int)a->queue_max) {
        bbf__net_backend_set_deadline(s->x->conn, bbf_now() + 86400.0);   /* waiting on the UI is not inactivity */
        while (r->queued >= (int)a->queue_max && !r->cancel && !a->closing && bbf__net_grant_valid(r->grant))
            bbf_cond_wait(a->cv, a->mu, 100);
        bbf__net_backend_set_deadline(s->x->conn, bbf_now() + a->inact_ms / 1000.0);
    }
    bbf_mutex_unlock(a->mu);
    if (r->cancel || !bbf__net_grant_valid(r->grant)) { bbf_strlcpy(s->reason, r->cancel == 2 ? "signed_out" : r->cancel ? "cancelled" : "revoked", sizeof s->reason); return 1; }
    ev_init(&e, r->id, BBF_API_EV_SSE);
    e.seq = fi.seq;
    bbf_strlcpy(e.type, fi.type, sizeof e.type);
    copy = (char *)bbf_alloc(len + 1);
    if (!copy) { bbf_strlcpy(s->reason, "closed", sizeof s->reason); return 1; }
    memcpy(copy, data, len);
    copy[len] = 0;
    e.data = copy;
    e.data_len = len;
    push(a, r, &e, copy);
    if (res == BBF_API_FRAME_RESET) { bbf_strlcpy(s->reason, "reset", sizeof s->reason); return 1; }
    return 0;
}

static int run_sse(bbf_api *a, areq *r, bbf_api_response *rs, char **body_out, bbf_error *err) {
    char url[API_URL_MAX], auth[API_TOKEN_MAX + 16];
    sbuf h;
    xfer x;
    sse_ctx s;
    bbf_sse_parser p;
    int rc;
    uint64_t gen;
    double dl = bbf_now() + a->inact_ms / 1000.0;
    if (!build_api_url(a, r, r->path, url)) return bbf_err(err, BBF_E_ARG, "api", "URL too long");
    bbf_mutex_lock(a->mu);
    gen = a->tok_gen;
    if (a->access[0]) snprintf(auth, sizeof auth, "Bearer %s", a->access); else auth[0] = 0;
    bbf_mutex_unlock(a->mu);
    if (!auth[0]) {
        if ((rc = refresh_tokens(a, r, gen, err)) != BBF_OK) { bbf_strlcpy(rs->problem_code, "unauthenticated", sizeof rs->problem_code); return rc; }
        bbf_mutex_lock(a->mu);
        snprintf(auth, sizeof auth, "Bearer %s", a->access);
        bbf_mutex_unlock(a->mu);
    }
    memset(&h, 0, sizeof h);
    sb_header(&h, "Authorization", auth);
    bbf__wipe(auth, sizeof auth);
    sb_add(&h, r->headers ? r->headers : "");
    memset(&x, 0, sizeof x);
    x.a = a;
    x.r = r;
    rc = h.bad ? bbf_err(err, BBF_E_INTERNAL, "api", "out of memory") : open_hop(&x, url, "GET", h.p, 0, NULL, 1, dl, err);
    if (h.p) bbf__wipe(h.p, h.n);
    free(h.p);
    head_to_response(rs, &x.head);
    if (rc != BBF_OK) { abort_reason(rc, rs->stop_reason, sizeof rs->stop_reason, &r->cancel); return rc; }
    if (x.head.status != 200) {
        char *resp = NULL;
        size_t rl = 0;
        if (x.head.status >= 300 && x.head.status < 400) {
            bbf__net_backend_close(x.conn);
            bbf_strlcpy(rs->problem_code, "invalid_request", sizeof rs->problem_code);
            return bbf_err(err, BBF_E_FORBIDDEN, "api", "API redirect refused");
        }
        rc = read_body(&x, a->json_max, bbf_now() + a->req_ms / 1000.0, &resp, &rl, err);
        bbf__net_backend_close(x.conn);
        if (rc == BBF_OK) { fill_problem(rs, resp, rl); *body_out = resp; rs->body_len = rl; }
        if (x.head.status == 401 && !strcmp(rs->problem_code, "session_revoked")) {
            bbf_mutex_lock(a->mu); erase_tokens_locked(a, 1); bbf_mutex_unlock(a->mu); auth_changed(a);
        } else if (x.head.status == 401 && refresh_tokens(a, r, gen, NULL) == BBF_OK) {
            bbf_strlcpy(rs->stop_reason, "auth_refreshed", sizeof rs->stop_reason);   /* caller resubscribes */
        }
        return bbf_err(err, bbf__api_problem_status(rs->problem_code[0] ? rs->problem_code : NULL, x.head.status), "api", "HTTP %d", x.head.status);
    }
    /* opened: watermark W (fresh) or the resumed position */
    memset(&s, 0, sizeof s);
    s.a = a;
    s.r = r;
    s.x = &x;
    s.last = r->last_event >= 0 ? r->last_event : (x.head.event_seq >= 0 ? x.head.event_seq : 0);
    {
        bbf_api_event e;
        ev_init(&e, r->id, BBF_API_EV_SSE_OPEN);
        e.seq = s.last;
        head_to_response(&e.response, &x.head);
        push(a, r, &e, NULL);
    }
    if (bbf_sse_init(&p, a->line_max, a->event_max, on_frame, &s) != BBF_OK) { bbf__net_backend_close(x.conn); return bbf_err(err, BBF_E_INTERNAL, "api", "out of memory"); }
    for (;;) {
        char chunk[4096];
        size_t got = 0;
        int prc;
        rc = bbf__net_backend_read(x.conn, chunk, sizeof chunk, &got, err);
        if (rc != BBF_OK) { abort_reason(rc, rs->stop_reason, sizeof rs->stop_reason, &r->cancel); break; }
        if (got == 0) { bbf_sse_end(&p); bbf_strlcpy(rs->stop_reason, "closed", sizeof rs->stop_reason); rc = BBF_OK; break; }
        bbf__net_backend_set_deadline(x.conn, bbf_now() + a->inact_ms / 1000.0);
        prc = bbf_sse_feed(&p, chunk, got);
        if (prc == BBF_SSE_STOPPED) {
            bbf_strlcpy(rs->stop_reason, s.reason[0] ? s.reason : "closed", sizeof rs->stop_reason);
            if (!strcmp(rs->stop_reason, "cancelled") || !strcmp(rs->stop_reason, "signed_out")) rc = BBF_CANCELLED;
            else if (!strcmp(rs->stop_reason, "revoked")) rc = BBF_E_FORBIDDEN;
            else rc = BBF_OK;
            break;
        }
        if (prc != BBF_SSE_OK) {
            bbf_strlcpy(rs->stop_reason, prc == BBF_SSE_ERR_UTF8 ? "invalid_utf8" : "oversized", sizeof rs->stop_reason);
            rc = BBF_OK;
            break;
        }
    }
    bbf_sse_free(&p);
    bbf__net_backend_close(x.conn);
    rs->event_seq = s.last;              /* last applied position (the next Last-Event-ID) */
    if (!strcmp(rs->stop_reason, "gap") || !strcmp(rs->stop_reason, "malformed") || !strcmp(rs->stop_reason, "unsupported") ||
        !strcmp(rs->stop_reason, "invalid_utf8") || !strcmp(rs->stop_reason, "oversized")) {
        bbf_api_event e;
        ev_init(&e, r->id, BBF_API_EV_SSE_GAP);
        e.seq = s.last;
        bbf_strlcpy(e.type, rs->stop_reason, sizeof e.type);
        push(a, r, &e, NULL);
    }
    if (rc == BBF_E_TIMEOUT) bbf_strlcpy(rs->stop_reason, "inactivity", sizeof rs->stop_reason);
    return rc;
}

/* ------------------------------------------------------------------ transfers */
static int storage_origin_ok(bbf_api *a, const char *url) {
    size_t n = origin_prefix(url);
    int i;
    if (!n || n >= API_ORIGIN_MAX) return 0;
    for (i = 0; i < a->nstorage; i++) if (strlen(a->storage[i]) == n && !strncmp(a->storage[i], url, n)) return 1;
    return 0;
}

static int run_upload(bbf_api *a, areq *r, bbf_api_response *rs, char **body_out, bbf_error *err) {
    xfer x;
    int rc, reason = 0;
    uint64_t sz = 0;
    double dl = bbf_now() + (r->timeout_ms ? r->timeout_ms : a->req_ms) / 1000.0;
    memset(&x, 0, sizeof x);
    x.a = a;
    x.r = r;
    if ((rc = bbf_path_check_local(r->local_path, &reason, err)) != BBF_OK) return rc;   /* never hydrates placeholders */
    if ((rc = bbf_file_open(r->local_path, BBF_FILE_READ, r->max_bytes, &x.f, err)) != BBF_OK) return rc;   /* no-follow */
    bbf_file_size(x.f, &sz);
    if (sz != r->exp_size || sz > r->max_bytes) {
        bbf_file_close(x.f);
        return bbf_err(err, BBF_E_VERIFY, "api", "upload source size %llu differs from the declared %llu", (unsigned long long)sz, (unsigned long long)r->exp_size);
    }
    x.size = sz;
    bbf_sha256_init(&x.sha);
    rc = open_hop(&x, r->url, "PUT", r->headers, sz, sz ? body_file : NULL, 0, dl, err);
    bbf_file_close(x.f);
    head_to_response(rs, &x.head);
    rs->transferred = x.done;
    if (x.verify_failed) { rs->outcome_unknown = 0; if (x.conn) bbf__net_backend_close(x.conn); return bbf_err(err, BBF_E_VERIFY, "api", "upload source changed: aborted"); }
    if (rc != BBF_OK) { rs->outcome_unknown = x.head.request_sent; return rc; }
    {
        char *resp = NULL;
        size_t rl = 0;
        rc = read_body(&x, 65536, dl, &resp, &rl, err);
        bbf__net_backend_close(x.conn);
        if (rc != BBF_OK) { rs->outcome_unknown = 1; return rc; }
        if (x.head.status >= 200 && x.head.status < 300) {
            if (sz == 0) { uint8_t d[32]; bbf_sha256_final(&x.sha, d); bbf_hex_encode(d, 32, rs->sha256); }
            else bbf_strlcpy(rs->sha256, r->exp_sha, sizeof rs->sha256);   /* verified in body_file before the last byte */
            bbf_free(resp);
            return BBF_OK;
        }
        *body_out = resp;
        rs->body_len = rl;
        return bbf_err(err, x.head.status >= 300 && x.head.status < 400 ? BBF_E_FORBIDDEN : bbf__api_problem_status(NULL, x.head.status),
                       "api", "storage answered HTTP %d", x.head.status);
    }
}

static int run_download(bbf_api *a, areq *r, bbf_api_response *rs, bbf_error *err) {
    xfer x;
    bbf_file *f = NULL;
    bbf_sha256_ctx sha;
    uint64_t n = 0;
    int rc, reason = 0;
    char chunk[65536];
    double dl = bbf_now() + (r->timeout_ms ? r->timeout_ms : a->req_ms) / 1000.0;
    memset(&x, 0, sizeof x);
    x.a = a;
    x.r = r;
    x.size = r->exp_size;
    if ((rc = bbf_path_check_local(r->local_path, &reason, err)) != BBF_OK) return rc;
    rc = open_hop(&x, r->url, "GET", r->headers, 0, NULL, 0, dl, err);
    head_to_response(rs, &x.head);
    if (rc != BBF_OK) return rc;
    if (x.head.status < 200 || x.head.status > 299) {
        bbf__net_backend_close(x.conn);
        return bbf_err(err, x.head.status >= 300 && x.head.status < 400 ? BBF_E_FORBIDDEN : bbf__api_problem_status(NULL, x.head.status),
                       "api", "storage answered HTTP %d", x.head.status);
    }
    if (x.head.content_length >= 0 && (uint64_t)x.head.content_length > r->max_bytes) {
        bbf__net_backend_close(x.conn);
        return bbf_err(err, BBF_E_UNSAFE, "api", "download exceeds the bound");
    }
    if ((rc = bbf_file_open(r->local_path, BBF_FILE_TRUNCATE, r->max_bytes, &f, err)) != BBF_OK) { bbf__net_backend_close(x.conn); return rc; }
    bbf_sha256_init(&sha);
    for (;;) {
        size_t got = 0;
        if (bbf_now() > dl) { rc = bbf_err(err, BBF_E_TIMEOUT, "api", "total timeout"); break; }
        if ((rc = bbf__net_backend_read(x.conn, chunk, sizeof chunk, &got, err)) != BBF_OK) break;
        if (got == 0) break;
        if (n + got > r->max_bytes) { rc = bbf_err(err, BBF_E_UNSAFE, "api", "download exceeds the bound"); break; }
        if ((rc = bbf_file_write(f, chunk, got, err)) != BBF_OK) break;
        bbf_sha256_update(&sha, chunk, got);
        n += got;
        x.done = n;
        progress(&x, 0);
    }
    bbf__net_backend_close(x.conn);
    if (rc == BBF_OK) rc = bbf_file_flush(f, err);
    bbf_file_close(f);
    rs->transferred = n;
    if (rc == BBF_OK) {
        uint8_t d[32];
        bbf_sha256_final(&sha, d);
        bbf_hex_encode(d, 32, rs->sha256);
        if ((r->exp_size && n != r->exp_size) || strcmp(rs->sha256, r->exp_sha))
            rc = bbf_err(err, BBF_E_VERIFY, "api", "downloaded bytes do not match the declared size/SHA-256: discarded");
    }
    if (rc != BBF_OK) bbf_remove(r->local_path);       /* nothing kept on any failure */
    else progress(&x, 1);
    return rc;
}

/* ------------------------------------------------------------------ worker */
static void worker(void *arg) {
    areq *r = (areq *)arg;
    bbf_api *a = r->api;
    bbf_api_event e;
    bbf_error err;
    char *body = NULL;
    int rc;
    memset(&err, 0, sizeof err);
    ev_init(&e, r->id, BBF_API_EV_DONE);
    switch (r->mode) {
        case BBF_API_MODE_SSE: rc = run_sse(a, r, &e.response, &body, &err); break;
        case BBF_API_MODE_UPLOAD: rc = run_upload(a, r, &e.response, &body, &err); break;
        case BBF_API_MODE_DOWNLOAD: rc = run_download(a, r, &e.response, &err); break;
        default: rc = run_json(a, r, &e.response, &body, &err); break;
    }
    if (r->cancel && rc != BBF_OK && rc != BBF_CANCELLED && !e.response.outcome_unknown && e.response.http_status == 0) rc = BBF_CANCELLED;
    e.response.status = rc;
    if (r->auth == BBF_API_AUTH_LOGOUT) {                 /* any completion signs out locally */
        bbf_mutex_lock(a->mu);
        erase_tokens_locked(a, 1);
        bbf_mutex_unlock(a->mu);
        auth_changed(a);
    }
    if (body) { e.response.body = body; if (!e.response.body_len) e.response.body_len = strlen(body); }
    push(a, r, &e, body);
    bbf_mutex_lock(a->mu);
    r->finished = 1;
    a->in_flight--;
    bbf_cond_broadcast(a->cv);
    bbf_mutex_unlock(a->mu);
}

static void areq_free(areq *r) {
    if (!r) return;
    if (r->body) { bbf__wipe(r->body, r->body_len); bbf_free(r->body); }
    if (r->headers) { bbf__wipe(r->headers, strlen(r->headers)); bbf_free(r->headers); }
    bbf_free(r->path); bbf_free(r->query); bbf_free(r->url); bbf_free(r->local_path); bbf_free(r->sse_stream);
    free(r);
}

/* ------------------------------------------------------------------ public API */
int bbf_api_new(const bbf_api_config *cfg, bbf_api **out, bbf_error *err) {
    bbf_api *a;
    int i;
    if (!out) return bbf_err(err, BBF_E_ARG, "api", "out is NULL");
    *out = NULL;
    if (!cfg || cfg->abi != BBF_API_CLIENT_ABI || cfg->size < (uint32_t)sizeof(bbf_api_config)) return bbf_err(err, BBF_E_INCOMPATIBLE, "api", "bbf_api_config abi/size");
    if (!origin_ok(cfg->api_origin)) return bbf_err(err, BBF_E_ARG, "api", "api_origin must be an exact https origin (http only to loopback fixtures)");
    if (!cfg->api_base_path || !path_ok(cfg->api_base_path, 0) || strlen(cfg->api_base_path) >= 128) return bbf_err(err, BBF_E_ARG, "api", "api_base_path");
    if (!bj_is_uuid(cfg->device_id)) return bbf_err(err, BBF_E_ARG, "api", "device_id must be a canonical UUID");
    if (cfg->storage_origin_count < 0 || cfg->storage_origin_count > API_STORAGE_MAX || (cfg->storage_origin_count && !cfg->storage_origins))
        return bbf_err(err, BBF_E_ARG, "api", "storage origins");
    for (i = 0; i < cfg->storage_origin_count; i++)
        if (!origin_ok(cfg->storage_origins[i])) return bbf_err(err, BBF_E_ARG, "api", "storage origin %d is not an exact origin", i);
    if (!(a = (bbf_api *)calloc(1, sizeof *a))) return bbf_err(err, BBF_E_INTERNAL, "api", "out of memory");
    bbf_strlcpy(a->origin, cfg->api_origin, sizeof a->origin);
    bbf_strlcpy(a->base, cfg->api_base_path, sizeof a->base);
    bbf_strlcpy(a->device, cfg->device_id, sizeof a->device);
    for (i = 0; i < cfg->storage_origin_count; i++) bbf_strlcpy(a->storage[i], cfg->storage_origins[i], API_ORIGIN_MAX);
    a->nstorage = cfg->storage_origin_count;
#define CLAMP(v, d, hi) ((v) == 0 ? (d) : (v) > (hi) ? (hi) : (v))
    a->json_max = CLAMP(cfg->json_max_bytes, 1048576u, 4194304u);
    a->line_max = CLAMP(cfg->sse_line_max_bytes, 65536u, 262144u);
    a->event_max = CLAMP(cfg->sse_event_max_bytes, 65536u, 262144u);
    a->queue_max = CLAMP(cfg->sse_queue_max_events, 1024u, 8192u);
    a->inact_ms = CLAMP(cfg->sse_inactivity_timeout_ms, 45000u, 120000u);
    a->conn_ms = CLAMP(cfg->connect_timeout_ms, 15000u, 30000u);
    a->req_ms = CLAMP(cfg->request_timeout_ms, 30000u, 120000u);
    a->max_in_flight = cfg->max_in_flight <= 0 ? 8 : cfg->max_in_flight > 64 ? 64 : cfg->max_in_flight;
#undef CLAMP
    a->mu = bbf_mutex_new();
    a->cv = bbf_cond_new();
    if (!a->mu || !a->cv) { if (a->mu) bbf_mutex_free(a->mu); if (a->cv) bbf_cond_free(a->cv); free(a); return bbf_err(err, BBF_E_INTERNAL, "api", "sync objects"); }
    /* a stored session (refresh token) makes the client signed in; nothing touches the network here */
    if (bbf__cred_load(a->origin, a->account, a->refresh, sizeof a->refresh) != BBF_OK) { a->account[0] = 0; bbf__wipe(a->refresh, sizeof a->refresh); }
    *out = a;
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_api_set_wakeup(bbf_api *a, void (*fn)(void *), void *user) {
    if (!a) return BBF_E_ARG;
    bbf_mutex_lock(a->mu);
    a->wake = fn;
    a->wake_user = user;
    bbf_mutex_unlock(a->mu);
    return BBF_OK;
}

int bbf_api_set_grant(bbf_api *a, uint64_t grant) {
    uint64_t old;
    if (!a) return BBF_E_ARG;
    if (grant && !bbf__net_grant_valid(grant)) return BBF_E_ARG;
    bbf_mutex_lock(a->mu);
    old = a->grant;
    a->grant = grant;
    bbf_mutex_unlock(a->mu);
    if (old && old != grant) bbf_net_grant_release(old);      /* aborts this client's requests under the old grant */
    return BBF_OK;
}

int bbf_api_submit(bbf_api *a, const bbf_api_request *rq, uint64_t *out_id, bbf_error *err) {
    areq *r;
    sbuf h;
    uint64_t g;
    int i, effect;
    if (out_id) *out_id = 0;
    if (!a || !out_id) return bbf_err(err, BBF_E_ARG, "api", "NULL argument");
    if (!rq || rq->abi != BBF_API_CLIENT_ABI || rq->size < (uint32_t)offsetof(bbf_api_request, sse_stream)) return bbf_err(err, BBF_E_INCOMPATIBLE, "api", "bbf_api_request abi/size");
    if (!method_name(rq->method)) return bbf_err(err, BBF_E_ARG, "api", "method");
    if (rq->mode < BBF_API_MODE_JSON || rq->mode > BBF_API_MODE_DOWNLOAD) return bbf_err(err, BBF_E_ARG, "api", "mode");
    if (rq->auth < BBF_API_AUTH_NONE || rq->auth > BBF_API_AUTH_LOGOUT) return bbf_err(err, BBF_E_ARG, "api", "auth");
    if (!rq->max_bytes) return bbf_err(err, BBF_E_ARG, "api", "max_bytes is required");
    effect = rq->method == BBF_API_POST || rq->method == BBF_API_PUT || rq->method == BBF_API_PATCH || rq->method == BBF_API_DELETE;
    memset(&h, 0, sizeof h);
    if (rq->mode == BBF_API_MODE_JSON || rq->mode == BBF_API_MODE_SSE) {
        if (rq->transfer_url || rq->local_path) return bbf_err(err, BBF_E_ARG, "api", "transfer fields on an API request");
        if (!path_ok(rq->path, 0) || !rq->path || !path_ok(rq->query, 1)) return bbf_err(err, BBF_E_ARG, "api", "path/query refused");
        if (effect && rq->auth != BBF_API_AUTH_NONE && rq->auth != BBF_API_AUTH_LOGIN && rq->auth != BBF_API_AUTH_LOGOUT && !rq->idempotency_key)
            return bbf_err(err, BBF_E_ARG, "api", "Idempotency-Key is required for an effectful authenticated request");
        if (rq->mode == BBF_API_MODE_SSE) {
            if (rq->method != BBF_API_GET || rq->auth != BBF_API_AUTH_BEARER || !rq->sse_stream || rq->size < (uint32_t)sizeof(bbf_api_request))
                return bbf_err(err, BBF_E_ARG, "api", "SSE needs GET, bearer auth and sse_stream");
            if (strncmp(rq->sse_stream, "run:", 4) && strncmp(rq->sse_stream, "scope:", 6)) return bbf_err(err, BBF_E_ARG, "api", "sse_stream");
        }
        sb_add(&h, rq->mode == BBF_API_MODE_SSE ? "Accept: text/event-stream\r\nCache-Control: no-cache\r\n" : "Accept: application/json\r\n");
        if (rq->body_len) {
            if (!rq->body || rq->body_len > a->json_max) return bbf_err(err, BBF_E_ARG, "api", "JSON body missing or over the bound");
            sb_add(&h, "Content-Type: application/json\r\n");
        }
        if (!sb_header(&h, "Idempotency-Key", rq->idempotency_key) || !sb_header(&h, "If-Match", rq->if_match) ||
            !sb_header(&h, "If-None-Match", rq->if_none_match) || !sb_header(&h, "Last-Event-ID", rq->last_event_id)) {
            free(h.p);
            return bbf_err(err, BBF_E_ARG, "api", "header value refused (control characters, CR/LF or too long)");
        }
    } else {
        /* storage transfer: signed URL on an advertised storage origin, never credentials */
        if (rq->auth != BBF_API_AUTH_NONE) return bbf_err(err, BBF_E_FORBIDDEN, "api", "credentials are never sent to a storage origin");
        if (!rq->transfer_url || strlen(rq->transfer_url) >= API_URL_MAX || !storage_origin_ok(a, rq->transfer_url))
            return bbf_err(err, BBF_E_FORBIDDEN, "api", "transfer URL is not on an advertised storage origin");
        if (!rq->local_path || !rq->expected_sha256 || strlen(rq->expected_sha256) != 64) return bbf_err(err, BBF_E_ARG, "api", "local_path and expected_sha256 are required");
        for (i = 0; i < 64; i++) { char c = rq->expected_sha256[i]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return bbf_err(err, BBF_E_ARG, "api", "expected_sha256"); }
        if (rq->mode == BBF_API_MODE_UPLOAD && (rq->method != BBF_API_PUT || rq->expected_size > rq->max_bytes)) return bbf_err(err, BBF_E_ARG, "api", "upload is one PUT of expected_size <= max_bytes");
        if (rq->mode == BBF_API_MODE_DOWNLOAD && rq->method != BBF_API_GET) return bbf_err(err, BBF_E_ARG, "api", "download is GET");
        if (rq->transfer_header_count < 0 || rq->transfer_header_count > API_XFER_HEADERS_MAX || (rq->transfer_header_count && !rq->transfer_headers))
            return bbf_err(err, BBF_E_ARG, "api", "transfer headers");
        for (i = 0; i < rq->transfer_header_count; i++) {
            const char *hv = rq->transfer_headers[i], *c = hv ? strchr(hv, ':') : NULL;
            size_t nl = c ? (size_t)(c - hv) : 0;
            const char *v = c ? c + 1 : NULL;
            if (v && *v == ' ') v++;
            if (!c || !hname_ok(hv, nl) || ieqn(hv, nl, "authorization") || ieqn(hv, nl, "cookie") || ieqn(hv, nl, "host") ||
                ieqn(hv, nl, "content-length") || ieqn(hv, nl, "transfer-encoding") || ieqn(hv, nl, "connection") ||
                ieqn(hv, nl, "proxy-authorization") || ieqn(hv, nl, "expect") || !bbf__net_header_value_ok(v, API_HV_MAX)) {
                free(h.p);
                return bbf_err(err, BBF_E_ARG, "api", "transfer header %d refused", i);
            }
            sb_add(&h, hv);
            sb_add(&h, "\r\n");
        }
    }
    if (h.bad) { free(h.p); return bbf_err(err, BBF_E_INTERNAL, "api", "out of memory"); }
    if (!(r = (areq *)calloc(1, sizeof *r))) { free(h.p); return bbf_err(err, BBF_E_INTERNAL, "api", "out of memory"); }
    r->api = a;
    r->method = rq->method;
    r->mode = rq->mode;
    r->auth = rq->auth;
    r->path = dup0(rq->path);
    r->query = dup0(rq->query);
    r->url = dup0(rq->transfer_url);
    r->headers = h.p ? bbf_strdup(h.p) : NULL;
    free(h.p);
    r->local_path = dup0(rq->local_path);
    r->sse_stream = rq->size >= (uint32_t)sizeof(bbf_api_request) ? dup0(rq->sse_stream) : NULL;
    if (rq->expected_sha256) bbf_strlcpy(r->exp_sha, rq->expected_sha256, sizeof r->exp_sha);
    r->exp_size = rq->expected_size;
    r->max_bytes = rq->max_bytes;
    r->timeout_ms = rq->timeout_ms;
    r->has_ikey = rq->idempotency_key != NULL;
    r->replayable = rq->method == BBF_API_GET || rq->method == BBF_API_HEAD || r->has_ikey ||
                    ((rq->method == BBF_API_PUT || rq->method == BBF_API_DELETE) && rq->if_match);
    r->last_event = -1;
    if (rq->last_event_id) {
        const char *p = rq->last_event_id;
        int64_t v = 0;
        if (!*p) { areq_free(r); return bbf_err(err, BBF_E_ARG, "api", "Last-Event-ID"); }
        for (; *p; p++) { if (*p < '0' || *p > '9' || v > INT64_MAX / 10 - 9) { areq_free(r); return bbf_err(err, BBF_E_ARG, "api", "Last-Event-ID must be a seq"); } v = v * 10 + (*p - '0'); }
        r->last_event = v;
    }
    if (rq->body_len) {
        if (!(r->body = (char *)bbf_alloc(rq->body_len))) { areq_free(r); return bbf_err(err, BBF_E_INTERNAL, "api", "out of memory"); }
        memcpy(r->body, rq->body, rq->body_len);
        r->body_len = rq->body_len;
    }
    if ((rq->mode == BBF_API_MODE_JSON || rq->mode == BBF_API_MODE_SSE) && (!r->path || (rq->query && !r->query))) { areq_free(r); return bbf_err(err, BBF_E_INTERNAL, "api", "out of memory"); }
    bbf_mutex_lock(a->mu);
    g = a->grant;
    if (a->closing) { bbf_mutex_unlock(a->mu); areq_free(r); return bbf_err(err, BBF_E_STATE, "api", "client is closing"); }
    if (!g || !bbf__net_grant_valid(g)) { bbf_mutex_unlock(a->mu); areq_free(r); return bbf_err(err, BBF_E_FORBIDDEN, "api", "network access is not granted (explicit user action required)"); }
    if (a->in_flight >= a->max_in_flight) { bbf_mutex_unlock(a->mu); areq_free(r); return bbf_err(err, BBF_E_BUSY, "api", "too many requests in flight"); }
    r->grant = g;
    r->id = ++a->next_id;
    r->next = a->reqs;
    a->reqs = r;
    a->in_flight++;
    r->th = bbf_thread_start(worker, r);
    if (!r->th) {
        a->reqs = r->next;
        a->in_flight--;
        bbf_mutex_unlock(a->mu);
        areq_free(r);
        return bbf_err(err, BBF_E_INTERNAL, "api", "cannot start a worker thread");
    }
    *out_id = r->id;
    bbf_mutex_unlock(a->mu);
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_api_cancel(bbf_api *a, uint64_t id) {
    areq *r;
    int rc = BBF_E_NOT_FOUND;
    if (!a) return BBF_E_ARG;
    bbf_mutex_lock(a->mu);
    for (r = a->reqs; r; r = r->next) if (r->id == id && !r->finished) { r->cancel = 1; rc = BBF_OK; }
    bbf_cond_broadcast(a->cv);
    bbf_mutex_unlock(a->mu);
    return rc;
}

static void free_delivered(bbf_api *a) {
    qev *q, *n;
    for (q = a->delivered; q; q = n) { n = q->next; if (q->buf) bbf_free(q->buf); free(q); }
    a->delivered = NULL;
}

/* joins and frees finished workers (main thread, mu NOT held) */
static void reap(bbf_api *a, int all) {
    for (;;) {
        areq **pp, *done = NULL;
        bbf_mutex_lock(a->mu);
        for (pp = &a->reqs; *pp; pp = &(*pp)->next) {
            if ((*pp)->finished) { done = *pp; *pp = done->next; break; }
        }
        if (!done && all && a->reqs) bbf_cond_wait(a->cv, a->mu, 50);
        {
            int more = a->reqs != NULL;
            bbf_mutex_unlock(a->mu);
            if (done) {
                qev *q;
                bbf_thread_join(done->th);
                bbf_mutex_lock(a->mu);
                for (q = a->qhead; q; q = q->next) if (q->rq == done) q->rq = NULL;   /* never touched again */
                bbf_mutex_unlock(a->mu);
                areq_free(done);
                continue;
            }
            if (!all || !more) return;
        }
    }
}

int bbf_api_poll(bbf_api *a, bbf_api_event *out, int cap) {
    int n = 0;
    qev *tail = NULL;
    if (!a || (cap > 0 && !out)) return BBF_E_ARG;
    reap(a, 0);
    bbf_mutex_lock(a->mu);
    free_delivered(a);
    while (n < cap && a->qhead) {
        qev *q = a->qhead;
        a->qhead = q->next;
        if (!a->qhead) a->qtail = NULL;
        q->next = NULL;
        if (q->rq) { q->rq->queued--; q->rq = NULL; }
        out[n] = q->ev;
        if (q->ev.kind == BBF_API_EV_SSE) { out[n].data = q->buf; }
        if (q->ev.kind == BBF_API_EV_DONE) { out[n].response.body = q->buf; }
        if (tail) tail->next = q; else a->delivered = q;
        tail = q;
        n++;
    }
    bbf_cond_broadcast(a->cv);           /* backpressure released */
    bbf_mutex_unlock(a->mu);
    return n;
}

int bbf_api_account(bbf_api *a, char out[37]) {
    int in;
    if (!a || !out) return BBF_E_ARG;
    bbf_mutex_lock(a->mu);
    in = a->account[0] && (a->refresh[0] || a->access[0]);
    bbf_strlcpy(out, in ? a->account : "", 37);
    bbf_mutex_unlock(a->mu);
    return in;
}

int bbf_api_forget_session(bbf_api *a) {
    if (!a) return BBF_E_ARG;
    bbf_mutex_lock(a->mu);
    erase_tokens_locked(a, 1);
    bbf_mutex_unlock(a->mu);
    auth_changed(a);
    return BBF_OK;
}

void bbf_api_free(bbf_api *a) {
    areq *r;
    uint64_t g;
    qev *q, *n;
    if (!a) return;
    bbf_mutex_lock(a->mu);
    a->closing = 1;
    for (r = a->reqs; r; r = r->next) r->cancel = 1;
    g = a->grant;
    a->grant = 0;
    bbf_cond_broadcast(a->cv);
    bbf_mutex_unlock(a->mu);
    if (g) bbf_net_grant_release(g);       /* N-7 order: network authority ends before any join */
    reap(a, 1);
    bbf_mutex_lock(a->mu);
    free_delivered(a);
    for (q = a->qhead; q; q = n) { n = q->next; if (q->buf) bbf_free(q->buf); free(q); }
    bbf__wipe(a->access, sizeof a->access);
    bbf__wipe(a->refresh, sizeof a->refresh);
    bbf_mutex_unlock(a->mu);
    bbf_cond_free(a->cv);
    bbf_mutex_free(a->mu);
    free(a);
}
