/* Core unit test: URL/source policy (QA finding F-02). Owner: A-CORE. Includes every case of E's G0 probe
 * (docs/development/phase02/qa/evidence/g0/url-policy-probe-0b49942.log) with the corrected expectations. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif

static int fake_dl(void *u, const char *url, const char *dst, int resume, volatile int *cancel,
                   void (*progress)(void *, uint64_t, uint64_t), void *pu, bbf_error *err) {
    (void)u; (void)url; (void)dst; (void)resume; (void)cancel; (void)progress; (void)pu;
    return bbf_err(err, BBF_E_NETWORK, "test", "fixture transport never downloads");
}

int main(void) {
    static const struct { const char *url; int expect; } cases[] = {
        /* E G0 probe cases */
        { "http://127.0.0.1:8080/c.json", BBF_OK }, { "http://localhost/x", BBF_OK },
        { "http://127.0.0.1.evil.com/", BBF_E_FORBIDDEN }, { "http://localhost@evil.com/", BBF_E_FORBIDDEN },
        { "http://evil.com/", BBF_E_FORBIDDEN }, { "HTTP://evil.com/", BBF_E_FORBIDDEN },
        { "https://api.github.com/", BBF_E_UNAVAILABLE }, { "ftp://x/", BBF_E_UNSUPPORTED },
        { "http://[::1]:9/", BBF_OK }, { "http://[::1]evil.com/", BBF_E_ARG },
        { "\\\\attacker\\share\\pkg.zip", BBF_E_FORBIDDEN }, { "//attacker/share/pkg.zip", BBF_E_FORBIDDEN },
        { "C:\\pkgs\\a.zip", BBF_OK },
        /* additional hardening */
        { "\\\\?\\C:\\pkgs\\a.zip", BBF_E_FORBIDDEN }, { "\\\\.\\pipe\\x", BBF_E_FORBIDDEN },
        { "\\??\\C:\\x", BBF_E_FORBIDDEN }, { "/\\attacker\\share", BBF_E_FORBIDDEN }, { "\\/attacker/share", BBF_E_FORBIDDEN },
        { "C:/pkgs/a.zip", BBF_OK }, { "pkgs/a.zip", BBF_OK }, { "/home/u/pkgs/a.zip", BBF_OK },
        { "http://127.0.0.1\\@evil.com/", BBF_E_ARG }, { "http://127.0.0.1%2eevil.com/", BBF_E_ARG },
        { "http:///x", BBF_E_ARG }, { "http://:80/x", BBF_E_ARG }, { "http://127.0.0.1:/x", BBF_E_ARG },
        { "http://127.0.0.1:99999/x", BBF_E_ARG }, { "http://127.0.0.1:0/x", BBF_E_ARG }, { "http://127.0.0.1:8a/x", BBF_E_ARG },
        { "http://[::1/x", BBF_E_ARG }, { "http://[::1]", BBF_OK }, { "http://LOCALHOST/x", BBF_E_FORBIDDEN },
        { "http://127.0.0.1/x\ny", BBF_E_ARG }, { "file:///C:/x", BBF_E_UNSUPPORTED }, { "https://user@github.com/", BBF_E_FORBIDDEN },
        { "", BBF_E_ARG }
    };
    size_t i;
    bbf_error e;
    bbf_transport t;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int r = bbf_net_url_policy(cases[i].url, &e);
        if (r != cases[i].expect) printf("  case %u '%s' -> %s, expected %s\n", (unsigned)i, cases[i].url, bbf_status_name(r), bbf_status_name(cases[i].expect));
        CHECK_EQ_INT(r, cases[i].expect);
        if (r != BBF_OK) CHECK(e.code == r && e.message[0] != 0);
    }
    CHECK_EQ_INT(bbf_net_url_policy(NULL, &e), BBF_E_ARG);
    /* with a transport registered, a valid https URL is allowed; malformed ones still are not */
    memset(&t, 0, sizeof t);
    t.abi = 1; t.size = (uint32_t)sizeof t; t.name = "fixture"; t.download = fake_dl;
    CHECK_EQ_INT(bbf_net_set_transport(&t), BBF_OK);
    CHECK_EQ_INT(bbf_net_url_policy("https://api.github.com/repos/x/y/releases", &e), BBF_OK);
    CHECK_EQ_INT(bbf_net_url_policy("HTTPS://api.github.com/", &e), BBF_OK);
    CHECK_EQ_INT(bbf_net_url_policy("https://[::1]evil/", &e), BBF_E_ARG);
    CHECK_EQ_INT(bbf_net_url_policy("https://a@b/", &e), BBF_E_FORBIDDEN);
    t.size = 4;
    CHECK_EQ_INT(bbf_net_set_transport(&t), BBF_E_INCOMPATIBLE);
    CHECK_EQ_INT(bbf_net_set_transport(NULL), BBF_OK);
    CHECK_EQ_INT(bbf_net_url_policy("https://api.github.com/", &e), BBF_E_UNAVAILABLE);
    /* F-09: mapped network drives (Windows). CI maps one with "net use" when the runner allows it and passes the
     * letter in BB_TEST_REMOTE_DRIVE; otherwise that case is reported NOT RUN. */
#if defined(_WIN32)
    {
        const char *rd = getenv("BB_TEST_REMOTE_DRIVE");
        DWORD mask = GetLogicalDrives();
        char p[16];
        int letter;
        for (letter = 'Z'; letter >= 'D'; letter--) if (!(mask & (1u << (letter - 'A')))) break;
        snprintf(p, sizeof p, "%c:\\pkg.zip", letter);
        CHECK_EQ_INT(bbf_net_url_policy(p, &e), BBF_E_FORBIDDEN);          /* no such volume: fail closed */
        if (rd && rd[0]) {
            snprintf(p, sizeof p, "%c:\\pkg.zip", rd[0]);
            CHECK_EQ_INT(bbf_net_url_policy(p, &e), BBF_E_FORBIDDEN);
            printf("remote_drive=checked %c:\n", rd[0]);
        } else printf("remote_drive=NOT RUN (no mapped network drive available on this runner)\n");
    }
#else
    printf("remote_drive=NOT RUN (Windows-only check)\n");
#endif
    /* F-14: links are resolved, not only the lexical path */
    CHECK_EQ_INT(bbf_path_is_local(NULL, &e), BBF_E_ARG);
    CHECK_EQ_INT(bbf_path_is_local("\\\\server\\share\\x", &e), BBF_E_FORBIDDEN);
    CHECK_EQ_INT(bbf_path_is_local("relative/not/existing/yet.zip", &e), BBF_OK);
#if defined(_WIN32)
    {
        wchar_t tmp[MAX_PATH], base[MAX_PATH + 64], l_unc[MAX_PATH + 96], l_loc[MAX_PATH + 96], l_rel[MAX_PATH + 96], d_loc[MAX_PATH + 96];
        char u8[3 * (MAX_PATH + 128)];
        int made;
        GetTempPathW(MAX_PATH, tmp);
        swprintf(base, MAX_PATH + 64, L"%lsbb-link-%lu", tmp, (unsigned long)GetCurrentProcessId());
        CreateDirectoryW(base, NULL);
        swprintf(d_loc, MAX_PATH + 96, L"%ls\\real", base); CreateDirectoryW(d_loc, NULL);
        swprintf(l_unc, MAX_PATH + 96, L"%ls\\to_unc", base);
        swprintf(l_loc, MAX_PATH + 96, L"%ls\\to_local", base);
        swprintf(l_rel, MAX_PATH + 96, L"%ls\\rel_to_unc", base);
        /* 0x1 directory, 0x2 allow unprivileged (developer mode); creating a link never touches its target */
        made = CreateSymbolicLinkW(l_unc, L"\\\\localhost\\C$\\Windows", 0x1 | 0x2) != 0;
        if (made) {
            CreateSymbolicLinkW(l_loc, d_loc, 0x1 | 0x2);
            CreateSymbolicLinkW(l_rel, L"to_unc", 0x1 | 0x2);
            WideCharToMultiByte(CP_UTF8, 0, l_unc, -1, u8, sizeof u8, NULL, NULL); strcat(u8, "\\pkg.zip");
            CHECK_EQ_INT(bbf_path_is_local(u8, &e), BBF_E_FORBIDDEN);
            CHECK_EQ_INT(bbf_net_url_policy(u8, &e), BBF_E_FORBIDDEN);
            WideCharToMultiByte(CP_UTF8, 0, l_rel, -1, u8, sizeof u8, NULL, NULL); strcat(u8, "\\pkg.zip");
            CHECK_EQ_INT(bbf_path_is_local(u8, &e), BBF_E_FORBIDDEN);            /* relative link chain to UNC */
            WideCharToMultiByte(CP_UTF8, 0, l_loc, -1, u8, sizeof u8, NULL, NULL); strcat(u8, "\\pkg.zip");
            CHECK_EQ_INT(bbf_path_is_local(u8, &e), BBF_OK);                    /* local link to a local dir */
            printf("symlink_unc=checked\n");
            RemoveDirectoryW(l_rel); RemoveDirectoryW(l_loc); RemoveDirectoryW(l_unc);
        } else printf("symlink_unc=NOT RUN (CreateSymbolicLinkW refused: %lu)\n", (unsigned long)GetLastError());
        RemoveDirectoryW(d_loc); RemoveDirectoryW(base);
    }
#else
    {
        char base[256], p1[300], p2[300], p3[300], p4[300], q[400];
        snprintf(base, sizeof base, "/tmp/bb-link-%ld", (long)getpid());
        mkdir(base, 0700);
        snprintf(p1, sizeof p1, "%s/real", base); mkdir(p1, 0700);
        snprintf(p2, sizeof p2, "%s/to_local", base); CHECK(symlink("real", p2) == 0);
        snprintf(p3, sizeof p3, "%s/to_net", base); CHECK(symlink("//server/share", p3) == 0);
        snprintf(p4, sizeof p4, "%s/loop", base); CHECK(symlink("loop", p4) == 0);
        snprintf(q, sizeof q, "%s/pkg.zip", p2); CHECK_EQ_INT(bbf_path_is_local(q, &e), BBF_OK);
        snprintf(q, sizeof q, "%s/pkg.zip", p3); CHECK_EQ_INT(bbf_path_is_local(q, &e), BBF_E_FORBIDDEN);
        snprintf(q, sizeof q, "%s/pkg.zip", p4); CHECK_EQ_INT(bbf_path_is_local(q, &e), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(bbf_net_url_policy(q, &e), BBF_E_FORBIDDEN);
        unlink(p2); unlink(p3); unlink(p4); rmdir(p1); rmdir(base);
        printf("symlink_unc=NOT RUN (Windows-only; POSIX link resolution checked)\n");
    }
#endif
    return CHECK_DONE("test_url_policy");
}
