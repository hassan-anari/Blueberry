/* E-QA independent acceptance: PH02-CR-003 (contract v1.3.0) Core behaviour corrections F-34, F-35, F-36 (static), F-37
 * and REQ D-11 (workflow allow-list text). Owner: E-QA. The v1.3.0 contract-only interfaces (membership, verified pins,
 * D-09/D-10) have no implementation in the core tree: they are reviewed in CR003_REVIEW.md, not executed here.
 * IDs: AB (additive), TS (F-34 temp scheme), NP (F-35 partial preserved), RS (F-37 replace while read), AB-SRC (F-36), WF (D-11). */
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#endif
#include "qa.h"
#include "bbf/bbf_contract.h"
#if defined(BBF_CONTRACT_VERSION_MINOR) && BBF_CONTRACT_VERSION_MINOR >= 3
#include "bbf/bbf_net.h"
#include "bbf/bbf_activation.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_update.h"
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
#include <fcntl.h>
#include <dirent.h>
typedef int qsock;
#define QS_BAD (-1)
#define qclose close
#endif

static int has(const char *s, const char *n) { return s && n && strstr(s, n) != NULL; }
static char *slurp(const char *p, size_t *n) {
    char *d = NULL;
    size_t l = 0;
    if (bbf_read_file(p, &d, &l) != BBF_OK) return NULL;
    if (n) *n = l;
    return d;
}
static void wraw(const char *p, const void *d, size_t n) { FILE *f = qa_fopen(p, "wb"); if (f) { if (n) fwrite(d, 1, n, f); fclose(f); } }
static int same(const char *p, const void *d, size_t n) {
    size_t l = 0;
    char *x = slurp(p, &l);
    int ok = x && l == n && (n == 0 || !memcmp(x, d, n));
    bbf_free(x);
    return ok;
}

/* ------------------------------------------------------------------ directory scan (F-34) */
static int is_hex_nz(const char *s, size_t n) {   /* lowercase hex, no leading zero (except "0") */
    size_t i;
    if (!n) return 0;
    for (i = 0; i < n; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return !(n > 1 && s[0] == '0');
}
/* name == "<stem>.<pid>-<n>.tmp" with the documented formatting; returns 1 and the pid text */
static int parse_temp(const char *name, const char *stem, char *pid, size_t pcap) {
    size_t sl = strlen(stem), n = strlen(name);
    const char *a, *dash, *end;
    if (n < sl + 8 || strncmp(name, stem, sl) || name[sl] != '.' || strcmp(name + n - 4, ".tmp")) return 0;
    a = name + sl + 1; end = name + n - 4;
    dash = memchr(a, '-', (size_t)(end - a));
    if (!dash || !is_hex_nz(a, (size_t)(dash - a)) || !is_hex_nz(dash + 1, (size_t)(end - dash - 1))) return 0;
    if (pid) { size_t k = (size_t)(dash - a) < pcap - 1 ? (size_t)(dash - a) : pcap - 1; memcpy(pid, a, k); pid[k] = 0; }
    return 1;
}
/* counts: scheme matches for stem, and every entry ending in ".tmp"; first scheme pid in pid */
static int scan(const char *dir, const char *stem, int *any_tmp, char *pid, size_t pcap) {
    int count = 0, anyt = 0;
    char name[1200];
#if defined(_WIN32)
    wchar_t wq[1200];
    char q[1200];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    snprintf(q, sizeof q, "%s\\*", dir);
    if (!MultiByteToWideChar(CP_UTF8, 0, q, -1, wq, 1200)) return -1;
    h = FindFirstFileW(wq, &fd);
    if (h == INVALID_HANDLE_VALUE) return -1;
    do {
        if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, (int)sizeof name, NULL, NULL)) continue;
#else
    DIR *d = opendir(dir);
    struct dirent *de;
    if (!d) return -1;
    while ((de = readdir(d)) != NULL) {
        snprintf(name, sizeof name, "%s", de->d_name);
#endif
        if (strlen(name) > 4 && !strcmp(name + strlen(name) - 4, ".tmp")) anyt++;
        if (parse_temp(name, stem, count == 0 ? pid : NULL, pcap)) count++;
#if defined(_WIN32)
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    }
    closedir(d);
#endif
    if (any_tmp) *any_tmp = anyt;
    return count;
}

/* ------------------------------------------------------------------ loopback server: GET /ten -> "0123456789" */
static struct { qsock ls; int port; volatile int stop; } srv;
static void srv_main(void *arg) {
    (void)arg;
    while (!srv.stop) {
        char b[4096];
        qsock c = accept(srv.ls, NULL, NULL);
        if (c == QS_BAD) continue;
        if (srv.stop) { qclose(c); break; }
        (void)recv(c, b, sizeof b, 0);
        {
            const char *r = "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 10\r\n\r\n0123456789";
            (void)send(c, r, (int)strlen(r), 0);
        }
        qa_sleep_ms(10);
        qclose(c);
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
    a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(0x7f000001); a.sin_port = 0;
    if (bind(srv.ls, (struct sockaddr *)&a, sizeof a) != 0 || listen(srv.ls, 8) != 0) return 0;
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

/* ------------------------------------------------------------------ AB: additive v1.3.0 */
static void ab_cases(void) {
    qa_expect("AB-01", !strcmp(BBF_CONTRACT_VERSION, "1.6.0") && BBF_CONTRACT_VERSION_MINOR == 6, "contract version %s (1.3.0 CR-003 interfaces carried into 1.4.0, 1.5.0 and the 1.6.0 admission candidate)", BBF_CONTRACT_VERSION);
    if (sizeof(void *) == 8)
        qa_expect("AB-02", sizeof(bbf_pkgreg_commit_req) == 88 && sizeof(bbf_pkgreg_info) == 544,
                  "v1.2.0 registry structs unchanged (commit_req %u, info %u)", (unsigned)sizeof(bbf_pkgreg_commit_req), (unsigned)sizeof(bbf_pkgreg_info));
    {
        bbf_pkgreg_installed_change m;
        BBF_STRUCT_INIT_HEADER(m, bbf_pkgreg_installed_change, 1);
        qa_expect("AB-03", m.abi == 1 && m.size == sizeof m && m.reset == 0 && m.mark_valid == 0 && !m.add_id && !m.remove_id,
                  "new membership change struct is versioned (abi/size header) and zero-initialised by BBF_STRUCT_INIT_HEADER (%u bytes)", (unsigned)sizeof m);
    }
    printf("   note AB: membership, verified pins, D-09/D-10 are CONTRACT-ONLY in this tree (no implementation; not linked)\n");
}

/* ------------------------------------------------------------------ TS: F-34 */
static void ts_cases(const char *self, const char *dir) {
    char d[700], tgt[800], pidf[800], pid[32] = "", cpid[32] = "";
    int any = 0, n, code = 0, sp, i;
    char *cp;
    snprintf(d, sizeof d, "%s%cts dir فارسی", dir, '/');
    bbf_mkdirs(d);
    snprintf(tgt, sizeof tgt, "%s/settings.json", d);
    for (i = 0; i < 25; i++) bbf_write_file_atomic(tgt, "{\"v\":1}", 7);
    n = scan(d, "settings.json", &any, pid, sizeof pid);
    qa_expect("TS-01", n == 0 && any == 0, "after 25 replacements no temporary of any name remains (scheme %d, *.tmp %d)", n, any);
    /* a writer that dies between creation and rename leaves exactly one temporary named as documented */
    snprintf(pidf, sizeof pidf, "%s/child.pid", d);
#if defined(_WIN32)
    _putenv_s("QA_CR003_DIR", d); _putenv_s("BBF_CRASH_AT", "fs.atomic.before_rename");
#else
    setenv("QA_CR003_DIR", d, 1); setenv("BBF_CRASH_AT", "fs.atomic.before_rename", 1);
#endif
    sp = qa_spawn_self(self, "ts-child", &code);
#if defined(_WIN32)
    _putenv_s("BBF_CRASH_AT", ""); _putenv_s("QA_CR003_DIR", "");
#else
    unsetenv("BBF_CRASH_AT"); unsetenv("QA_CR003_DIR");
#endif
    cp = slurp(pidf, NULL);
    if (cp) { snprintf(cpid, sizeof cpid, "%s", cp); bbf_free(cp); }
    n = scan(d, "settings.json", &any, pid, sizeof pid);
    qa_expect("TS-02", sp == 0 && code == 77 && n == 1 && any == 1 && cpid[0] && !strcmp(pid, cpid) && same(tgt, "{\"v\":1}", 7),
              "crash before rename leaves exactly one '<path>.<pid hex>-<n hex>.tmp' (lowercase, no leading zeros) whose pid is the dead writer's (%s vs %s); target unchanged (exit %d)",
              pid, cpid, code);
    /* the scan is not vacuous: a non-matching name is not counted */
    {
        char np[900];
        int m;
        snprintf(np, sizeof np, "%s/settings.json.0abc-1.tmp", d);   /* leading zero: not the scheme */
        wraw(np, "x", 1);
        m = scan(d, "settings.json", &any, NULL, 0);
        qa_expect("TS-03", m == 1 && any == 2, "scheme parser rejects a leading-zero pid (scheme %d, *.tmp %d)", m, any);
    }
}
static int ts_child(void) {
    const char *d = getenv("QA_CR003_DIR");
    char p[900];
    char buf[32];
    if (!d || !*d) return 9;
    snprintf(p, sizeof p, "%s/child.pid", d);
    snprintf(buf, sizeof buf, "%lx", (unsigned long)bbf_process_id());
    wraw(p, buf, strlen(buf));
    snprintf(p, sizeof p, "%s/settings.json", d);
    bbf_write_file_atomic(p, "{\"v\":2}", 7);   /* must not return: BBF_CRASH_AT fires before the rename */
    return 8;
}

/* ------------------------------------------------------------------ NP: F-35 */
static void np_cases(const char *dir) {
    static const char partial[] = "E-QA\x00\x01\xfe\xff partial bytes 0123456789";
    const size_t pl = sizeof partial - 1;
    char part[800], url[200], longv[BBF_NET_HEADER_VALUE_MAX + 8];
    int resume, k, kept = 0, cases = 0, refused = 0;
    bbf_error e;
    snprintf(part, sizeof part, "%s/np.part", dir);
    snprintf(url, sizeof url, "http://127.0.0.1:%d/ten", srv.port);
    memset(longv, 'v', sizeof longv - 1); longv[sizeof longv - 1] = 0;
    for (resume = 0; resume <= 1; resume++) {
        for (k = 0; k < 13; k++) {
            bbf_net_request rq;
            bbf_net_response rs, *prs = &rs;
            int st;
            BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
            BBF_STRUCT_INIT_HEADER(rs, bbf_net_response, 1);
            rq.url = url; rq.max_bytes = 64; rq.total_timeout_ms = 5000;
            bbf_net_authorize(1, "E-QA NP");
            switch (k) {
            case 0: rq.accept = "x\r\nX-E: 1"; break;
            case 1: rq.if_none_match = "\"a\"\nX: 1"; break;
            case 2: rq.accept = "\x1b[31m"; break;
            case 3: rq.if_none_match = " lead"; break;
            case 4: rq.accept = longv; break;
            case 5: rq.max_bytes = 0; break;
            case 6: rq.url = NULL; break;
            case 7: rq.url = "file:///C:/Windows/win.ini"; break;
            case 8: rq.url = "ftp://127.0.0.1/x"; break;
            case 9: rq.size = 8; break;
            case 10: rs.abi = 9; break;
            case 11: rs.size = 4; break;
            default: bbf_net_authorize(0, "E-QA NP unauthorized"); break;   /* valid request, no authorization */
            }
                    wraw(part, partial, pl);
            st = bbf_net_download(&rq, part, resume, prs, &e);
            cases++;
            if (st != BBF_OK) refused++;
            if (same(part, partial, pl)) kept++;
            else printf("   NP detail: resume=%d case=%d -> %s: partial CHANGED\n", resume, k, bbf_status_name(st));
        }
    }
    qa_expect("NP-01", refused == cases && kept == cases, "F-35: %d invalid/unauthorized downloads (13 kinds x resume 0/1): all refused (%d) and the partial file byte-identical in %d",
              cases, refused, kept);
    {   /* control: the same partial, a valid authorized request: the download path still writes */
        bbf_net_request rq;
        int st;
        BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
        rq.url = url; rq.max_bytes = 10; rq.total_timeout_ms = 5000;
        bbf_net_authorize(1, "E-QA NP control");
        wraw(part, partial, pl);
        st = bbf_net_download(&rq, part, 0, NULL, &e);
        qa_expect("NP-02", st == BBF_OK && same(part, "0123456789", 10), "control: a valid request replaces the partial with the body (%s)", bbf_status_name(st));
        bbf_net_authorize(0, "E-QA NP done");
    }
}

/* ------------------------------------------------------------------ RS: F-37 */
typedef struct holder {
    const char *path;
    int share_delete;
    volatile int opened, go_on, done;
    int open_ok;
    uint64_t got;
    size_t bad;
    char first;
} holder;
static void holder_main(void *p) {
    holder *h = (holder *)p;
    unsigned char buf[65536];
#if defined(_WIN32)
    wchar_t w[2048];
    HANDLE f;
    DWORD n = 0;
    MultiByteToWideChar(CP_UTF8, 0, h->path, -1, w, 2048);
    if (w[0] != L'\\') {   /* QA fix (R13): raw Win32 opens of > MAX_PATH names need the \\?\ form */
        wchar_t full[2048];
        DWORD k, n2 = GetFullPathNameW(w, 2040, full + 4, NULL);
        if (n2 && n2 < 2040) { full[0] = L'\\'; full[1] = L'\\'; full[2] = L'?'; full[3] = L'\\'; for (k = 4; full[k]; k++) if (full[k] == L'/') full[k] = L'\\'; wcscpy(w, full); }
    }
    f = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | (h->share_delete ? FILE_SHARE_DELETE : 0), NULL, OPEN_EXISTING, 0, NULL);
    h->open_ok = f != INVALID_HANDLE_VALUE;
    if (h->open_ok && ReadFile(f, buf, 4096, &n, NULL)) { size_t i; h->first = (char)buf[0]; for (i = 0; i < n; i++) if (buf[i] != (unsigned char)h->first) h->bad++; h->got += n; }
    h->opened = 1;
    while (!h->go_on) qa_sleep_ms(2);
    while (h->open_ok && ReadFile(f, buf, sizeof buf, &n, NULL) && n) { size_t i; for (i = 0; i < n; i++) if (buf[i] != (unsigned char)h->first) h->bad++; h->got += n; }
    if (h->open_ok) CloseHandle(f);
#else
    int f = open(h->path, O_RDONLY);
    ssize_t n;
    h->open_ok = f >= 0;
    if (h->open_ok && (n = read(f, buf, 4096)) > 0) { ssize_t i; h->first = (char)buf[0]; for (i = 0; i < n; i++) if (buf[i] != (unsigned char)h->first) h->bad++; h->got += (uint64_t)n; }
    h->opened = 1;
    while (!h->go_on) qa_sleep_ms(2);
    while (h->open_ok && (n = read(f, buf, sizeof buf)) > 0) { ssize_t i; for (i = 0; i < n; i++) if (buf[i] != (unsigned char)h->first) h->bad++; h->got += (uint64_t)n; }
    if (h->open_ok) close(f);
#endif
    h->done = 1;
}
static char g_old[300000], g_new[120000];
/* replace `path` while a reader holds it; returns the write status and fills the holder */
static int replace_under_reader(const char *path, int share_delete, holder *h) {
    qa_thread_t t;
    int st;
    memset(h, 0, sizeof *h);
    h->path = path; h->share_delete = share_delete;
    t = qa_thread_start(holder_main, h);
    while (!h->opened) qa_sleep_ms(2);
    st = bbf_write_file_atomic(path, g_new, sizeof g_new);
    h->go_on = 1;
    qa_thread_join(t);
    return st;
}
static void rs_cases(const char *dir) {
    char d[700], p[900], other[900];
    holder h;
    int st, any = 0;
    memset(g_old, 'A', sizeof g_old); memset(g_new, 'B', sizeof g_new);
    snprintf(d, sizeof d, "%s/rs فارسی", dir);
    bbf_mkdirs(d);
    snprintf(p, sizeof p, "%s/doc.bin", d);
    bbf_write_file_atomic(p, g_old, sizeof g_old);
    st = replace_under_reader(p, 1, &h);
    qa_expect("RS-01", st == BBF_OK && h.open_ok && h.first == 'A' && h.bad == 0 && h.got == sizeof g_old,
              "replace while a delete-sharing reader holds the file: OK (%s); the reader saw only the old object, whole (%llu bytes, %u foreign)",
              bbf_status_name(st), (unsigned long long)h.got, (unsigned)h.bad);
    qa_expect("RS-02", same(p, g_new, sizeof g_new) && scan(d, "doc.bin", &any, NULL, 0) == 0 && any == 0,
              "a new reader sees the complete replacement; no temporary left");
    /* a holder WITHOUT delete sharing (another program): refused, destination intact, no temporary left */
    bbf_write_file_atomic(p, g_old, sizeof g_old);
    st = replace_under_reader(p, 0, &h);
#if defined(_WIN32)
    qa_expect("RS-03", st == BBF_E_BUSY && same(p, g_old, sizeof g_old) && scan(d, "doc.bin", &any, NULL, 0) == 0 && any == 0,
              "holder without delete sharing: BUSY, destination unchanged, temporary removed (%s)", bbf_status_name(st));
#else
    qa_expect("RS-03", st == BBF_OK && h.bad == 0 && scan(d, "doc.bin", &any, NULL, 0) == 0 && any == 0, "POSIX: rename-over with an open reader (%s)", bbf_status_name(st));
#endif
    /* hard-linked destination held open by a delete-sharing reader: the name is replaced, the other link keeps its bytes */
    snprintf(other, sizeof other, "%s/other-link.bin", d);
    bbf_write_file_atomic(p, g_old, sizeof g_old);
    bbf_remove(other);
    {
        int linked;
#if defined(_WIN32)
        wchar_t w1[1024], w2[1024];
        MultiByteToWideChar(CP_UTF8, 0, p, -1, w1, 1024); MultiByteToWideChar(CP_UTF8, 0, other, -1, w2, 1024);
        linked = CreateHardLinkW(w2, w1, NULL) != 0;
#else
        linked = link(p, other) == 0;
#endif
        if (linked) {
            st = replace_under_reader(p, 1, &h);
            qa_expect("RS-04", st == BBF_OK && same(other, g_old, sizeof g_old) && same(p, g_new, sizeof g_new) && h.bad == 0,
                      "hard-linked destination under a reader: name replaced, other link untouched (%s)", bbf_status_name(st));
        } else qa_blocked("RS-04", "cannot create a hard link");
    }
    /* destination is a directory: refused, nothing left behind */
    {
        char dd[900];
        snprintf(dd, sizeof dd, "%s/isdir", d);
        bbf_mkdirs(dd);
        st = bbf_write_file_atomic(dd, "x", 1);
        qa_expect("RS-05", st != BBF_OK && bbf_exists(dd) == 1 && scan(d, "isdir", &any, NULL, 0) == 0, "directory destination refused (%s), no temporary left",
                  bbf_status_name(st));
    }
    /* long destination (> 260 UTF-16 units) under a reader */
    {
        char lp[2000];
        size_t L;
        snprintf(lp, sizeof lp, "%s/", d);
        while ((L = strlen(lp)) < 330) { snprintf(lp + L, sizeof lp - L, "long-segment-0123456789/"); }
        L = strlen(lp); snprintf(lp + L, sizeof lp - L, "f.bin");
        {
            char parent[2000];
            char *s;
            snprintf(parent, sizeof parent, "%s", lp);
            s = strrchr(parent, '/'); if (s) *s = 0;
            bbf_mkdirs(parent);
        }
        st = bbf_write_file_atomic(lp, g_old, sizeof g_old);
        if (st == BBF_OK) {
            st = replace_under_reader(lp, 1, &h);
            printf("   RS-06 detail: open_ok=%d got=%llu bad=%u\n", h.open_ok, (unsigned long long)h.got, (unsigned)h.bad);
            qa_expect("RS-06", st == BBF_OK && h.open_ok && h.bad == 0 && h.got == sizeof g_old && same(lp, g_new, sizeof g_new),
                      "long path (%u bytes) replaced under a delete-sharing reader (%s)", (unsigned)strlen(lp), bbf_status_name(st));
        } else qa_fail("RS-06", "long-path setup write failed (%s)", bbf_status_name(st));
    }
#if defined(_WIN32)
    /* rooted form: documented fallback to MoveFileExW (v1.2.0 behaviour); must stay safe (all-or-nothing, no temp) */
    {
        char rp[1200];
        wchar_t w[1024], full[1100];
        snprintf(p, sizeof p, "%s/rooted.bin", d);
        bbf_write_file_atomic(p, g_old, sizeof g_old);
        MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 1024);
        if (GetFullPathNameW(w, 1100, full, NULL) && WideCharToMultiByte(CP_UTF8, 0, full, -1, rp + 4, (int)sizeof rp - 4, NULL, NULL)) {
            memcpy(rp, "\\\\?\\", 4);
            st = replace_under_reader(rp, 1, &h);
            {
                int whole = same(p, g_new, sizeof g_new) || same(p, g_old, sizeof g_old);
                qa_expect("RS-07", whole && h.bad == 0 && scan(d, "rooted.bin", &any, NULL, 0) == 0,
                          "rooted '\\\\?\\' destination (fallback path) under a reader -> %s; destination whole, no temporary left", bbf_status_name(st));
                printf("   observation RS-07: rooted form result %s (BUSY = v1.2.0 MoveFileExW fallback; OK = handle rename)\n", bbf_status_name(st));
            }
        } else qa_fail("RS-07", "setup");
    }
#endif
}

/* ------------------------------------------------------------------ static: F-36 and D-11 */
static void src_cases(void) {
    char p[900];
    char *s;
    snprintf(p, sizeof p, "%s/src/platform/bbf_net_winhttp.c", QA_SOURCE_DIR);
    s = slurp(p, NULL);
    if (s) {
        int total = 0, bare = 0;
        const char *q;
        for (q = strstr(s, "call_end(c)"); q; q = strstr(q + 1, "call_end(c)")) {
            const char *ls = q;
            while (ls > s && ls[-1] != '\n') ls--;
            total++;
            if (!has(ls, "if (call_end(c))") || strstr(ls, "if (call_end(c))") > q) bare++;
        }
        qa_expect("SRC-36", total >= 4 && bare == 0, "F-36: every WinHTTP call result is gated on call_end's abort report (%d calls, %d unchecked)", total, bare);
        bbf_free(s);
    } else qa_fail("SRC-36", "cannot read %s", p);
    snprintf(p, sizeof p, "%s/.github/workflows/phase02-build.yml", QA_SOURCE_DIR);
    s = slurp(p, NULL);
    if (s) {
        const char *want = "DLL Name: (KERNEL32|api-ms-win-crt-[a-z0-9-]+|ucrtbase|ADVAPI32|USER32|bcrypt|PSAPI|WS2_32|GDI32|IMM32|OPENGL32|dwmapi|ole32|oleaut32|comdlg32|SHELL32|UxTheme|WINHTTP)\\.dll";
        int n = 0;
        const char *q;
        for (q = strstr(s, "grep -v -i -E \"DLL Name: ("); q; q = strstr(q + 1, "grep -v -i -E \"DLL Name: (")) n++;
        qa_expect("WF-11", has(s, want) && n == 1 && has(s, "echo \"::error::unexpected DLL import\"; exit 1"),
                  "REQ D-11: the single import gate allows exactly the v1.2.0 set plus WINHTTP, and still fails on anything else");
        bbf_free(s);
    } else qa_blocked("WF-11", "workflow file not in this tree");
}

int main(int argc, char **argv) {
    char dir[512];
    bbf_error e;
    qa_thread_t t;
    if (argc == 2 && !strcmp(argv[1], "ts-child")) { bbf_platform_init(&e); return ts_child(); }
    qa_begin("cr003");
#if !defined(_WIN32)
    signal(SIGPIPE, SIG_IGN);
#endif
    bbf_platform_init(&e);
    if (qa_tmpdir(dir, sizeof dir, "cr003") != 0) { qa_fail("CR3-00", "temp dir"); return qa_end(); }
    ab_cases();
    ts_cases(argv[0], dir);
    rs_cases(dir);
    src_cases();
    if (!srv_start()) { qa_fail("NP-00", "loopback server"); return qa_end(); }
    t = qa_thread_start(srv_main, NULL);
    np_cases(dir);
    srv_stop(t);
    return qa_end();
}
#else
int main(void) {
    qa_begin("cr003");
    qa_unavailable("CR003-ALL", "contract v1.3.0 not in this tree");
    return qa_end();
}
#endif
