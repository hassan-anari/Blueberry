/* Windows production network backend on WinHTTP (system HTTP stack). Owner: A-CORE. PH02-CR-002 D-01.
 * - TLS: system Schannel via WinHTTP, TLS 1.2+ (1.3 when the OS supports it); certificate chain, revocation-capable
 *   validation and host-name checks are WinHTTP defaults and are never relaxed: WINHTTP_OPTION_SECURITY_FLAGS is never
 *   set (bbf__net_tls_ignore_flags() == 0).
 * - Proxy: system configuration (WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, falling back to the default proxy settings).
 * - One hop per open: automatic redirects, cookies and authentication are disabled; no Accept-Encoding is sent (no
 *   transparent decompression, so byte bounds apply to what is received); automatic logon is never offered.
 * - Cancellation/deadline: a watchdog thread closes the request handle (the documented way to abort a synchronous
 *   WinHTTP call), so a blocked send/receive returns within ~50 ms of *cancel or the deadline. */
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
    int aborted;                    /* 1 cancel, 2 deadline */
    volatile int *cancel;
    double deadline;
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
        if (c->cancel && *c->cancel) why = 1;
        else if (bbf_now() > c->deadline) why = 2;
        if (why) {
            EnterCriticalSection(&c->lock);
            if (c->request && !c->aborted) {
                c->aborted = why;
                WinHttpCloseHandle(c->request);
                c->request = NULL;
            }
            LeaveCriticalSection(&c->lock);
            break;
        }
        Sleep(50);
    }
    return 0;
}

static HINTERNET req_of(bbf__net_conn *c) {
    HINTERNET r;
    EnterCriticalSection(&c->lock);
    r = c->request;
    LeaveCriticalSection(&c->lock);
    return r;
}

static int fail(bbf__net_conn *c, const char *what, bbf_error *err) {
    DWORD e = GetLastError();
    int why;
    EnterCriticalSection(&c->lock);
    why = c->aborted;
    LeaveCriticalSection(&c->lock);
    if (why == 1) return bbf_err(err, BBF_CANCELLED, "net", "cancelled");
    if (why == 2 || e == ERROR_WINHTTP_TIMEOUT) return bbf_err(err, BBF_E_TIMEOUT, "net", "timed out (%s)", what);
    if (e == ERROR_WINHTTP_SECURE_FAILURE || e == ERROR_WINHTTP_SECURE_CERT_DATE_INVALID ||
        e == ERROR_WINHTTP_SECURE_CERT_CN_INVALID || e == ERROR_WINHTTP_SECURE_INVALID_CA ||
        e == ERROR_WINHTTP_SECURE_CERT_REV_FAILED || e == ERROR_WINHTTP_SECURE_CHANNEL_ERROR ||
        e == ERROR_WINHTTP_SECURE_INVALID_CERT || e == ERROR_WINHTTP_SECURE_CERT_REVOKED ||
        e == ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE)
        return bbf_err(err, BBF_E_NETWORK, "net", "TLS verification failed (%lu): refused", (unsigned long)e);
    return bbf_err(err, BBF_E_NETWORK, "net", "%s failed (%lu)", what, (unsigned long)e);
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
    c->session = WinHttpOpen(L"Blueberry/0.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!c->session)
        c->session = WinHttpOpen(L"Blueberry/0.2", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!c->session) { int r = fail(c, "WinHttpOpen", err); bbf__net_backend_close(c); return r; }
    v = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(c->session, WINHTTP_OPTION_SECURE_PROTOCOLS, &v, sizeof v)) {
        v = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        if (!WinHttpSetOption(c->session, WINHTTP_OPTION_SECURE_PROTOCOLS, &v, sizeof v)) { int r = fail(c, "TLS 1.2 policy", err); bbf__net_backend_close(c); return r; }
    }
    {
        double left = (hop->deadline - bbf_now()) * 1000.0;
        int cms = (int)hop->connect_timeout_ms;
        ms = left < 1 ? 1 : left > 0x7fffffff ? 0x7fffffff : (int)left;
        if (cms > ms) cms = ms;
        WinHttpSetTimeouts(c->session, cms, cms, ms, ms);
    }
    c->connect = WinHttpConnect(c->session, host, uc.nPort, 0);
    if (!c->connect) { int r = fail(c, "WinHttpConnect", err); bbf__net_backend_close(c); return r; }
    c->request = WinHttpOpenRequest(c->connect, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                    secure ? WINHTTP_FLAG_SECURE : 0);
    if (!c->request) { int r = fail(c, "WinHttpOpenRequest", err); bbf__net_backend_close(c); return r; }
    v = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    WinHttpSetOption(c->request, WINHTTP_OPTION_DISABLE_FEATURE, &v, sizeof v);
    v = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
    WinHttpSetOption(c->request, WINHTTP_OPTION_AUTOLOGON_POLICY, &v, sizeof v);
    {
        char h8[512];
        int n = 0;
        wchar_t *wh;
        h8[0] = 0;
        if (hop->accept && strlen(hop->accept) < 200) n += snprintf(h8 + n, sizeof h8 - (size_t)n, "Accept: %s\r\n", hop->accept);
        if (hop->if_none_match && strlen(hop->if_none_match) < 150) n += snprintf(h8 + n, sizeof h8 - (size_t)n, "If-None-Match: %s\r\n", hop->if_none_match);
        if (hop->use_range) n += snprintf(h8 + n, sizeof h8 - (size_t)n, "Range: bytes=%llu-\r\n", (unsigned long long)hop->range_from);
        if (n > 0 && (wh = w8(h8)) != NULL) {
            WinHttpAddRequestHeaders(c->request, wh, (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
            free(wh);
        }
    }
    c->watchdog = CreateThread(NULL, 64 * 1024, watchdog_main, c, 0, NULL);
    if (!c->watchdog) { bbf__net_backend_close(c); return bbf_err(err, BBF_E_INTERNAL, "net", "watchdog thread"); }
    {
        HINTERNET r = req_of(c);
        if (!r || !WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
            int rc = fail(c, "WinHttpSendRequest", err); bbf__net_backend_close(c); return rc;
        }
        r = req_of(c);
        if (!r || !WinHttpReceiveResponse(r, NULL)) { int rc = fail(c, "WinHttpReceiveResponse", err); bbf__net_backend_close(c); return rc; }
        sz = sizeof status;
        r = req_of(c);
        if (!r || !WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX)) {
            int rc = fail(c, "status", err); bbf__net_backend_close(c); return rc;
        }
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
    *out = c;
    return BBF_OK;
}

int bbf__net_backend_read(bbf__net_conn *c, void *buf, size_t cap, size_t *got, bbf_error *err) {
    DWORD n = 0;
    HINTERNET r = req_of(c);
    *got = 0;
    if (!r || !WinHttpReadData(r, buf, cap > 0x100000 ? 0x100000 : (DWORD)cap, &n)) return fail(c, "WinHttpReadData", err);
    *got = n;
    return BBF_OK;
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
