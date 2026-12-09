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
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_crypto.h"
#if defined(_WIN32)
typedef SOCKET qsock;
#define QS_BAD INVALID_SOCKET
#define qclose closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <signal.h>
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
    else if (!strcmp(path, "/huge-cl")) { sputs(c, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 3000000000\r\n\r\n0123456789"); }
    else if (!strcmp(path, "/ten")) { hdr(c, "200 OK", "", 10); sputs(c, "0123456789"); }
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
typedef struct { int delay_ms; volatile int *flag; int revoke; } later_t;   /* revoke: 1 revoke, 2 grant */
static void later_main(void *p) {
    later_t *l = (later_t *)p;
    qa_sleep_ms(l->delay_ms);
    if (l->revoke == 1) bbf_net_authorize(0, "E-QA: revoke during request");
    else if (l->revoke == 2) bbf_net_authorize(1, "E-QA: grant during request");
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

/* ================================================================== CR-002 r2 acceptance (2026-12-08, E-QA)
 * Shared interfaces added in r2 and the F-27/F-31 refinements. Built only against a tree with the r2 symbols
 * (BBF_NET_GET_MAX marks r2); a v1.2.0 tree without them is the rejected r1 and FAILs R2-00. */
#if defined(BBF_NET_GET_MAX)
typedef struct { volatile int gate, started, ran; } jc_arg;
static int jc_until_cancel(bbf_job *j, void *a) { jc_arg *x = (jc_arg *)a; x->started = 1; x->ran = 1; while (!bbf_job_cancelled(j)) qa_sleep_ms(2); return BBF_CANCELLED; }
static int jc_mark(bbf_job *j, void *a) { jc_arg *x = (jc_arg *)a; (void)j; x->ran = 1; return BBF_OK; }
static int jc_noop(bbf_job *j, void *a) { (void)j; (void)a; return BBF_OK; }
static uint64_t jc_id(bbf_jobs *js, const char *title) {
    bbf_job_info inf[64];
    int n, i;
    memset(inf, 0, sizeof inf);
    inf[0].abi = 1; inf[0].size = (uint32_t)sizeof inf[0];
    n = bbf_jobs_list(js, inf, 64);
    for (i = 0; i < n && i < 64; i++) if (!strcmp(inf[i].title, title)) return inf[i].id;
    return 0;
}
typedef struct { bbf_jobs *js; volatile int stop; volatile int bad; volatile int calls; } jc_race;
static void jc_race_main(void *p) {
    jc_race *r = (jc_race *)p;
    uint64_t id = 1;
    while (!r->stop) {
        int st = bbf_jobs_cancel_id(r->js, id);
        if (st != BBF_OK && st != BBF_E_STATE && st != BBF_E_NOT_FOUND) r->bad++;
        r->calls++;
        id = id % 600 + 1;
    }
}
static void req6_cases(void) {
    bbf_error e;
    bbf_jobs_config cfg;
    bbf_jobs *js;
    jc_arg a, b;
    bbf_job *j1, *j2;
    uint64_t id1, id2;
    int st;
    memset(&cfg, 0, sizeof cfg); cfg.abi = 1; cfg.size = (uint32_t)sizeof cfg; cfg.workers = 1; cfg.max_queued = 0;
    qa_expect("JC-01", bbf_jobs_cancel_id(NULL, 1) == BBF_E_ARG, "NULL pool -> ARG (REQ-6)");
    js = bbf_jobs_new(&cfg, &e);
    if (!js) { qa_fail("JC-02", "bbf_jobs_new failed (%s)", bbf_status_name(e.code)); return; }
    qa_expect("JC-02", bbf_jobs_cancel_id(js, 0) == BBF_E_ARG && bbf_jobs_cancel_id(js, 0xFFFFFFFFFFFFull) == BBF_E_NOT_FOUND,
              "id 0 -> ARG; unknown id -> NOT_FOUND");
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
    j1 = bbf_job_submit(js, "qa", "jc-run", jc_until_cancel, &a, &e);
    while (j1 && !a.started) qa_sleep_ms(1);
    j2 = bbf_job_submit(js, "qa", "jc-queued", jc_mark, &b, &e);     /* one worker: stays queued behind j1 */
    id1 = jc_id(js, "jc-run"); id2 = jc_id(js, "jc-queued");
    st = bbf_jobs_cancel_id(js, id2);
    qa_expect("JC-03", j2 && id2 && st == BBF_OK && bbf_jobs_cancel_id(js, id2) == BBF_OK, "queued job: cancel requested, repeat is idempotent (%s)", bbf_status_name(st));
    {
        double t0 = qa_wall();
        st = bbf_jobs_cancel_id(js, id1);
        qa_expect("JC-04", j1 && id1 && st == BBF_OK && qa_wall() - t0 < 0.05, "running job: request only, never blocks (%s)", bbf_status_name(st));
    }
    qa_expect("JC-05", j1 && bbf_job_wait(j1, 5000) == 1 && bbf_job_result(j1) == BBF_CANCELLED, "running job ends CANCELLED");
    qa_expect("JC-06", j2 && bbf_job_wait(j2, 5000) == 1 && bbf_job_result(j2) == BBF_CANCELLED && b.ran == 0,
              "cancelled queued job never runs its function (ran %d)", b.ran);
    st = bbf_jobs_cancel_id(js, id1);
    qa_expect("JC-07", st == BBF_E_STATE, "terminal job still held -> STATE, nothing changed (%s)", bbf_status_name(st));
    bbf_job_release(j1); bbf_job_release(j2);
    st = bbf_jobs_cancel_id(js, id2);
    qa_expect("JC-08", st == BBF_E_STATE || st == BBF_E_NOT_FOUND, "terminal job after release -> STATE (history) or NOT_FOUND, never OK (%s)", bbf_status_name(st));
    {   /* lifetime: cancel_id against ids that are being submitted, finished and released concurrently */
        jc_race r;
        qa_thread_t t;
        int i, sub = 0, c0, during, started;
        double t_end;
        memset(&r, 0, sizeof r); r.js = js;
        t = qa_thread_start(jc_race_main, &r);
        /* JC-09 determinism (2026-12-09): the canceller must be RUNNING before the submissions start, and the race
         * window must actually contain cancel_id calls. Previously the 500 submissions could finish before the OS ever
         * scheduled the canceller (stubs run 48172088925: 0 calls), which proved nothing. Now: wait until it has made
         * a call, then submit at least 500 jobs and keep submitting until it has made >= 1000 calls DURING the
         * submissions (bounded: 20000 submits / 20 s). Assertions unchanged except the overlap is now required. */
        t_end = qa_wall() + 5.0;
        while (r.calls == 0 && qa_wall() < t_end) qa_sleep_ms(1);
        started = r.calls > 0;
        c0 = r.calls;
        t_end = qa_wall() + 20.0;
        for (i = 0; i < 20000 && (i < 500 || (r.calls - c0 < 1000 && qa_wall() < t_end)); i++) {
            bbf_job *j = bbf_job_submit(js, "qa", "jc-race", jc_noop, NULL, &e);
            if (j) { sub++; if (i % 3 == 0) bbf_job_wait(j, 2000); bbf_job_release(j); }
            else qa_sleep_ms(1);
        }
        during = r.calls - c0;
        r.stop = 1;
        qa_thread_join(t);
        qa_expect("JC-09", started && r.bad == 0 && sub >= 500 && during > 0,
                  "cancel_id raced with submit/finish/release: %d calls (%d during %d submits), only OK/STATE/NOT_FOUND (bad %d)",
                  r.calls, during, sub, r.bad);
    }
    bbf_jobs_free(js);
}

/* REQ-7: bbf_path_check_local is exactly bbf_path_is_local plus a reason */
static void req7_cases(const char *dir) {
    static const char *const corpus[] = {
        "\\\\server\\share\\x.bin", "//server/share/x.bin", "\\\\?\\UNC\\server\\share\\x", "\\\\.\\NUL", "\\\\?\\GLOBALROOT\\Device\\X",
        "\\??\\C:\\x", "\\\\.\\pipe\\x", "\\Device\\HarddiskVolume1\\x", "", "C:", "Z:\\definitely\\absent\\x", "relative/dir/file.txt",
        "\xff\xfe-not-utf8", "\\\\?\\C:\\Windows\\win.ini", "/tmp/qa-local", "C:\\Windows\\..\\Windows\\win.ini", NULL };
    char local[1100];
    int i, mism = 0, badreason = 0, n = 0;
    char where[512] = "";
    bbf_error e1, e2;
    for (i = 0; corpus[i]; i++) {
        int r = -1, a = bbf_path_is_local(corpus[i], &e1), b = bbf_path_check_local(corpus[i], &r, &e2);
        n++;
        if (a != b) { mism++; if (strlen(where) < 400) { size_t wl = strlen(where); if (snprintf(where + wl, sizeof where - wl, " [%d:%s/%s]", i, bbf_status_name(a), bbf_status_name(b)) < 0) where[0] = 0; } }
        if ((b == BBF_OK) != (r == BBF_PATH_LOCAL) || r < 0 || r > 7) badreason++;
    }
    snprintf(local, sizeof local, "%s/req7-local.txt", dir);
    wfile(local, "x");
    {
        int r = -1, a = bbf_path_is_local(local, &e1), b = bbf_path_check_local(local, &r, &e2);
        n++;
        if (a != b) mism++;
        if ((b == BBF_OK) != (r == BBF_PATH_LOCAL)) badreason++;
        qa_expect("PR-02", b == BBF_OK && r == BBF_PATH_LOCAL && bbf_path_check_local(local, NULL, &e2) == BBF_OK,
                  "local file -> OK + LOCAL; NULL reason pointer accepted (%s, %s)", bbf_status_name(b), bbf_path_reason_name(r));
    }
    qa_expect("PR-01", mism == 0 && badreason == 0, "%d paths: check_local status == path_is_local status, reason LOCAL iff OK (mismatch %d%s, bad reason %d)",
              n, mism, where, badreason);
    {
        int r = -1, b = bbf_path_check_local("\\\\server\\share\\x.bin", &r, &e2);
        qa_expect("PR-03", b != BBF_OK && r == BBF_PATH_NETWORK, "UNC -> NETWORK (%s, %s)", bbf_status_name(b), bbf_path_reason_name(r));
        b = bbf_path_check_local("", &r, &e2);
        qa_expect("PR-04", b != BBF_OK && r == BBF_PATH_INVALID, "empty -> INVALID (%s, %s)", bbf_status_name(b), bbf_path_reason_name(r));
#if defined(_WIN32)
        b = bbf_path_check_local("\\\\.\\NUL", &r, &e2);
        qa_expect("PR-05", b != BBF_OK && r == BBF_PATH_DEVICE, "\\\\.\\NUL -> DEVICE (%s, %s)", bbf_status_name(b), bbf_path_reason_name(r));
#endif
    }
    {
        int k, ok = 1;
        for (k = 0; k <= 7; k++) { const char *nm = bbf_path_reason_name(k); if (!nm || !*nm) ok = 0; }
        qa_expect("PR-06", ok && !strcmp(bbf_path_reason_name(BBF_PATH_LOCAL), "LOCAL"), "reason names 0..7 are non-empty; LOCAL for 0");
    }
    printf("   note: ONLINE_ONLY / CLOUD_PROVIDER reasons NOT RUN (need a real cloud provider placeholder)\n");
}

/* CR-C-05: long Unicode paths, sharing violations, atomic writes and hard links, CR-001 restrictions preserved */
static QA_UNUSED int count_tmp_siblings(const char *dir, const char *base) {
    int n = 0;
#if defined(_WIN32)
    wchar_t pat[2200];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    char p8[2100];
    snprintf(p8, sizeof p8, "%s\\*", dir);
    if (!MultiByteToWideChar(CP_UTF8, 0, p8, -1, pat, 2200)) return -1;
    {   /* long directory: \\?\ form */
        wchar_t full[2300];
        DWORD k = GetFullPathNameW(pat, 2300, full, NULL);
        if (k > 0 && k < 2290 && wcsncmp(full, L"\\\\?\\", 4)) { wchar_t t[2300]; wcscpy(t, L"\\\\?\\"); wcscat(t, full); h = FindFirstFileW(t, &fd); }
        else h = FindFirstFileW(pat, &fd);
    }
    if (h == INVALID_HANDLE_VALUE) return -1;
    do {
        char nm[1100];
        size_t bl = strlen(base), nl;
        WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, nm, sizeof nm, NULL, NULL);
        nl = strlen(nm);
        if (nl >= bl + 4 && !strncmp(nm, base, bl) && !strcmp(nm + nl - 4, ".tmp")) n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    (void)dir; (void)base;
#endif
    return n;
}
static void crc05_cases(const char *dir) {
    char deep[2100], f1[2200], f2[2200];
    int st, k;
    size_t units = 0;
    /* > MAX_PATH: Persian components with spaces */
    snprintf(deep, sizeof deep, "%s/lp", dir);
    for (k = 0; k < 8; k++) {
        size_t l = strlen(deep);
        if (snprintf(deep + l, sizeof deep - l, "/پوشه طولانی برای آزمون مسیر %d", k) >= (int)(sizeof deep - l)) break;
    }
    snprintf(f1, sizeof f1, "%s/فایل نهایی.bin", deep);
#if defined(_WIN32)
    { wchar_t w[2300]; int m = MultiByteToWideChar(CP_UTF8, 0, f1, -1, w, 2300); units = m > 0 ? (size_t)m - 1 : 0; }
#else
    units = strlen(f1);
#endif
    st = bbf_mkdirs(deep);
    qa_expect("LP-01", units > 260 && st == BBF_OK && bbf_exists(deep) == 1, "mkdirs beyond MAX_PATH (%u UTF-16 units) (%s)", (unsigned)units, bbf_status_name(st));
    st = bbf_write_file_atomic(f1, "long-path-payload", 17);
    {
        char *d = NULL; size_t l = 0; int r2 = bbf_read_file(f1, &d, &l);
        qa_expect("LP-02", st == BBF_OK && r2 == BBF_OK && l == 17 && d && !memcmp(d, "long-path-payload", 17), "atomic write + read beyond MAX_PATH (%s, %s)",
                  bbf_status_name(st), bbf_status_name(r2));
        bbf_free(d);
    }
    {
        char hx[65]; uint64_t by = 0;
        st = bbf_sha256_file(f1, hx, &by);
        qa_expect("LP-03", st == BBF_OK && by == 17, "sha256_file beyond MAX_PATH (%s, %llu bytes)", bbf_status_name(st), (unsigned long long)by);
    }
    {
        bbf_file *f = NULL; bbf_error e; uint64_t sz = 0;
        snprintf(f2, sizeof f2, "%s/stream.part", deep);
        st = bbf_file_open(f2, BBF_FILE_CREATE_NEW, 64, &f, &e);
        if (st == BBF_OK) { bbf_file_write(f, "abc", 3, &e); bbf_file_size(f, &sz); bbf_file_close(f); }
        qa_expect("LP-04", st == BBF_OK && sz == 3, "bbf_file CREATE_NEW/write beyond MAX_PATH (%s)", bbf_status_name(st));
        st = bbf_path_is_local(f2, &e);
        qa_expect("LP-05", st == BBF_OK, "bbf_path_is_local walks a long local path (%s)", bbf_status_name(st));
    }
    {
        char f3[2300];
        snprintf(f3, sizeof f3, "%s/renamed.bin", deep);
        st = bbf_rename(f2, f3);
        qa_expect("LP-06", st == BBF_OK && bbf_exists(f3) == 1 && bbf_exists(f2) != 1 && bbf_remove(f3) == BBF_OK && bbf_exists(f3) != 1,
                  "rename + remove beyond MAX_PATH (%s)", bbf_status_name(st));
    }
    {   /* the long form names the same object as the short form: ".." normalised before the \\?\ prefix */
        char viadots[2300]; char *d = NULL; size_t l = 0;
        if (snprintf(viadots, sizeof viadots, "%s/../%s/فایل نهایی.bin", deep, strrchr(deep, '/') + 1) >= (int)sizeof viadots) st = BBF_E_ARG;
        else st = bbf_read_file(viadots, &d, &l);
        qa_expect("LP-07", st == BBF_OK && l == 17, "'..' in a long path is normalised to the same file (%s)", bbf_status_name(st));
        bbf_free(d);
    }
#if defined(_WIN32)
    {   /* CR-001 restrictions preserved for long forms */
        char unc[2300]; bbf_error e; bbf_file *f = NULL; int a, b2, r = -1;
        snprintf(unc, sizeof unc, "\\\\localhost\\C$%s", deep + 2);
        for (k = (int)strlen(unc); k < 400 && k < (int)sizeof unc - 1; k++) unc[k] = 'u';
        unc[k] = 0;
        for (k = 2; unc[k]; k++) if (unc[k] == '/') unc[k] = '\\';
        a = bbf_path_is_local(unc, &e);
        b2 = bbf_file_open(unc, BBF_FILE_READ, 0, &f, &e); bbf_file_close(f); f = NULL;
        bbf_path_check_local(unc, &r, &e);
        qa_expect("LP-08", a == BBF_E_FORBIDDEN && b2 != BBF_OK && r == BBF_PATH_NETWORK, "long UNC path still refused, never prefixed into a local form (%s, %s, %s)",
                  bbf_status_name(a), bbf_status_name(b2), bbf_path_reason_name(r));
        snprintf(unc, sizeof unc, "\\\\?\\UNC\\localhost\\C$\\%0300d", 0);
        a = bbf_path_is_local(unc, &e);
        qa_expect("LP-09", a != BBF_OK, "long \\\\?\\UNC\\ path refused (%s)", bbf_status_name(a));
    }
    {   /* sharing violation -> BUSY */
        wchar_t w[2300]; HANDLE h; char hx[65]; char *d = NULL; size_t l = 0; bbf_file *f = NULL; bbf_error e; int r1, r2, r3;
        char lk[2300];
        snprintf(lk, sizeof lk, "%s/locked.bin", deep);
        bbf_write_file_atomic(lk, "locked", 6);
        { wchar_t t[2300]; MultiByteToWideChar(CP_UTF8, 0, lk, -1, t, 2300); { DWORD q = GetFullPathNameW(t, 2290, w, NULL); (void)q; }
          { wchar_t pre[2300]; wcscpy(pre, L"\\\\?\\"); wcscat(pre, w); wcscpy(w, pre); } }
        h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            r1 = bbf_read_file(lk, &d, &l); bbf_free(d);
            r2 = bbf_sha256_file(lk, hx, NULL);
            r3 = bbf_file_open(lk, BBF_FILE_READ, 0, &f, &e); bbf_file_close(f);
            CloseHandle(h);
            qa_expect("SV-01", r1 == BBF_E_BUSY && r2 == BBF_E_BUSY && r3 == BBF_E_BUSY, "sharing violation -> BUSY for read_file, sha256_file, bbf_file (%s, %s, %s)",
                      bbf_status_name(r1), bbf_status_name(r2), bbf_status_name(r3));
        } else qa_fail("SV-01", "cannot hold an exclusive handle on the long path (%lu)", (unsigned long)GetLastError());
    }
#endif
    {   /* atomic write never writes through a hard link at the destination; no temp file left */
        char other[2300], dst[2300], oldtmp[2300];
        snprintf(other, sizeof other, "%s/aw-other.txt", dir); snprintf(dst, sizeof dst, "%s/aw-dst.txt", dir);
        if (snprintf(oldtmp, sizeof oldtmp, "%s.tmp", dst) >= (int)sizeof oldtmp) oldtmp[0] = 0;
        wfile(other, "PRECIOUS");
        wfile(oldtmp, "PLANTED");
        if (mk_hardlink(other, dst)) {
            st = bbf_write_file_atomic(dst, "NEW", 3);
            qa_expect("AW-01", st == BBF_OK && fcontent(other, "PRECIOUS") && fcontent(dst, "NEW"), "atomic write onto a hard-linked destination replaces the name, other file untouched (%s)",
                      bbf_status_name(st));
            qa_expect("AW-02", fcontent(oldtmp, "PLANTED"), "a pre-placed '<path>.tmp' is never opened or truncated");
#if defined(_WIN32)
            {
                int left = count_tmp_siblings(dir, "aw-dst.txt");
                qa_expect("AW-03", left == 1, "only the planted '<path>.tmp' remains; the writer left no temporary file (%d *.tmp)", left);
            }
#endif
        } else qa_blocked("AW-01", "cannot create a hard link");
        printf("   observation F-34: bbf_write_file_atomic temporary name is '<path>.<pid>-<n>.tmp'; bbf_platform.h still documents '<path>.tmp'\n");
    }
    bbf_rmtree(deep);
}

/* F-27 refinements, F-31 limits and exact-size streaming */
static void r2_net_cases(const char *dir) {
    bbf_error e;
    char *d = NULL, part[1100];
    size_t l = 0;
    int st;
    qa_thread_t t;
    bbf_net_authorize(1, "E-QA r2");
    {   /* revoke + immediate re-grant: the old request must not be revived by the new grant */
        later_t lt = { 250, NULL, 1 };
        int ok0 = srv.hits_ok;
        t = qa_thread_start(later_main, &lt);
        qa_sleep_ms(300);
        bbf_net_authorize(1, "E-QA re-grant");
        st = get("/redir-slow", 64, 5, NULL, &d, &l, &e);   /* started after the re-grant: must succeed */
        qa_thread_join(t);
        qa_expect("NA-13", st == BBF_OK && srv.hits_ok == ok0 + 1, "a request started under a new grant succeeds (%s)", bbf_status_name(st));
        bbf_free(d); d = NULL;
    }
    {   /* revoked at 250 ms and re-granted at 400 ms, before the 302 arrives at 700 ms: the old request stays dead */
        later_t lr = { 250, NULL, 1 }, lg = { 400, NULL, 2 };
        qa_thread_t t2;
        int ok0 = srv.hits_ok;
        bbf_net_authorize(1, "E-QA");
        t = qa_thread_start(later_main, &lr);
        t2 = qa_thread_start(later_main, &lg);
        st = get("/redir-slow", 64, 5, NULL, &d, &l, &e);
        qa_thread_join(t); qa_thread_join(t2);
        qa_expect("NA-14", st == BBF_E_FORBIDDEN && srv.hits_ok == ok0 && d == NULL,
                  "revoke then re-grant during a request: the new grant never revives it, no redirect hop (%s, hop %s)", bbf_status_name(st),
                  srv.hits_ok > ok0 ? "OPENED" : "not opened");
        bbf_free(d); d = NULL;
        bbf_net_authorize(1, "E-QA");
    }
    {   /* re-authorizing while authorized keeps the grant: no spurious abort */
        bbf_net_request rq; later_t lt = { 300, NULL, 2 };
        BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/slow"); rq.max_bytes = 1 << 20;
        snprintf(part, sizeof part, "%s/regrant.part", dir);
        t = qa_thread_start(later_main, &lt);
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        qa_thread_join(t);
        qa_expect("NA-15", st == BBF_OK && fsize(part) == 65536, "grant while authorized does not abort a running download (%s, %lld bytes)",
                  bbf_status_name(st), (long long)fsize(part));
    }
    {   /* handle lifetime: revoke / cancel at many points of a request; only defined outcomes, no crash */
        int i, bad = 0;
        for (i = 0; i < 24; i++) {
            volatile int cancel = 0;
            later_t lt;
            bbf_net_request rq;
            bbf_net_authorize(1, "E-QA stress");
            lt.delay_ms = (i * 7) % 90; lt.flag = (i & 1) ? &cancel : NULL; lt.revoke = !(i & 1);
            BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U((i % 3) ? "/slow" : "/redir-slow"); rq.max_bytes = 1 << 20; rq.cancel = &cancel;
            rq.total_timeout_ms = 10000;
            t = qa_thread_start(later_main, &lt);
            st = bbf_net_get(&rq, NULL, &d, &l, &e);
            qa_thread_join(t);
            if (!(st == BBF_OK || st == BBF_E_FORBIDDEN || st == BBF_CANCELLED) || (st != BBF_OK && d)) bad++;
            bbf_free(d); d = NULL;
        }
        bbf_net_authorize(1, "E-QA");
        qa_expect("NA-16", bad == 0, "24 revoke/cancel points across connect, redirect and body: only OK/FORBIDDEN/CANCELLED, nothing returned on refusal (bad %d)", bad);
    }
    /* F-31 */
    {
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/ok"); rq.max_bytes = (uint64_t)BBF_NET_GET_MAX + 1;
        st = bbf_net_get(&rq, NULL, &d, &l, &e);
        qa_expect("NB-08", st == BBF_E_ARG && d == NULL, "bbf_net_get above BBF_NET_GET_MAX (16 MiB) refused (%s)", bbf_status_name(st));
        bbf_free(d); d = NULL;
        rq.max_bytes = BBF_NET_GET_MAX;
        st = bbf_net_get(&rq, NULL, &d, &l, &e);
        qa_expect("NB-09", st == BBF_OK && l == 5 && BBF_NET_GET_MAX == 16u * 1024u * 1024u, "exactly 16 MiB bound accepted (%s)", bbf_status_name(st));
        bbf_free(d); d = NULL;
    }
    {
        const bbf_transport *tr = bbf_net_transport();
        snprintf(part, sizeof part, "%s/huge.part", dir);
        st = tr && tr->download ? tr->download(tr->user, U("/huge-cl"), part, 0, NULL, NULL, NULL, &e) : BBF_E_INTERNAL;
        qa_expect("NB-10", st == BBF_E_UNSAFE && fsize(part) <= 0 && BBF_NET_ADAPTER_DOWNLOAD_MAX == (uint64_t)2 * 1024 * 1024 * 1024,
                  "generic adapter refuses a 3 GB Content-Length before the body (2 GiB ceiling) (%s, %lld bytes)", bbf_status_name(st), (long long)fsize(part));
    }
    {   /* exact-size streaming path used by D (manifest archive_bytes) */
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/ten"); rq.max_bytes = 10;
        snprintf(part, sizeof part, "%s/exact.part", dir);
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        qa_expect("NB-11", st == BBF_OK && fcontent(part, "0123456789"), "exact bound (10) streams the whole body (%s)", bbf_status_name(st));
        rq.max_bytes = 9;
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        qa_expect("NB-12", st == BBF_E_UNSAFE && fsize(part) <= 9, "bound one byte short -> UNSAFE before the body (%s, %lld bytes)", bbf_status_name(st), (long long)fsize(part));
    }
    {   /* F-24 ordering on downloads (observation): is an existing partial file touched before a header is refused? */
        bbf_net_request rq; BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1); rq.url = U("/ok"); rq.max_bytes = 64; rq.accept = "bad\r\nX: 1";
        snprintf(part, sizeof part, "%s/keep.part", dir);
        wfile(part, "PARTIAL");
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        printf("   observation NH-09 (P3): download with a refused header -> %s; existing partial file %s\n", bbf_status_name(st),
               fcontent(part, "PARTIAL") ? "kept" : "TRUNCATED before the refusal");
    }
}
#endif

int main(int argc, char **argv) {
    char dir[512];
    qa_thread_t t;
    bbf_error e;
    (void)argc; (void)argv;
    qa_begin("cr002");
#if !defined(_WIN32)
    signal(SIGPIPE, SIG_IGN);   /* the fixture writes to peers that hang up on purpose (QA fix: Linux runs died on SIGPIPE) */
#endif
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
#if defined(BBF_NET_GET_MAX)
    req6_cases();
    req7_cases(dir);
    crc05_cases(dir);
#else
    qa_fail("R2-00", "contract v1.2.0 r2 symbols (BBF_NET_GET_MAX ...) absent: this is the rejected r1 tree");
#endif
    if (!srv_start()) { qa_fail("NET-00", "loopback fixture server"); return qa_end(); }
    t = qa_thread_start(srv_main, NULL);
    net_cases(dir);
#if defined(BBF_NET_GET_MAX)
    r2_net_cases(dir);
#endif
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
