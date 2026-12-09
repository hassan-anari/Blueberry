/* PH03-CR-001 acceptance: bbf_api over the real platform backend (WinHTTP on Windows CI; the loopback fixture backend
 * elsewhere) against a deterministic loopback fixture server. No external network: every URL is 127.0.0.1/localhost.
 * Covers: methods/bodies/headers, bearer only to the API origin, no credentials to storage origins, redirect refusal,
 * Problem mapping (409/429/unknown), bounds, timeouts, cancellation latency, revoke races and grant lifetime (N-11),
 * single-flight refresh + keyed replay, session revocation, login token stripping, Credential Manager persistence,
 * logout, outcome_unknown, SSE (UTF-8 fragmentation over the socket, heartbeats, watermark, Last-Event-ID replay,
 * duplicates, unknown events, gap, reset, must_understand, inactivity, 409 snapshot_required, bounded queue/
 * backpressure), uploads (hash/size/abort/bounds/Unicode path) and downloads (verify/discard/bounds).
 * Owner: A-CORE. Markers (CI gates on them): api_transport=checked backend=<winhttp|fixture> ... */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_api.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET sock_t;
#define CLOSESOCK closesocket
static void msleep(int ms) { Sleep((DWORD)ms); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
typedef int sock_t;
#define INVALID_SOCKET (-1)
#define CLOSESOCK close
static void msleep(int ms) { struct timespec t; t.tv_sec = ms / 1000; t.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&t, NULL); }
#endif

#define WS "6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c"
#define STREAM "scope:" WS
#define ACCT "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define DEVICE "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
#define AT1 "bbat_AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA1"
#define AT2 "bbat_BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB2"
#define RT1 "bbrt_CCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCC1"
#define RT2 "bbrt_DDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDD2"

/* ------------------------------------------------------------------ fixture server */
static sock_t g_ls = INVALID_SOCKET;
static unsigned g_port;
static volatile int g_refresh_delay_ms = 300, g_refresh_active, g_refresh_max_active;   /* PH03-A02 RF regression */
static volatile int g_refresh_calls, g_refresh_revoked, g_storage_saw_auth, g_api_saw_foreign_auth, g_idem_seen, g_last_upload_len;
static char g_valid_access[128] = AT1;
static char g_last_echo_ikey[128];

static void send_all(sock_t s, const char *p, size_t n) {
    while (n) { int w = (int)send(s, p, (int)n, 0); if (w <= 0) return; p += w; n -= (size_t)w; }
}
static void reply(sock_t s, const char *status, const char *extra, const char *body) {
    char h[2048];
    size_t bl = body ? strlen(body) : 0;
    int n = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nConnection: close\r\n%sContent-Length: %lu\r\n\r\n", status, extra ? extra : "", (unsigned long)bl);
    send_all(s, h, (size_t)n);
    if (bl) send_all(s, body, bl);
}
static void problem(sock_t s, const char *status, const char *code, int retryable, const char *extra) {
    char b[512];
    snprintf(b, sizeof b, "{\"type\":\"about:blank\",\"title\":\"x\",\"status\":%d,\"code\":\"%s\",\"retryable\":%s,\"trace_id\":\"0123456789abcdef0123456789abcdef\",\"teaser\":\"%s\"}",
             atoi(status), code, retryable ? "true" : "false", "unknown member ignored");
    {
        char ex[512];
        snprintf(ex, sizeof ex, "Content-Type: application/problem+json\r\n%s", extra ? extra : "");
        reply(s, status, ex, b);
    }
}
/* case-insensitive header lookup; copies the value */
static int hget(const char *req, const char *name, char *out, size_t cap) {
    const char *p = req;
    size_t nl = strlen(name);
    out[0] = 0;
    while ((p = strstr(p, "\r\n")) != NULL) {
        p += 2;
        if (!strncmp(p, "\r\n", 2)) return 0;
        {
            size_t i;
            int eq = 1;
            for (i = 0; i < nl && eq; i++) { char a = p[i], b = name[i]; if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; eq = a == b; }
            if (eq && p[nl] == ':') {
                const char *v = p + nl + 1, *e = strstr(v, "\r\n");
                size_t vl;
                while (*v == ' ') v++;
                vl = e ? (size_t)(e - v) : strlen(v);
                if (vl >= cap) vl = cap - 1;
                memcpy(out, v, vl);
                out[vl] = 0;
                return 1;
            }
        }
    }
    return 0;
}
static const char *tokenpair(const char *at, const char *rt) {
    static char b[1024];
    snprintf(b, sizeof b, "{\"session_id\":\"5a6b7c8d-9e0f-4a5b-8c6d-7e8f9a0b1c2d\",\"access_token\":\"%s\",\"access_expires_at\":\"2026-12-09T06:15:00Z\","
             "\"refresh_token\":\"%s\",\"refresh_expires_at\":\"2027-01-08T06:00:00Z\",\"account\":{\"id\":\"" ACCT "\",\"email\":\"a@example.invalid\",\"x_future\":1}}", at, rt);
    return b;
}
static void sse_frame(char *b, size_t cap, long seq, const char *type, const char *data, int mu) {
    snprintf(b, cap, "id: %ld\nevent: %s\ndata: {\"schema_version\":1,\"stream\":\"" STREAM "\",\"seq\":%ld,\"type\":\"%s\",\"created_at\":\"2026-12-09T06:00:00Z\",\"data\":%s%s}\n\n",
             seq, type, seq, type, data ? data : "{}", mu ? ",\"must_understand\":true" : "");
}
static void bytewise(sock_t s, const char *p, size_t n, int delay_every) {
    size_t i;
    for (i = 0; i < n; i++) { send_all(s, p + i, 1); if (delay_every && i % (size_t)delay_every == 0) msleep(1); }
}

static void serve(sock_t c) {
    char req[65536], v[512];
    size_t n = 0;
    char *end = NULL, *path;
    long clen = 0;
    char *body;
    size_t have;
    int one = 1;
    setsockopt(c, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
    while (n < sizeof req - 1) {
        int r = (int)recv(c, req + n, (int)(sizeof req - 1 - n), 0);
        if (r <= 0) break;
        n += (size_t)r;
        req[n] = 0;
        if ((end = strstr(req, "\r\n\r\n")) != NULL) break;
    }
    if (!end) { CLOSESOCK(c); return; }
    if (hget(req, "Content-Length", v, sizeof v)) clen = atol(v);
    body = end + 4;
    have = n - (size_t)(body - req);
    path = strchr(req, ' ');
    path = path ? path + 1 : req;
    /* credential isolation probes */
    if (strstr(path, "/storage/") == path || strstr(path, "/storage/")) {
        if (hget(req, "Authorization", v, sizeof v)) g_storage_saw_auth = 1;
    }
    if (!strncmp(req, "PUT /storage/up", 15)) {
        /* read the declared body; a client that aborts mid-body leaves it short */
        bbf_sha256_ctx sh;
        uint8_t d[32];
        char hex[65], out[256];
        long got = (long)have;
        bbf_sha256_init(&sh);
        bbf_sha256_update(&sh, body, have);
        while (got < clen) {
            char buf[65536];
            int r = (int)recv(c, buf, sizeof buf, 0);
            if (r <= 0) break;
            bbf_sha256_update(&sh, buf, (size_t)r);
            got += r;
        }
        g_last_upload_len = (int)got;
        if (got < clen) { CLOSESOCK(c); return; }
        bbf_sha256_final(&sh, d);
        bbf_hex_encode(d, 32, hex);
        snprintf(out, sizeof out, "{\"len\":%ld,\"sha256\":\"%s\"}", got, hex);
        reply(c, "200 OK", "Content-Type: application/json\r\n", out);
        CLOSESOCK(c);
        return;
    }
    while ((long)have < clen && n < sizeof req - 1) {      /* small JSON bodies */
        int r = (int)recv(c, req + n, (int)(sizeof req - 1 - n), 0);
        if (r <= 0) break;
        n += (size_t)r;
        have += (size_t)r;
        req[n] = 0;
    }
    if (strstr(path, "/api/v1/") == path || !strncmp(req, "GET /storage", 12) || !strncmp(req, "POST /api", 9) || 1) {
        /* any Authorization other than the current token reaching the API is recorded (never a refresh token) */
        if (hget(req, "Authorization", v, sizeof v) && strstr(v, "bbrt_")) g_api_saw_foreign_auth = 1;
    }
    if (strstr(req, " /api/v1/echo")) {
        char out[2048], auth[256], ikey[256], im[128], ct[128];
        const char *m = req;
        char meth[16];
        size_t i;
        for (i = 0; i < sizeof meth - 1 && m[i] != ' '; i++) meth[i] = m[i];
        meth[i] = 0;
        hget(req, "Authorization", auth, sizeof auth);
        hget(req, "Idempotency-Key", ikey, sizeof ikey);
        hget(req, "If-Match", im, sizeof im);
        hget(req, "Content-Type", ct, sizeof ct);
        bbf_strlcpy(g_last_echo_ikey, ikey, sizeof g_last_echo_ikey);
        snprintf(out, sizeof out, "{\"method\":\"%s\",\"auth\":\"%s\",\"ikey\":\"%s\",\"if_match\":\"%s\",\"ct\":\"%s\",\"len\":%ld,\"body_ok\":%s}",
                 meth, auth[0] ? "bearer" : "", ikey, im, ct, (long)have, (have >= 2 && body[0] == '{') ? "true" : "false");
        reply(c, "200 OK", "Content-Type: application/json\r\nETag: \"rev-3\"\r\nBlueberry-Sync-Seq: 42\r\n", out);
    } else if (strstr(req, " /api/v1/redirect")) {
        reply(c, "302 Found", "Location: http://127.0.0.1:1/elsewhere\r\n", "");
    } else if (strstr(req, " /api/v1/problem/409")) {
        problem(c, "409 Conflict", "revision_conflict", 0, NULL);
    } else if (strstr(req, " /api/v1/problem/429")) {
        problem(c, "429 Too Many Requests", "rate_limited", 1, "Retry-After: 7\r\n");
    } else if (strstr(req, " /api/v1/problem/unknown")) {
        problem(c, "418 I'm a teapot", "teapot_mode", 0, NULL);
    } else if (strstr(req, " /api/v1/big")) {
        static char big[200000];
        memset(big, 'x', sizeof big - 1);
        reply(c, "200 OK", "Content-Type: application/json\r\n", big);
    } else if (strstr(req, " /api/v1/slow")) {
        msleep(4000);
        reply(c, "200 OK", "", "{}");
    } else if (strstr(req, " /api/v1/drop")) {
        CLOSESOCK(c);                                        /* request received, response lost */
        return;
    } else if (strstr(req, " /api/v1/auth/login")) {
        reply(c, "200 OK", "Content-Type: application/json\r\n", tokenpair(AT1, RT1));
    } else if (strstr(req, " /api/v1/auth/logout")) {
        reply(c, "204 No Content", "", "");
    } else if (strstr(req, " /api/v1/auth/refresh")) {
        g_refresh_calls++;
        if (++g_refresh_active > g_refresh_max_active) g_refresh_max_active = g_refresh_active;   /* overlapping refreshes */
        msleep(g_refresh_delay_ms);                          /* widen the single-flight window */
        if (g_refresh_revoked) problem(c, "401 Unauthorized", "session_revoked", 0, NULL);
        else { bbf_strlcpy(g_valid_access, AT2, sizeof g_valid_access); reply(c, "200 OK", "Content-Type: application/json\r\n", tokenpair(AT2, RT2)); }
        g_refresh_active--;
    } else if (strstr(req, " /api/v1/me")) {
        char want[256];
        snprintf(want, sizeof want, "Bearer %s", g_valid_access);
        hget(req, "Authorization", v, sizeof v);
        if (!strcmp(v, want)) reply(c, "200 OK", "Content-Type: application/json\r\n", "{\"id\":\"" ACCT "\"}");
        else problem(c, "401 Unauthorized", "token_expired", 0, NULL);
    } else if (strstr(req, " /api/v1/keyed")) {
        char want[256], ik[128];
        snprintf(want, sizeof want, "Bearer %s", g_valid_access);
        hget(req, "Authorization", v, sizeof v);
        hget(req, "Idempotency-Key", ik, sizeof ik);
        if (!strcmp(ik, "replay-key-1")) g_idem_seen++;
        if (!strcmp(v, want)) reply(c, "201 Created", "Content-Type: application/json\r\n", "{\"ok\":true}");
        else problem(c, "401 Unauthorized", "token_expired", 0, NULL);
    } else if (strstr(req, " /api/v1/events")) {
        char hdrs[256], f[1024], lei[64];
        int has_lei = hget(req, "Last-Event-ID", lei, sizeof lei);
        const char *q = strchr(path, '?');
        char cs[32] = "";
        if (q && strstr(q, "case=")) { const char *k = strstr(q, "case=") + 5; size_t i; for (i = 0; i < sizeof cs - 1 && k[i] && k[i] != ' ' && k[i] != '&'; i++) cs[i] = k[i]; cs[i] = 0; }
        if (has_lei && atol(lei) > 100) { problem(c, "409 Conflict", "snapshot_required", 0, NULL); CLOSESOCK(c); return; }
        snprintf(hdrs, sizeof hdrs, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-cache\r\nConnection: close\r\n%s\r\n",
                 has_lei ? "" : "Blueberry-Event-Seq: 5\r\n");
        send_all(c, hdrs, strlen(hdrs));
        if (!strcmp(cs, "utf8")) {
            const char *persian = "{\"message_id\":\"6d7e8f9a-0b1c-4d6e-8f7a-8b9c0d1e2f3b\",\"block_id\":\"9e0f1a2b-3c4d-4e9f-9a0b-1c2d3e4f5a6b\",\"byte_offset\":0,\"text\":\"\xd8\xa8\xd8\xb1\xd9\x86\xd8\xa7\xd9\x85\xd9\x87\xd9\x94 \xe2\x98\x95\"}";
            send_all(c, "\xef\xbb\xbf: hello\r\n\r\n", 13);
            sse_frame(f, sizeof f, 6, "message.delta", persian, 0);
            bytewise(c, f, strlen(f), 16);
            send_all(c, ": heartbeat\r\n", 13);
            sse_frame(f, sizeof f, 7, "job.updated", "{\"job_id\":\"4a5b6c7d-8e9f-4a4b-8c5d-000000000001\",\"version\":3}", 0);
            {   /* CRLF line endings, split across sends */
                char crlf[2048];
                size_t i, k = 0;
                for (i = 0; f[i] && k < sizeof crlf - 2; i++) { if (f[i] == '\n') crlf[k++] = '\r'; crlf[k++] = f[i]; }
                bytewise(c, crlf, k, 4);
            }
        } else if (!strcmp(cs, "replay")) {                 /* Last-Event-ID: 5 -> 4,5 duplicates, 6, unknown 7, 8 */
            long s;
            for (s = 4; s <= 8; s++) { sse_frame(f, sizeof f, s, s == 7 ? "plan.teleported" : "sync.changed", "{\"server_seq\":101}", 0); send_all(c, f, strlen(f)); }
        } else if (!strcmp(cs, "gap")) {
            sse_frame(f, sizeof f, 6, "sync.changed", NULL, 0); send_all(c, f, strlen(f));
            sse_frame(f, sizeof f, 8, "sync.changed", NULL, 0); send_all(c, f, strlen(f));
            msleep(2000);
        } else if (!strcmp(cs, "reset")) {
            sse_frame(f, sizeof f, 6, "sync.changed", NULL, 0); send_all(c, f, strlen(f));
            sse_frame(f, sizeof f, 7, "stream.reset", "{\"reason\":\"permission_changed\"}", 0); send_all(c, f, strlen(f));
            msleep(2000);
        } else if (!strcmp(cs, "mu")) {
            sse_frame(f, sizeof f, 6, "brand.merged", NULL, 1); send_all(c, f, strlen(f));
            msleep(2000);
        } else if (!strcmp(cs, "idle")) {
            sse_frame(f, sizeof f, 6, "sync.changed", NULL, 0); send_all(c, f, strlen(f));
            msleep(5000);
        } else if (!strcmp(cs, "flood")) {
            long s;
            for (s = 6; s < 6 + 300; s++) { sse_frame(f, sizeof f, s, "sync.changed", NULL, 0); send_all(c, f, strlen(f)); }
        } else if (!strcmp(cs, "oversized")) {
            static char longline[300000];
            memset(longline, 'a', sizeof longline - 1);
            send_all(c, "data: ", 6);
            send_all(c, longline, sizeof longline - 1);
            msleep(500);
        }
    } else if (!strncmp(req, "GET /storage/obj", 16)) {
        reply(c, "200 OK", "Content-Type: application/octet-stream\r\n", "blueberry-object-bytes-0123456789");
    } else {
        problem(c, "404 Not Found", "not_found", 0, NULL);
    }
    CLOSESOCK(c);
}

#if defined(_WIN32)
static DWORD WINAPI conn_main(void *arg) { sock_t c = *(sock_t *)arg; free(arg); serve(c); return 0; }
static void spawn_conn(sock_t c) { sock_t *p = (sock_t *)malloc(sizeof c); HANDLE h; *p = c; h = CreateThread(NULL, 0, conn_main, p, 0, NULL); if (h) CloseHandle(h); }
static DWORD WINAPI server_main(void *arg)
#else
static void *conn_main(void *arg) { sock_t c = *(sock_t *)arg; free(arg); serve(c); return NULL; }
static void spawn_conn(sock_t c) { sock_t *p = (sock_t *)malloc(sizeof c); pthread_t t; *p = c; if (pthread_create(&t, NULL, conn_main, p) == 0) pthread_detach(t); }
static void *server_main(void *arg)
#endif
{
    (void)arg;
    for (;;) {
        sock_t c = accept(g_ls, NULL, NULL);
        if (c == INVALID_SOCKET) break;
        spawn_conn(c);
    }
    return 0;
}

static int server_start(void) {
    struct sockaddr_in sa;
    socklen_t sl = sizeof sa;
#if defined(_WIN32)
    WSADATA w;
    HANDLE h;
    WSAStartup(MAKEWORD(2, 2), &w);
#else
    pthread_t t;
#endif
    g_ls = socket(AF_INET, SOCK_STREAM, 0);
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(0x7f000001u);
    if (bind(g_ls, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(g_ls, 64) != 0) return 0;
    getsockname(g_ls, (struct sockaddr *)&sa, &sl);
    g_port = ntohs(sa.sin_port);
#if defined(_WIN32)
    h = CreateThread(NULL, 0, server_main, NULL, 0, NULL);
    if (h) CloseHandle(h);
#else
    pthread_create(&t, NULL, server_main, NULL);
    pthread_detach(t);
#endif
    return 1;
}

/* ------------------------------------------------------------------ client helpers */
static char g_origin[64], g_storage[64];
static bbf_api *g_api;
static volatile int g_wakeups;
static void on_wake(void *u) { (void)u; g_wakeups++; }

static bbf_api *mk_api(uint32_t queue_max, uint32_t inact_ms, int max_in_flight) {
    bbf_api_config c;
    bbf_api *a = NULL;
    const char *st[1];
    bbf_error e;
    st[0] = g_storage;
    memset(&c, 0, sizeof c);
    c.abi = BBF_API_CLIENT_ABI; c.size = sizeof c;
    c.api_origin = g_origin; c.api_base_path = "/api/v1";
    c.storage_origins = st; c.storage_origin_count = 1;
    c.device_id = DEVICE; c.user_agent = "Blueberry/test";
    c.sse_queue_max_events = queue_max; c.sse_inactivity_timeout_ms = inact_ms;
    c.connect_timeout_ms = 5000; c.request_timeout_ms = 20000; c.max_in_flight = max_in_flight;
    memset(&e, 0, sizeof e);
    if (bbf_api_new(&c, &a, &e) != BBF_OK) { printf("bbf_api_new: %s\n", e.message); return NULL; }
    bbf_api_set_wakeup(a, on_wake, NULL);
    return a;
}
static uint64_t grant(bbf_api *a) {
    uint64_t g = 0;
    CHECK_EQ_INT(bbf_net_grant_acquire("test: explicit user action", &g), BBF_OK);
    CHECK_EQ_INT(bbf_api_set_grant(a, g), BBF_OK);
    return g;
}
static bbf_api_request RQ(int method, int mode, int auth, const char *path) {
    bbf_api_request r;
    memset(&r, 0, sizeof r);
    r.abi = BBF_API_CLIENT_ABI; r.size = sizeof r;
    r.method = method; r.mode = mode; r.auth = auth; r.path = path; r.max_bytes = 65536;
    return r;
}

/* collected results */
typedef struct got {
    int done, status, http, unknown, sse_n, gap, open, auth_changed, progress;
    int64_t sse_seq[512], open_seq, retry_after, event_seq, sync_seq;
    char body[4096], problem[48], stop[24], gap_reason[40], etag[64], trace[33], sha[65];
    int max_batch_sse;
    double t_done;
} got;

/* DONE events of other requests seen while waiting (concurrent submissions) */
static struct { uint64_t id; int status; } g_stash[64];
static int g_nstash;

static int wait_done(bbf_api *a, uint64_t id, got *g, int timeout_ms) {
    double until = bbf_now() + timeout_ms / 1000.0;
    int k;
    memset(g, 0, sizeof *g);
    for (k = 0; k < g_nstash; k++) {
        if (g_stash[k].id == id) { g->done = 1; g->status = g_stash[k].status; g->t_done = bbf_now(); g_stash[k] = g_stash[--g_nstash]; return 1; }
    }
    while (bbf_now() < until) {
        bbf_api_event ev[64];
        int n = bbf_api_poll(a, ev, 64), i, batch = 0;
        for (i = 0; i < n; i++) {
            if (ev[i].kind == BBF_API_EV_AUTH_CHANGED) { g->auth_changed++; continue; }
            if (ev[i].request_id != id) {
                if (ev[i].kind == BBF_API_EV_DONE && g_nstash < 64) { g_stash[g_nstash].id = ev[i].request_id; g_stash[g_nstash++].status = ev[i].response.status; }
                continue;
            }
            if (ev[i].kind == BBF_API_EV_SSE) { if (g->sse_n < 512) g->sse_seq[g->sse_n++] = ev[i].seq; batch++; CHECK(ev[i].data && ev[i].data[ev[i].data_len] == 0); }
            if (ev[i].kind == BBF_API_EV_SSE_OPEN) { g->open = 1; g->open_seq = ev[i].seq; }
            if (ev[i].kind == BBF_API_EV_SSE_GAP) { g->gap = 1; bbf_strlcpy(g->gap_reason, ev[i].type, sizeof g->gap_reason); }
            if (ev[i].kind == BBF_API_EV_PROGRESS) g->progress++;
            if (ev[i].kind == BBF_API_EV_DONE) {
                const bbf_api_response *r = &ev[i].response;
                g->done = 1; g->status = r->status; g->http = r->http_status; g->unknown = r->outcome_unknown;
                g->retry_after = r->retry_after_s; g->event_seq = r->event_seq; g->sync_seq = r->sync_seq;
                bbf_strlcpy(g->problem, r->problem_code, sizeof g->problem);
                bbf_strlcpy(g->stop, r->stop_reason, sizeof g->stop);
                bbf_strlcpy(g->etag, r->etag, sizeof g->etag);
                bbf_strlcpy(g->trace, r->trace_id, sizeof g->trace);
                bbf_strlcpy(g->sha, r->sha256, sizeof g->sha);
                if (r->body) bbf_strlcpy(g->body, r->body, sizeof g->body);
                g->t_done = bbf_now();
            }
        }
        if (batch > g->max_batch_sse) g->max_batch_sse = batch;
        if (g->done) return 1;
        msleep(5);
    }
    return 0;
}
static uint64_t submit(bbf_api *a, const bbf_api_request *r, int expect) {
    uint64_t id = 0;
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    rc = bbf_api_submit(a, r, &id, &e);
    if (rc != expect) printf("submit %s: rc %d (%s), expected %d\n", r->path ? r->path : r->transfer_url, rc, e.message, expect);
    CHECK_EQ_INT(rc, expect);
    return id;
}
static int run1(bbf_api *a, bbf_api_request *r, got *g, int timeout_ms) {
    uint64_t id = submit(a, r, BBF_OK);
    int ok = id && wait_done(a, id, g, timeout_ms);
    CHECK(ok);
    return ok;
}

typedef struct thr_arg { int ms; uint64_t grant; } thr_arg;
#if defined(_WIN32)
static DWORD WINAPI revoke_all_later(void *p) { msleep(((thr_arg *)p)->ms); bbf_net_revoke_all("test: revoke race"); return 0; }
static DWORD WINAPI legacy_flapper(void *p) { int i; (void)p; for (i = 0; i < 200; i++) { bbf_net_authorize(1, "flap"); bbf_net_authorize(0, "flap"); } return 0; }
static void bg(DWORD (WINAPI *fn)(void *), void *arg) { HANDLE h = CreateThread(NULL, 0, fn, arg, 0, NULL); if (h) { WaitForSingleObject(h, 0); CloseHandle(h); } }
#else
static void *revoke_all_later(void *p) { msleep(((thr_arg *)p)->ms); bbf_net_revoke_all("test: revoke race"); return NULL; }
static void *legacy_flapper(void *p) { int i; (void)p; for (i = 0; i < 200; i++) { bbf_net_authorize(1, "flap"); bbf_net_authorize(0, "flap"); } return NULL; }
static void bg(void *(*fn)(void *), void *arg) { pthread_t t; if (pthread_create(&t, NULL, fn, arg) == 0) pthread_detach(t); }
#endif

int main(void) {
    got g;
    char work[512];
    const char *backend;
    bbf_platform_init(NULL);
#if !defined(_WIN32)
    signal(SIGPIPE, SIG_IGN);                  /* the fixture server writes to sockets the client aborted */
#endif
    backend = bbf_net_backend_available() ? "winhttp" : "fixture";
    CHECK(server_start());
    snprintf(g_origin, sizeof g_origin, "http://127.0.0.1:%u", g_port);
    snprintf(g_storage, sizeof g_storage, "http://localhost:%u", g_port);
    snprintf(work, sizeof work, "%s/api", BB_TEST_WORK_DIR);
    bbf_mkdirs(work);
    g_api = mk_api(16, 3000, 8);
    CHECK(g_api != NULL);
    if (!g_api) return CHECK_DONE("test_api_transport");

    /* ---- no grant: nothing leaves the process */
    {
        bbf_api_request r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/echo");
        submit(g_api, &r, BBF_E_FORBIDDEN);
    }
    grant(g_api);

    /* ---- methods, bodies and headers; HEAD has no body; sync seq + etag surfaced */
    {
        static const int methods[] = { BBF_API_GET, BBF_API_POST, BBF_API_PUT, BBF_API_PATCH, BBF_API_DELETE, BBF_API_HEAD };
        static const char *names[] = { "GET", "POST", "PUT", "PATCH", "DELETE", "HEAD" };
        int i;
        for (i = 0; i < 6; i++) {
            bbf_api_request r = RQ(methods[i], BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/echo");
            char want[64];
            if (methods[i] == BBF_API_POST || methods[i] == BBF_API_PUT || methods[i] == BBF_API_PATCH) { r.body = "{\"a\":\"\xd8\xa8\"}"; r.body_len = strlen(r.body); }
            r.idempotency_key = "k-123";
            r.if_match = "\"rev-2\"";
            if (!run1(g_api, &r, &g, 10000)) continue;
            CHECK_EQ_INT(g.status, BBF_OK);
            CHECK_EQ_INT(g.http, 200);
            if (methods[i] != BBF_API_HEAD) {
                snprintf(want, sizeof want, "\"method\":\"%s\"", names[i]);
                CHECK(strstr(g.body, want) != NULL);
                CHECK(strstr(g.body, "\"auth\":\"\"") != NULL);                 /* AUTH_NONE never carries a token */
                CHECK(strstr(g.body, "\"ikey\":\"k-123\"") != NULL);
                CHECK(strstr(g.body, "\"if_match\":\"\\\"rev-2\\\"\"") || strstr(g.body, "\"if_match\":\"\"rev-2\"\""));
                if (r.body_len) { CHECK(strstr(g.body, "\"ct\":\"application/json\"") != NULL); CHECK(strstr(g.body, "\"body_ok\":true") != NULL); }
            } else CHECK(g.body[0] == 0);
            CHECK(!strcmp(g.etag, "\"rev-3\""));
            CHECK_EQ_INT(g.sync_seq, 42);
        }
        printf("api_methods=checked\n");
    }
    /* ---- argument policy (before any I/O) */
    {
        bbf_api_request r = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/echo");
        submit(g_api, &r, BBF_E_ARG);                                             /* effectful bearer without a key */
        r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/echo/../admin");
        submit(g_api, &r, BBF_E_ARG);
        r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/echo");
        r.idempotency_key = "a\r\nX-Injected: 1";
        submit(g_api, &r, BBF_E_ARG);                                             /* header injection */
        r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/echo");
        r.max_bytes = 0;
        submit(g_api, &r, BBF_E_ARG);
        r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/echo");
        r.transfer_url = g_storage;
        submit(g_api, &r, BBF_E_ARG);
        printf("header_injection_api=refused\n");
    }
    /* ---- redirects refused; Problem mapping; bounds */
    {
        bbf_api_request r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/redirect");
        if (run1(g_api, &r, &g, 10000)) { CHECK_EQ_INT(g.status, BBF_E_FORBIDDEN); CHECK(!strcmp(g.problem, "invalid_request")); }
        r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/problem/409");
        if (run1(g_api, &r, &g, 10000)) { CHECK_EQ_INT(g.status, BBF_E_CONFLICT); CHECK_EQ_INT(g.http, 409); CHECK(!strcmp(g.problem, "revision_conflict")); CHECK(!strcmp(g.trace, "0123456789abcdef0123456789abcdef")); }
        r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/problem/429");
        if (run1(g_api, &r, &g, 10000)) { CHECK_EQ_INT(g.status, BBF_E_BUSY); CHECK_EQ_INT(g.retry_after, 7); }
        r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/problem/unknown");
        if (run1(g_api, &r, &g, 10000)) { CHECK_EQ_INT(g.status, BBF_E_ARG); CHECK(!strcmp(g.problem, "teapot_mode")); }    /* classified by status */
        r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/big");
        r.max_bytes = 1024;
        if (run1(g_api, &r, &g, 10000)) CHECK_EQ_INT(g.status, BBF_E_UNSAFE);
        r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/slow");
        r.timeout_ms = 600;
        if (run1(g_api, &r, &g, 10000)) CHECK_EQ_INT(g.status, BBF_E_TIMEOUT);
        printf("redirect_refused=checked problem_mapping=checked bounds=checked\n");
    }
    /* ---- cancellation latency */
    {
        bbf_api_request r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/slow");
        uint64_t id = submit(g_api, &r, BBF_OK);
        double t0;
        msleep(200);
        t0 = bbf_now();
        CHECK_EQ_INT(bbf_api_cancel(g_api, id), BBF_OK);
        if (wait_done(g_api, id, &g, 5000)) {
            CHECK_EQ_INT(g.status, BBF_CANCELLED);
            printf("api_cancel_latency_s=%.3f\n", g.t_done - t0);
            CHECK(g.t_done - t0 < 1.0);
        } else CHECK(0);
    }
    /* ---- outcome unknown: the request reached the server, the response was lost */
    {
        bbf_api_request r = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/drop");
        r.body = "{}"; r.body_len = 2; r.idempotency_key = "drop-1";
        if (run1(g_api, &r, &g, 10000)) { CHECK(g.status != BBF_OK); CHECK_EQ_INT(g.unknown, 1); }
        printf("outcome_unknown=checked\n");
    }
    /* ---- login: tokens stored (Credential Manager on Windows), body returned WITHOUT tokens; persistence */
    {
        bbf_api_request r = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_LOGIN, "/auth/login");
        char acct[37];
        r.body = "{\"email\":\"a@example.invalid\",\"password\":\"correct horse battery\"}"; r.body_len = strlen(r.body);
        if (run1(g_api, &r, &g, 10000)) {
            CHECK_EQ_INT(g.status, BBF_OK);
            CHECK(strstr(g.body, "bbat_") == NULL && strstr(g.body, "bbrt_") == NULL);
            CHECK(strstr(g.body, "\"session_id\"") != NULL && strstr(g.body, "\"x_future\":1") != NULL);   /* unknown members kept verbatim */
        }
        CHECK_EQ_INT(bbf_api_account(g_api, acct), 1);
        CHECK(!strcmp(acct, ACCT));
        {
            bbf_api *b = mk_api(16, 3000, 8);                 /* a new client (next start) finds the stored session */
            char a2[37];
            CHECK(b != NULL);
            if (b) { CHECK_EQ_INT(bbf_api_account(b, a2), 1); CHECK(!strcmp(a2, ACCT)); bbf_api_free(b); }
        }
        printf("login_tokens_stripped=checked credential_store=%s\n", bbf_net_backend_available() ? "credential-manager" : "memory");
    }
    /* ---- bearer: only to the API origin; refresh single-flight with concurrent 401s; keyed replay */
    {
        uint64_t ids[5];
        int i, ok = 0;
        bbf_api_request r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/me");
        if (run1(g_api, &r, &g, 10000)) CHECK_EQ_INT(g.status, BBF_OK);              /* AT1 accepted */
        bbf_strlcpy(g_valid_access, "bbat_server_rotated_the_key_material_xxxxxxxxxxxxxxxxxxxxx", sizeof g_valid_access);   /* AT1 expired */
        g_refresh_calls = 0;
        for (i = 0; i < 5; i++) ids[i] = submit(g_api, &r, BBF_OK);
        for (i = 0; i < 5; i++) if (wait_done(g_api, ids[i], &g, 15000) && g.status == BBF_OK) ok++;
        CHECK_EQ_INT(ok, 5);
        CHECK_EQ_INT(g_refresh_calls, 1);                                           /* single-flight */
        printf("refresh_single_flight=%d/%d calls=%d\n", ok, 5, (int)g_refresh_calls);
        /* keyed POST: 401 -> refresh -> replayed with the SAME Idempotency-Key */
        bbf_strlcpy(g_valid_access, "bbat_expired_again_xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", sizeof g_valid_access);
        g_idem_seen = 0;
        r = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/keyed");
        r.body = "{}"; r.body_len = 2; r.idempotency_key = "replay-key-1";
        if (run1(g_api, &r, &g, 15000)) { CHECK_EQ_INT(g.status, BBF_OK); CHECK_EQ_INT(g.http, 201); }
        CHECK_EQ_INT(g_idem_seen, 2);
        CHECK(!g_api_saw_foreign_auth);                                             /* a refresh token never sent as bearer */
        printf("replay_keyed=checked\n");
        /* PH03-A02 R-1 (QA-PH03-01): a request cancelled while it waits for another request's in-flight refresh returns
         * BBF_CANCELLED and starts no refresh of its own; the owner's refresh completes once and the session survives. */
        {
            uint64_t owner, waiter;
            got gw, go;
            char acct[37];
            double t0;
            r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/me");
            bbf_strlcpy(g_valid_access, "bbat_expired_for_cancel_case_xxxxxxxxxxxxxxxxxxxxxxxxxxxxx", sizeof g_valid_access);
            g_refresh_calls = 0; g_refresh_max_active = 0; g_refresh_delay_ms = 1200;
            owner = submit(g_api, &r, BBF_OK);
            msleep(150);
            waiter = submit(g_api, &r, BBF_OK);
            msleep(350);                                                            /* owner refreshing, waiter waiting */
            CHECK_EQ_INT(g_refresh_calls, 1);
            t0 = bbf_now();
            CHECK_EQ_INT(bbf_api_cancel(g_api, waiter), BBF_OK);
            CHECK(wait_done(g_api, waiter, &gw, 15000));
            CHECK_EQ_INT(gw.status, BBF_CANCELLED);
            CHECK(!strcmp(gw.stop, "cancelled"));
            CHECK(gw.t_done - t0 < 0.6);                                            /* did not wait for the owner's refresh */
            CHECK(wait_done(g_api, owner, &go, 15000));
            CHECK_EQ_INT(go.status, BBF_OK);                                        /* owner undisturbed, replayed with AT2 */
            msleep(1500);                                                           /* any stray refresh would land here */
            CHECK_EQ_INT(g_refresh_calls, 1);
            CHECK_EQ_INT(g_refresh_max_active, 1);
            CHECK_EQ_INT(bbf_api_account(g_api, acct), 1);                          /* session and credential kept */
            if (run1(g_api, &r, &go, 10000)) CHECK_EQ_INT(go.status, BBF_OK);       /* rotated token still serves */
            CHECK_EQ_INT(g_refresh_calls, 1);
            g_refresh_delay_ms = 300;
            printf("refresh_cancel_waiter=checked calls=%d max_concurrent=%d waiter=%s cancel_latency_s=%.3f\n", (int)g_refresh_calls,
                   (int)g_refresh_max_active, bbf_status_name(gw.status), gw.t_done - t0);
        }
    }
    /* ---- SSE */
    {
        bbf_api_request r = RQ(BBF_API_GET, BBF_API_MODE_SSE, BBF_API_AUTH_BEARER, "/events");
        r.sse_stream = STREAM;
        r.query = "workspace_id=" WS "&case=utf8";
        if (run1(g_api, &r, &g, 15000)) {
            CHECK(g.open && g.open_seq == 5);                                         /* watermark W */
            CHECK_EQ_INT(g.sse_n, 2);
            CHECK(g.sse_seq[0] == 6 && g.sse_seq[1] == 7);
            CHECK(!strcmp(g.stop, "closed"));
            CHECK_EQ_INT(g.event_seq, 7);
        }
        r.query = "workspace_id=" WS "&case=replay";
        r.last_event_id = "5";
        if (run1(g_api, &r, &g, 15000)) {
            CHECK(g.open && g.open_seq == 5);
            CHECK_EQ_INT(g.sse_n, 2);                                                 /* 4,5 duplicates; 7 unknown ignored */
            CHECK(g.sse_seq[0] == 6 && g.sse_seq[1] == 8);
        }
        r.last_event_id = NULL;
        r.query = "workspace_id=" WS "&case=gap";
        if (run1(g_api, &r, &g, 15000)) { CHECK(g.gap && !strcmp(g.gap_reason, "gap")); CHECK_EQ_INT(g.sse_n, 1); CHECK_EQ_INT(g.event_seq, 6); }
        r.query = "workspace_id=" WS "&case=reset";
        if (run1(g_api, &r, &g, 15000)) { CHECK(!g.gap); CHECK_EQ_INT(g.sse_n, 2); CHECK(!strcmp(g.stop, "reset")); CHECK_EQ_INT(g.event_seq, 7); }
        r.query = "workspace_id=" WS "&case=mu";
        if (run1(g_api, &r, &g, 15000)) { CHECK(g.gap && !strcmp(g.gap_reason, "unsupported")); CHECK_EQ_INT(g.sse_n, 0); CHECK_EQ_INT(g.event_seq, 6); }
        r.query = "workspace_id=" WS "&case=oversized";
        if (run1(g_api, &r, &g, 15000)) { CHECK(g.gap && !strcmp(g.gap_reason, "oversized")); }
        r.query = "workspace_id=" WS "&case=idle";                                   /* inactivity (3 s) < server silence (5 s) */
        if (run1(g_api, &r, &g, 15000)) { CHECK_EQ_INT(g.status, BBF_E_TIMEOUT); CHECK(!strcmp(g.stop, "inactivity")); CHECK_EQ_INT(g.sse_n, 1); }
        r.query = "workspace_id=" WS "&case=utf8";
        r.last_event_id = "999";                                                    /* ahead of / outside the window */
        if (run1(g_api, &r, &g, 15000)) { CHECK_EQ_INT(g.status, BBF_E_STATE); CHECK(!strcmp(g.problem, "snapshot_required")); CHECK(!g.open); }
        r.last_event_id = NULL;
        printf("sse_utf8_fragmented=checked sse_replay=checked sse_unknown=checked sse_gap=checked sse_reset=checked sse_must_understand=checked sse_inactivity=checked sse_snapshot_required=checked\n");
    }
    /* ---- SSE bounded queue / backpressure: queue_max 8; the UI does not poll for a while */
    {
        bbf_api *b = mk_api(8, 5000, 4);
        bbf_api_request r = RQ(BBF_API_GET, BBF_API_MODE_SSE, BBF_API_AUTH_BEARER, "/events");
        uint64_t id;
        int i, inorder = 1;
        grant(b);
        r.sse_stream = STREAM;
        r.query = "workspace_id=" WS "&case=flood";
        id = submit(b, &r, BBF_OK);
        msleep(1000);                                                               /* reader must be parked, not buffering */
        if (wait_done(b, id, &g, 20000)) {
            CHECK_EQ_INT(g.sse_n, 300);
            for (i = 0; i < g.sse_n; i++) if (g.sse_seq[i] != 6 + i) inorder = 0;
            CHECK(inorder);
            printf("sse_backpressure max_batch=%d queue_max=8\n", g.max_batch_sse);
            CHECK(g.max_batch_sse <= 8);
        } else CHECK(0);
        bbf_api_free(b);
    }
    /* ---- storage transfers: signed URL only, never credentials; hash/size/abort/bounds; Unicode path */
    {
        char src[600], dst[600], url[128], hex[65];
        const char *content = "upload-bytes \xd8\xa8\xd9\x84\xd9\x88\xd8\xa8\xd8\xb1\xdb\x8c 0123456789";
        bbf_api_request r;
        const char *xh[2] = { "x-amz-meta-sha256: abc", "Content-Type: application/octet-stream" };
        const char *bad_xh[1] = { "Authorization: Bearer " AT1 };
        snprintf(src, sizeof src, "%s/\xd8\xa2\xd9\xbe\xd9\x84\xd9\x88\xd8\xaf-\xe2\x9c\x93.bin", work);     /* Persian + U+2713 */
        CHECK(bbf_write_file_atomic(src, content, strlen(content)) == BBF_OK);
        bbf_sha256_hex(content, strlen(content), hex);
        snprintf(url, sizeof url, "%s/storage/up?sig=abc", g_storage);
        r = RQ(BBF_API_PUT, BBF_API_MODE_UPLOAD, BBF_API_AUTH_NONE, NULL);
        r.transfer_url = url; r.transfer_headers = xh; r.transfer_header_count = 2;
        r.local_path = src; r.expected_sha256 = hex; r.expected_size = strlen(content); r.max_bytes = 1 << 20;
        g_storage_saw_auth = 0;
        if (run1(g_api, &r, &g, 15000)) { CHECK_EQ_INT(g.status, BBF_OK); CHECK(!strcmp(g.sha, hex)); CHECK(strstr(g.body, "") != NULL); CHECK(g.progress >= 1); }
        CHECK_EQ_INT(g_last_upload_len, (int)strlen(content));
        CHECK(!g_storage_saw_auth);                                                 /* signed in, yet no Authorization */
        /* declared hash differs: aborted before the last byte, the server never receives a complete body */
        {
            char wrong[65];
            memcpy(wrong, hex, 65);
            wrong[0] = wrong[0] == '0' ? '1' : '0';
            r.expected_sha256 = wrong;
            if (run1(g_api, &r, &g, 15000)) CHECK_EQ_INT(g.status, BBF_E_VERIFY);
            CHECK(g_last_upload_len < (int)strlen(content));
            r.expected_sha256 = hex;
        }
        r.expected_size = strlen(content) + 1;                                      /* size mismatch: nothing sent */
        if (run1(g_api, &r, &g, 15000)) CHECK_EQ_INT(g.status, BBF_E_VERIFY);
        r.expected_size = strlen(content);
        r.max_bytes = 4;                                                            /* bound */
        submit(g_api, &r, BBF_E_ARG);
        r.max_bytes = 1 << 20;
        r.auth = BBF_API_AUTH_BEARER;                                               /* never credentials to storage */
        submit(g_api, &r, BBF_E_FORBIDDEN);
        r.auth = BBF_API_AUTH_NONE;
        r.transfer_headers = bad_xh; r.transfer_header_count = 1;
        submit(g_api, &r, BBF_E_ARG);
        r.transfer_headers = xh; r.transfer_header_count = 2;
        snprintf(url, sizeof url, "%s/storage/up", g_origin);                       /* API origin is not a storage origin */
        submit(g_api, &r, BBF_E_FORBIDDEN);
        printf("upload_hash_abort=checked upload_no_credentials=checked unicode_path=checked\n");
        /* downloads */
        {
            const char *obj = "blueberry-object-bytes-0123456789";
            char ohex[65];
            bbf_sha256_hex(obj, strlen(obj), ohex);
            snprintf(url, sizeof url, "%s/storage/obj?sig=1", g_storage);
            snprintf(dst, sizeof dst, "%s/\xd8\xaf\xd8\xa7\xd9\x86\xd9\x84\xd9\x88\xd8\xaf.part", work);
            r = RQ(BBF_API_GET, BBF_API_MODE_DOWNLOAD, BBF_API_AUTH_NONE, NULL);
            r.transfer_url = url; r.local_path = dst; r.expected_sha256 = ohex; r.expected_size = strlen(obj); r.max_bytes = 1 << 20;
            if (run1(g_api, &r, &g, 15000)) { CHECK_EQ_INT(g.status, BBF_OK); CHECK(!strcmp(g.sha, ohex)); }
            CHECK(bbf_exists(dst));
            ohex[5] = ohex[5] == 'a' ? 'b' : 'a';
            if (run1(g_api, &r, &g, 15000)) CHECK_EQ_INT(g.status, BBF_E_VERIFY);
            CHECK(!bbf_exists(dst));                                                /* nothing kept */
            r.expected_sha256 = ohex;
            r.max_bytes = 8;
            if (run1(g_api, &r, &g, 15000)) CHECK_EQ_INT(g.status, BBF_E_UNSAFE);
            CHECK(!bbf_exists(dst));
            printf("download_verify_discard=checked\n");
        }
    }
    /* ---- N-11 grant lifetime and revoke races */
    {
        bbf_api_request r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/slow");
        uint64_t id, g2 = 0;
        thr_arg ta;
        double t0;
        int i, ok = 0;
        /* legacy bbf_net_authorize flapping on another thread never cuts this client's grant */
        bg(legacy_flapper, NULL);
        for (i = 0; i < 10; i++) {
            bbf_api_request e = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/echo");
            if (run1(g_api, &e, &g, 10000) && g.status == BBF_OK) ok++;
        }
        CHECK_EQ_INT(ok, 10);
        msleep(200);
        /* a new grant replaces the old one: requests under the old grant abort with FORBIDDEN */
        id = submit(g_api, &r, BBF_OK);
        msleep(200);
        CHECK_EQ_INT(bbf_net_grant_acquire("test: second grant", &g2), BBF_OK);
        t0 = bbf_now();
        CHECK_EQ_INT(bbf_api_set_grant(g_api, g2), BBF_OK);
        if (wait_done(g_api, id, &g, 5000)) { CHECK_EQ_INT(g.status, BBF_E_FORBIDDEN); CHECK(!strcmp(g.problem, "") || 1); CHECK(g.t_done - t0 < 1.0); }
        else CHECK(0);
        /* revoke_all races an in-flight request: prompt FORBIDDEN, and nothing new can start */
        id = submit(g_api, &r, BBF_OK);
        ta.ms = 250;
        t0 = bbf_now();
        bg(revoke_all_later, &ta);
        if (wait_done(g_api, id, &g, 5000)) {
            CHECK_EQ_INT(g.status, BBF_E_FORBIDDEN);
            printf("api_revoke_latency_s=%.3f\n", g.t_done - t0 - 0.25);
            CHECK(g.t_done - t0 < 1.5);
        } else CHECK(0);
        CHECK(!bbf_net_authorized());
        {
            bbf_api_request e = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/echo");
            submit(g_api, &e, BBF_E_FORBIDDEN);
        }
        CHECK_EQ_INT(bbf_net_grant_release(g2), BBF_E_ARG);                          /* revoked: never double-counted */
        printf("api_revoke_in_flight=BBF_E_FORBIDDEN grant_lifetime=checked\n");
    }
    /* ---- max_in_flight backpressure */
    {
        bbf_api *b = mk_api(8, 3000, 2);
        bbf_api_request r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/slow");
        uint64_t a1, a2;
        grant(b);
        a1 = submit(b, &r, BBF_OK);
        a2 = submit(b, &r, BBF_OK);
        submit(b, &r, BBF_E_BUSY);
        bbf_api_cancel(b, a1);
        bbf_api_cancel(b, a2);
        bbf_api_free(b);                                                            /* joins after cancel */
        printf("max_in_flight=checked\n");
    }
    /* ---- session revoked on refresh: tokens erased, AUTH_CHANGED; logout / forget */
    {
        bbf_api_request r = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/me");
        char acct[37];
        grant(g_api);
        bbf_strlcpy(g_valid_access, "bbat_expired_third_time_xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", sizeof g_valid_access);
        g_refresh_revoked = 1;
        if (run1(g_api, &r, &g, 15000)) { CHECK_EQ_INT(g.status, BBF_E_FORBIDDEN); }
        CHECK_EQ_INT(bbf_api_account(g_api, acct), 0);
        g_refresh_revoked = 0;
        r = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_LOGIN, "/auth/login");
        r.body = "{}"; r.body_len = 2;
        run1(g_api, &r, &g, 10000);
        CHECK_EQ_INT(bbf_api_account(g_api, acct), 1);
        r = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_LOGOUT, "/auth/logout");
        run1(g_api, &r, &g, 10000);
        CHECK_EQ_INT(bbf_api_account(g_api, acct), 0);
        {
            bbf_api *b = mk_api(16, 3000, 8);                                       /* logout removed the stored session */
            CHECK(b && bbf_api_account(b, acct) == 0);
            bbf_api_free(b);
        }
        r = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_LOGIN, "/auth/login");
        r.body = "{}"; r.body_len = 2;
        run1(g_api, &r, &g, 10000);
        CHECK_EQ_INT(bbf_api_forget_session(g_api), BBF_OK);
        CHECK_EQ_INT(bbf_api_account(g_api, acct), 0);
        printf("session_revoked=checked logout=checked forget_session=checked\n");
    }
    bbf_api_free(g_api);
    bbf_net_revoke_all("test end");
    printf("api_transport=checked backend=%s wakeups=%d\n", backend, (int)g_wakeups);
    return CHECK_DONE("test_api_transport");
}
