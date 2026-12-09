/* PH03-CR-001 N-11 (reference-counted grants, concurrent revocation, safe grant lifetime) and N-7 (revoke before
 * joining an undrained worker) on the real backend (WinHTTP on Windows CI) against a slow loopback server.
 * Owner: A-CORE. Markers: grants=checked n11_concurrent=... n7_join_after_revoke_s=... */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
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

static void serve_slow(sock_t c) {
    char b[4096];
    const char *r = "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 2\r\n\r\nok";
    recv(c, b, sizeof b, 0);
    msleep(2500);
    send(c, r, (int)strlen(r), 0);
    CLOSESOCK(c);
}
#if defined(_WIN32)
static DWORD WINAPI conn_main(void *a) { sock_t c = *(sock_t *)a; free(a); serve_slow(c); return 0; }
static DWORD WINAPI server_main(void *a) { (void)a; for (;;) { sock_t c = accept(g_ls, NULL, NULL); sock_t *p; HANDLE h; if (c == INVALID_SOCKET) break; p = malloc(sizeof c); *p = c; h = CreateThread(NULL, 0, conn_main, p, 0, NULL); if (h) CloseHandle(h); } return 0; }
#else
static void *conn_main(void *a) { sock_t c = *(sock_t *)a; free(a); serve_slow(c); return NULL; }
static void *server_main(void *a) { (void)a; for (;;) { sock_t c = accept(g_ls, NULL, NULL); sock_t *p; pthread_t t; if (c == INVALID_SOCKET) break; p = malloc(sizeof c); *p = c; if (pthread_create(&t, NULL, conn_main, p) == 0) pthread_detach(t); } return NULL; }
#endif
static int server_start(void) {
    struct sockaddr_in sa;
    socklen_t sl = sizeof sa;
#if defined(_WIN32)
    WSADATA w; HANDLE h;
    WSAStartup(MAKEWORD(2, 2), &w);
#else
    pthread_t t;
#endif
    g_ls = socket(AF_INET, SOCK_STREAM, 0);
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(0x7f000001u);
    if (bind(g_ls, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(g_ls, 16) != 0) return 0;
    getsockname(g_ls, (struct sockaddr *)&sa, &sl);
    g_port = ntohs(sa.sin_port);
#if defined(_WIN32)
    h = CreateThread(NULL, 0, server_main, NULL, 0, NULL); if (h) CloseHandle(h);
#else
    pthread_create(&t, NULL, server_main, NULL); pthread_detach(t);
#endif
    return 1;
}

typedef struct slow_req { int rc; double t_end; } slow_req;
static char g_url[128];
static void do_slow(void *arg) {
    slow_req *s = (slow_req *)arg;
    bbf_net_request rq;
    char *d = NULL;
    size_t n = 0;
    memset(&rq, 0, sizeof rq);
    rq.abi = 1; rq.size = sizeof rq; rq.url = g_url; rq.max_bytes = 1024; rq.total_timeout_ms = 10000;
    s->rc = bbf_net_get(&rq, NULL, &d, &n, NULL);
    bbf_free(d);
    s->t_end = bbf_now();
}
static volatile int g_stress_fail;
static void stress(void *arg) {
    int i;
    (void)arg;
    for (i = 0; i < 2000; i++) {
        uint64_t g = 0;
        if (bbf_net_grant_acquire("stress", &g) != BBF_OK || !bbf_net_authorized()) g_stress_fail++;
        if (bbf_net_grant_release(g) != BBF_OK) g_stress_fail++;
    }
}

int main(void) {
    uint64_t g1 = 0, g2 = 0, g3 = 0;
    bbf_platform_init(NULL);
#if !defined(_WIN32)
    signal(SIGPIPE, SIG_IGN);                  /* the fixture server writes to sockets the client aborted */
#endif
    bbf_log_close();
    CHECK(server_start());
    snprintf(g_url, sizeof g_url, "http://127.0.0.1:%u/slow", g_port);
    /* ---- reference counting, legacy mapping, double release, revoke_all */
    CHECK_EQ_INT(bbf_net_authorized(), 0);
    CHECK_EQ_INT(bbf_net_grant_acquire("a", NULL), BBF_E_ARG);
    CHECK_EQ_INT(bbf_net_authorize(1, "legacy"), BBF_OK);
    CHECK_EQ_INT(bbf_net_authorize(1, "legacy again: no second grant"), BBF_OK);
    CHECK_EQ_INT(bbf_net_grant_acquire("g1", &g1), BBF_OK);
    CHECK(g1 != 0);
    CHECK_EQ_INT(bbf_net_authorize(0, "legacy ends"), BBF_OK);
    CHECK_EQ_INT(bbf_net_authorized(), 1);                     /* N-11: the other holder keeps the network */
    CHECK_EQ_INT(bbf_net_grant_acquire("g2", &g2), BBF_OK);
    CHECK(g2 != g1);
    CHECK_EQ_INT(bbf_net_grant_release(g1), BBF_OK);
    CHECK_EQ_INT(bbf_net_grant_release(g1), BBF_E_ARG);        /* never double-counted */
    CHECK_EQ_INT(bbf_net_authorized(), 1);
    CHECK_EQ_INT(bbf_net_grant_release(g2), BBF_OK);
    CHECK_EQ_INT(bbf_net_authorized(), 0);
    CHECK_EQ_INT(bbf_net_grant_release(0), BBF_E_ARG);
    CHECK_EQ_INT(bbf_net_grant_acquire("g3", &g3), BBF_OK);
    CHECK(g3 > g2);                                            /* ids never reused */
    CHECK_EQ_INT(bbf_net_authorize(1, "legacy"), BBF_OK);
    CHECK_EQ_INT(bbf_net_revoke_all("revoke all"), BBF_OK);
    CHECK_EQ_INT(bbf_net_authorized(), 0);
    CHECK_EQ_INT(bbf_net_grant_release(g3), BBF_E_ARG);
    CHECK_EQ_INT(bbf_net_authorize(0, "after revoke: harmless"), BBF_OK);
    CHECK_EQ_INT(bbf_net_authorized(), 0);
    /* ---- concurrent acquire/release from 8 threads */
    {
        bbf_thread *t[8];
        int i;
        uint64_t hold = 0;
        CHECK_EQ_INT(bbf_net_grant_acquire("hold", &hold), BBF_OK);
        for (i = 0; i < 8; i++) t[i] = bbf_thread_start(stress, NULL);
        for (i = 0; i < 8; i++) bbf_thread_join(t[i]);
        CHECK_EQ_INT(g_stress_fail, 0);
        CHECK_EQ_INT(bbf_net_authorized(), 1);
        CHECK_EQ_INT(bbf_net_grant_release(hold), BBF_OK);
        CHECK_EQ_INT(bbf_net_authorized(), 0);
        printf("n11_concurrent=8x2000 failures=%d\n", (int)g_stress_fail);
    }
    /* ---- N-11 in flight: releasing ANOTHER holder's grant never aborts a transfer; releasing the last one does */
    {
        slow_req s;
        bbf_thread *t;
        double t0;
        CHECK_EQ_INT(bbf_net_grant_acquire("check", &g1), BBF_OK);
        CHECK_EQ_INT(bbf_net_grant_acquire("install", &g2), BBF_OK);
        memset(&s, 0, sizeof s);
        t = bbf_thread_start(do_slow, &s);
        msleep(300);
        CHECK_EQ_INT(bbf_net_grant_release(g1), BBF_OK);       /* "Check" ends while "Install" runs */
        bbf_thread_join(t);
        CHECK_EQ_INT(s.rc, BBF_OK);
        memset(&s, 0, sizeof s);
        t = bbf_thread_start(do_slow, &s);
        msleep(300);
        t0 = bbf_now();
        CHECK_EQ_INT(bbf_net_grant_release(g2), BBF_OK);       /* last holder: abort promptly (F-27) */
        bbf_thread_join(t);
        CHECK_EQ_INT(s.rc, BBF_E_FORBIDDEN);
        printf("n11_release_last_latency_s=%.3f\n", s.t_end - t0);
        CHECK(s.t_end - t0 < 1.0);
    }
    /* ---- N-7: revoke BEFORE joining an undrained worker: the join returns promptly, not after the transfer */
    {
        slow_req s;
        bbf_thread *t;
        double t0, tj;
        CHECK_EQ_INT(bbf_net_authorize(1, "worker"), BBF_OK);
        memset(&s, 0, sizeof s);
        t = bbf_thread_start(do_slow, &s);                     /* an "undrained" job blocked in a transfer */
        msleep(300);
        t0 = bbf_now();
        bbf_net_revoke_all("shutdown");
        bbf_thread_join(t);
        tj = bbf_now() - t0;
        CHECK_EQ_INT(s.rc, BBF_E_FORBIDDEN);
        printf("n7_join_after_revoke_s=%.3f\n", tj);
        CHECK(tj < 1.0);
    }
    printf("grants=checked backend=%s\n", bbf_net_backend_available() ? "winhttp" : "fixture");
    return CHECK_DONE("test_net_grants");
}
