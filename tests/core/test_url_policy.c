/* Core unit test: URL/source policy (QA finding F-02). Owner: A-CORE. Includes every case of E's G0 probe
 * (docs/development/phase02/qa/evidence/g0/url-policy-probe-0b49942.log) with the corrected expectations. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include "../../src/platform/bbf_platform_internal.h"   /* bbf__reparse_parse (A-owned internal seam) */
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

/* ---- F-14 regression: REPARSE_DATA_BUFFER parsing and buffer ownership (CI run 47978498690 use-after-free) ---- */
static void put16(unsigned char *b, size_t at, unsigned v) { b[at] = (unsigned char)(v & 0xFF); b[at + 1] = (unsigned char)(v >> 8); }
static void put32(unsigned char *b, size_t at, unsigned long v) { put16(b, at, (unsigned)(v & 0xFFFF)); put16(b, at + 2, (unsigned)(v >> 16)); }
/* builds a reparse buffer; `name` is ASCII written as UTF-16LE at the substitute-name offset `sub_off` */
static size_t mk_reparse(unsigned char *b, size_t cap, unsigned long tag, unsigned long flags, const char *name,
                         unsigned sub_off) {
    size_t path_at = tag == BBF__REPARSE_TAG_SYMLINK ? 20 : 16, nl = strlen(name), k, total;
    memset(b, 0xEE, cap);    /* poison: any read outside the declared data shows up as garbage */
    total = path_at + sub_off + 2 * nl;
    put32(b, 0, tag); put16(b, 4, (unsigned)(total - 8)); put16(b, 6, 0);
    put16(b, 8, sub_off); put16(b, 10, (unsigned)(2 * nl)); put16(b, 12, 0); put16(b, 14, 0);
    if (tag == BBF__REPARSE_TAG_SYMLINK) put32(b, 16, flags);
    for (k = 0; k < nl; k++) put16(b, path_at + sub_off + 2 * k, (unsigned char)name[k]);
    return total;
}
static int u16_eq(const uint16_t *w, const char *a) {
    size_t k;
    for (k = 0; a[k]; k++) if (w[k] != (unsigned char)a[k]) return 0;
    return w[k] == 0;
}
static void reparse_parser_tests(void) {
    unsigned char b[512], *heap;
    uint32_t tag, flags;
    uint16_t *t;
    size_t tl, n;
    /* symlink, absolute UNC target; the copy must stay valid after the raw buffer is freed (ownership regression) */
    heap = (unsigned char *)malloc(sizeof b);
    CHECK(heap != NULL);
    if (heap) {
        n = mk_reparse(heap, sizeof b, BBF__REPARSE_TAG_SYMLINK, 0, "\\??\\UNC\\localhost\\C$", 0);
        CHECK_EQ_INT(bbf__reparse_parse(heap, n, &tag, &flags, &t, &tl), BBF__REPARSE_OK);
        memset(heap, 0, sizeof b);
        free(heap);                                          /* raw buffer gone: tag/flags/target are copies */
        CHECK_EQ_INT((long long)tag, (long long)BBF__REPARSE_TAG_SYMLINK);
        CHECK_EQ_INT(flags, 0);
        CHECK(t != NULL && tl == strlen("\\??\\UNC\\localhost\\C$") && u16_eq(t, "\\??\\UNC\\localhost\\C$"));
        free(t);
    }
    /* relative symlink flag and a non-zero substitute offset */
    n = mk_reparse(b, sizeof b, BBF__REPARSE_TAG_SYMLINK, 1, "to_unc", 8);
    CHECK_EQ_INT(bbf__reparse_parse(b, n, &tag, &flags, &t, &tl), BBF__REPARSE_OK);
    CHECK_EQ_INT(flags, 1);
    CHECK(t && u16_eq(t, "to_unc"));
    free(t);
    /* junction / mount point */
    n = mk_reparse(b, sizeof b, BBF__REPARSE_TAG_MOUNT_POINT, 0, "\\??\\C:\\real", 0);
    CHECK_EQ_INT(bbf__reparse_parse(b, n, &tag, &flags, &t, &tl), BBF__REPARSE_OK);
    CHECK_EQ_INT((long long)tag, (long long)BBF__REPARSE_TAG_MOUNT_POINT);
    CHECK(t && u16_eq(t, "\\??\\C:\\real"));
    free(t);
    /* unsupported tag: the tag is still reported (it is used in the error AFTER the buffer is released) */
    n = mk_reparse(b, sizeof b, 0x9000001AUL /* cloud placeholder */, 0, "x", 0);
    put32(b, 0, 0x9000001AUL);
    CHECK_EQ_INT(bbf__reparse_parse(b, n, &tag, &flags, &t, &tl), BBF__REPARSE_UNSUPPORTED);
    CHECK_EQ_INT((long long)tag, 0x9000001AULL);
    CHECK(t == NULL);
    /* malformed: every one fails closed and returns no target */
    CHECK_EQ_INT(bbf__reparse_parse(NULL, 64, &tag, &flags, &t, &tl), BBF__REPARSE_MALFORMED);
    CHECK_EQ_INT(bbf__reparse_parse(b, 7, &tag, &flags, &t, &tl), BBF__REPARSE_MALFORMED);
    n = mk_reparse(b, sizeof b, BBF__REPARSE_TAG_SYMLINK, 0, "C:\\x", 0);
    CHECK_EQ_INT(bbf__reparse_parse(b, n - 1, &tag, &flags, &t, &tl), BBF__REPARSE_MALFORMED);      /* truncated */
    CHECK(t == NULL);
    put16(b, 10, 400);                                                                               /* sub_len past data */
    CHECK_EQ_INT(bbf__reparse_parse(b, n, &tag, &flags, &t, &tl), BBF__REPARSE_MALFORMED);
    n = mk_reparse(b, sizeof b, BBF__REPARSE_TAG_SYMLINK, 0, "C:\\x", 0);
    put16(b, 8, 1);                                                                                  /* odd offset */
    CHECK_EQ_INT(bbf__reparse_parse(b, n, &tag, &flags, &t, &tl), BBF__REPARSE_MALFORMED);
    n = mk_reparse(b, sizeof b, BBF__REPARSE_TAG_SYMLINK, 0, "C:\\x", 0);
    put16(b, 10, 0);                                                                                 /* empty target */
    CHECK_EQ_INT(bbf__reparse_parse(b, n, &tag, &flags, &t, &tl), BBF__REPARSE_MALFORMED);
    n = mk_reparse(b, sizeof b, BBF__REPARSE_TAG_SYMLINK, 0, "C:\\x", 0);
    put16(b, 4, 4);                                                                                  /* data shorter than header */
    CHECK_EQ_INT(bbf__reparse_parse(b, n, &tag, &flags, &t, &tl), BBF__REPARSE_MALFORMED);
    n = mk_reparse(b, sizeof b, BBF__REPARSE_TAG_SYMLINK, 0, "C:\\x", 0);
    put16(b, 20 + 2, 0);                                                                             /* embedded NUL */
    CHECK_EQ_INT(bbf__reparse_parse(b, n, &tag, &flags, &t, &tl), BBF__REPARSE_MALFORMED);
    CHECK(t == NULL);
    printf("reparse_parse=checked\n");
}

/* ---- F-21 regression: fail-closed NT / extended-length namespace classification of reparse targets ---- */
static int cls(const char *a, int relative, size_t *off) {
    uint16_t w[256];
    size_t k, n = strlen(a);
    for (k = 0; k < n && k < 255; k++) w[k] = (uint16_t)(unsigned char)a[k];
    return bbf__nt_target_classify(w, n, relative, off);
}
static void nt_namespace_tests(void) {
    static const char *forbidden_abs[] = {
        "\\??\\UNC\\localhost\\C$\\Windows", "\\??\\unc\\localhost\\C$", "\\??\\Unc\\h\\s", "\\\\?\\UNC\\h\\s", "\\\\?\\unc\\h\\s",
        "\\??\\Global\\UNC\\h\\s", "\\??\\global\\unc\\h\\s", "\\??\\GLOBAL\\C:\\x", "\\\\?\\Global\\C:\\x",
        "\\??\\GLOBALROOT\\Device\\Mup\\h\\s", "\\??\\globalroot\\device\\mup\\h", "\\\\?\\GlobalRoot\\Device\\HarddiskVolume1\\x",
        "\\Device\\Mup\\h\\s", "\\Device\\HarddiskVolume1\\x", "\\GLOBAL??\\C:\\x", "\\DosDevices\\C:\\x", "\\\\.\\C:\\x",
        "\\\\.\\pipe\\x", "\\??\\pipe\\x", "\\\\server\\share\\x", "\\Windows\\x", "C:\\x", "relative\\x", "",
        "\\??\\", "\\\\?\\", "\\??\\C", "\\??\\C:x", "\\??\\C:/x", "\\??\\1:\\x", "\\??\\CC:\\x", "/?\?/C:\\x", "\\?\\C:\\x",
        "\\?\?/C:\\x", "\\?/\\C:\\x", "\\\\?/C:\\x", "\\??\\Volume{}", "\\??\\Volume{0123456-89ab-cdef-0123-456789abcdef}",
        "\\??\\Volume{01234567-89ab-cdef-0123-456789abcdeg}\\", "\\??\\Volume{01234567-89ab-cdef-0123-456789abcdef}x",
        "\\??\\Volume{01234567_89ab-cdef-0123-456789abcdef}\\", "\\??\\Volum{01234567-89ab-cdef-0123-456789abcdef}\\",
        "\\??\\Volume01234567-89ab-cdef-0123-456789abcdef\\", "\\??\\..\\C:\\x", "\\??\\.\\C:\\x", "\\??\\\\C:\\x",
    };
    static const char *drive_ok[] = { "\\??\\C:\\x", "\\??\\c:\\x\\y", "\\\\?\\C:\\x", "\\\\?\\z:\\", "\\??\\D:" };
    static const char *vol_ok[] = {
        "\\??\\Volume{01234567-89ab-cdef-0123-456789abcdef}\\", "\\\\?\\volume{01234567-89AB-CDEF-0123-456789ABCDEF}\\x",
        "\\??\\VOLUME{01234567-89ab-cdef-0123-456789abcdef}",
    };
    size_t k, off;
    for (k = 0; k < sizeof forbidden_abs / sizeof *forbidden_abs; k++) {
        int c = cls(forbidden_abs[k], 0, &off);
        CHECK_EQ_INT(c, BBF__NT_FORBIDDEN);
        if (c != BBF__NT_FORBIDDEN) printf("  F-21 classify accepted: %s\n", forbidden_abs[k]);
    }
    for (k = 0; k < sizeof drive_ok / sizeof *drive_ok; k++) {
        off = 99;
        CHECK_EQ_INT(cls(drive_ok[k], 0, &off), BBF__NT_DRIVE);
        CHECK_EQ_INT(off, 4);
    }
    for (k = 0; k < sizeof vol_ok / sizeof *vol_ok; k++) {
        off = 99;
        CHECK_EQ_INT(cls(vol_ok[k], 0, &off), BBF__NT_VOLUME);
        CHECK_EQ_INT(off, 4);
    }
    /* relative symlinks: plain relative only; rooted, namespace, drive-relative or stream forms are ambiguous */
    CHECK_EQ_INT(cls("to_unc", 1, &off), BBF__NT_RELATIVE);
    CHECK_EQ_INT(cls("..\\real\\x", 1, &off), BBF__NT_RELATIVE);
    CHECK_EQ_INT(cls("\\Windows", 1, &off), BBF__NT_FORBIDDEN);
    CHECK_EQ_INT(cls("/x", 1, &off), BBF__NT_FORBIDDEN);
    CHECK_EQ_INT(cls("C:x", 1, &off), BBF__NT_FORBIDDEN);
    CHECK_EQ_INT(cls("a:stream", 1, &off), BBF__NT_FORBIDDEN);
    CHECK_EQ_INT(cls("\\??\\UNC\\h\\s", 1, &off), BBF__NT_FORBIDDEN);
    CHECK_EQ_INT(cls("", 1, &off), BBF__NT_FORBIDDEN);
    CHECK_EQ_INT(bbf__nt_target_classify(NULL, 4, 0, &off), BBF__NT_FORBIDDEN);
    {   /* embedded NUL never truncates into an accepted form */
        uint16_t w[] = { '\\', '?', '?', '\\', 'C', ':', '\\', 0, 'x' };
        CHECK_EQ_INT(bbf__nt_target_classify(w, 9, 0, &off), BBF__NT_FORBIDDEN);
    }
    printf("nt_namespace=checked\n");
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
    reparse_parser_tests();
    nt_namespace_tests();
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
            {
                /* junction (mount-point tag) coverage: a junction to a local dir is OK; a junction whose target holds a
                 * symlink to UNC is FORBIDDEN (the walk continues after resolving the junction) */
                wchar_t j_loc[MAX_PATH + 96], j_cmd[4 * MAX_PATH + 256], d_in[MAX_PATH + 96];
                swprintf(d_in, MAX_PATH + 96, L"%ls\\real\\inner_unc", base);
                swprintf(j_loc, MAX_PATH + 96, L"%ls\\junction", base);
                CreateSymbolicLinkW(d_in, L"\\\\localhost\\C$\\Windows", 0x1 | 0x2);
                swprintf(j_cmd, 4 * MAX_PATH + 256, L"cmd /c mklink /J \"%ls\" \"%ls\" >NUL 2>&1", j_loc, d_loc);
                DWORD ja;
                if (_wsystem(j_cmd) == 0 && (ja = GetFileAttributesW(j_loc)) != INVALID_FILE_ATTRIBUTES &&
                    (ja & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    WideCharToMultiByte(CP_UTF8, 0, j_loc, -1, u8, sizeof u8, NULL, NULL); strcat(u8, "\\pkg.zip");
                    CHECK_EQ_INT(bbf_path_is_local(u8, &e), BBF_OK);
                    WideCharToMultiByte(CP_UTF8, 0, j_loc, -1, u8, sizeof u8, NULL, NULL); strcat(u8, "\\inner_unc\\pkg.zip");
                    CHECK_EQ_INT(bbf_path_is_local(u8, &e), BBF_E_FORBIDDEN);
                    CHECK_EQ_INT(bbf_net_url_policy(u8, &e), BBF_E_FORBIDDEN);
                    printf("junction=checked\n");
                    RemoveDirectoryW(j_loc);
                } else printf("junction=NOT RUN (mklink /J failed)\n");
                RemoveDirectoryW(d_in);
            }
            {
                /* F-21 legitimate local forms stay allowed: symlink to \\?\Volume{GUID}\ (system volume), junction with a
                 * lower-case drive; a volume target with a ".." remainder is ambiguous -> FORBIDDEN */
                wchar_t vol[MAX_PATH], tgtw[MAX_PATH + 32], l_vol[MAX_PATH + 96], l_vdd[MAX_PATH + 96], j_lc[MAX_PATH + 96], cmd[4 * MAX_PATH + 256];
                DWORD ja2;
                swprintf(l_vol, MAX_PATH + 96, L"%ls\\to_volume", base);
                swprintf(l_vdd, MAX_PATH + 96, L"%ls\\to_volume_dotdot", base);
                swprintf(j_lc, MAX_PATH + 96, L"%ls\\junction_lc", base);
                if (GetVolumeNameForVolumeMountPointW(L"C:\\", vol, MAX_PATH)) {     /* "\\?\Volume{...}\" */
                    swprintf(tgtw, MAX_PATH + 32, L"%lsWindows", vol);
                    if (CreateSymbolicLinkW(l_vol, tgtw, 0x1 | 0x2)) {
                        WideCharToMultiByte(CP_UTF8, 0, l_vol, -1, u8, sizeof u8, NULL, NULL); strcat(u8, "\\win.ini");
                        CHECK_EQ_INT(bbf_path_is_local(u8, &e), BBF_OK);
                        printf("volume_guid_link=checked\n");
                        RemoveDirectoryW(l_vol);
                    } else printf("volume_guid_link=NOT RUN (%lu)\n", (unsigned long)GetLastError());
                    swprintf(tgtw, MAX_PATH + 32, L"%lsWindows\\..\\Windows", vol);
                    if (CreateSymbolicLinkW(l_vdd, tgtw, 0x1 | 0x2)) {
                        WideCharToMultiByte(CP_UTF8, 0, l_vdd, -1, u8, sizeof u8, NULL, NULL); strcat(u8, "\\win.ini");
                        CHECK_EQ_INT(bbf_path_is_local(u8, &e), BBF_E_FORBIDDEN);
                        RemoveDirectoryW(l_vdd);
                    }
                } else printf("volume_guid_link=NOT RUN (no volume name for C:)\n");
                {
                    wchar_t lc[MAX_PATH + 96];
                    wcscpy(lc, d_loc);
                    if (lc[0] >= L'A' && lc[0] <= L'Z') lc[0] = (wchar_t)(lc[0] + 32);
                    swprintf(cmd, 4 * MAX_PATH + 256, L"cmd /c mklink /J \"%ls\" \"%ls\" >NUL 2>&1", j_lc, lc);
                    if (_wsystem(cmd) == 0 && (ja2 = GetFileAttributesW(j_lc)) != INVALID_FILE_ATTRIBUTES &&
                        (ja2 & FILE_ATTRIBUTE_REPARSE_POINT)) {
                        WideCharToMultiByte(CP_UTF8, 0, j_lc, -1, u8, sizeof u8, NULL, NULL); strcat(u8, "\\pkg.zip");
                        CHECK_EQ_INT(bbf_path_is_local(u8, &e), BBF_OK);
                        printf("junction_lowercase_drive=checked\n");
                        RemoveDirectoryW(j_lc);
                    } else printf("junction_lowercase_drive=NOT RUN\n");
                }
            }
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
