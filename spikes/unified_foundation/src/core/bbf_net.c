/* Minimal HTTP/1.1 client (resumable GET with Range) and fixture file server over plain sockets.
 * Scope: the controlled local test source of this feasibility prototype (http:// only). A production client would
 * use WinHTTP (system TLS, proxy settings) behind the same functions. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_pkg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define BAD_SOCK INVALID_SOCKET
#define closesock closesocket
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <sys/time.h>
#include <signal.h>
#include <strings.h>
typedef int sock_t;
#define BAD_SOCK (-1)
#define closesock close
#endif

extern FILE *bbf_fopen(const char *path, const char *mode);

static void net_init(void) {
#ifdef _WIN32
    static int done; WSADATA w;
    if (!done) { WSAStartup(MAKEWORD(2, 2), &w); done = 1; }
#else
    signal(SIGPIPE, SIG_IGN);
#endif
}
static void set_timeout(sock_t s, int ms) {
#ifdef _WIN32
    DWORD t = (DWORD)ms;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&t, sizeof t);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&t, sizeof t);
#else
    struct timeval tv; tv.tv_sec = ms / 1000; tv.tv_usec = (ms % 1000) * 1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
}
static int parse_url(const char *url, char *host, size_t hc, char *port, size_t pc, char *path, size_t pathc) {
    const char *p, *slash, *colon;
    if (strncmp(url, "http://", 7)) return -1;
    p = url + 7;
    slash = strchr(p, '/');
    if (!slash) slash = p + strlen(p);
    colon = memchr(p, ':', (size_t)(slash - p));
    if (colon) {
        snprintf(host, hc, "%.*s", (int)(colon - p), p);
        snprintf(port, pc, "%.*s", (int)(slash - colon - 1), colon + 1);
    } else { snprintf(host, hc, "%.*s", (int)(slash - p), p); bbf_strlcpy(port, "80", pc); }
    bbf_strlcpy(path, *slash ? slash : "/", pathc);
    return 0;
}
static sock_t connect_to(const char *host, const char *port) {
    struct addrinfo hints, *res = NULL, *ai; sock_t s = BAD_SOCK;
    memset(&hints, 0, sizeof hints); hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, port, &hints, &res)) return BAD_SOCK;
    for (ai = res; ai; ai = ai->ai_next) {
        s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s == BAD_SOCK) continue;
        set_timeout(s, 15000);
        if (connect(s, ai->ai_addr, (int)ai->ai_addrlen) == 0) break;
        closesock(s); s = BAD_SOCK;
    }
    freeaddrinfo(res);
    return s;
}
static int send_all(sock_t s, const char *b, size_t n) {
    while (n) { int w = send(s, b, (int)n, 0); if (w <= 0) return -1; b += w; n -= (size_t)w; }
    return 0;
}
/* reads the response head; leftover body bytes are returned in body/bodylen */
static int read_head(sock_t s, char *head, size_t cap, char **body, size_t *bodylen) {
    size_t used = 0;
    while (used + 1 < cap) {
        int r = recv(s, head + used, (int)(cap - 1 - used), 0); char *e;
        if (r <= 0) return -1;
        used += (size_t)r; head[used] = 0;
        e = strstr(head, "\r\n\r\n");
        if (e) { *body = e + 4; *bodylen = used - (size_t)(e + 4 - head); e[2] = 0; return 0; }
    }
    return -1;
}
static uint64_t hdr_u64(const char *head, const char *name) {
    const char *p = head; size_t nl = strlen(name);
    while ((p = strchr(p, '\n'))) {
        p++;
#ifdef _WIN32
        if (!_strnicmp(p, name, nl) && p[nl] == ':') return strtoull(p + nl + 1, NULL, 10);
#else
        if (!strncasecmp(p, name, nl) && p[nl] == ':') return strtoull(p + nl + 1, NULL, 10);
#endif
    }
    return (uint64_t)-1;
}

static const bbf_transport *g_transport;
void bbf_net_set_transport(const bbf_transport *t) { g_transport = (t && t->abi == 1 && t->size >= sizeof(bbf_transport) && t->download) ? t : NULL; }
static int is_loopback(const char *h) {
    return !strcmp(h, "127.0.0.1") || !strcmp(h, "localhost") || !strcmp(h, "[::1]") || !strcmp(h, "::1");
}
int bbf_net_url_policy(const char *url, bbf_error *err) {
    char host[256], port[16], path[1024];
    if (!url) return bbf_err(err, BBF_E_ARG, "net", "no URL");
    if (!strncmp(url, "https://", 8)) {
        if (!g_transport) return bbf_err(err, BBF_E_UNSUPPORTED, "net", "https:// needs the production transport (WinHTTP + TLS), which is not part of this prototype");
        return 0;
    }
    if (!strncmp(url, "http://", 7)) {
        if (parse_url(url, host, sizeof host, port, sizeof port, path, sizeof path)) return bbf_err(err, BBF_E_ARG, "net", "bad URL %s", url);
        if (!is_loopback(host)) return bbf_err(err, BBF_E_FORBIDDEN, "net", "plain http:// is only allowed for the local fixture source (loopback); refused %s", host);
        return 0;
    }
    if (strstr(url, "://")) return bbf_err(err, BBF_E_UNSUPPORTED, "net", "unsupported URL scheme: %s", url);
    return 0;   /* local path */
}
int bbf_http_download(const char *url, const char *dst_part, int resume, const bbf_progress *pr, uint64_t *total, bbf_error *err) {
    char host[256], port[16], path[1024], req[1600], head[8192], *body = NULL; size_t bodylen = 0;
    int64_t have = 0; sock_t s; int status = 0; uint64_t clen, got = 0, expect; FILE *f; char buf[65536];
    if (bbf_net_url_policy(url, err)) return err ? err->code : BBF_E_FORBIDDEN;
    if (!strncmp(url, "https://", 8)) return g_transport->download(g_transport->user, url, dst_part, resume, pr, total, err);
    net_init();
    if (parse_url(url, host, sizeof host, port, sizeof port, path, sizeof path))
        return bbf_err(err, BBF_E_ARG, "net", "unsupported URL (http:// only in this prototype): %s", url);
    if (resume) { have = bbf_file_size(dst_part); if (have < 0) have = 0; }
    s = connect_to(host, port);
    if (s == BAD_SOCK) return bbf_err(err, BBF_E_NETWORK, "net", "cannot connect to %s:%s", host, port);
    if (have > 0) snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: %s\r\nRange: bytes=%lld-\r\nConnection: close\r\nUser-Agent: blueberry-foundation/0.1\r\n\r\n", path, host, (long long)have);
    else snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\nUser-Agent: blueberry-foundation/0.1\r\n\r\n", path, host);
    if (send_all(s, req, strlen(req)) || read_head(s, head, sizeof head, &body, &bodylen)) {
        closesock(s); return bbf_err(err, BBF_E_NETWORK, "net", "no HTTP response from %s", url);
    }
    sscanf(head, "HTTP/%*s %d", &status);
    clen = hdr_u64(head, "Content-Length");
    if (status == 416 && have > 0) { closesock(s); if (total) *total = (uint64_t)have; return BBF_OK; } /* already complete */
    if (status == 200 && have > 0) have = 0;                     /* server ignored Range: restart */
    else if (status != 200 && status != 206) { closesock(s); return bbf_err(err, BBF_E_NETWORK, "net", "HTTP %d for %s", status, url); }
    f = bbf_fopen(dst_part, have > 0 ? "ab" : "wb");
    if (!f) { closesock(s); return bbf_err(err, BBF_E_IO, "net", "cannot write %s", dst_part); }
    expect = clen == (uint64_t)-1 ? 0 : clen;
    if (total) *total = expect ? expect + (uint64_t)have : 0;
    if (bodylen) { fwrite(body, 1, bodylen, f); got += bodylen; }
    for (;;) {
        int r;
        if (pr && pr->cancel && *pr->cancel) { fclose(f); closesock(s); return bbf_err(err, BBF_CANCELLED, "net", "download cancelled (partial file kept for resume)"); }
        if (expect && got >= expect) break;
        r = recv(s, buf, sizeof buf, 0);
        if (r <= 0) break;
        if (fwrite(buf, 1, (size_t)r, f) != (size_t)r) { fclose(f); closesock(s); return bbf_err(err, BBF_E_IO, "net", "write failed"); }
        got += (uint64_t)r;
        if (pr && pr->report && expect) pr->report(pr->user, (double)(got + (uint64_t)have) / (double)(expect + (uint64_t)have), "download");
        if (strstr(dst_part, ".part")) bbf_crash_point("pkg.download.mid");   /* payload transfers only */
    }
    fflush(f); fclose(f); closesock(s);
    if (expect && got < expect)
        return bbf_err(err, BBF_E_INTERRUPTED, "net", "connection closed after %llu of %llu bytes (resumable)", (unsigned long long)(got + have), (unsigned long long)(expect + have));
    return BBF_OK;
}

char *bbf_http_get_small(const char *url, size_t max_bytes, size_t *len, bbf_error *err) {
    char tmp[1100]; char *data; size_t n;
    if (bbf_net_url_policy(url, err)) return NULL;
    if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) {           /* local path */
        data = bbf_read_file(url, &n);
        if (!data) { bbf_err(err, BBF_E_NOT_FOUND, "net", "cannot read %s", url); return NULL; }
        if (n > max_bytes) { free(data); bbf_err(err, BBF_E_FORMAT, "net", "%s too large", url); return NULL; }
        if (len) *len = n;
        return data;
    }
    {
        static volatile int seq;
        snprintf(tmp, sizeof tmp, "%s%sbbf_get_%d_%d.tmp", getenv("TEMP") ? getenv("TEMP") : "/tmp",
#ifdef _WIN32
                 "\\",
#else
                 "/",
#endif
                 bbf_getpid(), bbf_atomic_add(&seq, 1));
    }
    if (bbf_http_download(url, tmp, 0, NULL, NULL, err)) { bbf_remove(tmp); return NULL; }
    data = bbf_read_file(tmp, &n);
    bbf_remove(tmp);
    if (!data || n > max_bytes) { free(data); bbf_err(err, BBF_E_FORMAT, "net", "bad response for %s", url); return NULL; }
    if (len) *len = n;
    return data;
}

/* ------------------------------------------------------------------ fixture server */
int bbf_http_serve(const char *dir, int port, uint64_t drop_after, int throttle_kbps, volatile int *stop) {
    sock_t ls; struct sockaddr_in a; int one = 1; int dropped_once = 0;
    net_init();
    ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls == BAD_SOCK) return -1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof one);
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port); a.sin_addr.s_addr = htonl(0x7f000001);
    if (bind(ls, (struct sockaddr *)&a, sizeof a) || listen(ls, 16)) { closesock(ls); return -1; }
    fprintf(stderr, "bbf serve: http://127.0.0.1:%d/ -> %s (drop_after=%llu throttle=%dkbps)\n", port, dir, (unsigned long long)drop_after, throttle_kbps);
    while (!stop || !*stop) {
        fd_set rs; struct timeval tv; sock_t c; char req[4096]; int r; char method[8], path[1024], fp[1400];
        long long from = 0; const char *rg; FILE *f; int64_t size; char headb[512]; uint64_t sent = 0;
        FD_ZERO(&rs); FD_SET(ls, &rs); tv.tv_sec = 0; tv.tv_usec = 200000;
        if (select((int)ls + 1, &rs, NULL, NULL, &tv) <= 0) continue;
        c = accept(ls, NULL, NULL);
        if (c == BAD_SOCK) continue;
        set_timeout(c, 10000);
        r = recv(c, req, sizeof req - 1, 0);
        if (r <= 0) { closesock(c); continue; }
        req[r] = 0;
        if (sscanf(req, "%7s %1023s", method, path) != 2 || strstr(path, "..")) { send_all(c, "HTTP/1.1 400 Bad\r\nContent-Length: 0\r\n\r\n", 38); closesock(c); continue; }
        if (!strcmp(path, "/__stop")) { send_all(c, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", 38); closesock(c); break; }
        bbf_path_join(fp, sizeof fp, dir, path + 1);
        size = bbf_file_size(fp);
        if (size < 0 || bbf_is_dir(fp)) { send_all(c, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", 63); closesock(c); continue; }
        rg = strstr(req, "Range: bytes=");
        if (rg) from = atoll(rg + 13);
        if (from >= size && size > 0) { send_all(c, "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", 75); closesock(c); continue; }
        if (from > 0)
            snprintf(headb, sizeof headb, "HTTP/1.1 206 Partial Content\r\nContent-Length: %lld\r\nContent-Range: bytes %lld-%lld/%lld\r\nConnection: close\r\n\r\n",
                     (long long)(size - from), from, (long long)size - 1, (long long)size);
        else snprintf(headb, sizeof headb, "HTTP/1.1 200 OK\r\nContent-Length: %lld\r\nAccept-Ranges: bytes\r\nConnection: close\r\n\r\n", (long long)size);
        send_all(c, headb, strlen(headb));
        f = bbf_fopen(fp, "rb");
        if (f) {
            char buf[16384]; size_t n;
            fseek(f, (long)from, SEEK_SET);
            while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
                if (drop_after && !dropped_once && !strstr(path, "catalog") && sent + n > drop_after && size > (int64_t)drop_after) {   /* payloads only, never the catalogue */
                    size_t part = (size_t)(drop_after - sent);
                    send_all(c, buf, part); dropped_once = 1;
                    fprintf(stderr, "bbf serve: simulated interruption after %llu bytes of %s\n", (unsigned long long)drop_after, path);
                    break;
                }
                if (send_all(c, buf, n)) break;
                sent += n;
                if (throttle_kbps > 0) bbf_sleep_ms((int)(n * 1000 / ((size_t)throttle_kbps * 1024)));
            }
            fclose(f);
        }
        closesock(c);
    }
    closesock(ls);
    return 0;
}
