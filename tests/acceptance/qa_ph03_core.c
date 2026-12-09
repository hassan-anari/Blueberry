/* E-QA independent acceptance: Phase 03 Core and Network (PR #36, PH03-CR-001, N-7, N-11). Owner: E-QA.
 *
 * Independent of the A-CORE tests (own loopback server, own scenarios). Runs against the REAL platform backend
 * (WinHTTP on Windows CI; the loopback fixture backend on other hosts, which is NEVER reported as Windows evidence).
 * No external network: every URL is 127.0.0.1 / localhost.
 *
 * Cases (ids PH3C-*):
 *   N11-*  reference-counted grants: other holders, legacy mapping, last-release abort, ids, bounds, concurrency
 *   N7-*   composition shutdown (bbf_app_shutdown) revokes before the pool join; source order
 *   ORG-*  bearer only to the API origin, credential isolation from storage URLs, origin validation, redirects
 *   BND-*  bounds without Content-Length, total timeout, cancellation
 *   RF-*   single-flight refresh under cancellation, refresh failure recovery, replay/idempotency boundaries
 *   CM-*   real Windows Credential Manager record (Windows only; UNAVAILABLE elsewhere)
 *   SSE-*  stream isolation, duplicates, unknown events, wrong stream, invalid UTF-8, watermark, backpressure
 *   RCV-*  scope-recovery driver (SPEC §5.3/5.4/5.5) independent scenarios
 *   REC-*  reconciliation decisions (SPEC §4.6) independent vectors
 *   OFF-*  offline startup: no authority after bbf_app_init
 * Markers: qa_ph03_core backend=<winhttp|fixture> ...; QA-SUMMARY suite=ph03_core ... */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if defined(_WIN32)
#include <winsock2.h>                  /* before qa.h, which includes windows.h */
#include <ws2tcpip.h>
#endif
#include "qa.h"
#include "bbf/bbf_api.h"
#include "bbf/bbf_app.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include <stdint.h>
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincred.h>
typedef SOCKET sock_t;
#define CLOSESOCK closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <sys/socket.h>
typedef int sock_t;
#define INVALID_SOCKET (-1)
#define CLOSESOCK close
#endif

#define WS "6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c"
#define BRAND "1a2b3c4d-5e6f-4a1b-8c2d-3e4f5a6b7c8d"
#define S_WS "scope:" WS
#define S_BR "scope:" WS ":" BRAND
#define ACCT "7e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8c"
#define DEVICE "3d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7b"
#define SESSION "5a6b7c8d-9e0f-4a5b-8c6d-7e8f9a0b1c2e"

/* ================================================================== loopback server */
static sock_t g_ls = INVALID_SOCKET;
static unsigned g_port;
static bbf_mutex *g_smu;
/* refresh family model: one valid refresh token at a time; presenting any other one is reuse (SPEC §3) */
static char g_rt_valid[96], g_at_valid[96];
static int g_tok_n;
static volatile int g_refresh_calls, g_refresh_reuse, g_refresh_mode, g_refresh_delay_ms;
static volatile int g_hits_target, g_hits_post, g_hits_logout, g_hits_always401, g_storage_auth, g_auth_seen_on_storage_path;
static char g_last_ikey[128];

static void ssleep(int ms) { qa_sleep_ms(ms); }
static void send_all(sock_t s, const char *p, size_t n) {
    while (n) { int w = (int)send(s, p, (int)n, 0); if (w <= 0) return; p += w; n -= (size_t)w; }
}
static void reply(sock_t s, const char *status, const char *extra, const char *body) {
    char h[1024];
    size_t bl = body ? strlen(body) : 0;
    int n = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nConnection: close\r\n%sContent-Length: %lu\r\n\r\n", status, extra ? extra : "", (unsigned long)bl);
    send_all(s, h, (size_t)n);
    if (bl) send_all(s, body, bl);
}
static void problem(sock_t s, const char *status, const char *code) {
    char b[384];
    snprintf(b, sizeof b, "{\"type\":\"about:blank\",\"title\":\"t\",\"status\":%d,\"code\":\"%s\",\"retryable\":false,\"trace_id\":\"00112233445566778899aabbccddeeff\"}", atoi(status), code);
    reply(s, status, "Content-Type: application/problem+json\r\n", b);
}
static int hget(const char *req, const char *name, char *out, size_t cap) {
    const char *p = req;
    size_t nl = strlen(name);
    out[0] = 0;
    while ((p = strstr(p, "\r\n")) != NULL) {
        size_t i;
        int eq = 1;
        p += 2;
        if (!strncmp(p, "\r\n", 2)) return 0;
        for (i = 0; i < nl && eq; i++) { char a = p[i], b = name[i]; if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; eq = a == b; }
        if (eq && p[nl] == ':') {
            const char *v = p + nl + 1, *e;
            size_t vl;
            while (*v == ' ') v++;
            e = strstr(v, "\r\n");
            vl = e ? (size_t)(e - v) : strlen(v);
            if (vl >= cap) vl = cap - 1;
            memcpy(out, v, vl);
            out[vl] = 0;
            return 1;
        }
    }
    return 0;
}
static void new_pair(char *body, size_t cap) {      /* g_smu held */
    g_tok_n++;
    snprintf(g_at_valid, sizeof g_at_valid, "bbat_qa_access_%04d_xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", g_tok_n);
    snprintf(g_rt_valid, sizeof g_rt_valid, "bbrt_qa_refresh_%04d_yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy", g_tok_n);
    snprintf(body, cap, "{\"session_id\":\"" SESSION "\",\"access_token\":\"%s\",\"access_expires_at\":\"2026-12-09T06:15:00Z\","
             "\"refresh_token\":\"%s\",\"refresh_expires_at\":\"2027-01-08T06:00:00Z\",\"account\":{\"id\":\"" ACCT "\",\"email\":\"qa@example.invalid\"}}",
             g_at_valid, g_rt_valid);
}
static int bearer_ok(const char *req) {
    char v[256], want[160];
    int ok;
    hget(req, "Authorization", v, sizeof v);
    bbf_mutex_lock(g_smu);
    snprintf(want, sizeof want, "Bearer %s", g_at_valid);
    ok = g_at_valid[0] && !strcmp(v, want);
    bbf_mutex_unlock(g_smu);
    return ok;
}
static void frame(char *b, size_t cap, const char *stream, long seq, const char *type, int mu) {
    snprintf(b, cap, "id: %ld\nevent: %s\ndata: {\"schema_version\":1,\"stream\":\"%s\",\"seq\":%ld,\"type\":\"%s\",\"created_at\":\"2026-12-09T06:00:00Z\",\"data\":{}%s}\n\n",
             seq, type, stream, seq, type, mu ? ",\"must_understand\":true" : "");
}

static void serve(sock_t c) {
    char req[16384], v[256], *end = NULL, *body;
    size_t n = 0, have;
    long clen = 0;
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
    while ((long)have < clen && n < sizeof req - 1) {
        int r = (int)recv(c, req + n, (int)(sizeof req - 1 - n), 0);
        if (r <= 0) break;
        n += (size_t)r; have += (size_t)r; req[n] = 0;
    }
    if (strstr(req, " /storage/") || strstr(req, " /qa-storage/")) {
        if (hget(req, "Authorization", v, sizeof v) || hget(req, "Cookie", v, sizeof v)) g_storage_auth = 1;
    }
    if (strstr(req, " /api/v1/auth/login")) {
        char b[768];
        bbf_mutex_lock(g_smu);
        new_pair(b, sizeof b);
        bbf_mutex_unlock(g_smu);
        reply(c, "200 OK", "Content-Type: application/json\r\n", b);
    } else if (strstr(req, " /api/v1/auth/refresh")) {
        char b[768], presented[128] = "";
        const char *p = strstr(body, "\"refresh_token\":\"");
        int mode = g_refresh_mode;
        g_refresh_calls++;
        if (p) { size_t i; p += 17; for (i = 0; i < sizeof presented - 1 && p[i] && p[i] != '"'; i++) presented[i] = p[i]; presented[i] = 0; }
        if (g_refresh_delay_ms) ssleep(g_refresh_delay_ms);
        if (mode == 1) { problem(c, "500 Internal Server Error", "internal"); CLOSESOCK(c); return; }
        if (mode == 2) { CLOSESOCK(c); return; }                         /* transport failure, nothing rotated */
        bbf_mutex_lock(g_smu);
        if (strcmp(presented, g_rt_valid) != 0) {                         /* reuse of a rotated token: family revoked */
            g_refresh_reuse++;
            g_rt_valid[0] = 0;
            g_at_valid[0] = 0;
            bbf_mutex_unlock(g_smu);
            problem(c, "401 Unauthorized", "session_revoked");
        } else {
            new_pair(b, sizeof b);
            bbf_mutex_unlock(g_smu);
            reply(c, "200 OK", "Content-Type: application/json\r\n", b);
        }
    } else if (strstr(req, " /api/v1/auth/logout")) {
        g_hits_logout++;
        if (bearer_ok(req)) reply(c, "204 No Content", "", ""); else problem(c, "401 Unauthorized", "token_expired");
    } else if (strstr(req, " /api/v1/me")) {
        if (bearer_ok(req)) reply(c, "200 OK", "Content-Type: application/json\r\n", "{\"id\":\"" ACCT "\"}");
        else problem(c, "401 Unauthorized", "token_expired");
    } else if (strstr(req, " /api/v1/always401")) {
        g_hits_always401++;
        problem(c, "401 Unauthorized", "token_expired");
    } else if (strstr(req, " /api/v1/keyed-post")) {
        g_hits_post++;
        hget(req, "Idempotency-Key", g_last_ikey, sizeof g_last_ikey);
        if (bearer_ok(req)) reply(c, "201 Created", "Content-Type: application/json\r\n", "{\"ok\":true}");
        else problem(c, "401 Unauthorized", "token_expired");
    } else if (strstr(req, " /api/v1/redirect-same-origin")) {
        char loc[160];
        snprintf(loc, sizeof loc, "Location: http://127.0.0.1:%u/api/v1/target\r\n", g_port);
        reply(c, "307 Temporary Redirect", loc, "");
    } else if (strstr(req, " /api/v1/target")) {
        g_hits_target++;
        reply(c, "200 OK", "Content-Type: application/json\r\n", "{}");
    } else if (strstr(req, " /api/v1/nolength")) {                      /* close-delimited body, no Content-Length */
        static char big[70000];
        const char *h = "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\n\r\n";
        memset(big, 'x', sizeof big - 1);
        send_all(c, h, strlen(h));
        send_all(c, big, sizeof big - 1);
    } else if (strstr(req, " /api/v1/slow")) {
        ssleep(5000);
        reply(c, "200 OK", "Content-Type: application/json\r\n", "{}");
    } else if (strstr(req, " /qa-storage/obj")) {
        reply(c, "200 OK", "Content-Type: application/octet-stream\r\n", "qa-object");
    } else if (strstr(req, " /api/v1/events")) {
        char f[1024], cs[32] = "", hdr[256];
        const char *q = strstr(req, "case=");
        long s;
        int lei = hget(req, "Last-Event-ID", v, sizeof v);
        if (q) { size_t i; q += 5; for (i = 0; i < sizeof cs - 1 && q[i] && q[i] != ' ' && q[i] != '&'; i++) cs[i] = q[i]; cs[i] = 0; }
        if (!bearer_ok(req)) { problem(c, "401 Unauthorized", "token_expired"); CLOSESOCK(c); return; }
        snprintf(hdr, sizeof hdr, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n%s\r\n",
                 (!lei && strcmp(cs, "nowm")) ? "Blueberry-Event-Seq: 5\r\nBlueberry-Sync-Seq: 900\r\n" : "");
        send_all(c, hdr, strlen(hdr));
        if (!strcmp(cs, "ws") || !strcmp(cs, "br")) {                     /* two identities, independent seq */
            const char *st = !strcmp(cs, "ws") ? S_WS : S_BR;
            for (s = 6; s <= 9; s++) { frame(f, sizeof f, st, s, "sync.changed", 0); send_all(c, f, strlen(f)); ssleep(20); }
        } else if (!strcmp(cs, "dup")) {                                   /* <=W dropped; live duplicate dropped; no gap */
            long seqs[] = { 4, 5, 6, 6, 7, 5, 8 };
            size_t i;
            for (i = 0; i < sizeof seqs / sizeof seqs[0]; i++) { frame(f, sizeof f, S_WS, seqs[i], "job.updated", 0); send_all(c, f, strlen(f)); }
        } else if (!strcmp(cs, "unknown")) {
            frame(f, sizeof f, S_WS, 6, "sync.changed", 0); send_all(c, f, strlen(f));
            frame(f, sizeof f, S_WS, 7, "qa.future_kind", 0); send_all(c, f, strlen(f));
            frame(f, sizeof f, S_WS, 8, "sync.changed", 0); send_all(c, f, strlen(f));
        } else if (!strcmp(cs, "wrongstream")) {
            frame(f, sizeof f, S_WS, 6, "sync.changed", 0); send_all(c, f, strlen(f));
            frame(f, sizeof f, S_BR, 7, "sync.changed", 0); send_all(c, f, strlen(f));
            frame(f, sizeof f, S_WS, 7, "sync.changed", 0); send_all(c, f, strlen(f));
            ssleep(1500);
        } else if (!strcmp(cs, "badutf8")) {
            const char *bad = "id: 6\nevent: sync.changed\ndata: {\"schema_version\":1,\"stream\":\"" S_WS "\",\"seq\":6,\"type\":\"sync.changed\",\"created_at\":\"2026-12-09T06:00:00Z\",\"data\":{\"t\":\"\xc3\x28\"}}\n\n";
            send_all(c, bad, strlen(bad));
            ssleep(1500);
        } else if (!strcmp(cs, "nowm")) {                                 /* server omits the watermark (contract violation) */
            frame(f, sizeof f, S_WS, 6, "sync.changed", 0); send_all(c, f, strlen(f));
            ssleep(1500);
        } else if (!strcmp(cs, "flood")) {
            for (s = 6; s < 6 + 200; s++) { frame(f, sizeof f, S_WS, s, "sync.changed", 0); send_all(c, f, strlen(f)); }
        }
    } else {
        problem(c, "404 Not Found", "not_found");
    }
    CLOSESOCK(c);
}
static void conn_main(void *arg) { sock_t c = *(sock_t *)arg; free(arg); serve(c); }
static void server_main(void *arg) {
    (void)arg;
    for (;;) {
        sock_t c = accept(g_ls, NULL, NULL);
        sock_t *p;
        if (c == INVALID_SOCKET) break;
        p = (sock_t *)malloc(sizeof c);
        *p = c;
        if (!bbf_thread_start(conn_main, p)) { CLOSESOCK(c); free(p); }   /* never joined: test process */
    }
}
static int server_start(void) {
    struct sockaddr_in sa;
    socklen_t sl = sizeof sa;
#if defined(_WIN32)
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
#endif
    g_smu = bbf_mutex_new();
    g_ls = socket(AF_INET, SOCK_STREAM, 0);
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(0x7f000001u);
    if (bind(g_ls, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(g_ls, 64) != 0) return 0;
    getsockname(g_ls, (struct sockaddr *)&sa, &sl);
    g_port = ntohs(sa.sin_port);
    return bbf_thread_start(server_main, NULL) != NULL;
}

/* ================================================================== client helpers */
static char g_origin[64], g_storage[64], g_url_slow[128];
typedef struct res {
    int done, status, http, unknown, nsse, gap, open, auth_changed, max_batch;
    int64_t seq[256], open_seq, event_seq;
    char problem[48], stop[24], gap_reason[40], stream_seen[256][8];
    double t;
} res;
static bbf_api *mk(uint32_t queue_max) {
    bbf_api_config c;
    bbf_api *a = NULL;
    const char *st[1];
    st[0] = g_storage;
    memset(&c, 0, sizeof c);
    c.abi = BBF_API_CLIENT_ABI; c.size = sizeof c;
    c.api_origin = g_origin; c.api_base_path = "/api/v1";
    c.storage_origins = st; c.storage_origin_count = 1;
    c.device_id = DEVICE; c.sse_queue_max_events = queue_max; c.sse_inactivity_timeout_ms = 4000;
    c.connect_timeout_ms = 5000; c.request_timeout_ms = 15000; c.max_in_flight = 8;
    if (bbf_api_new(&c, &a, NULL) != BBF_OK) return NULL;
    return a;
}
static bbf_api_request RQ(int method, int mode, int auth, const char *path) {
    bbf_api_request r;
    memset(&r, 0, sizeof r);
    r.abi = BBF_API_CLIENT_ABI; r.size = sizeof r;
    r.method = method; r.mode = mode; r.auth = auth; r.path = path; r.max_bytes = 65536;
    return r;
}
/* events for other ids are counted into *others when given */
static int wait_for(bbf_api *a, uint64_t id, res *g, int timeout_ms, int poll_pause_ms) {
    double until = bbf_now() + timeout_ms / 1000.0;
    memset(g, 0, sizeof *g);
    while (bbf_now() < until) {
        bbf_api_event ev[64];
        int n = bbf_api_poll(a, ev, 64), i, batch = 0;
        for (i = 0; i < n; i++) {
            if (ev[i].kind == BBF_API_EV_AUTH_CHANGED) { g->auth_changed++; continue; }
            if (ev[i].request_id != id) continue;
            if (ev[i].kind == BBF_API_EV_SSE) {
                if (g->nsse < 256) {
                    g->seq[g->nsse] = ev[i].seq;
                    g->stream_seen[g->nsse][0] = ev[i].data && strstr(ev[i].data, "\"stream\":\"" S_BR "\"") ? 'B' : 'W';
                    g->nsse++;
                }
                batch++;
            }
            if (ev[i].kind == BBF_API_EV_SSE_OPEN) { g->open = 1; g->open_seq = ev[i].seq; }
            if (ev[i].kind == BBF_API_EV_SSE_GAP) { g->gap = 1; bbf_strlcpy(g->gap_reason, ev[i].type, sizeof g->gap_reason); }
            if (ev[i].kind == BBF_API_EV_DONE) {
                g->done = 1; g->status = ev[i].response.status; g->http = ev[i].response.http_status;
                g->unknown = ev[i].response.outcome_unknown; g->event_seq = ev[i].response.event_seq;
                bbf_strlcpy(g->problem, ev[i].response.problem_code, sizeof g->problem);
                bbf_strlcpy(g->stop, ev[i].response.stop_reason, sizeof g->stop);
                g->t = bbf_now();
            }
        }
        if (batch > g->max_batch) g->max_batch = batch;
        if (g->done) return 1;
        ssleep(poll_pause_ms);
    }
    return 0;
}
static int run(bbf_api *a, bbf_api_request *r, res *g, int timeout_ms) {
    uint64_t id = 0;
    int rc = bbf_api_submit(a, r, &id, NULL);
    if (rc != BBF_OK) { memset(g, 0, sizeof *g); g->status = rc; return 0; }
    return wait_for(a, id, g, timeout_ms, 5);
}
static void login(bbf_api *a) {
    res g;
    bbf_api_request r = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_LOGIN, "/auth/login");
    r.body = "{}"; r.body_len = 2;
    run(a, &r, &g, 10000);
}
static void expire_access(void) { bbf_mutex_lock(g_smu); snprintf(g_at_valid, sizeof g_at_valid, "bbat_rotated_away_%04d_zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz", ++g_tok_n); bbf_mutex_unlock(g_smu); }

/* bbf_net (legacy, grant-less) slow GET on a thread */
typedef struct slow { int rc; double t_end; } slow;
static void do_slow(void *arg) {
    slow *s = (slow *)arg;
    bbf_net_request rq;
    char *d = NULL;
    size_t n = 0;
    memset(&rq, 0, sizeof rq);
    rq.abi = 1; rq.size = sizeof rq; rq.url = g_url_slow; rq.max_bytes = 1024; rq.total_timeout_ms = 20000;
    s->rc = bbf_net_get(&rq, NULL, &d, &n, NULL);
    bbf_free(d);
    s->t_end = bbf_now();
}

/* ================================================================== N-11 */
static volatile int g_sampler_stop, g_sampler_drops, g_churn_fail;
static void sampler(void *arg) { (void)arg; while (!g_sampler_stop) if (!bbf_net_authorized()) g_sampler_drops++; }
static void churn(void *arg) {
    int i;
    (void)arg;
    for (i = 0; i < 1000; i++) {
        uint64_t g = 0;
        if (bbf_net_grant_acquire("qa churn", &g) != BBF_OK || !g) { g_churn_fail++; continue; }
        if (bbf_net_grant_release(g) != BBF_OK) g_churn_fail++;
        if (bbf_net_grant_release(g) != BBF_E_ARG) g_churn_fail++;           /* never double-counted */
    }
}
static void case_n11(void) {
    uint64_t a = 0, b = 0, ids[300];
    slow s;
    bbf_thread *t, *ths[8];
    double t0;
    int i, n, busy = 0, mono = 1;
    bbf_net_revoke_all("qa: clean start");
    qa_expect("N11-01", !bbf_net_authorized() && bbf_net_grant_release(0) == BBF_E_ARG && bbf_net_grant_release(123456789) == BBF_E_ARG,
              "denied at start; release(0) and an unknown id are BBF_E_ARG");
    /* holder A + legacy caller; legacy release and another holder's release never cut the in-flight transfer */
    bbf_net_grant_acquire("qa A", &a);
    bbf_net_grant_acquire("qa B", &b);
    bbf_net_authorize(1, "qa legacy");
    bbf_net_authorize(1, "qa legacy again");                                 /* no-op while held */
    memset(&s, 0, sizeof s);
    t = bbf_thread_start(do_slow, &s);
    ssleep(400);
    bbf_net_grant_release(b);
    bbf_net_authorize(0, "qa legacy ends");
    ssleep(300);
    qa_expect("N11-02", bbf_net_authorized() == 1, "network stays authorised while grant A is held after B and the legacy grant end");
    t0 = bbf_now();
    bbf_net_grant_release(a);                                                /* last holder */
    bbf_thread_join(t);
    qa_expect("N11-03", s.rc == BBF_E_FORBIDDEN && s.t_end - t0 < 1.0, "last release aborts the in-flight transfer: rc=%s latency=%.3fs",
              bbf_status_name(s.rc), s.t_end - t0);
    printf("qa_n11_last_release_latency_s=%.3f\n", s.t_end - t0);
    qa_expect("N11-04", bbf_net_authorize(0, "qa: no legacy grant held") == BBF_OK && !bbf_net_authorized(), "legacy release with nothing held is a harmless no-op");
    /* ids strictly increasing, never reused; 256-slot bound -> BUSY, nothing leaks */
    for (n = 0; n < 300; n++) {
        int rc = bbf_net_grant_acquire("qa bound", &ids[n]);
        if (rc == BBF_E_BUSY) { busy = 1; break; }
        if (n && ids[n] <= ids[n - 1]) mono = 0;
    }
    qa_expect("N11-05", busy && n == 256 && mono, "256 grants held, the next is BBF_E_BUSY (got %d), ids strictly increasing", n);
    for (i = 0; i < n; i++) bbf_net_grant_release(ids[i]);
    qa_expect("N11-06", !bbf_net_authorized(), "all released -> denied");
    {
        uint64_t again = 0;
        bbf_net_grant_acquire("qa reuse", &again);
        qa_expect("N11-07", again > ids[n - 1], "an id is never reused after release (%llu > %llu)", (unsigned long long)again, (unsigned long long)ids[n - 1]);
        /* concurrency: 8 threads churn acquire/release/double-release while `again` is held: authority never drops */
        g_sampler_stop = 0; g_sampler_drops = 0; g_churn_fail = 0;
        {
            bbf_thread *sp = bbf_thread_start(sampler, NULL);
            for (i = 0; i < 8; i++) ths[i] = bbf_thread_start(churn, NULL);
            for (i = 0; i < 8; i++) bbf_thread_join(ths[i]);
            g_sampler_stop = 1;
            bbf_thread_join(sp);
        }
        qa_expect("N11-08", g_sampler_drops == 0 && g_churn_fail == 0 && bbf_net_authorized(),
                  "8x1000 concurrent acquire/release/double-release under a held grant: drops=%d failures=%d", g_sampler_drops, g_churn_fail);
        bbf_net_grant_release(again);
        qa_expect("N11-09", !bbf_net_authorized(), "count returns to zero exactly after concurrency (no leaked or lost reference)");
    }
    /* revoke_all invalidates every id, including the legacy one; later release is BBF_E_ARG */
    bbf_net_grant_acquire("qa x", &a);
    bbf_net_authorize(1, "qa legacy");
    bbf_net_revoke_all("qa revoke");
    qa_expect("N11-10", !bbf_net_authorized() && bbf_net_grant_release(a) == BBF_E_ARG, "revoke_all: denied; revoked ids are BBF_E_ARG");
    bbf_net_authorize(1, "qa legacy after revoke");
    qa_expect("N11-11", bbf_net_authorized() == 1, "legacy authorize works again after revoke_all (legacy slot was reset)");
    bbf_net_authorize(0, "qa");
    qa_expect("N11-12", !bbf_net_authorized(), "and releases cleanly");
}

/* api request under a client grant survives other holders' churn and aborts when its grant is replaced */
static void case_n11_api(bbf_api *api) {
    uint64_t g = 0, other = 0, id = 0;
    res r;
    bbf_api_request rq = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/slow");
    double t0;
    bbf_net_grant_acquire("qa api", &g);
    bbf_api_set_grant(api, g);
    bbf_net_grant_acquire("qa other", &other);
    bbf_api_submit(api, &rq, &id, NULL);
    ssleep(300);
    t0 = bbf_now();
    bbf_net_grant_release(other);                                            /* not the client's grant: keeps running */
    bbf_net_revoke_all("qa: shutdown-like revoke while an api request runs");
    wait_for(api, id, &r, 5000, 5);
    qa_expect("N11-13", r.done && r.status == BBF_E_FORBIDDEN && r.t - t0 < 1.0, "revoke_all aborts a bbf_api request promptly: %s in %.3fs",
              bbf_status_name(r.status), r.t - t0);
    qa_expect("N11-14", bbf_api_submit(api, &rq, &id, NULL) == BBF_E_FORBIDDEN, "after revoke the client cannot submit (no silent re-authorisation)");
}

/* ================================================================== N-7 via the real composition root */
static void case_n7(void) {
    char root[512], *src;
    size_t len;
    bbf_app_config c;
    bbf_app *app;
    uint64_t g = 0;
    slow s;
    bbf_thread *t;
    double t0, t_shut;
    if (qa_tmpdir(root, sizeof root, "ph03n7") != 0) { qa_fail("N7-00", "temp dir"); return; }
    memset(&c, 0, sizeof c); c.abi = 1; c.size = (uint32_t)sizeof c; c.data_root = root; c.headless = 1; c.locale = BBF_LOCALE_EN;
    app = bbf_app_init(&c, NULL);
    if (!app) { qa_fail("N7-01", "bbf_app_init headless"); return; }
    qa_expect("OFF-01", !bbf_net_authorized(), "offline startup: no network authority after bbf_app_init");
    bbf_net_grant_acquire("qa: user action before shutdown", &g);
    memset(&s, 0, sizeof s);
    t = bbf_thread_start(do_slow, &s);                                        /* a transfer that would outlive shutdown */
    ssleep(400);
    t0 = bbf_now();
    bbf_app_shutdown(app);
    t_shut = bbf_now() - t0;
    bbf_thread_join(t);
    qa_expect("N7-02", s.rc == BBF_E_FORBIDDEN && s.t_end - t0 < 1.0, "bbf_app_shutdown aborts an in-flight transfer: rc=%s after %.3fs (shutdown %.3fs)",
              bbf_status_name(s.rc), s.t_end - t0, t_shut);
    printf("qa_n7_app_shutdown_abort_s=%.3f qa_n7_app_shutdown_total_s=%.3f\n", s.t_end - t0, t_shut);
    qa_expect("N7-03", !bbf_net_authorized() && bbf_net_grant_release(g) == BBF_E_ARG, "after shutdown: denied and the grant id is revoked");
    /* source order: revoke_all precedes the UI free, the drain and the pool join in bbf_app_shutdown */
    {
        char path[600];
        snprintf(path, sizeof path, "%s/src/app/bbf_app.c", QA_SOURCE_DIR);
        src = qa_read(path, &len);
        if (!src) { qa_fail("N7-04", "cannot read %s", path); return; }
        {
            const char *f = strstr(src, "void bbf_app_shutdown(bbf_app *a)");
            const char *rv = f ? strstr(f, "bbf_net_revoke_all(") : NULL, *ui = f ? strstr(f, "bbf_ui_free(") : NULL,
                       *dr = f ? strstr(f, "drain_jobs(") : NULL, *jf = f ? strstr(f, "bbf_jobs_free(") : NULL;
            qa_expect("N7-04", f && rv && ui && dr && jf && rv < ui && rv < dr && rv < jf,
                      "bbf_app_shutdown: bbf_net_revoke_all is before bbf_ui_free, drain_jobs and bbf_jobs_free");
        }
        free(src);
    }
}

/* ================================================================== origin / credentials / redirects / bounds */
static void case_origin(bbf_api *api) {
    res r;
    uint64_t id = 0;
    char url[256];
    bbf_api_request rq;
    const char *hdr_auth[] = { "Authorization: Bearer x" }, *hdr_inj[] = { "X-Amz-Meta: a\r\nAuthorization: Bearer x" },
               *hdr_pa[] = { "Proxy-Authorization: Basic eA==" }, *hdr_ck[] = { "cookie: a=b" };
    /* storage download while signed in: no Authorization / Cookie reaches storage */
    g_storage_auth = 0;
    rq = RQ(BBF_API_GET, BBF_API_MODE_DOWNLOAD, BBF_API_AUTH_NONE, NULL);
    snprintf(url, sizeof url, "%s/qa-storage/obj", g_storage);
    {
        char dst[600], root[512];
        qa_tmpdir(root, sizeof root, "ph03dl");
        snprintf(dst, sizeof dst, "%s/obj.part", root);
        rq.transfer_url = url; rq.local_path = dst;
        rq.expected_sha256 = "0000000000000000000000000000000000000000000000000000000000000000";   /* wrong: discarded */
        run(api, &rq, &r, 10000);
        qa_expect("ORG-01", r.done && r.status == BBF_E_VERIFY && !g_storage_auth && !qa_file_exists(dst),
                  "signed-in storage download carries no credentials; hash mismatch discards the file (%s)", bbf_status_name(r.status));
    }
    /* transfer to the API origin (not advertised) / userinfo trick / bearer on a transfer: refused before any I/O */
    rq = RQ(BBF_API_GET, BBF_API_MODE_DOWNLOAD, BBF_API_AUTH_NONE, NULL);
    rq.local_path = "qa.part"; rq.expected_sha256 = "0000000000000000000000000000000000000000000000000000000000000000";
    snprintf(url, sizeof url, "%s/api/v1/me", g_origin);
    rq.transfer_url = url;
    qa_expect("ORG-02", bbf_api_submit(api, &rq, &id, NULL) == BBF_E_FORBIDDEN, "transfer to the (unadvertised) API origin refused");
    snprintf(url, sizeof url, "%s@127.0.0.1:%u/qa-storage/obj", g_storage, g_port);
    qa_expect("ORG-03", bbf_api_submit(api, &rq, &id, NULL) == BBF_E_FORBIDDEN, "storage origin followed by userinfo '@' refused");
    snprintf(url, sizeof url, "%s.evil.invalid/qa-storage/obj", g_storage);
    qa_expect("ORG-04", bbf_api_submit(api, &rq, &id, NULL) == BBF_E_FORBIDDEN, "storage origin as a host prefix refused");
    snprintf(url, sizeof url, "%s/qa-storage/obj", g_storage);
    rq.auth = BBF_API_AUTH_BEARER;
    qa_expect("ORG-05", bbf_api_submit(api, &rq, &id, NULL) == BBF_E_FORBIDDEN, "bearer auth on a storage transfer refused");
    rq.auth = BBF_API_AUTH_NONE;
    rq.transfer_header_count = 1;
    rq.transfer_headers = hdr_auth;
    {
        int a1 = bbf_api_submit(api, &rq, &id, NULL);
        rq.transfer_headers = hdr_inj; { int a2 = bbf_api_submit(api, &rq, &id, NULL);
        rq.transfer_headers = hdr_pa; { int a3 = bbf_api_submit(api, &rq, &id, NULL);
        rq.transfer_headers = hdr_ck; { int a4 = bbf_api_submit(api, &rq, &id, NULL);
        qa_expect("ORG-06", a1 == BBF_E_ARG && a2 == BBF_E_ARG && a3 == BBF_E_ARG && a4 == BBF_E_ARG,
                  "TransferTarget headers Authorization / CRLF injection / Proxy-Authorization / cookie refused (%d %d %d %d)", a1, a2, a3, a4); } } }
    }
    /* API origin validation (config): host-prefix of a loopback name must not pass as loopback */
    {
        bbf_api_config c;
        bbf_api *b = NULL;
        int rc1, rc2, rc3;
        memset(&c, 0, sizeof c);
        c.abi = BBF_API_CLIENT_ABI; c.size = sizeof c; c.api_base_path = "/api/v1"; c.device_id = DEVICE;
        c.api_origin = "http://127.0.0.1.evil.invalid";
        rc1 = bbf_api_new(&c, &b, NULL);
        if (rc1 == BBF_OK) {
            /* fail-closed check: the shared URL policy must still refuse the plaintext non-loopback origin */
            uint64_t g = 0, rid = 0;
            res rr;
            bbf_api_request q = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/me");
            bbf_net_grant_acquire("qa origin", &g);
            bbf_api_set_grant(b, g);
            rc3 = bbf_api_submit(b, &q, &rid, NULL);
            if (rc3 == BBF_OK) { wait_for(b, rid, &rr, 15000, 5); rc3 = rr.status; }
            bbf_api_free(b);
            b = NULL;
            qa_expect("ORG-07b", rc3 == BBF_E_FORBIDDEN || rc3 == BBF_E_ARG, "a request on that origin is still refused by the URL policy (%s)", bbf_status_name(rc3));
        }
        qa_expect("ORG-07", rc1 == BBF_E_ARG, "bbf_api_new refuses http://127.0.0.1.evil.invalid as api_origin (got %s)", bbf_status_name(rc1));
        c.api_origin = "http://localhost.evil.invalid:8080";
        rc2 = bbf_api_new(&c, &b, NULL);
        if (b) bbf_api_free(b);
        b = NULL;
        qa_expect("ORG-08", rc2 == BBF_E_ARG, "bbf_api_new refuses http://localhost.evil.invalid:8080 as api_origin (got %s)", bbf_status_name(rc2));
        c.api_origin = "https://api.example.invalid/x";
        qa_expect("ORG-09", bbf_api_new(&c, &b, NULL) == BBF_E_ARG, "api_origin with a path refused");
        if (b) bbf_api_free(b);
    }
    /* redirect to the SAME origin is still refused and never followed */
    g_hits_target = 0;
    rq = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/redirect-same-origin");
    run(api, &rq, &r, 10000);
    qa_expect("ORG-10", r.done && r.status == BBF_E_FORBIDDEN && r.http == 307 && g_hits_target == 0 && !strcmp(r.problem, "invalid_request"),
              "307 to the same API origin refused, not followed (status %s, http %d, target hits %d)", bbf_status_name(r.status), r.http, g_hits_target);
    /* bounds without Content-Length; total timeout; cancellation */
    rq = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/nolength");
    rq.max_bytes = 4096;
    run(api, &rq, &r, 10000);
    qa_expect("BND-01", r.done && r.status == BBF_E_UNSAFE, "close-delimited 70 KB body over a 4 KB bound -> BBF_E_UNSAFE (%s)", bbf_status_name(r.status));
    rq = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_NONE, "/slow");
    rq.timeout_ms = 700;
    {
        double t0 = bbf_now();
        run(api, &rq, &r, 10000);
        qa_expect("BND-02", r.done && r.status == BBF_E_TIMEOUT && r.t - t0 < 2.0, "total timeout 700 ms -> BBF_E_TIMEOUT after %.3fs (%s)", r.t - t0, bbf_status_name(r.status));
    }
    rq.timeout_ms = 0;
    if (bbf_api_submit(api, &rq, &id, NULL) == BBF_OK) {
        double t0;
        ssleep(300);
        t0 = bbf_now();
        bbf_api_cancel(api, id);
        wait_for(api, id, &r, 5000, 2);
        qa_expect("BND-03", r.done && r.status == BBF_CANCELLED && r.t - t0 < 0.5, "cancel -> BBF_CANCELLED in %.3fs", r.t - t0);
        printf("qa_cancel_latency_s=%.3f\n", r.t - t0);
    } else qa_fail("BND-03", "submit");
}

/* ================================================================== refresh / replay */
static void case_refresh(bbf_api *api) {
    res r1, r2;
    uint64_t id1 = 0, id2 = 0;
    char acct[37];
    bbf_api_request me = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/me");
    /* RF-01: a request cancelled while it waits for another request's refresh must not start a second refresh with the
     * same (about to be rotated) refresh token: single-flight + SPEC §3 reuse detection */
    login(api);
    expire_access();
    g_refresh_calls = 0; g_refresh_reuse = 0; g_refresh_mode = 0; g_refresh_delay_ms = 1200;
    bbf_api_submit(api, &me, &id1, NULL);
    ssleep(150);
    bbf_api_submit(api, &me, &id2, NULL);
    ssleep(350);                                                              /* id1 refreshing, id2 waiting */
    bbf_api_cancel(api, id2);
    wait_for(api, id2, &r2, 15000, 5);
    wait_for(api, id1, &r1, 15000, 5);
    ssleep(1500);
    printf("qa_refresh_cancel_waiter calls=%d reuse=%d r1=%s r2=%s signed_in=%d\n", (int)g_refresh_calls, (int)g_refresh_reuse,
           bbf_status_name(r1.status), bbf_status_name(r2.status), bbf_api_account(api, acct));
    qa_expect("RF-01", g_refresh_calls == 1 && g_refresh_reuse == 0 && bbf_api_account(api, acct) == 1,
              "cancelling a request that waits on an in-flight refresh starts no second refresh (refresh calls=%d, reuse detections=%d, signed in=%d)",
              (int)g_refresh_calls, (int)g_refresh_reuse, bbf_api_account(api, acct));
    g_refresh_delay_ms = 0;
    /* RF-02/03: refresh failure (500, then dropped connection) keeps the session; a later request recovers with one refresh */
    login(api);
    expire_access();
    g_refresh_mode = 1; g_refresh_calls = 0; g_refresh_reuse = 0;
    run(api, &me, &r1, 10000);
    qa_expect("RF-02", r1.done && r1.status != BBF_OK && bbf_api_account(api, acct) == 1, "refresh HTTP 500: request fails (%s), session kept", bbf_status_name(r1.status));
    g_refresh_mode = 2;
    run(api, &me, &r1, 10000);
    qa_expect("RF-03", r1.done && r1.status != BBF_OK && bbf_api_account(api, acct) == 1, "refresh transport failure: request fails (%s), session kept", bbf_status_name(r1.status));
    g_refresh_mode = 0; g_refresh_calls = 0;
    run(api, &me, &r1, 10000);
    qa_expect("RF-04", r1.done && r1.status == BBF_OK && g_refresh_calls == 1 && g_refresh_reuse == 0, "recovery: next request refreshes once and succeeds (%s, calls %d)",
              bbf_status_name(r1.status), (int)g_refresh_calls);
    /* RF-05: replay is bounded to one: an endpoint that keeps answering 401 is sent exactly twice with one refresh */
    expire_access();
    g_hits_always401 = 0; g_refresh_calls = 0;
    {
        bbf_api_request q = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/always401");
        run(api, &q, &r1, 10000);
        qa_expect("RF-05", r1.done && r1.status == BBF_E_FORBIDDEN && g_hits_always401 == 2 && g_refresh_calls == 1,
                  "persistent 401: one refresh, one replay, then BBF_E_FORBIDDEN (hits %d, refresh %d)", (int)g_hits_always401, (int)g_refresh_calls);
    }
    /* RF-06: effectful authenticated requests without an Idempotency-Key never leave the process */
    {
        static const int m[] = { BBF_API_POST, BBF_API_PUT, BBF_API_PATCH, BBF_API_DELETE };
        int i, ok = 1;
        for (i = 0; i < 4; i++) {
            bbf_api_request q = RQ(m[i], BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/keyed-post");
            q.body = "{}"; q.body_len = 2; q.if_match = "\"rev-1\"";
            if (bbf_api_submit(api, &q, &id1, NULL) != BBF_E_ARG) ok = 0;
        }
        qa_expect("RF-06", ok, "POST/PUT/PATCH/DELETE with bearer and no Idempotency-Key refused at submit (BBF_E_ARG)");
    }
    /* RF-07: keyed POST replayed once after refresh with the SAME key */
    expire_access();
    g_hits_post = 0;
    {
        bbf_api_request q = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/keyed-post");
        q.body = "{\"x\":1}"; q.body_len = 7; q.idempotency_key = "qa-key-7";
        run(api, &q, &r1, 10000);
        qa_expect("RF-07", r1.done && r1.status == BBF_OK && r1.http == 201 && g_hits_post == 2 && !strcmp(g_last_ikey, "qa-key-7"),
                  "keyed POST: 401 -> refresh -> replay with the same key (hits %d)", (int)g_hits_post);
    }
    /* RF-08: logout on an expired token is not replayed, and signs out locally */
    expire_access();
    g_hits_logout = 0; g_refresh_calls = 0;
    {
        bbf_api_request q = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_LOGOUT, "/auth/logout");
        run(api, &q, &r1, 10000);
        qa_expect("RF-08", r1.done && g_hits_logout == 1 && g_refresh_calls == 0 && bbf_api_account(api, acct) == 0,
                  "logout: sent once, no refresh/replay, local sign-out (hits %d, refresh %d)", (int)g_hits_logout, (int)g_refresh_calls);
    }
}

/* ================================================================== Credential Manager (Windows only) */
static void case_credman(bbf_api *api) {
#if defined(_WIN32)
    wchar_t target[512];
    PCREDENTIALW c = NULL;
    char rt[128] = "";
    res r;
    bbf_api_request me = RQ(BBF_API_GET, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/me");
    char t8[512];
    snprintf(t8, sizeof t8, "Blueberry/api/%s/%s", g_origin, ACCT);
    MultiByteToWideChar(CP_UTF8, 0, t8, -1, target, 512);
    login(api);
    if (CredReadW(target, CRED_TYPE_GENERIC, 0, &c)) {
        char user[64];
        size_t bl = c->CredentialBlobSize < sizeof rt - 1 ? c->CredentialBlobSize : sizeof rt - 1;
        memcpy(rt, c->CredentialBlob, bl);
        rt[bl] = 0;
        WideCharToMultiByte(CP_UTF8, 0, c->UserName ? c->UserName : L"", -1, user, sizeof user, NULL, NULL);
        bbf_mutex_lock(g_smu);
        qa_expect("CM-01", c->Persist == CRED_PERSIST_LOCAL_MACHINE && !strcmp(user, ACCT) && !strcmp(rt, g_rt_valid) && !strstr(rt, "bbat_"),
                  "Credential Manager record: GENERIC, LOCAL_MACHINE persistence, user=account id, blob = current refresh token only");
        bbf_mutex_unlock(g_smu);
        CredFree(c);
    } else qa_fail("CM-01", "no Credential Manager record %s after login (GetLastError %lu)", t8, (unsigned long)GetLastError());
    /* rotation updates the stored refresh token */
    expire_access();
    run(api, &me, &r, 10000);
    c = NULL;
    if (CredReadW(target, CRED_TYPE_GENERIC, 0, &c)) {
        size_t bl = c->CredentialBlobSize < sizeof rt - 1 ? c->CredentialBlobSize : sizeof rt - 1;
        memcpy(rt, c->CredentialBlob, bl);
        rt[bl] = 0;
        bbf_mutex_lock(g_smu);
        qa_expect("CM-02", r.status == BBF_OK && !strcmp(rt, g_rt_valid), "after refresh the stored refresh token is the rotated one");
        bbf_mutex_unlock(g_smu);
        CredFree(c);
    } else qa_fail("CM-02", "record missing after refresh");
    /* no access token persisted anywhere under Blueberry/ */
    {
        DWORD n = 0, i;
        PCREDENTIALW *list = NULL;
        int leak = 0;
        if (CredEnumerateW(L"Blueberry/*", 0, &n, &list)) {
            for (i = 0; i < n; i++) {
                DWORD k;
                for (k = 0; k + 5 <= list[i]->CredentialBlobSize; k++) if (!memcmp(list[i]->CredentialBlob + k, "bbat_", 5)) leak = 1;
            }
            CredFree(list);
        }
        qa_expect("CM-03", !leak, "no access token in any Blueberry Credential Manager blob");
    }
    /* a new client (next start) restores the session from Credential Manager; forget deletes the record */
    {
        bbf_api *b = mk(16);
        char acct[37];
        qa_expect("CM-04", b && bbf_api_account(b, acct) == 1 && !strcmp(acct, ACCT), "new client restores the signed-in account from Credential Manager");
        if (b) bbf_api_free(b);
    }
    bbf_api_forget_session(api);
    c = NULL;
    qa_expect("CM-05", !CredReadW(target, CRED_TYPE_GENERIC, 0, &c) && GetLastError() == ERROR_NOT_FOUND, "forget_session deletes the Credential Manager record");
    if (c) CredFree(c);
    printf("qa_credential_manager=checked\n");
#else
    (void)api;
    qa_unavailable("CM-00", "Windows Credential Manager checks run only on Windows (fixture host keeps tokens in memory)");
#endif
}

/* ================================================================== SSE transport */
static int seqs_are(const res *r, const int64_t *want, int n) {
    int i;
    if (r->nsse != n) return 0;
    for (i = 0; i < n; i++) if (r->seq[i] != want[i]) return 0;
    return 1;
}
static void case_sse(void) {
    bbf_api *a = mk(16), *bp = mk(4);
    uint64_t g = 0, gb = 0, iw = 0, ib = 0;
    res rw, rb, r;
    bbf_api_request q;
    if (!a || !bp) { qa_fail("SSE-00", "clients"); return; }
    bbf_net_grant_acquire("qa sse", &g);
    bbf_api_set_grant(a, g);
    login(a);
    /* SSE-01: two identities concurrently, each with its own gap-free seq; frames never cross */
    q = RQ(BBF_API_GET, BBF_API_MODE_SSE, BBF_API_AUTH_BEARER, "/events");
    q.query = "workspace_id=" WS "&case=ws"; q.sse_stream = S_WS;
    bbf_api_submit(a, &q, &iw, NULL);
    q.query = "workspace_id=" WS "&brand_id=" BRAND "&case=br"; q.sse_stream = S_BR;
    bbf_api_submit(a, &q, &ib, NULL);
    {
        /* drain both: poll everything, route by id */
        double until = bbf_now() + 10;
        int dw = 0, db = 0, crossed = 0;
        memset(&rw, 0, sizeof rw); memset(&rb, 0, sizeof rb);
        while ((!dw || !db) && bbf_now() < until) {
            bbf_api_event ev[64];
            int n = bbf_api_poll(a, ev, 64), i;
            for (i = 0; i < n; i++) {
                res *t = ev[i].request_id == iw ? &rw : ev[i].request_id == ib ? &rb : NULL;
                if (!t) continue;
                if (ev[i].kind == BBF_API_EV_SSE && t->nsse < 256) {
                    int isb = ev[i].data && strstr(ev[i].data, "\"stream\":\"" S_BR "\"") != NULL;
                    if ((t == &rw) == isb) crossed = 1;
                    t->seq[t->nsse++] = ev[i].seq;
                }
                if (ev[i].kind == BBF_API_EV_SSE_GAP) t->gap = 1;
                if (ev[i].kind == BBF_API_EV_DONE) { if (t == &rw) dw = 1; else db = 1; bbf_strlcpy(t->stop, ev[i].response.stop_reason, sizeof t->stop); }
            }
            ssleep(5);
        }
        {
            const int64_t want[] = { 6, 7, 8, 9 };
            qa_expect("SSE-01", dw && db && !crossed && !rw.gap && !rb.gap && seqs_are(&rw, want, 4) && seqs_are(&rb, want, 4),
                      "scope:<ws> and scope:<ws>:<brand> concurrently: each 6..9 gap-free, no frame of one identity on the other");
        }
    }
    /* SSE-02: watermark W=5: frames <= W dropped, a live duplicate and a stale replay dropped, no gap */
    q = RQ(BBF_API_GET, BBF_API_MODE_SSE, BBF_API_AUTH_BEARER, "/events");
    q.query = "workspace_id=" WS "&case=dup"; q.sse_stream = S_WS;
    run(a, &q, &r, 10000);
    {
        const int64_t want[] = { 6, 7, 8 };
        qa_expect("SSE-02", r.open && r.open_seq == 5 && seqs_are(&r, want, 3) && !r.gap && !strcmp(r.stop, "closed") && r.event_seq == 8,
                  "watermark 5: 4,5,6,6,7,5,8 -> applied 6,7,8; SSE_OPEN seq=%lld; next Last-Event-ID %lld", (long long)r.open_seq, (long long)r.event_seq);
    }
    /* SSE-03: unknown type (no must_understand) advances last silently */
    q.query = "workspace_id=" WS "&case=unknown";
    run(a, &q, &r, 10000);
    {
        const int64_t want[] = { 6, 8 };
        qa_expect("SSE-03", seqs_are(&r, want, 2) && !r.gap && r.event_seq == 8, "6 known, 7 unknown, 8 known -> applied 6,8, last=8, no gap");
    }
    /* SSE-04: a frame of another identity stops the stream as malformed; nothing of it applied */
    q.query = "workspace_id=" WS "&case=wrongstream";
    run(a, &q, &r, 10000);
    {
        const int64_t want[] = { 6 };
        qa_expect("SSE-04", seqs_are(&r, want, 1) && r.gap && !strcmp(r.gap_reason, "malformed") && r.event_seq == 6,
                  "foreign-stream frame -> SSE_GAP malformed, last stays 6 (gap reason '%s')", r.gap_reason);
    }
    /* SSE-05: invalid UTF-8 stops with invalid_utf8 */
    q.query = "workspace_id=" WS "&case=badutf8";
    run(a, &q, &r, 10000);
    qa_expect("SSE-05", r.nsse == 0 && r.gap && !strcmp(r.gap_reason, "invalid_utf8"), "invalid UTF-8 -> stop 'invalid_utf8', nothing applied ('%s')", r.gap_reason);
    /* SSE-06: no watermark on a fresh subscription (server contract violation): nothing is applied on a guess */
    q.query = "workspace_id=" WS "&case=nowm";
    run(a, &q, &r, 10000);
    printf("qa_sse_no_watermark applied=%d gap=%d reason=%s open_seq=%lld\n", r.nsse, r.gap, r.gap_reason, (long long)r.open_seq);
    qa_expect("SSE-06", r.nsse == 0 && r.gap, "fresh subscription without Blueberry-Event-Seq: frame 6 not applied on an assumed watermark (fails safe as gap)");
    /* SSE-07: bounded queue: 200 frames, queue 4, UI polls slowly: never more than 4 queued, all delivered in order */
    bbf_net_grant_acquire("qa sse bp", &gb);
    bbf_api_set_grant(bp, gb);
    login(bp);                                                                /* own session (rotates the server pair) */
    q.query = "workspace_id=" WS "&case=flood";
    {
        uint64_t id = 0;
        int i, inorder = 1;
        bbf_api_submit(bp, &q, &id, NULL);
        ssleep(800);                                                          /* UI busy: reader must stop at 4 */
        wait_for(bp, id, &r, 30000, 15);
        for (i = 0; i < r.nsse; i++) if (r.seq[i] != 6 + i) inorder = 0;
        printf("qa_sse_backpressure frames=%d max_batch=%d\n", r.nsse, r.max_batch);
        qa_expect("SSE-07", r.done && r.nsse == 200 && inorder && r.max_batch <= 4 && !r.gap,
                  "queue 4: 200 frames delivered in order, max %d per poll, no gap", r.max_batch);
    }
    bbf_api_free(bp);
    bbf_api_forget_session(a);
    bbf_api_free(a);
}

/* ================================================================== recovery driver */
static const char *env(char *b, size_t cap, long seq, const char *type, int mu) {
    snprintf(b, cap, "{\"schema_version\":1,\"stream\":\"" S_WS "\",\"seq\":%ld,\"type\":\"%s\",\"created_at\":\"2026-12-09T06:00:00Z\",\"data\":{}%s}",
             seq, type, mu ? ",\"must_understand\":true" : "");
    return b;
}
static int feed(bbf_api_recovery *r, long seq, const char *type, int mu) {
    char b[512], id[24];
    uint32_t bo;
    snprintf(id, sizeof id, "%ld", seq);
    env(b, sizeof b, seq, type, mu);
    return bbf_api_recovery_frame(r, id, type, b, strlen(b), &bo);
}
static void case_recovery(void) {
    bbf_api_recovery_config c;
    bbf_api_recovery *r = NULL;
    uint32_t bo = 0;
    const char *d;
    size_t l;
    int a1, a2, a3, a4, ok;
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = sizeof c; c.stream = S_WS; c.buffer_max_events = 3; c.attempts_max = 3;
    if (bbf_api_recovery_new(&c, &r) != BBF_OK) { qa_fail("RCV-00", "new"); return; }
    a1 = bbf_api_recovery_connect(r, &bo);
    a2 = bbf_api_recovery_opened(r, 10);
    qa_expect("RCV-01", a1 == BBF_API_RECOVER_SUBSCRIBE_FRESH && a2 == BBF_API_RECOVER_SNAPSHOT && bbf_api_recovery_last(r) == -1,
              "first connect: fresh subscription, W=10 -> snapshot, nothing applied yet");
    a1 = feed(r, 10, "sync.changed", 0); a2 = feed(r, 11, "job.updated", 0); a3 = feed(r, 12, "sync.changed", 0);
    qa_expect("RCV-02", a1 == BBF_API_RECOVER_BUFFERED && a2 == BBF_API_RECOVER_BUFFERED && a3 == BBF_API_RECOVER_BUFFERED,
              "frames during the snapshot are buffered, none applied");
    bbf_api_recovery_snapshot_done(r);
    a1 = bbf_api_recovery_next_buffered(r, &d, &l, &bo);                     /* 10 <= W: duplicate, skipped */
    ok = a1 == BBF_API_RECOVER_APPLY && d && strstr(d, "\"seq\":11");
    a2 = bbf_api_recovery_next_buffered(r, &d, &l, &bo);
    ok = ok && a2 == BBF_API_RECOVER_APPLY && d && strstr(d, "\"seq\":12");
    a3 = bbf_api_recovery_next_buffered(r, &d, &l, &bo);
    qa_expect("RCV-03", ok && a3 == BBF_API_RECOVER_NONE && bbf_api_recovery_mode(r) == BBF_API_RMODE_LIVE && bbf_api_recovery_last(r) == 12,
              "snapshot_done: last=W, buffered 10 dropped (<=W), 11,12 applied in order, then live");
    a1 = feed(r, 13, "sync.changed", 0);
    a2 = feed(r, 13, "sync.changed", 0);
    a3 = feed(r, 14, "qa.unknown_kind", 0);
    a4 = feed(r, 16, "sync.changed", 0);
    qa_expect("RCV-04", a1 == BBF_API_RECOVER_APPLY && a2 == BBF_API_RECOVER_NONE && a3 == BBF_API_RECOVER_NONE && a4 == BBF_API_RECOVER_SUBSCRIBE_FRESH &&
              bbf_api_recovery_last(r) == 14, "live: 13 apply, 13 dup, 14 unknown advances, 16 gap -> fresh recovery (last 14)");
    /* overflow: buffer 3, 4th frame restarts recovery with a new watermark */
    bbf_api_recovery_opened(r, 20);
    feed(r, 21, "sync.changed", 0); feed(r, 22, "sync.changed", 0); feed(r, 23, "sync.changed", 0);
    a1 = feed(r, 24, "sync.changed", 0);
    qa_expect("RCV-05", a1 == BBF_API_RECOVER_SUBSCRIBE_FRESH, "recovery buffer overflow -> discard and resubscribe fresh");
    /* attempts bounded: attempts_max 3 (gap = 1, overflow = 2, this close = 3), the 4th failure degrades */
    a1 = bbf_api_recovery_closed(r, 1, &bo);
    a2 = bbf_api_recovery_closed(r, 1, &bo);
    qa_expect("RCV-06", a1 == BBF_API_RECOVER_SUBSCRIBE_FRESH && a2 == BBF_API_RECOVER_DEGRADED && bbf_api_recovery_mode(r) == BBF_API_RMODE_DEGRADED &&
              bbf_api_recovery_connect(r, &bo) == BBF_API_RECOVER_DEGRADED, "attempts exhausted -> degraded; connect never auto-reconnects");
    bbf_api_recovery_restart(r);
    a1 = bbf_api_recovery_connect(r, &bo);
    qa_expect("RCV-07", a1 == BBF_API_RECOVER_SUBSCRIBE_REPLAY, "explicit restart with a known position -> replay subscription (Last-Event-ID = %lld)",
              (long long)bbf_api_recovery_last(r));
    bbf_api_recovery_opened(r, -1);
    a1 = feed(r, 15, "sync.changed", 0);                                      /* last 14 -> 15 */
    a2 = feed(r, 16, "stream.reset", 0);
    a3 = bbf_api_recovery_opened(r, 30);
    ok = bbf_api_recovery_last(r) == 16;
    qa_expect("RCV-08", a1 == BBF_API_RECOVER_APPLY && a2 == BBF_API_RECOVER_SUBSCRIBE_FRESH && a3 == BBF_API_RECOVER_SNAPSHOT && ok,
              "stream.reset advances last past it (16) and restarts recovery WITHOUT Last-Event-ID");
    bbf_api_recovery_snapshot_done(r);
    bbf_api_recovery_next_buffered(r, &d, &l, &bo);
    a1 = feed(r, 16, "stream.reset", 0);                                      /* a redelivered reset is a duplicate: no loop */
    a2 = feed(r, 31, "brand.merged", 1);
    qa_expect("RCV-09", a1 == BBF_API_RECOVER_NONE && a2 == BBF_API_RECOVER_DEGRADED && bbf_api_recovery_last(r) == 31,
              "redelivered reset is a duplicate (no reset loop); must_understand unknown -> degraded, last advanced to 31");
    bbf_api_recovery_restart(r);
    bbf_api_recovery_connect(r, &bo);
    bbf_api_recovery_opened(r, -1);
    a1 = bbf_api_recovery_closed(r, 0, &bo);
    a2 = bbf_api_recovery_closed(r, 1, &bo);
    qa_expect("RCV-10", a1 == BBF_API_RECOVER_SUBSCRIBE_REPLAY && a2 == BBF_API_RECOVER_SUBSCRIBE_FRESH,
              "disconnect while live -> replay; 409 snapshot_required -> fresh recovery");
    bbf_api_recovery_free(r);
}

/* ================================================================== reconciliation */
#define SHA_A "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define SHA_B "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
#define OPID "4b5c6d7e-8f9a-4b1c-8d2e-3f4a5b6c7d8e"
#define IKEY "content_item:9c8b7a6d-5e4f-4d3c-8b2a-000000000301:3"
static int decide(int is_delete, int64_t rev, const char *json, bbf_api_reconcile_decision *o) {
    bbf_api_reconcile_query q;
    memset(&q, 0, sizeof q);
    q.abi = 1; q.size = sizeof q;
    q.idempotency_key = IKEY; q.op_id = OPID; q.entity = "content_item"; q.entity_id = "9c8b7a6d-5e4f-4d3c-8b2a-000000000301";
    q.entity_rev = rev; q.is_delete = is_delete; q.sha256 = is_delete ? NULL : SHA_A;
    memset(o, 0, sizeof *o);
    o->abi = 1; o->size = sizeof *o;
    return bbf_api_reconcile_decide(&q, json, strlen(json), o);
}
#define RR(state, ev, ar, as, ss, head, se) "{\"idempotency_key\":\"" IKEY "\",\"op_id\":\"" OPID "\",\"state\":\"" state "\",\"evidence\":\"" ev "\",\"acked_rev\":" ar ",\"acked_sha256\":" as ",\"server_seq\":" ss ",\"server_head\":" head ",\"same_effect\":" se "}"
#define HEAD(rev, sha, del) "{\"rev\":" rev ",\"sha256\":\"" sha "\",\"deleted\":" del "}"
static void case_reconcile(void) {
    bbf_api_reconcile_decision o;
    struct { const char *id; int del; int64_t rev; const char *json; int want; int64_t acked; } v[] = {
        { "REC-01", 0, 3, RR("applied", "idempotency_record", "3", "\"" SHA_A "\"", "17", HEAD("3", SHA_A, "false"), "null"), BBF_API_RECONCILE_SUCCEEDED, 3 },
        { "REC-02", 0, 3, RR("applied", "revision_history", "3", "\"" SHA_A "\"", "17", HEAD("5", SHA_B, "false"), "null"), BBF_API_RECONCILE_SUCCEEDED, 3 },
        { "REC-03", 0, 3, RR("applied", "idempotency_record", "4", "\"" SHA_A "\"", "17", "null", "null"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-04", 0, 3, RR("applied", "idempotency_record", "3", "\"" SHA_B "\"", "17", "null", "null"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-05", 0, 3, RR("applied", "none", "3", "\"" SHA_A "\"", "17", "null", "null"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-06", 1, 3, RR("applied", "revision_history", "3", "null", "17", HEAD("3", SHA_B, "true"), "null"), BBF_API_RECONCILE_SUCCEEDED, 3 },
        { "REC-07", 1, 3, RR("applied", "revision_history", "3", "\"" SHA_B "\"", "17", HEAD("3", SHA_B, "true"), "null"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-08", 0, 3, RR("not_applied", "revision_history", "null", "null", "null", HEAD("2", SHA_B, "false"), "null"), BBF_API_RECONCILE_PENDING, 0 },
        { "REC-09", 0, 3, RR("not_applied", "revision_history", "null", "null", "null", "null", "null"), BBF_API_RECONCILE_PENDING, 0 },
        { "REC-10", 0, 3, RR("not_applied", "none", "null", "null", "null", "null", "null"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-11", 0, 3, RR("not_applied", "revision_history", "null", "null", "null", HEAD("3", SHA_B, "false"), "null"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-12", 0, 3, RR("in_progress", "idempotency_record", "null", "null", "null", "null", "null"), BBF_API_RECONCILE_STAY_UNKNOWN, 0 },
        { "REC-13", 0, 3, RR("superseded", "revision_history", "null", "null", "null", HEAD("3", SHA_B, "false"), "false"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-14", 0, 3, RR("superseded", "revision_history", "null", "null", "null", HEAD("3", SHA_A, "false"), "true"), BBF_API_RECONCILE_CONFLICT_SAME_EFFECT, 0 },
        { "REC-15", 0, 3, RR("superseded", "revision_history", "null", "null", "null", "null", "true"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-16", 0, 3, RR("indeterminate", "none", "null", "null", "null", HEAD("9", SHA_B, "true"), "null"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-17", 0, 3, RR("teleported", "none", "null", "null", "null", "null", "null"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-18", 0, 3, "{\"idempotency_key\":\"other\",\"op_id\":\"" OPID "\",\"state\":\"applied\",\"evidence\":\"idempotency_record\",\"acked_rev\":3,\"acked_sha256\":\"" SHA_A "\",\"server_seq\":1,\"server_head\":null,\"same_effect\":null}", BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-19", 0, 3, RR("applied", "idempotency_record", "3", "\"" SHA_A "\"", "null", "null", "null"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-20", 0, 3, RR("in_progress", "idempotency_record", "3", "null", "null", "null", "null"), BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-21", 0, 3, "{\"state\":\"applied\"}", BBF_API_RECONCILE_CONFLICT, 0 },
        { "REC-22", 0, 3, "not json", BBF_API_RECONCILE_CONFLICT, 0 },
    };
    size_t i;
    int all = 1;
    for (i = 0; i < sizeof v / sizeof v[0]; i++) {
        int rc = decide(v[i].del, v[i].rev, v[i].json, &o);
        int ok = rc == BBF_OK && o.outcome == v[i].want && (v[i].want != BBF_API_RECONCILE_SUCCEEDED || o.acked_rev == v[i].acked);
        if (!ok) { all = 0; qa_fail(v[i].id, "outcome %d (want %d) reason '%s'", o.outcome, v[i].want, o.reason); }
    }
    qa_expect("REC-ALL", all, "22 independent ReconcileResult vectors (SPEC 4.6 table, exact ACK, delete digest, evidence rules, tampering)");
    {
        bbf_api_reconcile_query q;
        memset(&q, 0, sizeof q);
        q.abi = 1; q.size = sizeof q; q.idempotency_key = IKEY; q.op_id = OPID; q.entity = "content_item"; q.entity_id = "x"; q.entity_rev = 3;
        q.is_delete = 1; q.sha256 = SHA_A;
        memset(&o, 0, sizeof o); o.abi = 1; o.size = sizeof o;
        qa_expect("REC-23", bbf_api_reconcile_decide(&q, "{}", 2, &o) == BBF_E_ARG, "query: sha256 must be NULL exactly for a delete (BBF_E_ARG)");
    }
}

int main(void) {
    bbf_api *api;
    uint64_t g = 0;
    const char *backend;
    qa_begin("ph03_core");
    bbf_platform_init(NULL);
#if !defined(_WIN32)
    signal(SIGPIPE, SIG_IGN);
#endif
    backend = bbf_net_backend_available() ? "winhttp" : "fixture";
    if (!server_start()) { qa_fail("SRV", "loopback server"); return qa_end(); }
    snprintf(g_origin, sizeof g_origin, "http://127.0.0.1:%u", g_port);
    snprintf(g_storage, sizeof g_storage, "http://localhost:%u", g_port);
    snprintf(g_url_slow, sizeof g_url_slow, "http://127.0.0.1:%u/api/v1/slow", g_port);
    printf("qa_ph03_core backend=%s\n", backend);

    case_n11();
    api = mk(16);
    if (!api) { qa_fail("API", "bbf_api_new"); return qa_end(); }
    case_n11_api(api);
    case_n7();
    bbf_net_grant_acquire("qa: explicit action", &g);
    bbf_api_set_grant(api, g);
    login(api);
    case_origin(api);
    case_refresh(api);
    case_credman(api);
    bbf_api_forget_session(api);
    bbf_api_free(api);
    case_sse();
    case_recovery();
    case_reconcile();
    bbf_net_revoke_all("qa end");
    printf("qa_ph03_core=checked backend=%s\n", backend);
    return qa_end();
}
