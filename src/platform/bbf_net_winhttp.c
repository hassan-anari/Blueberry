/* Windows production network backend on WinHTTP (system HTTP stack). Owner: A-CORE. PH02-CR-002 D-01.
 * - TLS: system Schannel via WinHTTP, TLS 1.2+ (1.3 when the OS supports it); certificate chain, revocation-capable
 *   validation and host-name checks are WinHTTP defaults and are never relaxed: WINHTTP_OPTION_SECURITY_FLAGS is never
 *   set (bbf__net_tls_ignore_flags() == 0).
 * - Proxy: system configuration (WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, falling back to the default proxy settings).
 * - One hop per open: automatic redirects, cookies and authentication are disabled; no Accept-Encoding is sent (no
 *   transparent decompression, so byte bounds apply to what is received); automatic logon is never offered.
 * - Certificate revocation (r2, F-30): WINHTTP_ENABLE_SSL_REVOCATION on every request. Policy is HARD-FAIL: a revoked
 *   certificate and an unavailable revocation service (offline CRL/OCSP, ERROR_WINHTTP_SECURE_CERT_REV_FAILED) both
 *   refuse the connection with BBF_E_NETWORK; nothing is retried without the check.
 * - Every security-relevant call is checked (r2, F-25): TLS protocol policy, disabling redirects/cookies/
 *   authentication, the auto-logon policy, revocation, timeouts and adding request headers. If any of them fails the
 *   hop fails closed BEFORE WinHttpSendRequest (BBF_E_NETWORK); there is no fallback to WinHTTP defaults. (The only
 *   fallbacks are to stricter-or-equal settings: TLS 1.2-only when 1.3 is not offered; the system default proxy when
 *   automatic proxy discovery is unavailable.)
 * - Header values are re-validated here (F-24 defence in depth): CR/LF/control characters never reach WinHTTP.
 * - Cancellation / deadline / revocation (F-27): a watchdog thread aborts a request that is blocked inside WinHTTP by
 *   closing its request handle (the documented way to abort a synchronous call). Handle lifetime: the handle is only
 *   closed by the watchdog while the worker is INSIDE a WinHTTP call on it (in_call, under the lock); otherwise the
 *   watchdog only marks the connection aborted and the worker, which checks the mark under the same lock before every
 *   call, never touches the handle again. The worker closes whatever is left after joining the watchdog.
 *   F-36 (v1.3.0): with the synchronous API the worker cannot enter the WinHTTP call atomically with setting in_call, so
 *   the watchdog may close the handle in the short window after call_begin and before the call starts; the worker then
 *   passes a closed handle value once (WinHTTP normally fails it with ERROR_INVALID_HANDLE). Correction: call_end reports
 *   the abort and the result of that call is discarded in every case, so the request fails with the abort's status
 *   (CANCELLED / TIMEOUT / FORBIDDEN) and no byte, header or status from it is used. Residual (P3, recorded): if a
 *   concurrent request in the same process were handed the same handle value in that window, the one stale call could
 *   act on that other request; its own policy layer, byte bounds and signed-manifest verification still apply. Removing
 *   it entirely needs the asynchronous WinHTTP callback model (a later CR; the accepted transport is not replaced). */
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "bbf_net_internal.h"
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BBF__NET_HV_MAX 256
#ifndef WINHTTP_OPTION_ENABLE_FEATURE
#define WINHTTP_OPTION_ENABLE_FEATURE 79
#endif
#ifndef WINHTTP_ENABLE_SSL_REVOCATION
#define WINHTTP_ENABLE_SSL_REVOCATION 0x00000001
#endif
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif
#ifndef WINHTTP_DISABLE_AUTHENTICATION
#define WINHTTP_DISABLE_AUTHENTICATION 0x00000004
#endif

struct bbf__net_conn {
    HINTERNET session, connect, request;
    CRITICAL_SECTION lock;
    HANDLE watchdog;
    volatile LONG done;
    int aborted;                    /* 1 cancel, 2 deadline, 3 authorization revoked */
    int in_call;                    /* worker is inside a WinHTTP call on `request` (under lock) */
    uint32_t tok;
    uint64_t grant;                 /* PH03 N-11: also abort when this grant ends (0 = none) */
    int incremental;                /* PH03: SSE reads return available bytes */
    volatile int *cancel;
    double deadline;                /* read/written under lock (PH03: SSE inactivity moves it) */
};

int bbf__net_backend_production(void) { return 1; }
uint32_t bbf__net_tls_ignore_flags(void) { return 0; }

static wchar_t *w8(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); w = NULL; }
    return w;
}

static DWORD WINAPI watchdog_main(void *arg) {
    bbf__net_conn *c = (bbf__net_conn *)arg;
    while (!InterlockedCompareExchange(&c->done, 0, 0)) {
        int why = 0;
        double dl;
        EnterCriticalSection(&c->lock);
        dl = c->deadline;
        LeaveCriticalSection(&c->lock);
        if (c->cancel && *c->cancel) why = 1;
        else if (bbf_now() > dl) why = 2;
        else if (!bbf__net_hop_valid(c->tok, c->grant)) why = 3;
        if (why) {
            EnterCriticalSection(&c->lock);
            if (!c->aborted) {
                c->aborted = why;
                if (c->in_call && c->request) {       /* unblock the worker; it never uses the handle again */
                    WinHttpCloseHandle(c->request);
                    c->request = NULL;
                }
            }
            LeaveCriticalSection(&c->lock);
            break;
        }
        Sleep(20);
    }
    return 0;
}

/* enter / leave a WinHTTP call on the request handle; NULL when the connection was aborted */
static HINTERNET call_begin(bbf__net_conn *c) {
    HINTERNET r = NULL;
    EnterCriticalSection(&c->lock);
    if (!c->aborted && c->request) { c->in_call = 1; r = c->request; }
    LeaveCriticalSection(&c->lock);
    return r;
}
/* F-36 (v1.3.0): returns the abort reason observed when the call ended (0 = not aborted). An abort that happened at any
 * point between call_begin and here — including the window before the worker entered WinHTTP, where the watchdog may
 * already have closed the handle value the worker then passed — overrides the call's own result: every caller treats
 * the call as failed and discards whatever it returned (bytes, status, headers). So no data or status obtained through
 * a handle the watchdog closed is ever used, whatever WinHTTP returned for the stale handle value. */
static int call_end(bbf__net_conn *c) {
    int why;
    EnterCriticalSection(&c->lock);
    c->in_call = 0;
    why = c->aborted;
    LeaveCriticalSection(&c->lock);
    return why;
}

static int fail(bbf__net_conn *c, const char *what, bbf_error *err) {
    DWORD e = GetLastError();
    int why;
    EnterCriticalSection(&c->lock);
    why = c->aborted;
    LeaveCriticalSection(&c->lock);
    if (why == 1) return bbf_err(err, BBF_CANCELLED, "net", "cancelled");
    if (why == 3) return bbf_err(err, BBF_E_FORBIDDEN, "net", "network authorization was revoked");
    if (why == 2 || e == ERROR_WINHTTP_TIMEOUT) return bbf_err(err, BBF_E_TIMEOUT, "net", "timed out (%s)", what);
    if (e == ERROR_WINHTTP_SECURE_CERT_REV_FAILED)
        return bbf_err(err, BBF_E_NETWORK, "net", "certificate revocation status unavailable: refused (hard-fail policy)");
    if (e == ERROR_WINHTTP_SECURE_CERT_REVOKED)
        return bbf_err(err, BBF_E_NETWORK, "net", "certificate revoked: refused");
    if (e == ERROR_WINHTTP_SECURE_FAILURE || e == ERROR_WINHTTP_SECURE_CERT_DATE_INVALID ||
        e == ERROR_WINHTTP_SECURE_CERT_CN_INVALID || e == ERROR_WINHTTP_SECURE_INVALID_CA ||
        e == ERROR_WINHTTP_SECURE_CHANNEL_ERROR || e == ERROR_WINHTTP_SECURE_INVALID_CERT ||
        e == ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE)
        return bbf_err(err, BBF_E_NETWORK, "net", "TLS verification failed (%lu): refused", (unsigned long)e);
    return bbf_err(err, BBF_E_NETWORK, "net", "%s failed (%lu)", what, (unsigned long)e);
}

/* a security policy call failed: fail closed before anything is sent */
static int policy_fail(bbf__net_conn *c, const char *what, bbf_error *err) {
    DWORD e = GetLastError();
    bbf__net_backend_close(c);
    return bbf_err(err, BBF_E_NETWORK, "net", "cannot establish %s (%lu): request not sent", what, (unsigned long)e);
}

static void parse_raw_headers(bbf__net_head *head, const wchar_t *raw) {
    int n = WideCharToMultiByte(CP_UTF8, 0, raw, -1, NULL, 0, NULL, NULL);
    char *s, *line;
    if (n <= 0 || (s = (char *)malloc((size_t)n)) == NULL) return;
    WideCharToMultiByte(CP_UTF8, 0, raw, -1, s, n, NULL, NULL);
    line = s;
    while (*line) {
        char *e = strstr(line, "\r\n"), *colon;
        size_t l = e ? (size_t)(e - line) : strlen(line);
        colon = memchr(line, ':', l);
        if (colon && colon != line) bbf__net_head_field(head, line, (size_t)(colon - line), colon + 1, l - (size_t)(colon + 1 - line));
        if (!e) break;
        line = e + 2;
    }
    free(s);
}

int bbf__net_backend_open(const bbf__net_hop *hop, bbf__net_head *head, bbf__net_conn **out, bbf_error *err) {
    URL_COMPONENTS uc;
    wchar_t *wurl, host[256], path[2048];
    bbf__net_conn *c;
    DWORD v, sz, status = 0;
    int secure, ms;
    *out = NULL;
    if (!bbf__net_header_value_ok(hop->accept, BBF__NET_HV_MAX) || !bbf__net_header_value_ok(hop->if_none_match, BBF__NET_HV_MAX))
        return bbf_err(err, BBF_E_ARG, "net", "header value refused");   /* defence in depth (F-24) */
    if (!(wurl = w8(hop->url))) return bbf_err(err, BBF_E_ARG, "net", "URL is not valid UTF-8");
    memset(&uc, 0, sizeof uc);
    uc.dwStructSize = sizeof uc;
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc)) { free(wurl); return bbf_err(err, BBF_E_ARG, "net", "URL cannot be parsed"); }
    free(wurl);
    secure = uc.nScheme == INTERNET_SCHEME_HTTPS;
    if (!secure && uc.nScheme != INTERNET_SCHEME_HTTP) return bbf_err(err, BBF_E_UNSUPPORTED, "net", "unsupported scheme");
    {   /* path + query (WinHttpCrackUrl splits them) */
        wchar_t *wu = w8(hop->url), *p, *q;
        if (!wu) return bbf_err(err, BBF_E_ARG, "net", "URL");
        p = wcsstr(wu, L"://");
        p = p ? p + 3 : wu;
        while (*p && *p != L'/' && *p != L'?' && *p != L'#') p++;
        q = wcschr(p, L'#');
        if (q) *q = 0;
        if (wcslen(p) >= 2048) { free(wu); return bbf_err(err, BBF_E_ARG, "net", "URL path too long"); }
        if (*p == L'?' || *p == 0) { path[0] = L'/'; wcscpy(path + 1, p); }
        else wcscpy(path, p);
        free(wu);
    }
    c = (bbf__net_conn *)calloc(1, sizeof *c);
    if (!c) return bbf_err(err, BBF_E_INTERNAL, "net", "out of memory");
    InitializeCriticalSection(&c->lock);
    c->cancel = hop->cancel;
    c->deadline = hop->deadline;
    c->tok = hop->auth_token;
    c->grant = hop->grant;
    c->incremental = hop->incremental;
    if (hop->method && !bbf__net_method_ok(hop->method)) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_ARG, "net", "method refused"); }
    if (hop->body_len > 0xFFFFFFFEull) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_UNSAFE, "net", "request body too large for one request"); }
    c->session = WinHttpOpen(L"Blueberry/0.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!c->session)
        c->session = WinHttpOpen(L"Blueberry/0.2", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!c->session) { int r = fail(c, "WinHttpOpen", err); bbf__net_backend_close(c); return r; }
    v = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(c->session, WINHTTP_OPTION_SECURE_PROTOCOLS, &v, sizeof v)) {
        v = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;                    /* stricter-or-equal fallback only */
        if (!WinHttpSetOption(c->session, WINHTTP_OPTION_SECURE_PROTOCOLS, &v, sizeof v)) return policy_fail(c, "TLS 1.2+ policy", err);
    }
    {
        double left = (hop->deadline - bbf_now()) * 1000.0;
        int cms = (int)hop->connect_timeout_ms;
        ms = left < 1 ? 1 : left > 0x7fffffff ? 0x7fffffff : (int)left;
        if (cms > ms) cms = ms;
        if (!WinHttpSetTimeouts(c->session, cms, cms, ms, ms)) return policy_fail(c, "timeouts", err);
    }
    c->connect = WinHttpConnect(c->session, host, uc.nPort, 0);
    if (!c->connect) { int r = fail(c, "WinHttpConnect", err); bbf__net_backend_close(c); return r; }
    {
        wchar_t wm[20];
        const char *m = hop->method ? hop->method : "GET";
        size_t i;
        for (i = 0; m[i] && i < 19; i++) wm[i] = (wchar_t)m[i];
        wm[i] = 0;
        c->request = WinHttpOpenRequest(c->connect, wm, path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                    secure ? WINHTTP_FLAG_SECURE : 0);
    }
    if (!c->request) { int r = fail(c, "WinHttpOpenRequest", err); bbf__net_backend_close(c); return r; }
    v = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!WinHttpSetOption(c->request, WINHTTP_OPTION_DISABLE_FEATURE, &v, sizeof v))
        return policy_fail(c, "disabled redirects/cookies/authentication", err);
    v = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
    if (!WinHttpSetOption(c->request, WINHTTP_OPTION_AUTOLOGON_POLICY, &v, sizeof v)) return policy_fail(c, "auto-logon policy", err);
    if (secure) {
        v = WINHTTP_ENABLE_SSL_REVOCATION;
        if (!WinHttpSetOption(c->request, WINHTTP_OPTION_ENABLE_FEATURE, &v, sizeof v)) return policy_fail(c, "certificate revocation checking", err);
    }
    {   /* request headers: exact length, values validated (F-24; PH03 extra headers validated by bbf_api); no silent
         * truncation */
        size_t cap = 3 * (BBF__NET_HV_MAX + 32) + (hop->headers ? strlen(hop->headers) : 0) + 64;
        char *h8 = (char *)malloc(cap);
        size_t n = 0;
        wchar_t *wh;
        if (!h8) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_INTERNAL, "net", "out of memory"); }
        h8[0] = 0;
        if (hop->accept) n += (size_t)snprintf(h8 + n, cap - n, "Accept: %s\r\n", hop->accept);
        if (hop->if_none_match) n += (size_t)snprintf(h8 + n, cap - n, "If-None-Match: %s\r\n", hop->if_none_match);
        if (hop->use_range) n += (size_t)snprintf(h8 + n, cap - n, "Range: bytes=%llu-\r\n", (unsigned long long)hop->range_from);
        if (hop->headers && n < cap) n += (size_t)snprintf(h8 + n, cap - n, "%s", hop->headers);
        if (n >= cap) { free(h8); bbf__net_backend_close(c); return bbf_err(err, BBF_E_ARG, "net", "request headers too long"); }
        if (n > 0) {
            if ((wh = w8(h8)) == NULL) { free(h8); bbf__net_backend_close(c); return bbf_err(err, BBF_E_ARG, "net", "header encoding"); }
            if (!WinHttpAddRequestHeaders(c->request, wh, (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) {
                free(wh);
                free(h8);
                return policy_fail(c, "request headers", err);
            }
            free(wh);
        }
        free(h8);
    }
    c->watchdog = CreateThread(NULL, 64 * 1024, watchdog_main, c, 0, NULL);
    if (!c->watchdog) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_INTERNAL, "net", "watchdog thread"); }
    {
        HINTERNET r;
        BOOL ok;
        if (!(r = call_begin(c))) { int rc = fail(c, "aborted", err); bbf__net_backend_close(c); return rc; }
        ok = WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, (DWORD)hop->body_len, 0);
        if (call_end(c)) ok = FALSE;
        if (!ok) { int rc = fail(c, "WinHttpSendRequest", err); bbf__net_backend_close(c); return rc; }
        head->request_sent = 1;          /* PH03: the head may have reached the server from here on */
        if (hop->body_len) {             /* PH03: streamed request body, bounded chunks, every write abortable */
            uint64_t left = hop->body_len;
            char *chunk = (char *)malloc(65536);
            if (!chunk || !hop->body_read) { free(chunk); bbf__net_backend_close(c); return bbf_err(err, BBF_E_ARG, "net", "request body"); }
            while (left > 0) {
                size_t got = 0;
                DWORD wrote = 0;
                int rrc = hop->body_read(hop->body_user, chunk, left < 65536 ? (size_t)left : 65536, &got, err);
                if (rrc != BBF_OK) { free(chunk); bbf__net_backend_close(c); return rrc; }
                if (got == 0 || got > left) { free(chunk); bbf__net_backend_close(c); return bbf_err(err, BBF_E_VERIFY, "net", "request body length changed while sending"); }
                if (!(r = call_begin(c))) { int rc = fail(c, "aborted", err); free(chunk); bbf__net_backend_close(c); return rc; }
                ok = WinHttpWriteData(r, chunk, (DWORD)got, &wrote);
                if (call_end(c)) ok = FALSE;
                if (!ok || wrote != (DWORD)got) { int rc = fail(c, "WinHttpWriteData", err); free(chunk); bbf__net_backend_close(c); return rc; }
                left -= got;
            }
            free(chunk);
        }
        if (!(r = call_begin(c))) { int rc = fail(c, "aborted", err); bbf__net_backend_close(c); return rc; }
        ok = WinHttpReceiveResponse(r, NULL);
        if (call_end(c)) ok = FALSE;
        if (!ok) { int rc = fail(c, "WinHttpReceiveResponse", err); bbf__net_backend_close(c); return rc; }
        if (!(r = call_begin(c))) { int rc = fail(c, "aborted", err); bbf__net_backend_close(c); return rc; }
        sz = sizeof status;
        ok = WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
        if (ok) {
            head->status = (int)status;
            sz = 0;
            WinHttpQueryHeaders(r, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, NULL, &sz, WINHTTP_NO_HEADER_INDEX);
            if (sz > 0 && sz < 256 * 1024) {
                wchar_t *raw = (wchar_t *)malloc(sz + sizeof(wchar_t));
                if (raw && WinHttpQueryHeaders(r, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, raw, &sz, WINHTTP_NO_HEADER_INDEX)) {
                    raw[sz / sizeof(wchar_t)] = 0;
                    parse_raw_headers(head, raw);
                }
                free(raw);
            }
        }
        if (call_end(c)) ok = FALSE;      /* F-36: headers read through an aborted handle are discarded */
        if (!ok) { int rc = fail(c, "status", err); bbf__net_backend_close(c); return rc; }
    }
    *out = c;
    return BBF_OK;
}

int bbf__net_backend_read(bbf__net_conn *c, void *buf, size_t cap, size_t *got, bbf_error *err) {
    DWORD n = 0, avail = 0, want = cap > 0x100000 ? 0x100000 : (DWORD)cap;
    BOOL ok;
    HINTERNET r;
    *got = 0;
    if (c->incremental) {            /* PH03 SSE: block until some bytes are available, then read only those */
        if (!(r = call_begin(c))) return fail(c, "aborted", err);
        ok = WinHttpQueryDataAvailable(r, &avail);
        if (call_end(c)) ok = FALSE;
        if (!ok) return fail(c, "WinHttpQueryDataAvailable", err);
        if (avail == 0) return BBF_OK;                 /* end of body */
        if (avail < want) want = avail;
    }
    r = call_begin(c);
    if (!r) return fail(c, "aborted", err);
    ok = WinHttpReadData(r, buf, want, &n);
    if (call_end(c)) { ok = FALSE; n = 0; }   /* F-36: bytes read through an aborted handle are never delivered */
    if (!ok) return fail(c, "WinHttpReadData", err);
    *got = n;
    return BBF_OK;
}

void bbf__net_backend_set_deadline(bbf__net_conn *c, double deadline) {
    if (!c) return;
    EnterCriticalSection(&c->lock);
    c->deadline = deadline;
    LeaveCriticalSection(&c->lock);
}

void bbf__net_backend_close(bbf__net_conn *c) {
    if (!c) return;
    InterlockedExchange(&c->done, 1);
    if (c->watchdog) { WaitForSingleObject(c->watchdog, INFINITE); CloseHandle(c->watchdog); }
    if (c->request) WinHttpCloseHandle(c->request);
    if (c->connect) WinHttpCloseHandle(c->connect);
    if (c->session) WinHttpCloseHandle(c->session);
    DeleteCriticalSection(&c->lock);
    free(c);
}
#else
typedef int bbf__net_winhttp_unused;
#endif
