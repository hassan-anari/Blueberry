/* Core unit test: CR-C-05 long-path file operations and REQ-7 path refusal reasons (contract v1.2.0). Owner: A-CORE.
 * Long Persian/Unicode paths beyond MAX_PATH through every shared helper C uses, sharing-violation mapping, malformed
 * paths, security-sensitive variants (UNC, device, NT namespace, links) that must stay refused, and atomic writes that
 * replace (never write through) an existing link at the destination. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_activation.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

#if defined(_WIN32)
#define BBF_SEP '\\'
#else
#define BBF_SEP '/'
#endif
static char base[600];
/* "پروژه بلوبری" (Persian "Blueberry project") + spaces: 23 UTF-16 units per component */
#define FA "\xd9\xbe\xd8\xb1\xd9\x88\xda\x98\xd9\x87 \xd8\xa8\xd9\x84\xd9\x88\xd8\xa8\xd8\xb1\xdb\x8c - long"

static int reason_of(const char *p) {
    int r = -1;
    bbf_error e;
    bbf_path_check_local(p, &r, &e);
    return r;
}

int main(void) {
    char deep[4096], f1[4200], f2[4200], *data = NULL, hex[65];
    size_t n = 0, units;
    uint64_t bytes = 0;
    int i, r;
    bbf_error e;
    bbf_platform_init(NULL);
    snprintf(base, sizeof base, "%s/lp-%lu", BB_TEST_WORK_DIR, (unsigned long)bbf_process_id());
#if defined(_WIN32)
    { char *q; for (q = base; *q; q++) if (*q == '/') *q = '\\'; }
#endif
    bbf_rmtree(base);
    /* build a directory chain well beyond MAX_PATH (260) in UTF-16 units */
    strcpy(deep, base);
    for (i = 0; i < 14; i++) {
        size_t l = strlen(deep);
        snprintf(deep + l, sizeof deep - l, "%c%s %02d", '/', FA, i);
    }
#if defined(_WIN32)
    { char *q; for (q = deep; *q; q++) if (*q == '/') *q = '\\'; }
    units = (size_t)MultiByteToWideChar(CP_UTF8, 0, deep, -1, NULL, 0);
#else
    units = strlen(deep);
#endif
    printf("long_path_utf16_units=%lu\n", (unsigned long)units);
    CHECK(units > 300);
    CHECK_EQ_INT(bbf_mkdirs(deep), BBF_OK);
    CHECK_EQ_INT(bbf_exists(deep), 1);
    CHECK_EQ_INT(bbf_mkdirs(deep), BBF_OK);                                  /* idempotent */
    snprintf(f1, sizeof f1, "%s%c%s.json", deep, BBF_SEP, FA);
    snprintf(f2, sizeof f2, "%s%c%s-2.json", deep, BBF_SEP, FA);
    CHECK_EQ_INT(bbf_write_file_atomic(f1, "{\"a\":1}", 7), BBF_OK);
    CHECK_EQ_INT(bbf_exists(f1), 1);
    CHECK_EQ_INT(bbf_read_file(f1, &data, &n), BBF_OK);
    CHECK(n == 7 && data && !memcmp(data, "{\"a\":1}", 7));
    bbf_free(data); data = NULL;
    CHECK_EQ_INT(bbf_write_file_atomic(f1, "{\"a\":2}", 7), BBF_OK);       /* replace */
    CHECK_EQ_INT(bbf_sha256_file(f1, hex, &bytes), BBF_OK);
    CHECK_EQ_INT(bytes, 7);
    {
        char h2[65];
        CHECK_EQ_INT(bbf_sha256_hex("{\"a\":2}", 7, h2), BBF_OK);
        CHECK(!strcmp(hex, h2));
    }
    CHECK_EQ_INT(bbf_rename(f1, f2), BBF_OK);
    CHECK_EQ_INT(bbf_exists(f1), 0);
    CHECK_EQ_INT(bbf_exists(f2), 1);
    CHECK_EQ_INT(bbf_path_is_local(f2, &e), BBF_OK);                      /* the locality walk covers long paths */
    CHECK_EQ_INT(reason_of(f2), BBF_PATH_LOCAL);
    {
        bbf_file *f = NULL;
        CHECK_EQ_INT(bbf_file_open(f2, BBF_FILE_READ, 0, &f, &e), BBF_OK);
        bbf_file_close(f);
    }
    /* no temporary files are left next to the destination */
    {
        char probe[4300];
        snprintf(probe, sizeof probe, "%s.tmp", f2);
        CHECK_EQ_INT(bbf_exists(probe), 0);
    }
    CHECK_EQ_INT(bbf_remove(f2), BBF_OK);
    CHECK_EQ_INT(bbf_remove(f2), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bbf_read_file(f2, &data, &n), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bbf_sha256_file(f2, hex, &bytes), BBF_E_NOT_FOUND);

    /* sharing violation -> BBF_E_BUSY (Windows: another handle holds the file without sharing) */
#if defined(_WIN32)
    {
        wchar_t *w;
        HANDLE h;
        int len;
        char lp[4300];
        CHECK_EQ_INT(bbf_write_file_atomic(f1, "x", 1), BBF_OK);
        snprintf(lp, sizeof lp, "\\\\?\\%s", f1);
        len = MultiByteToWideChar(CP_UTF8, 0, lp, -1, NULL, 0);
        w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)len);
        MultiByteToWideChar(CP_UTF8, 0, lp, -1, w, len);
        h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        CHECK(h != INVALID_HANDLE_VALUE);
        CHECK_EQ_INT(bbf_sha256_file(f1, hex, &bytes), BBF_E_BUSY);
        CHECK_EQ_INT(bbf_read_file(f1, &data, &n), BBF_E_BUSY);
        CHECK_EQ_INT(bbf_remove(f1), BBF_E_BUSY);
        CloseHandle(h);
        free(w);
        CHECK_EQ_INT(bbf_remove(f1), BBF_OK);
        printf("sharing_violation=checked\n");
    }
#else
    printf("sharing_violation=NOT RUN (Windows-only semantics)\n");
#endif

    /* atomic write replaces, never writes through, a link or hard link at the destination (F-26) */
    {
        char other[4300], dst[4300];
        snprintf(other, sizeof other, "%s%cother.txt", deep, BBF_SEP);
        snprintf(dst, sizeof dst, "%s%cdst.txt", deep, BBF_SEP);
        CHECK_EQ_INT(bbf_write_file_atomic(other, "PRECIOUS", 8), BBF_OK);
#if defined(_WIN32)
        {
            wchar_t wd[2200], wo[2200];
            char a[4400], b[4400];
            snprintf(a, sizeof a, "\\\\?\\%s", dst); snprintf(b, sizeof b, "\\\\?\\%s", other);
            MultiByteToWideChar(CP_UTF8, 0, a, -1, wd, 2200);
            MultiByteToWideChar(CP_UTF8, 0, b, -1, wo, 2200);
            r = CreateHardLinkW(wd, wo, NULL) ? 0 : -1;
        }
#else
        r = link(other, dst);
#endif
        if (r == 0) {
            CHECK_EQ_INT(bbf_write_file_atomic(dst, "NEW", 3), BBF_OK);
            CHECK_EQ_INT(bbf_read_file(other, &data, &n), BBF_OK);
            CHECK(n == 8 && !memcmp(data, "PRECIOUS", 8));
            bbf_free(data); data = NULL;
            CHECK_EQ_INT(bbf_read_file(dst, &data, &n), BBF_OK);
            CHECK(n == 3 && !memcmp(data, "NEW", 3));
            bbf_free(data); data = NULL;
            printf("atomic_hardlink_dst=checked\n");
        } else printf("atomic_hardlink_dst=NOT RUN\n");
    }
    CHECK_EQ_INT(bbf_rmtree(base), BBF_OK);
    CHECK_EQ_INT(bbf_exists(base), 0);

    /* malformed paths */
    CHECK_EQ_INT(bbf_mkdirs(""), BBF_E_ARG);
    CHECK_EQ_INT(bbf_write_file_atomic(NULL, "x", 1), BBF_E_ARG);
#if defined(_WIN32)
    CHECK(bbf_write_file_atomic("C:\\bb-\xff\xfe-invalid.txt", "x", 1) != BBF_OK);   /* invalid UTF-8 never guessed */
    CHECK(bbf_read_file("C:\\bb-\xc3-invalid.txt", &data, &n) != BBF_OK);
#endif

    /* REQ-7: stable refusal reasons; bbf_path_is_local status unchanged */
    CHECK_EQ_INT(bbf_path_check_local("", &r, &e), BBF_E_ARG);
    CHECK_EQ_INT(r, BBF_PATH_INVALID);
    CHECK_EQ_INT(bbf_path_check_local(NULL, NULL, &e), BBF_E_ARG);
    CHECK_EQ_INT(reason_of("\\\\server\\share\\x.zip"), BBF_PATH_NETWORK);
    CHECK_EQ_INT(reason_of("//server/share/x.zip"), BBF_PATH_NETWORK);
    CHECK_EQ_INT(reason_of("\\\\?\\C:\\x.zip"), BBF_PATH_DEVICE);
    CHECK_EQ_INT(reason_of("\\\\.\\PIPE\\x"), BBF_PATH_DEVICE);
    CHECK_EQ_INT(reason_of("\\??\\C:\\x"), BBF_PATH_DEVICE);
    CHECK_EQ_INT(bbf_path_check_local("\\\\server\\share\\x", &r, &e), bbf_path_is_local("\\\\server\\share\\x", &e));
    CHECK(!strcmp(bbf_path_reason_name(BBF_PATH_ONLINE_ONLY), "ONLINE_ONLY"));
    CHECK(!strcmp(bbf_path_reason_name(BBF_PATH_UNSUPPORTED_LINK), "UNSUPPORTED_LINK"));
    CHECK(!strcmp(bbf_path_reason_name(99), "UNKNOWN_OR_UNSAFE"));
    {
        char lt[700];
        snprintf(lt, sizeof lt, "%s%clocal.txt", BB_TEST_WORK_DIR, BBF_SEP);
        CHECK_EQ_INT(bbf_path_check_local(lt, &r, &e), BBF_OK);
        CHECK_EQ_INT(r, BBF_PATH_LOCAL);
    }
#if defined(_WIN32)
    {
        DWORD drives = GetLogicalDrives();
        char letter = 0, p[16];
        for (i = 25; i >= 3; i--) if (!(drives & (1u << i))) { letter = (char)('A' + i); break; }
        if (letter) {
            snprintf(p, sizeof p, "%c:\\x.zip", letter);
            CHECK_EQ_INT(reason_of(p), BBF_PATH_INVALID);                 /* drive does not exist */
        }
        {
            char lnk[700];
            wchar_t wl[700];
            snprintf(lnk, sizeof lnk, "%s\\to_unc_%lu", BB_TEST_WORK_DIR, (unsigned long)bbf_process_id());
            { char *q; for (q = lnk; *q; q++) if (*q == '/') *q = '\\'; }
            MultiByteToWideChar(CP_UTF8, 0, lnk, -1, wl, 700);
            if (CreateSymbolicLinkW(wl, L"\\\\localhost\\C$\\Windows", 0x1 | 0x2)) {
                char inside[800];
                snprintf(inside, sizeof inside, "%s\\win.ini", lnk);
                CHECK_EQ_INT(bbf_path_check_local(inside, &r, &e), BBF_E_FORBIDDEN);
                CHECK_EQ_INT(r, BBF_PATH_NETWORK);
                RemoveDirectoryW(wl);
                printf("reason_link_unc=checked\n");
            } else printf("reason_link_unc=NOT RUN (%lu)\n", (unsigned long)GetLastError());
        }
        {
            const char *rd = getenv("BB_TEST_REMOTE_DRIVE");
            if (rd && rd[0] && rd[1] == ':') {
                char p2[16];
                snprintf(p2, sizeof p2, "%c:\\x.zip", rd[0]);
                CHECK_EQ_INT(reason_of(p2), BBF_PATH_NETWORK);
                printf("reason_remote_drive=checked %c:\n", rd[0]);
            } else printf("reason_remote_drive=NOT RUN\n");
        }
        printf("reason_online_only=NOT RUN (needs a real cloud provider placeholder; manual acceptance)\n");
    }
#else
    {
        char a[700], b[700];
        snprintf(a, sizeof a, "%s/r_net_%lu", BB_TEST_WORK_DIR, (unsigned long)bbf_process_id());
        snprintf(b, sizeof b, "%s/r_loop_%lu", BB_TEST_WORK_DIR, (unsigned long)bbf_process_id());
        unlink(a); unlink(b);
        CHECK(symlink("//server/share", a) == 0);
        CHECK(symlink(b, b) == 0);
        {
            char x[800];
            snprintf(x, sizeof x, "%s/x", a);
            CHECK_EQ_INT(reason_of(x), BBF_PATH_NETWORK);
            snprintf(x, sizeof x, "%s/x", b);
            CHECK_EQ_INT(reason_of(x), BBF_PATH_UNSUPPORTED_LINK);
        }
        unlink(a); unlink(b);
        printf("reason_link_unc=checked (POSIX)\n");
    }
#endif
    printf("long_paths=checked\n");
    return CHECK_DONE("test_longpath");
}
