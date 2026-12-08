/* Core unit test: bounded streaming file access + link detection (PH02-CR-002 D-02). Owner: A-CORE. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_activation.h"   /* bbf_process_id */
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

static char base[512];
static void P(char *out, const char *name) { snprintf(out, 1024, "%s/%s", base, name); }

int main(void) {
    char a[1024], b[1024], d[1024], l[1024];
    bbf_file *f = NULL;
    bbf_error e;
    size_t got;
    uint64_t sz;
    char buf[64];
    snprintf(base, sizeof base, "%s/file-%lu", BB_TEST_WORK_DIR, (unsigned long)bbf_process_id());
    bbf_rmtree(base);
    CHECK_EQ_INT(bbf_mkdirs(base), BBF_OK);
    P(a, "a.bin"); P(b, "b.bin"); P(d, "dir"); P(l, "link");

    /* argument checks */
    CHECK_EQ_INT(bbf_file_open(NULL, BBF_FILE_READ, 0, &f, &e), BBF_E_ARG);
    CHECK_EQ_INT(bbf_file_open(a, 9, 10, &f, &e), BBF_E_ARG);
    CHECK_EQ_INT(bbf_file_open(a, BBF_FILE_CREATE_NEW, 0, &f, &e), BBF_E_ARG);   /* writers state a bound */
    CHECK(f == NULL);
    CHECK_EQ_INT(bbf_file_open(a, BBF_FILE_READ, 0, &f, &e), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bbf_file_close(NULL), BBF_OK);
    CHECK_EQ_INT(bbf_path_is_link(NULL), BBF_E_ARG);
    CHECK_EQ_INT(bbf_path_is_link(a), BBF_E_NOT_FOUND);

    /* create-new, bounded writes */
    CHECK_EQ_INT(bbf_file_open(a, BBF_FILE_CREATE_NEW, 10, &f, &e), BBF_OK);
    CHECK_EQ_INT(bbf_file_write(f, "01234567", 8, &e), BBF_OK);
    CHECK_EQ_INT(bbf_file_write(f, "xyz", 3, &e), BBF_E_UNSAFE);                   /* would reach 11 > 10 */
    CHECK_EQ_INT(bbf_file_size(f, &sz), BBF_OK);
    CHECK_EQ_INT(sz, 8);
    CHECK_EQ_INT(bbf_file_write(f, "89", 2, &e), BBF_OK);                           /* exactly the bound */
    CHECK_EQ_INT(bbf_file_flush(f, &e), BBF_OK);
    CHECK_EQ_INT(bbf_file_close(f), BBF_OK);
    f = NULL;
    CHECK_EQ_INT(bbf_file_open(a, BBF_FILE_CREATE_NEW, 10, &f, &e), BBF_E_CONFLICT);  /* never replaces */
    CHECK_EQ_INT(bbf_path_is_link(a), 0);

    /* read back in pieces */
    CHECK_EQ_INT(bbf_file_open(a, BBF_FILE_READ, 0, &f, &e), BBF_OK);
    CHECK_EQ_INT(bbf_file_write(f, "x", 1, &e), BBF_E_STATE);
    CHECK_EQ_INT(bbf_file_read(f, buf, 4, &got, &e), BBF_OK);
    CHECK_EQ_INT(got, 4);
    CHECK(memcmp(buf, "0123", 4) == 0);
    CHECK_EQ_INT(bbf_file_read(f, buf, sizeof buf, &got, &e), BBF_OK);
    CHECK_EQ_INT(got, 6);
    CHECK(memcmp(buf, "456789", 6) == 0);
    CHECK_EQ_INT(bbf_file_read(f, buf, sizeof buf, &got, &e), BBF_OK);
    CHECK_EQ_INT(got, 0);                                                           /* EOF */
    bbf_file_close(f);

    /* append: existing bytes count against the bound; truncate empties */
    CHECK_EQ_INT(bbf_file_open(a, BBF_FILE_APPEND, 9, &f, &e), BBF_E_UNSAFE);       /* already 10 > 9 */
    CHECK_EQ_INT(bbf_file_open(a, BBF_FILE_APPEND, 12, &f, &e), BBF_OK);
    CHECK_EQ_INT(bbf_file_write(f, "AB", 2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_file_write(f, "C", 1, &e), BBF_E_UNSAFE);
    bbf_file_close(f);
    {
        char *data = NULL;
        size_t n = 0;
        CHECK_EQ_INT(bbf_read_file(a, &data, &n), BBF_OK);
        CHECK_EQ_INT(n, 12);
        CHECK(data && memcmp(data, "0123456789AB", 12) == 0);
        bbf_free(data);
    }
    CHECK_EQ_INT(bbf_file_open(a, BBF_FILE_TRUNCATE, 4, &f, &e), BBF_OK);
    CHECK_EQ_INT(bbf_file_size(f, &sz), BBF_OK);
    CHECK_EQ_INT(sz, 0);
    bbf_file_close(f);

    /* streaming a multi-MiB file in chunks */
    {
        static unsigned char chunk[65536];
        size_t i, total = 0, bad = 0;
        for (i = 0; i < sizeof chunk; i++) chunk[i] = (unsigned char)(i * 7u + 3u);
        CHECK_EQ_INT(bbf_file_open(b, BBF_FILE_CREATE_NEW, 80u * sizeof chunk, &f, &e), BBF_OK);
        for (i = 0; i < 80; i++) CHECK_EQ_INT(bbf_file_write(f, chunk, sizeof chunk, &e), BBF_OK);
        bbf_file_close(f);
        CHECK_EQ_INT(bbf_file_open(b, BBF_FILE_READ, 0, &f, &e), BBF_OK);
        for (;;) {
            unsigned char rb[40000];
            CHECK_EQ_INT(bbf_file_read(f, rb, sizeof rb, &got, &e), BBF_OK);
            if (!got) break;
            for (i = 0; i < got; i++) if (rb[i] != chunk[(total + i) % sizeof chunk]) bad++;
            total += got;
        }
        bbf_file_close(f);
        CHECK_EQ_INT(total, 80u * sizeof chunk);
        CHECK_EQ_INT(bad, 0);
    }

    /* F-26: a writer never modifies a file through a second hard link (checked on the handle, before truncation) */
    {
        char h1[1024], h2[1024], *data = NULL;
        size_t dn = 0;
        int made;
        P(h1, "precious.bin"); P(h2, "alias.part");
        CHECK_EQ_INT(bbf_write_file_atomic(h1, "PRECIOUS", 8), BBF_OK);
#if defined(_WIN32)
        {
            wchar_t w1[1024], w2[1024];
            MultiByteToWideChar(CP_UTF8, 0, h1, -1, w1, 1024);
            MultiByteToWideChar(CP_UTF8, 0, h2, -1, w2, 1024);
            made = CreateHardLinkW(w2, w1, NULL) != 0;
        }
#else
        made = link(h1, h2) == 0;
#endif
        if (made) {
            CHECK_EQ_INT(bbf_file_open(h2, BBF_FILE_TRUNCATE, 100, &f, &e), BBF_E_FORBIDDEN);
            CHECK_EQ_INT(bbf_file_open(h2, BBF_FILE_APPEND, 100, &f, &e), BBF_E_FORBIDDEN);
            CHECK_EQ_INT(bbf_file_open(h1, BBF_FILE_TRUNCATE, 100, &f, &e), BBF_E_FORBIDDEN);   /* either name */
            CHECK_EQ_INT(bbf_file_open(h2, BBF_FILE_CREATE_NEW, 100, &f, &e), BBF_E_CONFLICT);
            CHECK_EQ_INT(bbf_file_open(h2, BBF_FILE_READ, 0, &f, &e), BBF_OK);                  /* reading is fine */
            bbf_file_close(f);
            f = NULL;
            CHECK_EQ_INT(bbf_read_file(h1, &data, &dn), BBF_OK);
            CHECK(dn == 8 && data && !memcmp(data, "PRECIOUS", 8));
            bbf_free(data);
            bbf_remove(h2);
            CHECK_EQ_INT(bbf_remove(h2) == BBF_OK || !bbf_exists(h2), 1);
            CHECK_EQ_INT(bbf_file_open(h1, BBF_FILE_APPEND, 100, &f, &e), BBF_OK);              /* single link again */
            bbf_file_close(f);
            f = NULL;
            printf("file_hardlink=checked\n");
        } else printf("file_hardlink=NOT RUN\n");
    }

    /* directories are never opened as files */
    CHECK_EQ_INT(bbf_mkdirs(d), BBF_OK);
    CHECK(bbf_file_open(d, BBF_FILE_READ, 0, &f, &e) != BBF_OK);
    CHECK(f == NULL);
    CHECK_EQ_INT(bbf_path_is_link(d), 0);

    /* links: the final component is never followed */
#if defined(_WIN32)
    {
        wchar_t wl[1024], wa[1024];
        MultiByteToWideChar(CP_UTF8, 0, l, -1, wl, 1024);
        MultiByteToWideChar(CP_UTF8, 0, a, -1, wa, 1024);
        if (CreateSymbolicLinkW(wl, wa, 0x2 /* ALLOW_UNPRIVILEGED_CREATE */)) {
            CHECK_EQ_INT(bbf_path_is_link(l), 1);
            CHECK_EQ_INT(bbf_file_open(l, BBF_FILE_READ, 0, &f, &e), BBF_E_FORBIDDEN);
            CHECK_EQ_INT(bbf_file_open(l, BBF_FILE_APPEND, 100, &f, &e), BBF_E_FORBIDDEN);
            CHECK_EQ_INT(bbf_file_open(l, BBF_FILE_TRUNCATE, 100, &f, &e), BBF_E_FORBIDDEN);
            CHECK_EQ_INT(bbf_file_open(l, BBF_FILE_CREATE_NEW, 100, &f, &e), BBF_E_CONFLICT);
            DeleteFileW(wl);
            printf("file_symlink=checked\n");
        } else printf("file_symlink=NOT RUN (%lu)\n", (unsigned long)GetLastError());
        {   /* junction to a local directory: a link, never opened as a file */
            char cmd[3200], j[1024];
            P(j, "junc");
            snprintf(cmd, sizeof cmd, "cmd /c mklink /J \"%s\" \"%s\" >NUL 2>&1", j, d);
            {
                size_t k;
                for (k = 0; cmd[k]; k++) if (cmd[k] == '/' && k > 14) cmd[k] = '\\';
            }
            if (system(cmd) == 0 && bbf_path_is_link(j) == 1) {
                CHECK_EQ_INT(bbf_file_open(j, BBF_FILE_READ, 0, &f, &e), BBF_E_FORBIDDEN);
                printf("file_junction=checked\n");
            } else printf("file_junction=NOT RUN\n");
            {
                wchar_t wj[1024];
                MultiByteToWideChar(CP_UTF8, 0, j, -1, wj, 1024);
                RemoveDirectoryW(wj);
            }
        }
        CHECK_EQ_INT(bbf_file_open("\\\\localhost\\C$\\Windows\\win.ini", BBF_FILE_READ, 0, &f, &e), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(bbf_file_open("\\\\?\\C:\\Windows\\win.ini", BBF_FILE_READ, 0, &f, &e), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(bbf_file_open("NUL", BBF_FILE_READ, 0, &f, &e) == BBF_OK, 0);
    }
#else
    CHECK(symlink(a, l) == 0);
    CHECK_EQ_INT(bbf_path_is_link(l), 1);
    CHECK_EQ_INT(bbf_file_open(l, BBF_FILE_READ, 0, &f, &e), BBF_E_FORBIDDEN);
    CHECK_EQ_INT(bbf_file_open(l, BBF_FILE_APPEND, 100, &f, &e), BBF_E_FORBIDDEN);
    CHECK_EQ_INT(bbf_file_open(l, BBF_FILE_TRUNCATE, 100, &f, &e), BBF_E_FORBIDDEN);
    CHECK_EQ_INT(bbf_file_open(l, BBF_FILE_CREATE_NEW, 100, &f, &e), BBF_E_CONFLICT);
    unlink(l);
    CHECK(bbf_file_open("/dev/null", BBF_FILE_READ, 0, &f, &e) != BBF_OK);          /* not a regular file */
    printf("file_symlink=checked\n");
#endif
    bbf_rmtree(base);
    return CHECK_DONE("test_file");
}
