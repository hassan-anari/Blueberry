/* Core unit test: network policy layer + production backend against a deterministic loopback fixture server
 * (PH02-CR-002 D-01). Owner: A-CORE. No external network: every URL is http://127.0.0.1:<ephemeral port>, except the
 * TLS case, which speaks https:// to the same plain-HTTP loopback server and must fail closed. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_activation.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include "../../src/platform/bbf_net_internal.h"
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
#include <pthread.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
typedef int sock_t;
#define INVALID_SOCKET (-1)
#define CLOSESOCK close
static void msleep(int ms) { struct timespec t; t.tv_sec = ms / 1000; t.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&t, NULL); }
#endif

static sock_t g_ls = INVALID_SOCKET;
static unsigned g_port;
static volatile int g_stop;
static char g_body4k[4000];

static void send_all(sock_t s, const char *p, size_t n) {
    while (n) {
        int w = (int)send(s, p, (int)n, 0);
        if (w <= 0) return;
        p += w;
        n -= (size_t)w;
    }
}
static void reply(sock_t s, const char *status, const char *extra, const char *body, long blen, int send_len) {
    char h[1024];
    int n = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nConnection: close\r\n%s", status, extra ? extra : "");
    if (send_len) n += snprintf(h + n, sizeof h - (size_t)n, "Content-Length: %ld\r\n", blen);
    n += snprintf(h + n, sizeof h - (size_t)n, "\r\n");
    send_all(s, h, (size_t)n);
    if (body && blen > 0) send_all(s, body, (size_t)blen);
}
static const char *hdr(const char *req, const char *name) {   /* value start or NULL (case-sensitive names, ours) */
    const char *p = strstr(req, name);
    return p ? p + strlen(name) : NULL;
}

static void serve(sock_t c) {
    char req[8192], path[512], extra[512];
    int n = 0;
    while (n < (int)sizeof req - 1) {
        int r = (int)recv(c, req + n, (int)(sizeof req - 1 - (size_t)n), 0);
        if (r <= 0) break;
        n += r;
        req[n] = 0;
        if (req[0] != 'G') {   /* not plain HTTP (e.g. a TLS ClientHello): answer in plain text and close at once */
            send_all(c, "HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n", 47);
            CLOSESOCK(c);
            return;
        }
        if (strstr(req, "\r\n\r\n")) break;
    }
    req[n] = 0;
    if (sscanf(req, "GET %511s ", path) != 1) { CLOSESOCK(c); return; }
    if (!strcmp(path, "/ok"))
        reply(c, "200 OK", "ETag: \"v1\"\r\nContent-Type: text/plain\r\nX-RateLimit-Remaining: 59\r\nX-RateLimit-Reset: 1700000000\r\n", "hello", 5, 1);
    else if (!strcmp(path, "/etag")) {
        const char *v = hdr(req, "If-None-Match: ");
        if (v && !strncmp(v, "\"v1\"", 4)) reply(c, "304 Not Modified", "ETag: \"v1\"\r\n", NULL, 0, 0);
        else reply(c, "200 OK", "ETag: \"v1\"\r\n", "fresh", 5, 1);
    } else if (!strcmp(path, "/big")) reply(c, "200 OK", NULL, g_body4k, 4000, 1);
    else if (!strcmp(path, "/nolen")) reply(c, "200 OK", NULL, g_body4k, 4000, 0);
    else if (!strcmp(path, "/r1")) reply(c, "302 Found", "Location: /ok\r\n", NULL, 0, 1);
    else if (!strcmp(path, "/r2")) { snprintf(extra, sizeof extra, "Location: http://127.0.0.1:%u/r1\r\n", g_port); reply(c, "301 Moved", extra, NULL, 0, 1); }
    else if (!strcmp(path, "/loop")) reply(c, "302 Found", "Location: /loop\r\n", NULL, 0, 1);
    else if (!strcmp(path, "/rel")) reply(c, "302 Found", "Location: ok\r\n", NULL, 0, 1);
    else if (!strcmp(path, "/schemerel")) reply(c, "302 Found", "Location: //example.com/x\r\n", NULL, 0, 1);
    else if (!strcmp(path, "/remote")) reply(c, "307 Temporary", "Location: http://example.com/x\r\n", NULL, 0, 1);
    else if (!strcmp(path, "/file")) reply(c, "302 Found", "Location: file:///C:/Windows/win.ini\r\n", NULL, 0, 1);
    else if (!strcmp(path, "/unc")) reply(c, "302 Found", "Location: \\\\server\\share\\x\r\n", NULL, 0, 1);
    else if (!strcmp(path, "/nolocation")) reply(c, "302 Found", NULL, NULL, 0, 1);
    else if (!strcmp(path, "/429")) reply(c, "429 Too Many Requests", "Retry-After: 30\r\n", NULL, 0, 1);
    else if (!strcmp(path, "/403rl")) reply(c, "403 Forbidden", "X-RateLimit-Remaining: 0\r\nX-RateLimit-Reset: 1700000999\r\n", NULL, 0, 1);
    else if (!strcmp(path, "/500")) reply(c, "500 Internal Server Error", NULL, "x", 1, 1);
    else if (!strcmp(path, "/short")) { reply(c, "200 OK", "Content-Length: 100\r\n", g_body4k, 50, 0); }
    else if (!strcmp(path, "/slow")) {
        reply(c, "200 OK", "Content-Length: 100\r\n", "s", 1, 0);
        { int k; for (k = 0; k < 60 && !g_stop; k++) msleep(50); }
    } else if (!strcmp(path, "/range") || !strcmp(path, "/norange")) {
        const char *rg = hdr(req, "Range: bytes=");
        long from = rg ? atol(rg) : 0;
        if (rg && !strcmp(path, "/range") && from > 0 && from < 4000) {
            snprintf(extra, sizeof extra, "Content-Range: bytes %ld-3999/4000\r\n", from);
            reply(c, "206 Partial Content", extra, g_body4k + from, 4000 - from, 1);
        } else reply(c, "200 OK", NULL, g_body4k, 4000, 1);
    } else reply(c, "404 Not Found", NULL, "nf", 2, 1);
    CLOSESOCK(c);
}

#if defined(_WIN32)
static DWORD WINAPI conn_main(void *arg) { sock_t c = *(sock_t *)arg; free(arg); serve(c); return 0; }
static void spawn_conn(sock_t c) {
    sock_t *p = (sock_t *)malloc(sizeof *p);
    HANDLE h;
    if (!p) { CLOSESOCK(c); return; }
    *p = c;
    h = CreateThread(NULL, 0, conn_main, p, 0, NULL);
    if (h) CloseHandle(h); else { free(p); CLOSESOCK(c); }
}
static DWORD WINAPI server_main(void *arg)
#else
static void *conn_main(void *arg) { sock_t c = *(sock_t *)arg; free(arg); serve(c); return NULL; }
static void spawn_conn(sock_t c) {
    sock_t *p = (sock_t *)malloc(sizeof *p);
    pthread_t t;
    if (!p) { CLOSESOCK(c); return; }
    *p = c;
    if (pthread_create(&t, NULL, conn_main, p) == 0) pthread_detach(t); else { free(p); CLOSESOCK(c); }
}
static void *server_main(void *arg)
#endif
{
    (void)arg;
    while (!g_stop) {
        sock_t c = accept(g_ls, NULL, NULL);
        if (c == INVALID_SOCKET) break;
        if (g_stop) { CLOSESOCK(c); break; }
        spawn_conn(c);
    }
    return 0;
}

static volatile int g_cancel;
#if defined(_WIN32)
static DWORD WINAPI revoker(void *arg) { (void)arg; msleep(300); bbf_net_authorize(0, "test: revoke in flight"); return 0; }
static DWORD WINAPI canceller(void *arg) { (void)arg; msleep(300); g_cancel = 1; return 0; }
static void start_thread(DWORD (WINAPI *fn)(void *)) { HANDLE h = CreateThread(NULL, 0, fn, NULL, 0, NULL); if (h) CloseHandle(h); }
#else
static void *canceller(void *arg) { (void)arg; msleep(300); g_cancel = 1; return NULL; }
static void *revoker(void *arg) { (void)arg; msleep(300); bbf_net_authorize(0, "test: revoke in flight"); return NULL; }
static void start_thread(void *(*fn)(void *)) { pthread_t t; if (pthread_create(&t, NULL, fn, NULL) == 0) pthread_detach(t); }
#endif

static int server_start(void) {
    struct sockaddr_in sa;
    socklen_t sl = sizeof sa;
#if defined(_WIN32)
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w) != 0) return 0;
#endif
    g_ls = socket(AF_INET, SOCK_STREAM, 0);
    if (g_ls == INVALID_SOCKET) return 0;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(0x7f000001u);
    sa.sin_port = 0;
    if (bind(g_ls, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(g_ls, 16) != 0) return 0;
    if (getsockname(g_ls, (struct sockaddr *)&sa, &sl) != 0) return 0;
    g_port = ntohs(sa.sin_port);
    start_thread(server_main);
    return 1;
}

static char u[256];
static const char *U(const char *path) { snprintf(u, sizeof u, "http://127.0.0.1:%u%s", g_port, path); return u; }
static bbf_net_request RQ(const char *url, uint64_t max) {
    bbf_net_request r;
    BBF_STRUCT_INIT_HEADER(r, bbf_net_request, 1);
    r.url = url;
    r.max_bytes = max;
    r.connect_timeout_ms = 3000;
    r.total_timeout_ms = 10000;
    return r;
}
static int get(const char *path, uint64_t max, bbf_net_response *rs, char **d, size_t *n) {
    bbf_net_request r = RQ(U(path), max);
    bbf_error e;
    return bbf_net_get(&r, rs, d, n, &e);
}
static uint64_t g_prog_calls;
static void prog(void *uu, uint64_t done, uint64_t total) { (void)uu; (void)done; (void)total; g_prog_calls++; }

int main(void) {
    bbf_net_response rs;
    bbf_error e;
    char *d = NULL, base[1024], part[1100];
    size_t n = 0;
    int i, prod = bbf_net_backend_available();
    for (i = 0; i < 4000; i++) g_body4k[i] = (char)('a' + (i * 7) % 26);
    BBF_STRUCT_INIT_HEADER(rs, bbf_net_response, 1);
    bbf_platform_init(NULL);
    CHECK(server_start());
    printf("fixture server 127.0.0.1:%u, production backend %d\n", g_port, prod);
    CHECK_EQ_INT(bbf__net_tls_ignore_flags(), 0u);

    /* NA: denied by default; nothing reaches the network before explicit authorization */
    CHECK_EQ_INT(bbf_net_authorized(), 0);
    CHECK_EQ_INT(get("/ok", 100, &rs, &d, &n), BBF_E_FORBIDDEN);
    CHECK(d == NULL);
    CHECK_EQ_INT(bbf_net_url_policy("https://example.com/x", &e), BBF_E_UNAVAILABLE);   /* no transport until authorized */
    {
        bbf_net_request r = RQ(U("/range"), 10000);
        snprintf(base, sizeof base, "%s/net-%lu", BB_TEST_WORK_DIR, (unsigned long)bbf_process_id());
        bbf_rmtree(base);
        bbf_mkdirs(base);
        snprintf(part, sizeof part, "%s/dl.part", base);
        CHECK_EQ_INT(bbf_net_download(&r, part, 0, NULL, &e), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(bbf_exists(part), 0);
    }
    CHECK_EQ_INT(bbf_net_authorize(1, "test: fixture"), BBF_OK);
    CHECK_EQ_INT(bbf_net_authorized(), 1);
    CHECK_EQ_INT(bbf_net_url_policy("https://example.com/x", &e), prod ? BBF_OK : BBF_E_UNAVAILABLE);

    /* basic GET + metadata */
    CHECK_EQ_INT(get("/ok", 100, &rs, &d, &n), BBF_OK);
    CHECK_EQ_INT(n, 5);
    CHECK(d && !strcmp(d, "hello"));
    CHECK_EQ_INT(rs.http_status, 200);
    CHECK(!strcmp(rs.etag, "\"v1\""));
    CHECK(!strcmp(rs.content_type, "text/plain"));
    CHECK_EQ_INT(rs.ratelimit_remaining, 59);
    CHECK_EQ_INT(rs.ratelimit_reset_unix, 1700000000LL);
    CHECK_EQ_INT(rs.content_length, 5);
    CHECK_EQ_INT(rs.redirects, 0);
    CHECK(!strcmp(rs.final_url, U("/ok")));
    bbf_free(d); d = NULL;
    /* conditional request */
    {
        bbf_net_request r = RQ(U("/etag"), 100);
        r.if_none_match = "\"v1\"";
        CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_OK);
        CHECK_EQ_INT(rs.not_modified, 1);
        CHECK_EQ_INT(rs.http_status, 304);
        CHECK_EQ_INT(n, 0);
        bbf_free(d); d = NULL;
    }
    /* bounds */
    CHECK_EQ_INT(get("/big", 1000, &rs, &d, &n), BBF_E_UNSAFE);      /* Content-Length above the bound */
    CHECK(d == NULL);
    CHECK_EQ_INT(get("/nolen", 1000, &rs, &d, &n), BBF_E_UNSAFE);    /* body grows past the bound */
    CHECK(d == NULL);
    CHECK_EQ_INT(get("/nolen", 4000, &rs, &d, &n), BBF_OK);          /* exactly the bound */
    CHECK_EQ_INT(n, 4000);
    CHECK(d && !memcmp(d, g_body4k, 4000));
    bbf_free(d); d = NULL;
    {
        bbf_net_request r = RQ(U("/ok"), 0);
        CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_ARG);    /* a bound is mandatory */
    }
    /* redirects */
    CHECK_EQ_INT(get("/r1", 100, &rs, &d, &n), BBF_OK);
    CHECK_EQ_INT(rs.redirects, 1);
    CHECK(!strcmp(rs.final_url, U("/ok")));
    bbf_free(d); d = NULL;
    CHECK_EQ_INT(get("/r2", 100, &rs, &d, &n), BBF_OK);
    CHECK_EQ_INT(rs.redirects, 2);
    bbf_free(d); d = NULL;
    CHECK_EQ_INT(get("/loop", 100, &rs, &d, &n), BBF_E_FORBIDDEN);
    CHECK_EQ_INT(rs.redirects, 5);
    {
        bbf_net_request r = RQ(U("/r1"), 100);
        r.max_redirects = -1;
        CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_FORBIDDEN);   /* redirects disabled */
        r.max_redirects = 1000;
        r.url = U("/loop");
        CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(rs.redirects, BBF_NET_MAX_REDIRECTS_CAP);
    }
    CHECK_EQ_INT(get("/rel", 100, &rs, &d, &n), BBF_E_FORBIDDEN);
    CHECK_EQ_INT(get("/schemerel", 100, &rs, &d, &n), BBF_E_FORBIDDEN);
    CHECK_EQ_INT(get("/remote", 100, &rs, &d, &n), BBF_E_FORBIDDEN);  /* http:// to a non-loopback host */
    CHECK(get("/file", 100, &rs, &d, &n) != BBF_OK);
    CHECK_EQ_INT(get("/unc", 100, &rs, &d, &n), BBF_E_FORBIDDEN);
    CHECK_EQ_INT(get("/nolocation", 100, &rs, &d, &n), BBF_E_FORBIDDEN);
    CHECK(d == NULL);
    /* status mapping */
    CHECK_EQ_INT(get("/429", 100, &rs, &d, &n), BBF_E_BUSY);
    CHECK_EQ_INT(rs.retry_after_s, 30);
    CHECK_EQ_INT(get("/403rl", 100, &rs, &d, &n), BBF_E_BUSY);
    CHECK_EQ_INT(rs.ratelimit_remaining, 0);
    CHECK_EQ_INT(rs.ratelimit_reset_unix, 1700000999LL);
    CHECK_EQ_INT(get("/500", 100, &rs, &d, &n), BBF_E_NETWORK);
    CHECK_EQ_INT(rs.http_status, 500);
    CHECK_EQ_INT(get("/nothere", 100, &rs, &d, &n), BBF_E_NETWORK);
    CHECK_EQ_INT(get("/short", 1000, &rs, &d, &n), BBF_E_NETWORK);
    CHECK(d == NULL);
    /* F-24: caller-controlled header values are validated before anything is sent */
    {
        static const char *bad[] = { "text/plain\r\nX-Injected: 1", "text/plain\nX-Injected: 1", "a\rb", "a\001b",
                                     "a\177b", " leading", "trailing ", "" };
        char longv[300];
        size_t k;
        for (k = 0; k < sizeof bad / sizeof *bad; k++) {
            bbf_net_request r = RQ(U("/ok"), 100);
            r.accept = bad[k];
            CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_ARG);
            CHECK(d == NULL);
            r.accept = NULL;
            r.if_none_match = bad[k];
            CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_ARG);
            CHECK(d == NULL);
        }
        memset(longv, 'a', sizeof longv - 1);
        longv[sizeof longv - 1] = 0;                                    /* 299 > BBF_NET_HEADER_VALUE_MAX: refused, not dropped */
        {
            bbf_net_request r = RQ(U("/ok"), 100);
            r.if_none_match = longv;
            CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_ARG);
            r.if_none_match = "\"v1\"\tx";                           /* HTAB inside is a legal value */
            r.accept = "application/json, text/plain;q=0.5";
            CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_OK);
            bbf_free(d); d = NULL;
        }
        printf("header_injection=checked\n");
    }
    /* F-31: in-memory bodies are bounded by BBF_NET_GET_MAX */
    {
        bbf_net_request r = RQ(U("/ok"), (uint64_t)BBF_NET_GET_MAX + 1);
        CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_ARG);
    }
    /* URL policy on the request itself */
    {
        bbf_net_request r = RQ("http://example.com/x", 100);
        CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_FORBIDDEN);
        r.url = "ftp://127.0.0.1/x";
        CHECK(bbf_net_get(&r, &rs, &d, &n, &e) != BBF_OK);
        r.url = "C:\\Windows\\win.ini";
        CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_ARG);
        r.url = "http://user:pw@127.0.0.1/x";
        CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_FORBIDDEN);
    }
    /* timeouts and cancellation */
    {
        bbf_net_request r = RQ(U("/slow"), 1000);
        double t0 = bbf_now();
        r.total_timeout_ms = 500;
        CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_E_TIMEOUT);
        CHECK(bbf_now() - t0 < 2.0);
        g_cancel = 0;
        r.total_timeout_ms = 10000;
        r.cancel = &g_cancel;
        start_thread(canceller);
        t0 = bbf_now();
        CHECK_EQ_INT(bbf_net_get(&r, &rs, &d, &n, &e), BBF_CANCELLED);
        CHECK(bbf_now() - t0 < 2.0);
        printf("cancel_latency_s=%.3f\n", bbf_now() - t0);
    }
    /* TLS: https:// to a plain-HTTP loopback port never succeeds (Windows: WinHTTP handshake fails -> NETWORK) */
    {
        char hu[256];
        bbf_net_request r;
        int rc;
        snprintf(hu, sizeof hu, "https://127.0.0.1:%u/ok", g_port);
        r = RQ(hu, 100);
        rc = bbf_net_get(&r, &rs, &d, &n, &e);
        CHECK(rc != BBF_OK);
        CHECK(d == NULL);
        if (prod) CHECK_EQ_INT(rc, BBF_E_NETWORK); else CHECK_EQ_INT(rc, BBF_E_UNAVAILABLE);
        printf("tls_plain_port=%s (%s)\n", bbf_status_name(rc), e.message);
    }
    /* downloads: bounded, resumable, never through a link */
    {
        bbf_net_request r = RQ(U("/range"), 4000);
        bbf_file *f = NULL;
        char *data = NULL;
        size_t dl = 0;
        r.progress = prog;
        CHECK_EQ_INT(bbf_net_download(&r, part, 0, &rs, &e), BBF_OK);
        CHECK(g_prog_calls > 0);
        CHECK_EQ_INT(bbf_read_file(part, &data, &dl), BBF_OK);
        CHECK(dl == 4000 && data && !memcmp(data, g_body4k, 4000));
        bbf_free(data); data = NULL;
        /* resume from 1000 bytes */
        bbf_remove(part);
        CHECK_EQ_INT(bbf_file_open(part, BBF_FILE_CREATE_NEW, 1000, &f, &e), BBF_OK);
        CHECK_EQ_INT(bbf_file_write(f, g_body4k, 1000, &e), BBF_OK);
        bbf_file_close(f);
        CHECK_EQ_INT(bbf_net_download(&r, part, 1, &rs, &e), BBF_OK);
        CHECK_EQ_INT(rs.http_status, 206);
        CHECK_EQ_INT(rs.bytes, 3000);
        CHECK_EQ_INT(bbf_read_file(part, &data, &dl), BBF_OK);
        CHECK(dl == 4000 && data && !memcmp(data, g_body4k, 4000));
        bbf_free(data); data = NULL;
        /* server ignoring Range: restart from zero, still exact */
        bbf_remove(part);
        CHECK_EQ_INT(bbf_file_open(part, BBF_FILE_CREATE_NEW, 1000, &f, &e), BBF_OK);
        CHECK_EQ_INT(bbf_file_write(f, "XXXXXXXXXX", 10, &e), BBF_OK);
        bbf_file_close(f);
        r.url = U("/norange");
        CHECK_EQ_INT(bbf_net_download(&r, part, 1, &rs, &e), BBF_OK);
        CHECK_EQ_INT(bbf_read_file(part, &data, &dl), BBF_OK);
        CHECK(dl == 4000 && data && !memcmp(data, g_body4k, 4000));
        bbf_free(data); data = NULL;
        /* bound below the size */
        r.max_bytes = 3000;
        CHECK_EQ_INT(bbf_net_download(&r, part, 0, &rs, &e), BBF_E_UNSAFE);
        /* interrupted body -> resumable */
        r.max_bytes = 1000;
        r.url = U("/short");
        CHECK_EQ_INT(bbf_net_download(&r, part, 0, &rs, &e), BBF_E_INTERRUPTED);
#if !defined(_WIN32)
        {
            char lk[1200];
            snprintf(lk, sizeof lk, "%s/link.part", base);
            CHECK(symlink(part, lk) == 0);
            r.url = U("/range");
            r.max_bytes = 4000;
            CHECK_EQ_INT(bbf_net_download(&r, lk, 0, &rs, &e), BBF_E_FORBIDDEN);
        }
#endif
    }
    /* F-35 (v1.3.0): every refusable request field is validated BEFORE the partial file is opened, truncated or appended
     * to. An existing partial download stays byte-for-byte identical for every refused input, resume or not. */
    {
        static const char partial[] = "PARTIAL-\x01\xff-bytes-0123456789";
        static const char *bad_values[] = { "a\r\nX-Injected: 1", "a\nb", "tab-ok\x01", " lead", "trail ", "\x7f" };
        bbf_file *f = NULL;
        bbf_net_response bad_rs;
        char *data = NULL;
        size_t dl = 0, k;
        int resume, cases = 0, kept = 0;
        CHECK_EQ_INT(bbf_net_authorize(1, "test: F-35"), BBF_OK);
        for (resume = 0; resume <= 1; resume++) {
            for (k = 0; k < sizeof bad_values / sizeof bad_values[0] + 5; k++) {
                bbf_net_request r = RQ(U("/range"), 4000);
                bbf_net_response *prs = &rs;
                int want = BBF_E_ARG, rc;
                char longv[BBF_NET_HEADER_VALUE_MAX + 2];
                bbf_remove(part);
                CHECK_EQ_INT(bbf_file_open(part, BBF_FILE_CREATE_NEW, 1000, &f, &e), BBF_OK);
                CHECK_EQ_INT(bbf_file_write(f, partial, sizeof partial - 1, &e), BBF_OK);
                bbf_file_close(f);
                if (k < sizeof bad_values / sizeof bad_values[0]) {
                    if (k % 2) r.accept = bad_values[k]; else r.if_none_match = bad_values[k];
                } else if (k == sizeof bad_values / sizeof bad_values[0]) {
                    memset(longv, 'a', sizeof longv - 1); longv[sizeof longv - 1] = 0; r.accept = longv;   /* over-length */
                } else if (k == sizeof bad_values / sizeof bad_values[0] + 1) {
                    r.url = "file:///C:/Windows/win.ini"; want = -1;                       /* refused by URL policy */
                } else if (k == sizeof bad_values / sizeof bad_values[0] + 2) {
                    r.url = "https://example.invalid/x";  want = BBF_E_UNAVAILABLE;          /* no registered https transport... */
                    if (bbf_net_url_policy(r.url, NULL) == BBF_OK) { want = -9999; }         /* ...unless the adapter is registered */
                } else if (k == sizeof bad_values / sizeof bad_values[0] + 3) {
                    r.size = 4; want = BBF_E_INCOMPATIBLE;                                   /* truncated request struct */
                } else {
                    memset(&bad_rs, 0, sizeof bad_rs); bad_rs.abi = 7; bad_rs.size = (uint32_t)sizeof bad_rs;
                    prs = &bad_rs; want = BBF_E_INCOMPATIBLE;                                /* foreign response struct */
                }
                if (want == -9999) continue;   /* https allowed while authorized: not a refusal case in this build */
                rc = bbf_net_download(&r, part, resume, prs, &e);
                cases++;
                if (want == BBF_E_UNAVAILABLE || want == -1) CHECK(rc != BBF_OK); else CHECK_EQ_INT(rc, want);
                CHECK_EQ_INT(bbf_read_file(part, &data, &dl), BBF_OK);
                if (dl == sizeof partial - 1 && data && !memcmp(data, partial, dl)) kept++;
                else printf("F-35 partial changed: resume=%d case=%u rc=%s len=%u\n", resume, (unsigned)k, bbf_status_name(rc), (unsigned)dl);
                bbf_free(data); data = NULL;
            }
        }
        CHECK_EQ_INT(kept, cases);
        /* control: a valid resume still appends after the preserved bytes */
        {
            bbf_net_request r = RQ(U("/norange"), 4000);
            CHECK_EQ_INT(bbf_net_download(&r, part, 1, &rs, &e), BBF_OK);
        }
        bbf_remove(part);
        printf("partial_preserved=checked cases=%d kept=%d\n", cases, kept);
    }
    /* F-27: revocation aborts a request that is in flight (blocked in the backend) promptly with FORBIDDEN */
    {
        bbf_net_request r = RQ(U("/slow"), 1000);
        double t0 = bbf_now();
        int rc;
        start_thread(revoker);
        rc = bbf_net_get(&r, &rs, &d, &n, &e);
        CHECK_EQ_INT(rc, BBF_E_FORBIDDEN);
        CHECK(d == NULL);
        CHECK(bbf_now() - t0 < 2.0);
        printf("revoke_in_flight=%s latency_s=%.3f\n", bbf_status_name(rc), bbf_now() - t0);
        CHECK_EQ_INT(bbf_net_authorized(), 0);
        CHECK_EQ_INT(bbf_net_authorize(1, "test: re-grant"), BBF_OK);
    }
    /* v1 bbf_transport adapter: same gate and policy */
    {
        const bbf_transport *t = bbf_net_transport();
        CHECK(t && t->abi == 1 && t->size >= sizeof(bbf_transport) && t->get_small && t->download);
        CHECK_EQ_INT(t->get_small(t->user, U("/ok"), 100, &d, &n, &e), BBF_OK);
        CHECK(d && !strcmp(d, "hello"));
        bbf_free(d); d = NULL;
        CHECK_EQ_INT(t->get_small(t->user, U("/big"), 100, &d, &n, &e), BBF_E_UNSAFE);
        CHECK_EQ_INT(bbf_net_authorize(0, "test: revoke"), BBF_OK);
        CHECK_EQ_INT(t->get_small(t->user, U("/ok"), 100, &d, &n, &e), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(bbf_net_url_policy("https://example.com/x", &e), BBF_E_UNAVAILABLE);   /* adapter unregistered */
    }
    printf("net_policy_layer=checked backend=%s\n", prod ? "winhttp" : "posix-loopback-fixture");
    g_stop = 1;
    CLOSESOCK(g_ls);
    bbf_rmtree(base);
    return CHECK_DONE("test_net");
}
