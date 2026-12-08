/* E-QA network boundary (local-first, no provider calls, no implicit network): bbf_net_url_policy, transport
 * registration, availability hint. Includes G0 finding F-02 regression (UNC / // paths, malformed IPv6 authority).
 * Contract: bbf_platform.h network section (PR #9 policy). */
#include "qa.h"
#include "bbf/bbf_platform.h"

typedef struct { const char *id; const char *url; int want; const char *why; } qa_url_case;

static int dl_calls, get_calls;
static int fake_download(void *u, const char *url, const char *dst, int resume, volatile int *cancel,
                         void (*progress)(void *, uint64_t, uint64_t), void *pu, bbf_error *err) {
    (void)u; (void)url; (void)dst; (void)resume; (void)cancel; (void)progress; (void)pu; (void)err; dl_calls++; return BBF_E_NETWORK;
}
static int fake_get(void *u, const char *url, size_t mx, char **d, size_t *l, bbf_error *err) {
    (void)u; (void)url; (void)mx; (void)d; (void)l; (void)err; get_calls++; return BBF_E_NETWORK;
}

int main(void) {
    bbf_error e; int i;
    static const qa_url_case cases[] = {
        { "URL-01", "http://127.0.0.1:8080/catalog.json", BBF_OK, "loopback fixture IPv4" },
        { "URL-02", "http://localhost/x", BBF_OK, "loopback fixture name" },
        { "URL-03", "http://[::1]:9/x", BBF_OK, "loopback fixture IPv6" },
        { "URL-04", "http://example.com/x", BBF_E_FORBIDDEN, "plain http to a public host" },
        { "URL-05", "http://127.0.0.1.evil.example/x", BBF_E_FORBIDDEN, "loopback-prefixed public host" },
        { "URL-06", "http://localhost.evil.example/x", BBF_E_FORBIDDEN, "localhost-prefixed public host" },
        { "URL-07", "http://localhost@evil.example/x", BBF_E_FORBIDDEN, "credentials / userinfo host confusion" },
        { "URL-08", "http://user:pw@127.0.0.1/x", BBF_E_FORBIDDEN, "credentials in loopback URL" },
        { "URL-09", "ftp://example.com/x", BBF_E_UNSUPPORTED, "unsupported scheme" },
        { "URL-10", "file:///C:/x.zip", BBF_E_UNSUPPORTED, "file:// scheme" },
        { "URL-11", "", BBF_E_ARG, "empty URL" },
        { "URL-12", "C:\\pkgs\\a.zip", BBF_OK, "local drive path (offline import)" },
        { "URL-13", "pkgs/a.zip", BBF_OK, "relative local path" },
        /* F-02 regressions (G0 finding, owner A-CORE). Expected per local-first policy: no implicit network. */
        { "F02-01", "\\\\attacker\\share\\pkg.zip", BBF_E_FORBIDDEN, "UNC path = implicit SMB network access" },
        { "F02-02", "//attacker/share/pkg.zip", BBF_E_FORBIDDEN, "//host path = UNC on Windows" },
        { "F02-03", "\\\\?\\UNC\\attacker\\share\\pkg.zip", BBF_E_FORBIDDEN, "extended-length UNC" },
        { "F02-04", "\\\\.\\pipe\\x", BBF_E_FORBIDDEN, "device namespace" },
        { "F02-05", "http://[::1]evil.example/x", BBF_E_FORBIDDEN, "garbage after bracketed loopback host" },
        { "F02-06", "/\\attacker\\share\\pkg.zip", BBF_E_FORBIDDEN, "mixed-separator UNC" },
        { "F02-07", "\\??\\UNC\\attacker\\share\\x", BBF_E_FORBIDDEN, "NT object namespace path" },
        { "F02-08", "http://127.0.0.1:99999/x", BBF_E_ARG, "port out of range" },
        { "F02-09", "http://127.0.0.1%2eevil.example/x", BBF_E_ARG, "percent-encoded authority" },
        { "F02-10", "http://127.0.0.1\\@evil.example/x", BBF_E_FORBIDDEN, "backslash/userinfo confusion" },
    };
    qa_begin("net_policy");
    for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        int st = bbf_net_url_policy(cases[i].url, &e);
        int ok = (st == cases[i].want);
        /* F02-05: BBF_E_ARG is an acceptable rejection for a malformed authority */
        if (!ok && strcmp(cases[i].id, "F02-05") == 0 && st == BBF_E_ARG) ok = 1;
        if (!ok && strncmp(cases[i].id, "F02", 3) == 0 && (st == BBF_E_ARG || st == BBF_E_UNSUPPORTED)) ok = 1;
        if (st == BBF_E_NOT_IMPLEMENTED) qa_blocked(cases[i].id, "url policy not implemented");
        else qa_expect(cases[i].id, ok, "%s: \"%s\" -> %s (expected %s)", cases[i].why, cases[i].url, bbf_status_name(st),
                       bbf_status_name(cases[i].want));
    }
    qa_expect("URL-14", bbf_net_url_policy(NULL, &e) == BBF_E_ARG, "NULL URL -> ARG");
    {
        int st = bbf_net_url_policy("HTTP://example.com/x", &e);
        qa_expect("URL-15", st != BBF_OK, "upper-case scheme to public host is not allowed (%s)", bbf_status_name(st));
    }
    /* https without a registered transport is unavailable, never silently allowed */
    bbf_net_set_transport(NULL);
    qa_expect_status("NET-01", bbf_net_url_policy("https://example.com/c.json", &e), BBF_E_UNAVAILABLE,
                     "https:// without the production transport");
    {
        bbf_transport t; memset(&t, 0, sizeof t);
        t.abi = 1; t.size = (uint32_t)sizeof t; t.name = "qa-counting"; t.download = fake_download; t.get_small = fake_get;
        qa_expect_status("NET-02", bbf_net_set_transport(&t), BBF_OK, "register test transport");
        qa_expect_status("NET-03", bbf_net_url_policy("https://example.com/c.json", &e), BBF_OK, "https:// allowed once a transport exists");
        t.abi = 2;
        qa_expect_status("NET-04", bbf_net_set_transport(&t), BBF_E_INCOMPATIBLE, "transport with wrong ABI rejected");
        t.abi = 1; t.size = 8;
        qa_expect_status("NET-05", bbf_net_set_transport(&t), BBF_E_INCOMPATIBLE, "truncated transport rejected");
        t.size = (uint32_t)sizeof t; t.download = NULL;
        qa_expect_status("NET-06", bbf_net_set_transport(&t), BBF_E_INCOMPATIBLE, "transport without download rejected");
        qa_expect("NET-07", dl_calls == 0 && get_calls == 0, "policy checks never perform a transfer (calls=%d/%d)", dl_calls, get_calls);
        bbf_net_set_transport(NULL);
        qa_expect_status("NET-08", bbf_net_url_policy("https://example.com/c.json", &e), BBF_E_UNAVAILABLE, "transport removal takes effect");
    }
    qa_expect("NET-09", bbf_net_available() == 0 || bbf_net_available() == 1, "availability hint is a boolean, never a network call");
#if defined(_WIN32)
    {   /* F-09 (contract v1.1.0): mapped network drives. BB_TEST_REMOTE_DRIVE is set by CI when it mapped one (net use). */
        const char *rd = getenv("BB_TEST_REMOTE_DRIVE");
        DWORD drives = GetLogicalDrives(); char unused = 0, p[64]; int c;
        for (c = 'Z'; c >= 'D' && !unused; c--) if (!(drives & (1u << (c - 'A')))) unused = (char)c;
#if BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1
        /* QA fix 2026-12-08: mapped-drive refusal is contract v1.1.0 (F-09); a v1.0.0 tree does not promise it */
        qa_unavailable("F09-01..03", "contract %s in this tree; mapped-drive refusal is v1.1.0", BBF_CONTRACT_VERSION);
        (void)rd; unused = 0;
        if (0) {
#else
        if (unused) {
#endif
            snprintf(p, sizeof p, "%c:\\bbqa\\pkg.zip", unused);
            qa_expect_status("F09-01", bbf_net_url_policy(p, &e), BBF_E_FORBIDDEN, "drive letter that does not exist (cannot classify) fails closed");
        }
        qa_expect_status("F09-02", bbf_net_url_policy("C:\\Windows\\Temp\\bbqa.zip", &e), BBF_OK, "fixed local drive stays allowed");
#if BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1
        if (0) {
#else
        if (rd && rd[0] && rd[1] == ':') {
#endif
            static const char *fmt[] = { "%c:\\bbqa\\pkg.zip", "%c:/bbqa/pkg.zip", "%c:bbqa\\pkg.zip", "%c:", "%c:\\..\\..\\pkg.zip" };
            int i, ok = 1, st = 0; char low[64];
            for (i = 0; i < 5; i++) {
                snprintf(p, sizeof p, fmt[i], rd[0]);
                if ((st = bbf_net_url_policy(p, &e)) != BBF_E_FORBIDDEN) { ok = 0; break; }
            }
            snprintf(low, sizeof low, "%c:\\x", rd[0] | 0x20);
            qa_expect("F09-03", ok && bbf_net_url_policy(low, &e) == BBF_E_FORBIDDEN,
                      "mapped network drive %s refused in every spelling (drive-relative, forward slash, bare, dot-dot, lower case)%s%s",
                      rd, ok ? "" : ": accepted ", ok ? "" : p);
            (void)st;
        } else printf("   note: F09-03 NOT RUN (no mapped network drive in this environment; CI maps one)\n");
        {   /* reparse-point bypass: a local directory symlink whose target is a UNC share */
            char dir[512], link[600];
            wchar_t wl[600], wt[64];
            if (qa_tmpdir(dir, sizeof dir, "reparse") == 0) {
                snprintf(link, sizeof link, "%s\\to-unc", dir);
                MultiByteToWideChar(CP_UTF8, 0, link, -1, wl, 600);
                MultiByteToWideChar(CP_UTF8, 0, "\\\\localhost\\C$\\Windows", -1, wt, 64);
                if (CreateSymbolicLinkW(wl, wt, 0x1 | 0x2)) {
                    int st;
                    snprintf(p, sizeof p, "%s", "");
                    snprintf(link + strlen(link), sizeof link - strlen(link), "\\win.ini");
                    st = bbf_net_url_policy(link, &e);
                    if (st == BBF_E_FORBIDDEN) qa_pass("F09-04", "path through a local symlink to a UNC share refused");
                    else qa_open("F09-04", "path through a local directory symlink to \\\\localhost\\C$ -> %s: the policy is lexical (contract v1.1.0 "
                                 "names UNC/device/NT/mapped-drive paths only); reparse targets are not resolved (A2 review F-14)", bbf_status_name(st));
                    RemoveDirectoryW(wl);
                } else printf("   note: F09-04 NOT RUN (CreateSymbolicLinkW failed: %lu)\n", (unsigned long)GetLastError());
            }
        }
    }
#endif
    return qa_end();
}
