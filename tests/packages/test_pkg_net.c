/* Packages over the SHARED transport (contract v1.2.0, PH02-CR-002 D-01): no fixture transport is injected here, so
 * every request goes through bbf_net_get / bbf_net_download (A's policy layer; loopback http only, the POSIX backend or
 * WinHTTP). A tiny loopback HTTP server serves a fixture repository. Fixture-signed (test keys); NOT production
 * acceptance (no TLS, no GitHub, no production trust). Owner: D-PACKAGES. */
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "pkg_fixture.h"
#include "bbf_check.h"
#include "bbf/bbf_net.h"
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <winsock2.h>
typedef SOCKET sock_t;
#define CLOSESOCK closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <signal.h>
typedef int sock_t;
#define INVALID_SOCKET (-1)
#define CLOSESOCK close
#endif

static char g_dir[700];
static sock_t g_ls = INVALID_SOCKET;
static unsigned g_port;
static volatile int g_stop;
static volatile int g_mode;      /* 0 serve; 1 archives +64 bytes (oversized body); 2 archives truncated, no length */
static volatile int g_requests;

static void send_all(sock_t c, const char *p, size_t n) {
    while (n) {
        int w = (int)send(c, p, (int)(n > 65536 ? 65536 : n), 0);
        if (w <= 0) return;
        p += w;
        n -= (size_t)w;
    }
}

static void serve(sock_t c) {
    char req[4096], path[1024], file[1800], hdr[256];
    int n = (int)recv(c, req, sizeof req - 1, 0), is_zip;
    char *d = NULL, *sp;
    size_t len = 0;
    if (n <= 0) { CLOSESOCK(c); return; }
    req[n] = 0;
    g_requests++;
    if (strncmp(req, "GET /", 5)) { CLOSESOCK(c); return; }
    bbf_strlcpy(path, req + 4, sizeof path);
    if ((sp = strchr(path, ' ')) != NULL) *sp = 0;
    if (strstr(path, "..")) { send_all(c, "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", 63); CLOSESOCK(c); return; }
    snprintf(file, sizeof file, "%s%s", g_dir, path);
    d = fx_read(file, &len);
    if (!d) { send_all(c, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", 63); CLOSESOCK(c); return; }
    is_zip = strlen(path) > 4 && !strcmp(path + strlen(path) - 4, ".zip");
    if (is_zip && g_mode == 1) {
        char *big = (char *)bbf_alloc(len + 64);
        if (big) { memcpy(big, d, len); memset(big + len, 'X', 64); bbf_free(d); d = big; len += 64; }
        snprintf(hdr, sizeof hdr, "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n");   /* no length: the bound must cut it */
        send_all(c, hdr, strlen(hdr));
        send_all(c, d, len);
        bbf_free(d);
        CLOSESOCK(c);
        return;
    }
    if (is_zip && g_mode == 2) {
        snprintf(hdr, sizeof hdr, "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n");
        send_all(c, hdr, strlen(hdr));
        send_all(c, d, len / 2);                                                      /* short body, connection closed */
        bbf_free(d);
        CLOSESOCK(c);
        return;
    }
    snprintf(hdr, sizeof hdr, "HTTP/1.1 200 OK\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n", (unsigned long)len);
    send_all(c, hdr, strlen(hdr));
    send_all(c, d, len);
    bbf_free(d);
    CLOSESOCK(c);
}

static void server_main(void *arg) {
    (void)arg;
    while (!g_stop) {
        sock_t c = accept(g_ls, NULL, NULL);
        if (c == INVALID_SOCKET) break;
        if (g_stop) { CLOSESOCK(c); break; }
        serve(c);
    }
}

static int server_start(void) {
    struct sockaddr_in sa;
#if defined(_WIN32)
    int sl = sizeof sa;
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w) != 0) return 0;
#else
    socklen_t sl = sizeof sa;
    signal(SIGPIPE, SIG_IGN);
#endif
    g_ls = socket(AF_INET, SOCK_STREAM, 0);
    if (g_ls == INVALID_SOCKET) return 0;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(0x7f000001u);
    if (bind(g_ls, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(g_ls, 16) != 0) return 0;
    if (getsockname(g_ls, (struct sockaddr *)&sa, &sl) != 0) return 0;
    g_port = ntohs(sa.sin_port);
    return bbf_thread_start(server_main, NULL) != NULL;
}

int main(void) {
    bbf_error e;
    char root[600], url[256], v[64], sha[65], e1[2048], e2[2048], csv[4200];
    static char bigdata[3 * 1024 * 1024];
    fx_key kd, kc;
    bbf_pkgmgr *pm;
    int rc, i;
    bbf_platform_init(&e);
    fx_root(root, sizeof root, "net");
    snprintf(g_dir, sizeof g_dir, "%s/repo", root);
    bbf_mkdirs(g_dir);
    fx_key_make(&kd, "test-data", 41);
    fx_key_make(&kc, "test-catalog", 42);
    {   /* a 3 MiB pseudo-random asset: the archive is streamed to disk, never held as a whole in memory by D */
        fx_entry f[2];
        uint32_t x = 12345;
        for (i = 0; i < (int)sizeof bigdata; i++) { x = x * 1103515245u + 12345u; bigdata[i] = (char)(x >> 24); }
        f[0].name = "fonts/big.ttf"; f[0].data = bigdata; f[0].len = sizeof bigdata;
        f[1].name = "fonts/a.ttf"; f[1].data = "AAAA\n"; f[1].len = 5;
        CHECK(fx_package(g_dir, &kd, "bb.big", "1.0.0", "font", "", f, 2, sha) == BBF_OK);
        CHECK(fx_package(g_dir, &kd, "bb.big", "1.1.0", "font", "", f, 2, sha) == BBF_OK);
        fx_catalog_entry(e1, sizeof e1, g_dir, "bb.big", "1.0.0", "font", "[]", NULL);
        fx_catalog_entry(e2, sizeof e2, g_dir, "bb.big", "1.1.0", "font", "[]", NULL);
        snprintf(csv, sizeof csv, "%s,%s", e1, e2);
        CHECK(fx_catalog(g_dir, &kc, 1, bbf_unix_ms() + 86400000LL, csv, NULL) == BBF_OK);
    }
    CHECK(server_start());
    snprintf(url, sizeof url, "http://127.0.0.1:%u/catalog.json", g_port);
    pm = fx_open(root, &e);
    CHECK(pm != NULL);
    if (!pm) return CHECK_DONE("test_pkg_net");
    CHECK(bbf_pkg_trust_add(pm, kd.id, kd.pub, "data", &e) == BBF_OK && bbf_pkg_trust_add(pm, kc.id, kc.pub, "catalog", &e) == BBF_OK);

    /* explicit authorization only: denied by default, nothing reaches the server */
    CHECK(bbf_net_authorized() == 0);
    CHECK(bbf_pkg_catalog_fetch(pm, url, &e) == BBF_E_FORBIDDEN && g_requests == 0);
    CHECK(bbf_net_authorize(1, "test: user pressed Install") == BBF_OK);
    rc = bbf_pkg_catalog_fetch(pm, url, &e);
    if (rc) printf("catalog: %s\n", e.message);
    CHECK(rc == BBF_OK && g_requests == 2);                                      /* catalogue + signature */

    /* oversized archive body (no Content-Length): cut at the EXACT signed size by bbf_net, never installed */
    g_mode = 1;
    rc = bbf_pkg_install(pm, "bb.big", "=1.0.0", NULL, &e);
    CHECK(rc == BBF_E_UNSAFE && bbf_pkg_active(pm, "bb.big", v, sizeof v, NULL, 0) == 0);
    /* truncated body: interrupted, resumable, never installed */
    g_mode = 2;
    rc = bbf_pkg_install(pm, "bb.big", "=1.0.0", NULL, &e);
    CHECK(rc != BBF_OK && bbf_pkg_active(pm, "bb.big", v, sizeof v, NULL, 0) == 0);
    /* honest server: streamed download, exact size + hash, transactional install */
    g_mode = 0;
    rc = bbf_pkg_install(pm, "bb.big", "=1.0.0", NULL, &e);
    if (rc) printf("install: %s\n", e.message);
    CHECK(rc == BBF_OK && bbf_pkg_active(pm, "bb.big", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.0.0"));
    CHECK(bbf_pkg_verify(pm, "bb.big", &e) == BBF_OK);
    /* revocation of the authorization applies to the next request immediately */
    CHECK(bbf_net_authorize(0, "test: user revoked") == BBF_OK);
    CHECK(bbf_pkg_install(pm, "bb.big", "=1.1.0", NULL, &e) == BBF_E_FORBIDDEN && bbf_pkg_active(pm, "bb.big", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.0.0"));
    bbf_pkg_close(pm);
    g_stop = 1;
    CLOSESOCK(g_ls);
    bbf_rmtree(root);
    return CHECK_DONE("test_pkg_net");
}
