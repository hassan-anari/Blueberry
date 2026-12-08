/* E-QA independent acceptance: PH02-CR-002 (contract v1.2.0) — bbf_net (D-01), bbf_file (D-02), trust gate (D-05),
 * activation record (D-08). Owner: E-QA. Not production code.
 * Built only when include/bbf/bbf_net.h exists (QA_HAVE_CR002); otherwise UNAVAILABLE-BY-CONFIG.
 * Network: a loopback HTTP/1.1 fixture server in this process (127.0.0.1, ephemeral port). No live endpoint.
 * CR-002 regression acceptance (2026-12-08, after CR-002-NO-GO on 3c2f22c, docs/development/phase02/qa/CR002_REVIEW.md):
 *   F-24 NH-01..NH-07 (CR/LF/CTL in Accept and If-None-Match refused before any connection; valid values still sent),
 *   F-25 SRC-01 (static: every security-relevant WinHTTP call's result is checked), F-26 FL-11/FL-11b/NF-02 (writers
 *   refuse a file with more than one hard link, other file untouched), F-27 NA-11 (no redirect hop after revocation),
 *   F-28 AC-15 (duplicate key -> FORMAT), F-29 PW-01..03 (an inaccessible live process is never reported as exited).
 *   F-30/F-31/F-32 and NA-12 are recommendations: reported as observations, never PASS/FAIL.
 *   Exact status codes are not pinned where the contract revision has not fixed them: the cases require "refused"
 *   (st != BBF_OK) plus the observable safety property, and print the status for the record. */
#if defined(_WIN32)
#include <winsock2.h>   /* before windows.h (qa.h) */
#include <ws2tcpip.h>
#endif
#include "qa.h"
#if defined(QA_HAVE_CR002)
#include "bbf/bbf_net.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_activation.h"
#include "bbf/bbf_pkg.h"
#if defined(_WIN32)
typedef SOCKET qsock;
#define QS_BAD INVALID_SOCKET
#define qclose closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <sys/stat.h>
typedef int qsock;
#define QS_BAD (-1)
#define qclose close
#endif

/* ------------------------------------------------------------------ fixture server */
static struct {
    qsock ls;
    int port;
    volatile int stop;
    volatile int conns;
    volatile int hits_ok, hits_loop, hits_hdr;
    char last_req[4096];
} srv;

static void ssend(qsock s, const char *p, size_t n) {
    while (n) { int w = (int)send(s, p, (int)(n > 65536 ? 65536 : n), 0); if (w <= 0) return; p += w; n -= (size_t)w; }
}
static void sputs(qsock s, const char *p) { ssend(s, p, strlen(p)); }
static void hdr(qsock s, const char *status, const char *extra, long cl) {
    char b[1024];
    if (cl >= 0) snprintf(b, sizeof b, "HTTP/1.1 %s\r\nConnection: close\r\n%sContent-Length: %ld\r\n\r\n", status, extra, cl);
    else snprintf(b, sizeof b, "HTTP/1.1 %s\r\nConnection: close\r\n%s\r\n", status, extra);
    sputs(s, b);
}
static void serve_one(qsock c) {
    char req[4096], path[512];
    int n = 0, r;
    memset(req, 0, sizeof req);
    while (n < (int)sizeof req - 1) {
        r = (int)recv(c, req + n, (int)(sizeof req - 1 - (size_t)n), 0);
        if (r <= 0) break;
        n += r;
        req[n] = 0;
        if (strstr(req, "\r\n\r\n")) break;
    }
    memcpy(srv.last_req, req, sizeof req);
    if (sscanf(req, "GET %511s", path) != 1) { qclose(c); return; }
    if (!strcmp(path, "/ok")) { srv.hits_ok++; hdr(c, "200 OK", "ETag: \"v1\"\r\n", 5); sputs(c, "hello"); }
    else if (!strcmp(path, "/hdr")) { srv.hits_hdr++; hdr(c, "200 OK", "", 2); sputs(c, "ok"); }
    else if (!strcmp(path, "/big-cl")) { hdr(c, "200 OK", "", 100000); sputs(c, "xxxxxxxxxx"); qa_sleep_ms(200); }
    else if (!strcmp(path, "/big-nocl")) {
        static char blk[8192]; int i;
        memset(blk, 'z', sizeof blk);
        hdr(c, "200 OK", "", -1);
        for (i = 0; i < 25 && !srv.stop; i++) ssend(c, blk, sizeof blk);   /* 200 KiB, close-delimited */
    }
    else if (!strcmp(path, "/short")) { hdr(c, "200 OK", "", 100); sputs(c, "0123456789"); }
    else if (!strcmp(path, "/slow")) {
        static char blk[1024]; int i;
        memset(blk, 's', sizeof blk);
        hdr(c, "200 OK", "", 65536);
        for (i = 0; i < 64 && !srv.stop; i++) { if (send(c, blk, sizeof blk, 0) <= 0) break; qa_sleep_ms(50); }
    }
    else if (!strcmp(path, "/stall")) { hdr(c, "200 OK", "", 10); { int i; for (i = 0; i < 60 && !srv.stop; i++) qa_sleep_ms(50); } }
    else if (!strcmp(path, "/redir-slow")) { qa_sleep_ms(700); hdr(c, "302 Found", "Location: /ok\r\n", 0); }
    else if (!strcmp(path, "/redir-loop")) { srv.hits_loop++; hdr(c, "302 Found", "Location: /redir-loop\r\n", 0); }
    else if (!strcmp(path, "/redir-ok")) { hdr(c, "302 Found", "Location: /ok\r\n", 0); }
    else if (!strcmp(path, "/redir-file")) { hdr(c, "302 Found", "Location: file:///C:/Windows/win.ini\r\n", 0); }
    else if (!strcmp(path, "/redir-sr")) { char l[128]; snprintf(l, sizeof l, "Location: //127.0.0.1:%d/ok\r\n", srv.port); hdr(c, "302 Found", l, 0); }
    else if (!strcmp(path, "/redir-rel")) { hdr(c, "302 Found", "Location: ok\r\n", 0); }
    else if (!strcmp(path, "/redir-bs")) { hdr(c, "302 Found", "Location: /\\127.0.0.1\\share\r\n", 0); }
    else if (!strcmp(path, "/redir-remote")) { hdr(c, "302 Found", "Location: http://192.0.2.1/ok\r\n", 0); }
    else if (!strcmp(path, "/redir-cred")) { char l[128]; snprintf(l, sizeof l, "Location: http://u:p@127.0.0.1:%d/ok\r\n", srv.port); hdr(c, "302 Found", l, 0); }
    else if (!strcmp(path, "/range")) {
        if (strstr(req, "Range: bytes=5-")) { hdr(c, "206 Partial Content", "Content-Range: bytes 5-9/10\r\n", 5); sputs(c, "56789"); }
        else { hdr(c, "200 OK", "", 10); sputs(c, "0123456789"); }
    }
    else if (!strcmp(path, "/range-bad")) { hdr(c, "206 Partial Content", "Content-Range: bytes 3-9/10\r\n", 7); sputs(c, "3456789"); }
    else if (!strcmp(path, "/range-ignore")) { hdr(c, "200 OK", "", 10); sputs(c, "0123456789"); }
    else if (!strcmp(path, "/e304")) {
        if (strstr(req, "If-None-Match: \"v1\"")) hdr(c, "304 Not Modified", "ETag: \"v1\"\r\n", -1);
        else { hdr(c, "200 OK", "ETag: \"v1\"\r\n", 2); sputs(c, "ok"); }
    }
    else if (!strcmp(path, "/e429")) hdr(c, "429 Too Many Requests", "Retry-After: 30\r\n", 0);
    else if (!strcmp(path, "/e403rl")) hdr(c, "403 Forbidden", "X-RateLimit-Remaining: 0\r\nX-RateLimit-Reset: 1999999999\r\n", 0);
    else if (!strcmp(path, "/e500")) hdr(c, "500 Internal Server Error", "", 0);
    else hdr(c, "404 Not Found", "", 0);
#if defined(_WIN32)
    shutdown(c, SD_SEND);
#else
    shutdown(c, SHUT_WR);
#endif
    qa_sleep_ms(20);
    qclose(c);
}
static void srv_main(void *arg) {
    (void)arg;
    while (!srv.stop) {
        qsock c = accept(srv.ls, NULL, NULL);
        if (c == QS_BAD) continue;
        if (srv.stop) { qclose(c); break; }
        srv.conns++;
        serve_one(c);
    }
}
static int srv_start(void) {
    struct sockaddr_in a;
    socklen_t al = sizeof a;
#if defined(_WIN32)
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w) != 0) return 0;
#endif
    srv.ls = socket(AF_INET, SOCK_STREAM, 0);
    if (srv.ls == QS_BAD) return 0;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(0x7f000001);
    a.sin_port = 0;
    if (bind(srv.ls, (struct sockaddr *)&a, sizeof a) != 0 || listen(srv.ls, 16) != 0) return 0;
    if (getsockname(srv.ls, (struct sockaddr *)&a, &al) != 0) return 0;
    srv.port = ntohs(a.sin_port);
    return 1;
}
static void srv_stop(qa_thread_t t) {
    struct sockaddr_in a;
    qsock s;
    srv.stop = 1;
    s = socket(AF_INET, SOCK_STREAM, 0);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(0x7f000001); a.sin_port = htons((unsigned short)srv.port);
    if (s != QS_BAD) { connect(s, (struct sockaddr *)&a, sizeof a); qclose(s); }
    qa_thread_join(t);
    qclose(srv.ls);
}

static char *U(const char *path) {
    static char b[8][256];
    static int k;
    k = (k + 1) % 8;
    snprintf(b[k], sizeof b[k], "http://127.0.0.1:%d%s", srv.port, path);
    return b[k];
}
static int get(const char *path, uint64_t max, int maxr, bbf_net_response *rs, char **d, size_t *l, bbf_error *e) {
    bbf_net_request rq;
    BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
    rq.url = U(path); rq.max_bytes = max; rq.max_redirects = maxr;
    rq.total_timeout_ms = 10000; rq.connect_timeout_ms = 5000;
    return bbf_net_get(&rq, rs, d, l, e);
}
static int64_t fsize(const char *p) {
    FILE *f = qa_fopen(p, "rb");
    long n;
    if (!f) return -1;
    fseek(f, 0, SEEK_END); n = ftell(f); fclose(f);
    return n;
}
static int fcontent(const char *p, const char *want) {
    char b[256]; size_t n; FILE *f = qa_fopen(p, "rb");
    if (!f) return 0;
    n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0;
    return n == strlen(want) && !memcmp(b, want, n);
}
static void wfile(const char *p, const char *s) { FILE *f = qa_fopen(p, "wb"); if (f) { fputs(s, f); fclose(f); } }

static int mk_hardlink(const char *existing, const char *lnk) {
#if defined(_WIN32)
    wchar_t a[1100], b[1100];
    MultiByteToWideChar(CP_UTF8, 0, existing, -1, a, 1100); MultiByteToWideChar(CP_UTF8, 0, lnk, -1, b, 1100);
    return CreateHardLinkW(b, a, NULL) != 0;
#else
    return link(existing, lnk) == 0;
#endif
}

/* ------------------------------------------------------------------ threads used by revocation/cancel cases */
typedef struct { int delay_ms; volatile int *flag; int revoke; } later_t;
static void later_main(void *p) {
    later_t *l = (later_t *)p;
    qa_sleep_ms(l->delay_ms);
    if (l->revoke) bbf_net_authorize(0, "E-QA: revoke during request");
    if (l->flag) *l->flag = 1;
}

static void net_cases(const char *dir) {
    bbf_error e;
    bbf_net_response rs;
    char *d = NULL, part[1100];
    size_t l = 0;
    int st, c0;
    qa_thread_t t;

    /* ---- authorization */
    qa_expect("NA-01", bbf_net_authorized() == 0, "process starts with network access DENIED (authorized=%d)", bbf_net_authorized());
    c0 = srv.conns;
    st = get("/ok", 64, 0, NULL, &d, &l, &e);
    qa_expect("NA-02", st == BBF_E_FORBIDDEN && d == NULL && srv.conns == c0, "request before authorization -> FORBIDDEN, no connection (%s, conns +%d)",
              bbf_status_name(st), srv.conns - c0);
    bbf_free(d); d = NULL;
    snprintf(part, sizeof part, "%s/pre.part", dir);
    {
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/ok"); rq.max_bytes = 64;
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        qa_expect("NA-03", st == BBF_E_FORBIDDEN && srv.conns == c0 && fsize(part) < 0,
                  "download before authorization -> FORBIDDEN, no connection, no file (%s)", bbf_status_name(st));
    }
    {
        const bbf_transport *tr = bbf_net_transport();
        st = tr && tr->get_small ? tr->get_small(tr->user, U("/ok"), 64, &d, &l, &e) : BBF_E_INTERNAL;
        qa_expect("NA-04", st == BBF_E_FORBIDDEN && srv.conns == c0, "bbf_transport adapter before authorization -> FORBIDDEN (%s)", bbf_status_name(st));
        bbf_free(d); d = NULL;
    }
#if defined(_WIN32)
    st = bbf_net_url_policy("https://example.invalid/x", &e);
    qa_expect("NA-05", st != BBF_OK, "https URL policy refuses before authorization (%s)", bbf_status_name(st));
#endif
    bbf_net_authorize(1, "E-QA acceptance");
#if defined(_WIN32)
    qa_expect("NA-06", bbf_net_backend_available() == 1 && bbf_net_authorized() == 1, "WinHTTP backend present and authorized");
    st = bbf_net_url_policy("https://example.invalid/x", &e);
    qa_expect("NA-07", st == BBF_OK, "https URL policy accepts while authorized (adapter registered) (%s)", bbf_status_name(st));
#endif
    BBF_STRUCT_INIT_HEADER(rs, bbf_net_response, 1);
    st = get("/ok", 64, 0, &rs, &d, &l, &e);
    qa_expect("NA-08", st == BBF_OK && l == 5 && d && !memcmp(d, "hello", 5) && rs.http_status == 200 && !strcmp(rs.etag, "\"v1\""),
              "authorized GET returns body and metadata (%s, len %u, etag %s)", bbf_status_name(st), (unsigned)l, rs.etag);
    bbf_free(d); d = NULL;
    bbf_net_authorize(0, "E-QA revoke");
    c0 = srv.conns;
    st = get("/ok", 64, 0, NULL, &d, &l, &e);
    qa_expect("NA-09", st == BBF_E_FORBIDDEN && srv.conns == c0, "request after revocation -> FORBIDDEN, no connection (%s)", bbf_status_name(st));
    bbf_free(d); d = NULL;
#if defined(_WIN32)
    st = bbf_net_url_policy("https://example.invalid/x", &e);
    qa_expect("NA-10", st != BBF_OK, "revocation unregisters the adapter: https refused again (%s)", bbf_status_name(st));
#endif
    /* revocation while a request is in flight. F-27: a redirect is a new hop (new connection, possibly a new host) and
     * must re-check authorization -> NA-11 is REQUIRED. Aborting a body already streaming (NA-12) is a recommendation. */
    bbf_net_authorize(1, "E-QA");
    {
        later_t lt = { 250, NULL, 1 };
        int ok0 = srv.hits_ok;
        t = qa_thread_start(later_main, &lt);
        st = get("/redir-slow", 64, 5, NULL, &d, &l, &e);
        qa_thread_join(t);
        qa_expect("NA-11", st != BBF_OK && srv.hits_ok == ok0 && d == NULL,
                  "revoked 250 ms into a request whose 302 arrives at 700 ms -> refused, no redirect hop after revocation (%s, hop %s) [F-27]",
                  bbf_status_name(st), srv.hits_ok > ok0 ? "OPENED" : "not opened");
        printf("   na11_hop_after_revoke=%d\n", srv.hits_ok > ok0);
        bbf_free(d); d = NULL;
    }
    bbf_net_authorize(1, "E-QA");
    {
        later_t lt = { 300, NULL, 1 };
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/slow"); rq.max_bytes = 1 << 20;
        snprintf(part, sizeof part, "%s/rv.part", dir);
        t = qa_thread_start(later_main, &lt);
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        qa_thread_join(t);
        printf("   observation NA-12 (recommendation, F-27): revoked 300 ms into a 3.2 s download -> %s, %lld bytes written\n", bbf_status_name(st), (long long)fsize(part));
        printf("   na12_download_after_revoke=%s\n", bbf_status_name(st));
    }
    bbf_net_authorize(1, "E-QA");

    /* ---- cancellation (before any case that occupies the single-threaded fixture) */
    {
        volatile int cancel = 0;
        later_t lt = { 300, &cancel, 0 };
        bbf_net_request rq; double t0, lat;
        BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/slow"); rq.max_bytes = 1 << 20; rq.cancel = &cancel;
        snprintf(part, sizeof part, "%s/cancel.part", dir);
        t0 = qa_wall();
        t = qa_thread_start(later_main, &lt);
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        lat = qa_wall() - t0 - 0.300;
        qa_thread_join(t);
        qa_expect("NT-02", st == BBF_CANCELLED && lat < 0.5 && fsize(part) >= 0 && fsize(part) < 65536,
                  "cancel during download -> CANCELLED within %.3f s, partial file kept (%lld bytes) (%s)", lat, (long long)fsize(part), bbf_status_name(st));
        printf("   qa_cancel_latency_s=%.3f\n", lat);
    }

    /* ---- bounds */
    snprintf(part, sizeof part, "%s/b1.part", dir);
    st = get("/big-cl", 1000, 0, NULL, &d, &l, &e);
    qa_expect("NB-01", st == BBF_E_UNSAFE && d == NULL, "Content-Length above bound -> UNSAFE, nothing returned (%s)", bbf_status_name(st));
    bbf_free(d); d = NULL;
    st = get("/big-nocl", 65536, 0, NULL, &d, &l, &e);
    qa_expect("NB-02", st == BBF_E_UNSAFE && d == NULL, "close-delimited body growing past bound -> UNSAFE, nothing returned (%s)", bbf_status_name(st));
    bbf_free(d); d = NULL;
    {
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/big-nocl"); rq.max_bytes = 65536;
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        qa_expect("NB-03", st == BBF_E_UNSAFE && fsize(part) <= 65536, "download past bound -> UNSAFE, file <= bound (%s, %lld bytes)",
                  bbf_status_name(st), (long long)fsize(part));
        rq.url = U("/ok"); rq.max_bytes = 0;
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        qa_expect("NB-04", st == BBF_E_ARG, "max_bytes 0 refused for download (%s)", bbf_status_name(st));
    }
    st = get("/ok", 0, 0, NULL, &d, &l, &e);
    qa_expect("NB-05", st == BBF_E_ARG && d == NULL, "max_bytes 0 refused for get (%s)", bbf_status_name(st));
    bbf_free(d); d = NULL;
    st = get("/short", 1000, 0, NULL, &d, &l, &e);
    qa_expect("NB-06", st == BBF_E_NETWORK && d == NULL, "body shorter than Content-Length -> NETWORK for get (%s)", bbf_status_name(st));
    bbf_free(d); d = NULL;
    {
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/short"); rq.max_bytes = 1000;
        snprintf(part, sizeof part, "%s/short.part", dir);
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        qa_expect("NB-07", st == BBF_E_INTERRUPTED, "download cut short -> INTERRUPTED (resumable) (%s)", bbf_status_name(st));
    }

    /* ---- redirects */
    {
        int h0 = srv.hits_loop;
        st = get("/redir-loop", 64, 50, NULL, &d, &l, &e);
        qa_expect("NR-01", st == BBF_E_FORBIDDEN && srv.hits_loop - h0 <= BBF_NET_MAX_REDIRECTS_CAP + 1,
                  "redirect loop with max_redirects 50 stops at the hard cap (%s, %d hops)", bbf_status_name(st), srv.hits_loop - h0);
        bbf_free(d); d = NULL;
        h0 = srv.hits_loop;
        st = get("/redir-loop", 64, 0, NULL, &d, &l, &e);
        qa_expect("NR-02", st == BBF_E_FORBIDDEN && srv.hits_loop - h0 == 6, "default limit 5 (%s, %d requests)", bbf_status_name(st), srv.hits_loop - h0);
        bbf_free(d); d = NULL;
    }
    {
        static const struct { const char *id, *path, *why; } rr[] = {
            { "NR-03", "/redir-file", "file: Location" }, { "NR-04", "/redir-sr", "scheme-relative Location" },
            { "NR-05", "/redir-rel", "relative Location" }, { "NR-06", "/redir-bs", "backslash (UNC-like) Location" },
            { "NR-07", "/redir-remote", "http:// to a non-loopback host" }, { "NR-08", "/redir-cred", "credentials in Location" },
        };
        size_t i;
        for (i = 0; i < sizeof rr / sizeof *rr; i++) {
            int ok0 = srv.hits_ok, c1 = srv.conns;
            st = get(rr[i].path, 64, 5, NULL, &d, &l, &e);
            qa_expect(rr[i].id, st != BBF_OK && d == NULL && srv.hits_ok == ok0 && srv.conns == c1 + 1,
                      "%s refused without a second hop (%s)", rr[i].why, bbf_status_name(st));
            bbf_free(d); d = NULL;
        }
    }
    BBF_STRUCT_INIT_HEADER(rs, bbf_net_response, 1);
    st = get("/redir-ok", 64, -1, &rs, &d, &l, &e);
    qa_expect("NR-09", st == BBF_E_FORBIDDEN, "max_redirects < 0: a redirect is not followed (%s)", bbf_status_name(st));
    bbf_free(d); d = NULL;
    BBF_STRUCT_INIT_HEADER(rs, bbf_net_response, 1);
    st = get("/redir-ok", 64, 0, &rs, &d, &l, &e);
    qa_expect("NR-10", st == BBF_OK && rs.redirects == 1 && strstr(rs.final_url, "/ok") != NULL,
              "root-relative redirect followed, final URL reported (%s, %d, %s)", bbf_status_name(st), rs.redirects, rs.final_url);
    bbf_free(d); d = NULL;

    /* ---- status mapping */
    {
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
        rq.url = U("/e304"); rq.max_bytes = 64; rq.if_none_match = "\"v1\"";
        BBF_STRUCT_INIT_HEADER(rs, bbf_net_response, 1);
        st = bbf_net_get(&rq, &rs, &d, &l, &e);
        qa_expect("NS-01", st == BBF_OK && rs.not_modified == 1 && l == 0, "304 for If-None-Match -> OK + not_modified (%s, %d)", bbf_status_name(st), rs.not_modified);
        bbf_free(d); d = NULL;
    }
    BBF_STRUCT_INIT_HEADER(rs, bbf_net_response, 1);
    st = get("/e429", 64, 0, &rs, &d, &l, &e);
    qa_expect("NS-02", st == BBF_E_BUSY && rs.retry_after_s == 30, "429 + Retry-After -> BUSY, retry_after 30 (%s, %lld)", bbf_status_name(st), (long long)rs.retry_after_s);
    bbf_free(d); d = NULL;
    BBF_STRUCT_INIT_HEADER(rs, bbf_net_response, 1);
    st = get("/e403rl", 64, 0, &rs, &d, &l, &e);
    qa_expect("NS-03", st == BBF_E_BUSY && rs.ratelimit_remaining == 0, "403 with rate limit exhausted -> BUSY (%s)", bbf_status_name(st));
    bbf_free(d); d = NULL;
    BBF_STRUCT_INIT_HEADER(rs, bbf_net_response, 1);
    st = get("/e500", 64, 0, &rs, &d, &l, &e);
    qa_expect("NS-04", st == BBF_E_NETWORK && rs.http_status == 500 && d == NULL, "500 -> NETWORK, http_status 500 (%s)", bbf_status_name(st));
    bbf_free(d); d = NULL;

    /* ---- resume integrity */
    snprintf(part, sizeof part, "%s/r.part", dir);
    {
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.max_bytes = 10;
        wfile(part, "01234"); rq.url = U("/range");
        st = bbf_net_download(&rq, part, 1, NULL, &e);
        qa_expect("NM-01", st == BBF_OK && fcontent(part, "0123456789"), "206 at the partial size completes the file (%s)", bbf_status_name(st));
        wfile(part, "01234"); rq.url = U("/range-bad");
        st = bbf_net_download(&rq, part, 1, NULL, &e);
        qa_expect("NM-02", st != BBF_OK && !fcontent(part, "012343456789"), "206 starting elsewhere is refused, nothing spliced (%s)", bbf_status_name(st));
        wfile(part, "01234"); rq.url = U("/range-ignore");
        st = bbf_net_download(&rq, part, 1, NULL, &e);
        qa_expect("NM-03", st == BBF_OK && fcontent(part, "0123456789"), "server ignoring Range restarts from zero (%s)", bbf_status_name(st));
        wfile(part, "0123456789AB"); rq.url = U("/range");
        st = bbf_net_download(&rq, part, 1, NULL, &e);
        qa_expect("NM-04", st == BBF_E_UNSAFE, "existing partial already above the bound -> UNSAFE (%s)", bbf_status_name(st));
    }

    /* ---- request header injection (F-24): caller-supplied Accept / If-None-Match must never add or split headers.
     * Required: a value with CR, LF or another control character (except HTAB) is refused before any connection; the
     * injected text never reaches the wire. Positive controls: valid values are still sent. */
    {
        static const struct { const char *id, *why, *accept, *inm; } inj[] = {
            { "NH-01", "CR/LF in Accept", "text/plain\r\nX-QA-Injected: 1", NULL },
            { "NH-02", "CR/LF in If-None-Match", NULL, "\"v1\"\r\nX-QA-Injected: 1" },
            { "NH-03", "bare LF in Accept", "text/plain\nX-QA-Injected: 1", NULL },
            { "NH-04", "bare CR in If-None-Match", NULL, "\"v1\"\rX-QA-Injected: 1" },
            { "NH-05", "control character 0x01 in Accept", "text/plain\001X-QA-Injected", NULL },
            { "NH-06", "DEL 0x7F in If-None-Match", NULL, "\"v1\"\177X-QA-Injected" },
        };
        size_t i;
        for (i = 0; i < sizeof inj / sizeof *inj; i++) {
            bbf_net_request rq; int h0 = srv.hits_hdr; c0 = srv.conns;
            BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
            rq.url = U("/hdr"); rq.max_bytes = 64; rq.accept = inj[i].accept; rq.if_none_match = inj[i].inm;
            rq.total_timeout_ms = 10000; rq.connect_timeout_ms = 5000;
            memset(srv.last_req, 0, sizeof srv.last_req);
            st = bbf_net_get(&rq, NULL, &d, &l, &e);
            qa_sleep_ms(30);
            qa_expect(inj[i].id, st != BBF_OK && d == NULL && srv.conns == c0 && srv.hits_hdr == h0 && strstr(srv.last_req, "X-QA-Injected") == NULL,
                      "%s -> refused before any connection, nothing injected (%s, conns +%d) [F-24]", inj[i].why, bbf_status_name(st), srv.conns - c0);
            bbf_free(d); d = NULL;
        }
    }
    {
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
        rq.url = U("/hdr"); rq.max_bytes = 64; rq.accept = "application/json,\ttext/plain;q=0.5"; rq.if_none_match = "\"qa-etag\"";
        rq.total_timeout_ms = 10000; rq.connect_timeout_ms = 5000;
        memset(srv.last_req, 0, sizeof srv.last_req);
        st = bbf_net_get(&rq, NULL, &d, &l, &e);
        qa_expect("NH-07", st == BBF_OK && strstr(srv.last_req, "application/json") != NULL && strstr(srv.last_req, "If-None-Match: \"qa-etag\"") != NULL,
                  "positive control: valid Accept (with HTAB) and If-None-Match are still sent (%s)", bbf_status_name(st));
        bbf_free(d); d = NULL;
    }
    {   /* over-length values: v1.2.0 silently drops them (Accept >= 200, If-None-Match >= 150). Recommendation only. */
        char big[400]; bbf_net_request rq;
        memset(big, 'a', sizeof big - 1); big[sizeof big - 1] = 0;
        BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
        rq.url = U("/hdr"); rq.max_bytes = 64; rq.if_none_match = big;
        rq.total_timeout_ms = 10000; rq.connect_timeout_ms = 5000;
        memset(srv.last_req, 0, sizeof srv.last_req);
        st = bbf_net_get(&rq, NULL, &d, &l, &e);
        printf("   observation NH-08 (recommendation): 399-byte If-None-Match -> %s, header %s\n", bbf_status_name(st),
               st != BBF_OK ? "refused" : strstr(srv.last_req, "If-None-Match:") ? "sent" : "SILENTLY DROPPED");
        bbf_free(d); d = NULL;
    }
    /* ---- total timeout (last: the stalled fixture stays busy ~3 s) */
    {
        bbf_net_request rq; double t0;
        BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/stall"); rq.max_bytes = 64; rq.total_timeout_ms = 800;
        t0 = qa_wall();
        st = bbf_net_get(&rq, NULL, &d, &l, &e);
        qa_expect("NT-01", st == BBF_E_TIMEOUT && qa_wall() - t0 < 2.5, "stalled body with total timeout 0.8 s -> TIMEOUT in %.2f s (%s)", qa_wall() - t0, bbf_status_name(st));
        bbf_free(d); d = NULL;
    }
    /* ---- downloads never follow a link at the destination */
    {
        char tgt[1100], lnk[1100];
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/ok"); rq.max_bytes = 64;
        snprintf(tgt, sizeof tgt, "%s/victim.txt", dir); snprintf(lnk, sizeof lnk, "%s/dst-link.part", dir);
        wfile(tgt, "KEEP");
#if defined(_WIN32)
        {
            wchar_t wt[700], wl[700];
            MultiByteToWideChar(CP_UTF8, 0, tgt, -1, wt, 700); MultiByteToWideChar(CP_UTF8, 0, lnk, -1, wl, 700);
            if (CreateSymbolicLinkW(wl, wt, 0x2)) {
                st = bbf_net_download(&rq, lnk, 0, NULL, &e);
                qa_expect("NF-01", st == BBF_E_FORBIDDEN && fcontent(tgt, "KEEP"), "download onto a symlink -> FORBIDDEN, target untouched (%s)", bbf_status_name(st));
                DeleteFileW(wl);
            } else qa_blocked("NF-01", "cannot create a file symlink (%lu)", (unsigned long)GetLastError());
        }
#else
        if (symlink(tgt, lnk) == 0) {
            st = bbf_net_download(&rq, lnk, 0, NULL, &e);
            qa_expect("NF-01", st == BBF_E_FORBIDDEN && fcontent(tgt, "KEEP"), "download onto a symlink -> FORBIDDEN, target untouched (%s)", bbf_status_name(st));
            unlink(lnk);
        } else qa_blocked("NF-01", "cannot create a symlink");
#endif
    }
    /* ---- F-26: a download never writes through a hard link into another file */
    {
        char other[1100], hl[1100];
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/ok"); rq.max_bytes = 64;
        snprintf(other, sizeof other, "%s/net-other.txt", dir); snprintf(hl, sizeof hl, "%s/net-hl.part", dir);
        wfile(other, "PRECIOUS");
        if (mk_hardlink(other, hl)) {
            st = bbf_net_download(&rq, hl, 0, NULL, &e);
            qa_expect("NF-02", st != BBF_OK && fcontent(other, "PRECIOUS"), "download onto a hard-linked .part -> refused, other file untouched (%s) [F-26]",
                      bbf_status_name(st));
            st = bbf_net_download(&rq, hl, 1, NULL, &e);
            qa_expect("NF-03", st != BBF_OK && fcontent(other, "PRECIOUS"), "resume onto a hard-linked .part -> refused, other file untouched (%s) [F-26]",
                      bbf_status_name(st));
        } else qa_blocked("NF-02", "cannot create a hard link");
    }
}

/* ------------------------------------------------------------------ bbf_file */
static void file_cases(const char *dir) {
    bbf_error e;
    bbf_file *f = NULL;
#if defined(_WIN32)
    bbf_file *g = NULL;
#endif
    char p[1100], q[1100];
    int st;
    snprintf(p, sizeof p, "%s/f1.bin", dir);
    st = bbf_file_open(p, BBF_FILE_CREATE_NEW, 0, &f, &e);
    qa_expect("FL-01", st == BBF_E_ARG && !f, "writer without max_bytes refused (%s)", bbf_status_name(st));
    st = bbf_file_open(p, BBF_FILE_CREATE_NEW, 8, &f, &e);
    qa_expect("FL-02", st == BBF_OK && f, "CREATE_NEW on a free path (%s)", bbf_status_name(st));
    if (f) {
        st = bbf_file_write(f, "12345", 5, &e);
        qa_expect("FL-03", st == BBF_OK, "write within bound");
        st = bbf_file_write(f, "6789", 4, &e);
        { uint64_t sz = 0; bbf_file_size(f, &sz);
          qa_expect("FL-04", st == BBF_E_UNSAFE && sz == 5, "write past bound writes nothing -> UNSAFE (%s, size %llu)", bbf_status_name(st), (unsigned long long)sz); }
#if defined(_WIN32)
        st = bbf_file_open(p, BBF_FILE_APPEND, 64, &g, &e);
        qa_expect("FL-05", st == BBF_E_BUSY && !g, "second writer while a writer holds the file -> BUSY (%s)", bbf_status_name(st));
        bbf_file_close(g); g = NULL;
        { wchar_t w[700]; MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 700);
          qa_expect("FL-06", !DeleteFileW(w), "file cannot be deleted while a writer holds it"); }
#endif
        bbf_file_close(f); f = NULL;
    }
    st = bbf_file_open(p, BBF_FILE_CREATE_NEW, 8, &f, &e);
    qa_expect("FL-07", st == BBF_E_CONFLICT && !f, "CREATE_NEW never replaces an existing file (%s)", bbf_status_name(st));
    bbf_file_close(f); f = NULL;
    st = bbf_file_open(p, BBF_FILE_APPEND, 4, &f, &e);
    qa_expect("FL-08", st == BBF_E_UNSAFE && !f, "APPEND to a file already above max_bytes -> UNSAFE (%s)", bbf_status_name(st));
    bbf_file_close(f); f = NULL;
    st = bbf_file_open(dir, BBF_FILE_READ, 0, &f, &e);
    qa_expect("FL-09", st != BBF_OK && !f, "directory refused (%s)", bbf_status_name(st));
    bbf_file_close(f); f = NULL;
    /* links at the final component, all modes */
    snprintf(q, sizeof q, "%s/f1.lnk", dir);
    {
        int made;
#if defined(_WIN32)
        wchar_t wp[700], wq[700];
        MultiByteToWideChar(CP_UTF8, 0, p, -1, wp, 700); MultiByteToWideChar(CP_UTF8, 0, q, -1, wq, 700);
        made = CreateSymbolicLinkW(wq, wp, 0x2) != 0;
#else
        made = symlink(p, q) == 0;
#endif
        if (made) {
            int m, bad = 0;
            for (m = BBF_FILE_READ; m <= BBF_FILE_TRUNCATE; m++) {
                st = bbf_file_open(q, m, 64, &f, &e);
                if (st == BBF_OK) bad++;
                bbf_file_close(f); f = NULL;
            }
            qa_expect("FL-10", bad == 0 && bbf_path_is_link(q) == 1 && fcontent(p, "12345"),
                      "symlink at the final component refused in every mode, target untouched (%d opened)", bad);
        } else qa_blocked("FL-10", "cannot create a file symlink");
    }
    /* hard link (F-26): a writer must never reach another file's data through a second name. Required: TRUNCATE and
     * APPEND on a file whose link count is > 1 are refused before any byte changes; the other name is untouched. */
    {
        char other[1100], hl[1100];
        snprintf(other, sizeof other, "%s/other.txt", dir); snprintf(hl, sizeof hl, "%s/hl.part", dir);
        wfile(other, "PRECIOUS");
        if (mk_hardlink(other, hl)) {
            st = bbf_file_open(hl, BBF_FILE_TRUNCATE, 64, &f, &e);
            if (st == BBF_OK) { bbf_file_write(f, "X", 1, &e); bbf_file_close(f); f = NULL; }
            qa_expect("FL-11", st != BBF_OK && fcontent(other, "PRECIOUS"), "TRUNCATE on a hard link to another file -> refused, other file %s (%s) [F-26]",
                      fcontent(other, "PRECIOUS") ? "unchanged" : "MODIFIED", bbf_status_name(st));
            printf("   fl11_hardlink_writer=%s\n", bbf_status_name(st));
            wfile(other, "PRECIOUS");
            st = bbf_file_open(hl, BBF_FILE_APPEND, 64, &f, &e);
            if (st == BBF_OK) { bbf_file_write(f, "X", 1, &e); bbf_file_close(f); f = NULL; }
            qa_expect("FL-11b", st != BBF_OK && fcontent(other, "PRECIOUS"), "APPEND on a hard link to another file -> refused, other file %s (%s) [F-26]",
                      fcontent(other, "PRECIOUS") ? "unchanged" : "MODIFIED", bbf_status_name(st));
            st = bbf_file_open(hl, BBF_FILE_READ, 0, &f, &e);
            printf("   observation FL-11c: READ through a hard link -> %s (reading is not a finding)\n", bbf_status_name(st));
            bbf_file_close(f); f = NULL;
        } else qa_blocked("FL-11", "cannot create a hard link");
    }
    qa_expect("FL-12", bbf_path_is_link(NULL) < 0 && bbf_path_is_link("") < 0, "bbf_path_is_link NULL/empty -> negative");
    snprintf(q, sizeof q, "%s/nope", dir);
    qa_expect("FL-13", bbf_path_is_link(q) == BBF_E_NOT_FOUND, "bbf_path_is_link missing -> NOT_FOUND");
#if defined(_WIN32)
    st = bbf_file_open("\\\\localhost\\C$\\Windows\\win.ini", BBF_FILE_READ, 0, &f, &e);
    qa_expect("FL-14", st == BBF_E_FORBIDDEN && !f, "UNC path refused (%s)", bbf_status_name(st));
    bbf_file_close(f); f = NULL;
    st = bbf_file_open("\\\\.\\NUL", BBF_FILE_READ, 0, &f, &e);
    qa_expect("FL-15", st != BBF_OK && !f, "device path refused (%s)", bbf_status_name(st));
    bbf_file_close(f); f = NULL;
#endif
}

/* ------------------------------------------------------------------ activation record */
static void put_version(const char *root, const char *v) {
    char a[1100], b[1200], c[1400];
    if (strlen(root) > 900 || strlen(v) > 60) return;
    snprintf(a, sizeof a, "%s/versions", root); qa_mkdir(a);
    snprintf(b, sizeof b, "%s/%s", a, v); qa_mkdir(b);
    snprintf(c, sizeof c, "%s/%s", b, BBF_ACTIVATION_ENTRY); wfile(c, "entry");
}
static void act_cases(const char *dir) {
    bbf_error e;
    char root[700], rec[1100], v[64];
    int st, trial = 0;
    bbf_activation a;
    snprintf(root, sizeof root, "%s/app", dir); qa_mkdir(root);
    put_version(root, "1.0.0"); put_version(root, "1.1.0");
    snprintf(rec, sizeof rec, "%s/activation.json", root);
    st = bbf_activation_select(root, v, sizeof v, &trial, &e);
    qa_expect("AC-01", st == BBF_E_NOT_FOUND && !v[0], "no record -> nothing selected (%s)", bbf_status_name(st));
    st = bbf_activation_init(root, "1.0.0", &e);
    qa_expect("AC-02", st == BBF_OK, "init 1.0.0 (%s)", bbf_status_name(st));
    st = bbf_activation_set_pending(root, "1.1.0", 2, &e);
    qa_expect("AC-03", st == BBF_OK, "pending 1.1.0, 2 attempts (%s)", bbf_status_name(st));
    st = bbf_activation_confirm(root, "1.1.0", &e);
    qa_expect("AC-04", st == BBF_E_STATE, "confirm before any trial start refused (%s)", bbf_status_name(st));
    st = bbf_activation_select(root, v, sizeof v, &trial, &e);
    BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1); bbf_activation_read(root, &a, &e);
    qa_expect("AC-05", st == BBF_OK && !strcmp(v, "1.1.0") && trial == 1 && a.attempts == 1, "first select: trial, attempt counted durably (%s, %s, attempts %d)", bbf_status_name(st), v, a.attempts);
    st = bbf_activation_select(root, v, sizeof v, &trial, &e);
    st = bbf_activation_select(root, v, sizeof v, &trial, &e);
    BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1); bbf_activation_read(root, &a, &e);
    qa_expect("AC-06", st == BBF_OK && !strcmp(v, "1.0.0") && trial == 0 && !a.pending[0] && a.failed_count == 1 && !strcmp(a.failed[0], "1.1.0"),
              "exhausted trial rolled back to current and recorded failed (%s, %s)", bbf_status_name(st), v);
    st = bbf_activation_set_pending(root, "1.1.0", 2, &e);
    qa_expect("AC-07", st == BBF_E_CONFLICT, "failed version never re-staged automatically (%s)", bbf_status_name(st));
    /* malformed records: each must stop selection with FORMAT and leave the file as it was */
    {
        static const struct { const char *id, *why, *body; } bad[] = {
            { "AC-08", "trailing data", "{\"schema\": 1, \"current\": \"1.0.0\"} x" },
            { "AC-09", "unknown key", "{\"schema\": 1, \"current\": \"1.0.0\", \"evil\": 1}" },
            { "AC-10", "escape in string", "{\"schema\": 1, \"current\": \"1.0\\u002e0\"}" },
            { "AC-11", "invalid version", "{\"schema\": 1, \"current\": \"1.0\"}" },
            { "AC-12", "schema 2", "{\"schema\": 2, \"current\": \"1.0.0\"}" },
            { "AC-13", "no current", "{\"schema\": 1, \"pending\": \"1.1.0\"}" },
            { "AC-14", "path traversal in version", "{\"schema\": 1, \"current\": \"../../x\"}" },
            { "AC-15", "duplicate key (later value would win)", "{\"schema\": 1, \"current\": \"1.0.0\", \"current\": \"1.1.0\"}" },
            { "AC-16", "attempts above range", "{\"schema\": 1, \"current\": \"1.0.0\", \"attempts\": 101}" },
            { "AC-15b", "duplicate schema key", "{\"schema\": 1, \"schema\": 1, \"current\": \"1.0.0\"}" },
            { "AC-15c", "duplicate pending key", "{\"schema\": 1, \"current\": \"1.0.0\", \"pending\": \"1.1.0\", \"pending\": \"1.1.0\"}" },
        };
        size_t i;
        for (i = 0; i < sizeof bad / sizeof *bad; i++) {
            wfile(rec, bad[i].body);
            st = bbf_activation_select(root, v, sizeof v, &trial, &e);
            if (i == 7) printf("   ac15_duplicate_key=%s\n", bbf_status_name(st));   /* F-28: AC-15 is REQUIRED like AC-08..16 */
            qa_expect(bad[i].id, st == BBF_E_FORMAT && !v[0] && fcontent(rec, bad[i].body), "%s -> FORMAT, nothing selected, record untouched (%s)",
                      bad[i].why, bbf_status_name(st));
        }
    }
    /* link in versions/<v>: a broken trial is rolled back, never launched */
    {
        char fresh[700], vd[1100], tgt[1100];
        snprintf(fresh, sizeof fresh, "%s/app2", dir); qa_mkdir(fresh);
        put_version(fresh, "2.0.0");
        snprintf(tgt, sizeof tgt, "%s/elsewhere", dir); qa_mkdir(tgt);
        { char ent[1400]; snprintf(ent, sizeof ent, "%s/%s", tgt, BBF_ACTIVATION_ENTRY); wfile(ent, "evil"); }
        snprintf(vd, sizeof vd, "%s/versions/2.1.0", fresh);
        bbf_activation_init(fresh, "2.0.0", &e);
        {
            int made;
#if defined(_WIN32)
            wchar_t a1[700], b1[700];
            MultiByteToWideChar(CP_UTF8, 0, tgt, -1, a1, 700); MultiByteToWideChar(CP_UTF8, 0, vd, -1, b1, 700);
            made = CreateSymbolicLinkW(b1, a1, 0x3) != 0;
#else
            made = symlink(tgt, vd) == 0;
#endif
            if (made) {
                st = bbf_activation_set_pending(fresh, "2.1.0", 2, &e);
                qa_expect("AC-17", st != BBF_OK, "staging a version whose directory is a link refused (%s)", bbf_status_name(st));
            } else qa_blocked("AC-17", "cannot create a directory symlink");
        }
    }
}

/* ------------------------------------------------------------------ F-29: process wait */
#if defined(_WIN32)
#include <tlhelp32.h>
/* a live process this test cannot open for SYNCHRONIZE (protected/minimal system processes), or 0 when none */
static DWORD inaccessible_pid(void) {
    HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe;
    DWORD found = 0;
    if (sn == INVALID_HANDLE_VALUE) return 0;
    pe.dwSize = sizeof pe;
    if (Process32FirstW(sn, &pe)) do {
        HANDLE h;
        if (pe.th32ProcessID == 0) continue;
        h = OpenProcess(SYNCHRONIZE, FALSE, pe.th32ProcessID);
        if (h) { CloseHandle(h); continue; }
        if (GetLastError() == ERROR_ACCESS_DENIED) { found = pe.th32ProcessID; break; }
    } while (Process32NextW(sn, &pe));
    CloseHandle(sn);
    return found;
}
#endif
static void proc_cases(void) {
    int st;
    st = bbf_process_wait_exit(bbf_process_id(), 50);
    qa_expect("PW-01", st == BBF_E_TIMEOUT, "positive control: waiting on this live process times out (%s)", bbf_status_name(st));
    st = bbf_process_wait_exit(0x7FFFFFF0u, 50);
    qa_expect("PW-02", st == BBF_OK, "a process id that does not exist is reported as exited (%s)", bbf_status_name(st));
#if defined(_WIN32)
    {
        DWORD pid = inaccessible_pid();
        if (pid) {
            st = bbf_process_wait_exit((uint32_t)pid, 100);
            qa_expect("PW-03", st != BBF_OK, "live process that cannot be opened (pid %lu, ACCESS_DENIED) is never reported as exited (%s) [F-29]",
                      (unsigned long)pid, bbf_status_name(st));
        } else {
            /* every process was openable (elevated runner): the property is still checked on a live system process */
            st = bbf_process_wait_exit(4u, 100);
            qa_expect("PW-03", st != BBF_OK, "live System process is never reported as exited (%s) [F-29; ACCESS_DENIED path not reachable on this runner]",
                      bbf_status_name(st));
            printf("   note: PW-03 no ACCESS_DENIED process found; F-29 denied path covered by SRC-02\n");
        }
    }
#else
    st = bbf_process_wait_exit(1u, 50);
    qa_expect("PW-03", st != BBF_OK, "live pid 1 (EPERM for non-root) is never reported as exited (%s) [F-29]", bbf_status_name(st));
#endif
}

/* ------------------------------------------------------------------ static source checks (F-25, F-29) + observations */
/* counts occurrences of call( in src whose statement starts with the call (result ignored); comment lines skipped */
static int unchecked_calls(const char *src, const char *call, int *total) {
    const char *p = src;
    int bad = 0;
    size_t n = strlen(call);
    *total = 0;
    while ((p = strstr(p, call)) != NULL) {
        const char *ls = p, *q;
        int only_ws = 1, comment = 0;
        if (p[n] != '(') { p += n; continue; }
        while (ls > src && ls[-1] != '\n') ls--;
        for (q = ls; q < p; q++) {
            if (*q == ' ' || *q == '\t') continue;
            if (*q == '*' || (*q == '/' && (q[1] == '*' || q[1] == '/'))) comment = 1;
            only_ws = 0;
            break;
        }
        if (!comment) {
            (*total)++;
            if (only_ws || !strncmp(ls + strspn(ls, " \t"), "(void)", 6)) bad++;
        }
        p += n;
    }
    return bad;
}
static void src_cases(void) {
#if defined(QA_SOURCE_DIR)
    char path[1200];
    size_t len = 0;
    char *w, *nc, *fc, *ac;
    snprintf(path, sizeof path, "%s/src/platform/bbf_net_winhttp.c", QA_SOURCE_DIR);
    w = qa_read(path, &len);
    if (!w) { qa_fail("SRC-01", "cannot read %s", path); }
    else {
        static const char *const calls[] = { "WinHttpSetOption", "WinHttpAddRequestHeaders", "WinHttpSetTimeouts" };
        int i, bad = 0, tot = 0, t1;
        char what[256] = "";
        for (i = 0; i < 3; i++) {
            int b = unchecked_calls(w, calls[i], &t1);
            size_t wl = strlen(what);
            bad += b; tot += t1;
            if (snprintf(what + wl, sizeof what - wl, "%s%s %d/%d", i ? ", " : "", calls[i], b, t1) >= (int)(sizeof what - wl))
                what[sizeof what - 1] = 0;
        }
        qa_expect("SRC-01", tot > 0 && bad == 0, "static: every security-relevant WinHTTP call result is checked (unchecked: %s) [F-25]", what);
        printf("   observation F-30 (recommendation): certificate revocation checking %s in bbf_net_winhttp.c\n",
               strstr(w, "WINHTTP_ENABLE_SSL_REVOCATION") ? "ENABLED" : "not enabled");
        free(w);
    }
    snprintf(path, sizeof path, "%s/src/platform/bbf_activation.c", QA_SOURCE_DIR);
    ac = qa_read(path, &len);
    if (!ac) qa_fail("SRC-02", "cannot read %s", path);
    else {
        const char *f = strstr(ac, "bbf_process_wait_exit(uint32_t");
        const char *o = f ? strstr(f, "OpenProcess(") : NULL;
        const char *end = o ? strstr(o, "WaitForSingleObject") : NULL;
        int distinguishes = 0;
        if (o && end) {
            const char *k = strstr(o, "ERROR_INVALID_PARAMETER");
            distinguishes = k && k < end;
        }
        qa_expect("SRC-02", o && end && distinguishes,
                  "static: OpenProcess failure is only 'exited' for ERROR_INVALID_PARAMETER (other errors never mean exited) [F-29]");
        free(ac);
    }
    snprintf(path, sizeof path, "%s/src/platform/bbf_net.c", QA_SOURCE_DIR);
    nc = qa_read(path, &len);
    if (nc) {
        const char *t = NULL, *q = nc;   /* the definition is the last occurrence (the first is the prototype) */
        while ((q = strstr(q, "static int tr_download(void *user")) != NULL) { t = q; q++; }
        const char *m = t ? strstr(t, "rq.max_bytes =") : NULL;
        char line[160] = "not found";
        if (m) { size_t k = strcspn(m, ";\n"); if (k > sizeof line - 1) k = sizeof line - 1; memcpy(line, m, k); line[k] = 0; }
        printf("   observation F-31 (recommendation): generic transport adapter ceiling: %s\n", line);
        free(nc);
    }
    snprintf(path, sizeof path, "%s/src/platform/bbf_file.c", QA_SOURCE_DIR);
    fc = qa_read(path, &len);
    if (fc) {
        printf("   observation F-32 (recommendation, P2): post-open handle locality check %s in bbf_file.c\n",
               (strstr(fc, "GetFinalPathNameByHandle") || strstr(fc, "GetVolumeInformationByHandle")) ? "present" : "absent");
        free(fc);
    }
#else
    qa_fail("SRC-01", "QA_SOURCE_DIR not defined");
#endif
}

int main(int argc, char **argv) {
    char dir[512];
    qa_thread_t t;
    bbf_error e;
    (void)argc; (void)argv;
    qa_begin("cr002");
    bbf_platform_init(&e);
    if (qa_tmpdir(dir, sizeof dir, "cr002") != 0) { qa_fail("CR-00", "temp dir"); return qa_end(); }
    {
        bbf_trust_gate g;
        int st;
        memset(&g, 0xA5, sizeof g);
        st = bbf_pkg_trust_gate(NULL, &g, &e);
        qa_expect("TG-01", st == BBF_E_ARG && g.verify_native_entry == NULL && g.package_state == NULL && g.user == NULL,
                  "trust gate over no package manager -> ARG and a zeroed gate (%s)", bbf_status_name(st));
    }
    file_cases(dir);
    act_cases(dir);
    proc_cases();
    src_cases();
    if (!srv_start()) { qa_fail("NET-00", "loopback fixture server"); return qa_end(); }
    t = qa_thread_start(srv_main, NULL);
    net_cases(dir);
    bbf_net_authorize(0, "E-QA done");
    srv_stop(t);
    return qa_end();
}
#else
int main(void) {
    qa_begin("cr002");
    qa_unavailable("CR002-ALL", "contract v1.2.0 (bbf_net.h) not in this tree");
    return qa_end();
}
#endif
