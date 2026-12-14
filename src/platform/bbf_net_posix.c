/* Non-Windows network backend: plain HTTP/1.1 to loopback fixture servers only (local cheap checks of the policy layer).
 * Owner: A-CORE. Not a production backend (bbf__net_backend_production() == 0): https:// is BBF_E_UNAVAILABLE here,
 * and a non-loopback host never reaches a socket (bbf_net_url_policy already refuses http:// to them). */
#if !defined(_WIN32)
#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#include "bbf_net_internal.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

struct bbf__net_conn {
    int fd;
    double deadline;
    volatile int *cancel;
    uint32_t tok;
    uint64_t grant;
    char buf[8192];
    size_t have, off;
    int64_t remaining;                 /* body bytes left (Content-Length), -1 = until close */
};

int bbf__net_backend_production(void) { return 0; }
uint32_t bbf__net_tls_ignore_flags(void) { return 0; }

/* waits until fd is ready (POLLIN/POLLOUT) in 50 ms slices, honouring cancel and the deadline */
static int wait_fd(bbf__net_conn *c, short ev, double until, bbf_error *err) {
    for (;;) {
        struct pollfd p;
        int r;
        if (c->cancel && *c->cancel) return bbf_err(err, BBF_CANCELLED, "net", "cancelled");
        if (!bbf__net_hop_valid(c->tok, c->grant)) return bbf_err(err, BBF_E_FORBIDDEN, "net", "network authorization was revoked");
        if (bbf_now() > until) return bbf_err(err, BBF_E_TIMEOUT, "net", "timed out");
        p.fd = c->fd;
        p.events = ev;
        p.revents = 0;
        r = poll(&p, 1, 50);
        if (r > 0) return BBF_OK;
        if (r < 0 && errno != EINTR) return bbf_err(err, BBF_E_NETWORK, "net", "poll failed");
    }
}

static int raw_read(bbf__net_conn *c, bbf_error *err) {
    ssize_t n;
    int rc = wait_fd(c, POLLIN, c->deadline, err);
    if (rc != BBF_OK) return rc;
    n = recv(c->fd, c->buf, sizeof c->buf, 0);
    if (n < 0) return bbf_err(err, BBF_E_NETWORK, "net", "recv failed");
    c->have = (size_t)n;
    c->off = 0;
    return BBF_OK;
}

int bbf__net_backend_open(const bbf__net_hop *hop, bbf__net_head *head, bbf__net_conn **out, bbf_error *err) {
    const char *u = hop->url, *hs, *path;
    char host[64], *req = NULL, hdr[16384];
    size_t reqcap;
    unsigned port = 80;
    size_t hn, hl = 0;
    int rc, n;
    struct sockaddr_in sa;
    bbf__net_conn *c;
    *out = NULL;
    if (strncmp(u, "http://", 7) != 0) return bbf_err(err, BBF_E_UNAVAILABLE, "net", "no production HTTPS backend on this platform");
    if (!bbf__net_header_value_ok(hop->accept, 256) || !bbf__net_header_value_ok(hop->if_none_match, 256))
        return bbf_err(err, BBF_E_ARG, "net", "header value refused");   /* defence in depth (F-24) */
    hs = u + 7;
    path = hs;
    while (*path && *path != '/' && *path != '?') path++;
    hn = (size_t)(path - hs);
    if (hn >= sizeof host) return bbf_err(err, BBF_E_ARG, "net", "host too long");
    memcpy(host, hs, hn);
    host[hn] = 0;
    {
        char *colon = strrchr(host, ':');
        if (colon && host[0] != '[') { port = (unsigned)atoi(colon + 1); *colon = 0; }
    }
    if (strcmp(host, "127.0.0.1") && strcmp(host, "localhost")) return bbf_err(err, BBF_E_UNAVAILABLE, "net", "fixture backend: loopback IPv4 only");
    c = (bbf__net_conn *)calloc(1, sizeof *c);
    if (!c) return bbf_err(err, BBF_E_INTERNAL, "net", "out of memory");
    c->deadline = hop->deadline;
    c->cancel = hop->cancel;
    c->tok = hop->auth_token;
    c->grant = hop->grant;
    c->remaining = -1;
    c->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (c->fd < 0) { free(c); return bbf_err(err, BBF_E_NETWORK, "net", "socket failed"); }
    fcntl(c->fd, F_SETFL, fcntl(c->fd, F_GETFL) | O_NONBLOCK);
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((unsigned short)port);
    sa.sin_addr.s_addr = htonl(0x7f000001u);
    if (connect(c->fd, (struct sockaddr *)&sa, sizeof sa) != 0 && errno != EINPROGRESS) {
        bbf__net_backend_close(c);
        return bbf_err(err, BBF_E_NETWORK, "net", "connect failed");
    }
    {
        double cu = bbf_now() + hop->connect_timeout_ms / 1000.0;
        int soerr = 0;
        socklen_t sl = sizeof soerr;
        if ((rc = wait_fd(c, POLLOUT, cu < c->deadline ? cu : c->deadline, err)) != BBF_OK) { bbf__net_backend_close(c); return rc; }
        if (getsockopt(c->fd, SOL_SOCKET, SO_ERROR, &soerr, &sl) != 0 || soerr) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_NETWORK, "net", "connect failed"); }
    }
    if (hop->method && !bbf__net_method_ok(hop->method)) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_ARG, "net", "method refused"); }
    reqcap = 4096 + (hop->headers ? strlen(hop->headers) : 0);
    if ((req = (char *)malloc(reqcap)) == NULL) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_INTERNAL, "net", "out of memory"); }
    n = snprintf(req, reqcap, "%s %s HTTP/1.1\r\nHost: %.*s\r\nUser-Agent: Blueberry\r\nConnection: close\r\n",
                 hop->method ? hop->method : "GET", *path ? path : "/", (int)hn, hs);
    if (hop->accept) n += snprintf(req + n, reqcap - (size_t)n, "Accept: %s\r\n", hop->accept);
    if (hop->if_none_match) n += snprintf(req + n, reqcap - (size_t)n, "If-None-Match: %s\r\n", hop->if_none_match);
    if (hop->use_range) n += snprintf(req + n, reqcap - (size_t)n, "Range: bytes=%llu-\r\n", (unsigned long long)hop->range_from);
    if (hop->headers) n += snprintf(req + n, reqcap - (size_t)n, "%s", hop->headers);
    if (hop->body_len || (hop->method && strcmp(hop->method, "GET") && strcmp(hop->method, "HEAD") && strcmp(hop->method, "DELETE")))
        n += snprintf(req + n, reqcap - (size_t)n, "Content-Length: %llu\r\n", (unsigned long long)hop->body_len);
    n += snprintf(req + n, reqcap - (size_t)n, "\r\n");
    if (n <= 0 || (size_t)n >= reqcap) { free(req); bbf__net_backend_close(c); return bbf_err(err, BBF_E_ARG, "net", "request too long"); }
    {
        size_t sent = 0;
        while (sent < (size_t)n) {
            ssize_t w;
            if ((rc = wait_fd(c, POLLOUT, c->deadline, err)) != BBF_OK) { free(req); bbf__net_backend_close(c); return rc; }
            w = send(c->fd, req + sent, (size_t)n - sent, MSG_NOSIGNAL);
            if (w <= 0) { free(req); bbf__net_backend_close(c); return bbf_err(err, BBF_E_NETWORK, "net", "send failed"); }
            sent += (size_t)w;
            head->request_sent = 1;
        }
    }
    free(req);
    if (hop->body_len) {
        uint64_t left = hop->body_len;
        char chunk[16384];
        if (!hop->body_read) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_ARG, "net", "body without reader"); }
        while (left > 0) {
            size_t got = 0, off = 0;
            if ((rc = hop->body_read(hop->body_user, chunk, left < sizeof chunk ? (size_t)left : sizeof chunk, &got, err)) != BBF_OK) { bbf__net_backend_close(c); return rc; }
            if (got == 0 || got > left) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_VERIFY, "net", "request body length changed while sending"); }
            while (off < got) {
                ssize_t w;
                if ((rc = wait_fd(c, POLLOUT, c->deadline, err)) != BBF_OK) { bbf__net_backend_close(c); return rc; }
                w = send(c->fd, chunk + off, got - off, MSG_NOSIGNAL);
                if (w <= 0) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_NETWORK, "net", "send failed"); }
                off += (size_t)w;
            }
            left -= got;
        }
    }
    /* read the head (bounded to 16 KiB) */
    for (;;) {
        char *end;
        if (c->off >= c->have) {
            if ((rc = raw_read(c, err)) != BBF_OK) { bbf__net_backend_close(c); return rc; }
            if (c->have == 0) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_NETWORK, "net", "connection closed before response"); }
        }
        while (c->off < c->have && hl < sizeof hdr - 1) hdr[hl++] = c->buf[c->off++];
        hdr[hl] = 0;
        if ((end = strstr(hdr, "\r\n\r\n")) != NULL) {
            size_t extra = hl - (size_t)(end + 4 - hdr);
            /* push back body bytes that were copied into hdr */
            c->off -= extra;
            *end = 0;
            break;
        }
        if (hl >= sizeof hdr - 1) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_NETWORK, "net", "response head too large"); }
    }
    {
        char *line = hdr, *nl;
        if (strncmp(line, "HTTP/1.", 7) != 0 || strlen(line) < 12) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_NETWORK, "net", "malformed status line"); }
        head->status = atoi(line + 9);
        while ((nl = strstr(line, "\r\n")) != NULL) {
            char *f = nl + 2, *colon, *fe = strstr(f, "\r\n");
            size_t fl = fe ? (size_t)(fe - f) : strlen(f);
            colon = memchr(f, ':', fl);
            if (colon) bbf__net_head_field(head, f, (size_t)(colon - f), colon + 1, fl - (size_t)(colon + 1 - f));
            line = f;
        }
    }
    c->remaining = (head->status == 304 || head->status == 204 || (hop->method && !strcmp(hop->method, "HEAD"))) ? 0 : head->content_length;
    *out = c;
    return BBF_OK;
}

int bbf__net_backend_read(bbf__net_conn *c, void *buf, size_t cap, size_t *got, bbf_error *err) {
    size_t n;
    int rc;
    *got = 0;
    if (c->remaining == 0) return BBF_OK;
    if (c->off >= c->have) {
        if ((rc = raw_read(c, err)) != BBF_OK) return rc == BBF_E_NETWORK ? rc : rc;
        if (c->have == 0) {
            if (c->remaining > 0) return bbf_err(err, BBF_E_NETWORK, "net", "connection closed early");
            return BBF_OK;
        }
    }
    n = c->have - c->off;
    if (n > cap) n = cap;
    if (c->remaining > 0 && (int64_t)n > c->remaining) n = (size_t)c->remaining;
    memcpy(buf, c->buf + c->off, n);
    c->off += n;
    if (c->remaining > 0) c->remaining -= (int64_t)n;
    *got = n;
    return BBF_OK;
}

void bbf__net_backend_set_deadline(bbf__net_conn *c, double deadline) { if (c) c->deadline = deadline; }

void bbf__net_backend_close(bbf__net_conn *c) {
    if (!c) return;
    if (c->fd >= 0) close(c->fd);
    free(c);
}
#else
typedef int bbf__net_posix_unused;
#endif
