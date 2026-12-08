/* Core unit test: platform seam (A1 port). Threads/mutex/condvar (timeout without spinning), filesystem (atomic write,
 * read, mkdirs, rmtree, join), data roots, disk space, temp cleanup, CSPRNG/UUID, process statistics, dynamic loading
 * of the injectable test module DLL through the real LoadLibraryExW/dlopen path + ABI negotiation, fault injection.
 * Owner: A-CORE. */
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_module.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <stdio.h>
#include <string.h>

typedef struct shared { bbf_mutex *m; bbf_cond *c; int counter, ready; } shared;

static void worker(void *arg) {
    shared *s = (shared *)arg;
    int i;
    for (i = 0; i < 10000; i++) { bbf_mutex_lock(s->m); s->counter++; bbf_mutex_unlock(s->m); }
    bbf_mutex_lock(s->m);
    s->ready++;
    bbf_cond_broadcast(s->c);
    bbf_mutex_unlock(s->m);
}

static void touch(const char *path, const char *text) { CHECK(bbf_write_file_atomic(path, text, strlen(text)) == BBF_OK); }

int main(void) {
    bbf_error e;
    char base[1024], p1[1100], p2[1200], *data = NULL;
    size_t len = 0;
    bbf_paths paths;
    CHECK(bbf_platform_init(&e) == BBF_OK);

    /* ---- threads, mutex, condition variable */
    {
        shared s;
        bbf_thread *t[4];
        int i, r;
        double t0;
        memset(&s, 0, sizeof s);
        s.m = bbf_mutex_new(); s.c = bbf_cond_new();
        CHECK(s.m && s.c);
        for (i = 0; i < 4; i++) t[i] = bbf_thread_start(worker, &s);
        bbf_mutex_lock(s.m);
        while (s.ready < 4) if (bbf_cond_wait(s.c, s.m, 5000) == BBF_E_TIMEOUT) break;
        bbf_mutex_unlock(s.m);
        for (i = 0; i < 4; i++) CHECK(bbf_thread_join(t[i]) == BBF_OK);
        CHECK_EQ_INT(s.counter, 40000);
        CHECK_EQ_INT(s.ready, 4);
        bbf_mutex_lock(s.m);
        t0 = bbf_now();
        r = bbf_cond_wait(s.c, s.m, 50);            /* nobody signals: bounded wait returns TIMEOUT */
        bbf_mutex_unlock(s.m);
        CHECK_EQ_INT(r, BBF_E_TIMEOUT);
        CHECK(bbf_now() - t0 >= 0.04);
        CHECK(bbf_thread_join(NULL) == BBF_E_ARG && bbf_cond_wait(NULL, s.m, 0) == BBF_E_ARG);
        bbf_cond_free(s.c); bbf_mutex_free(s.m);
        CHECK(bbf_thread_start(NULL, NULL) == NULL);
    }

    /* ---- filesystem (UTF-8 names incl. Persian) */
    CHECK(bbf_path_join(base, sizeof base, BB_TEST_WORK_DIR, "platform-test") == BBF_OK);
    bbf_rmtree(base);
    CHECK(bbf_mkdirs(base) == BBF_OK && bbf_exists(base));
    CHECK(bbf_path_join(p1, sizeof p1, base, "پوشه/nested/dir") == BBF_OK);
    CHECK(bbf_mkdirs(p1) == BBF_OK && bbf_exists(p1));
    CHECK(bbf_path_join(p2, sizeof p2, p1, "فایل.json") == BBF_OK);
    touch(p2, "{\"v\":1}");
    touch(p2, "{\"v\":2}");                         /* atomic replace of an existing file */
    CHECK(bbf_read_file(p2, &data, &len) == BBF_OK && len == 7 && strcmp(data, "{\"v\":2}") == 0);
    bbf_free(data);
    {
        char tmp[1300];
        snprintf(tmp, sizeof tmp, "%s.tmp", p2);
        CHECK(!bbf_exists(tmp));                      /* no leftover temp file */
    }
    CHECK(bbf_read_file("definitely/not/here.json", &data, &len) == BBF_E_NOT_FOUND && data == NULL);
    CHECK(bbf_remove(p2) == BBF_OK && !bbf_exists(p2));
    {
        char small[8];
        CHECK(bbf_path_join(small, sizeof small, "abcdef", "ghijk") == BBF_E_ARG && small[0] == 0);
    }

    /* ---- data roots under an explicit base (never the user's real profile in tests) */
    CHECK(bbf_paths_init(&paths, base, &e) == BBF_OK);
    CHECK(bbf_exists(bbf_root(&paths, BBF_ROOT_PACKAGES)) && bbf_exists(bbf_root(&paths, BBF_ROOT_LOGS)));
    CHECK(strstr(bbf_root(&paths, BBF_ROOT_TEMP), "temp") != NULL && !paths.portable);
    CHECK(strcmp(bbf_root(&paths, BBF_ROOT_COUNT), "") == 0);

    /* ---- disk space + temp cleanup */
    {
        uint64_t fb = 0;
        char old[1300], fresh[1300];
        CHECK(bbf_disk_free_bytes(base, &fb) == BBF_OK && fb > 0);
        CHECK(bbf_disk_free_bytes("Z:/no/such/volume/xyz", &fb) != BBF_OK || fb > 0);
        bbf_path_join(old, sizeof old, bbf_root(&paths, BBF_ROOT_TEMP), "stale.part");
        bbf_path_join(fresh, sizeof fresh, bbf_root(&paths, BBF_ROOT_TEMP), "fresh.part");
        touch(old, "x");
        touch(fresh, "y");
        CHECK(bbf_temp_cleanup(bbf_root(&paths, BBF_ROOT_TEMP), 3600) == 0);   /* both younger than 1 h */
        CHECK(bbf_temp_cleanup(bbf_root(&paths, BBF_ROOT_TEMP), -1) == BBF_E_ARG);
        bbf_sleep_ms(1100);
        CHECK(bbf_temp_cleanup(bbf_root(&paths, BBF_ROOT_TEMP), 0) == 2);       /* both older than 0 s */
        CHECK(!bbf_exists(old) && !bbf_exists(fresh));
    }

    /* ---- CSPRNG + UUID */
    {
        uint8_t a[32], b[32];
        char u1[37], u2[37];
        CHECK(bbf_random_bytes(a, sizeof a) == BBF_OK && bbf_random_bytes(b, sizeof b) == BBF_OK && memcmp(a, b, 32) != 0);
        CHECK(bbf_uuid_v4(u1) == BBF_OK && bbf_uuid_v4(u2) == BBF_OK && strcmp(u1, u2) != 0);
        CHECK(bbf_uuid_is_canonical(u1) && u1[14] == '4' && strchr("89ab", u1[19]) != NULL);
    }

    /* ---- process statistics */
    {
        bbf_proc_stats st;
        BBF_STRUCT_INIT_HEADER(st, bbf_proc_stats, 1);
        CHECK(bbf_proc_stats_get(&st) == BBF_OK);
        CHECK(st.working_set > 0 && st.threads >= 1 && st.handles > 0);
        st.size = 8;
        CHECK(bbf_proc_stats_get(&st) == BBF_E_INCOMPATIBLE);
    }

    /* ---- dynamic loading: the real DLL boundary with the injectable test module */
    {
        void *lib = bbf_dl_open(BB_TEST_MODULE_PATH, &e);
        CHECK(lib != NULL);
        if (!lib) printf("dl_open: %s\n", e.message);
        if (lib) {
            void *sym = bbf_dl_sym(lib, BBF_MODULE_ENTRY_SYMBOL);
            bbf_module_entry_fn entry;
            const bbf_module_desc *d;
            CHECK(sym != NULL);
            memcpy(&entry, &sym, sizeof entry);
            d = entry ? entry(BBF_MODULE_ABI) : NULL;
            CHECK(bbf_module_negotiate(d, BBF_MODULE_ABI, BBF_CORE_API_VERSION, &e) == BBF_OK);
            CHECK(entry && entry(BBF_MODULE_ABI + 1) == NULL);
            CHECK(bbf_dl_is_loaded(BB_TEST_MODULE_FILE));
            CHECK(bbf_dl_sym(lib, "no_such_symbol") == NULL);
            CHECK(bbf_dl_close(lib) == BBF_OK);
            CHECK(!bbf_dl_is_loaded(BB_TEST_MODULE_FILE));   /* unmapped after the only reference is closed */
        }
        CHECK(bbf_dl_open("no-such-module.dll", &e) == NULL && e.code == BBF_E_MODULE);
    }

    /* ---- fault injection (compiled only into test builds with BB_FAULT_INJECTION) */
    {
        int r = bbf_fault_set(BBF_FAULT_DISK_FULL, base, 0);
        if (r == BBF_OK) {
            CHECK(bbf_write_file_atomic(p2, "z", 1) == BBF_E_DISK_FULL && !bbf_exists(p2));
            bbf_fault_clear_all();
            CHECK(bbf_write_file_atomic(p2, "z", 1) == BBF_OK);
            CHECK(bbf_fault_set(BBF_FAULT_CLOCK_OFFSET, NULL, 3600000) == BBF_OK);
            {
                int64_t t = bbf_unix_ms();
                bbf_fault_clear_all();
                CHECK(t - bbf_unix_ms() > 3500000);
            }
            printf("fault_injection=on\n");
        } else {
            CHECK_EQ_INT(r, BBF_E_UNSUPPORTED);
            printf("fault_injection=off (NOT RUN: disk-full/clock cases)\n");
        }
    }
    CHECK(bbf_rmtree(base) == BBF_OK && !bbf_exists(base));
    return CHECK_DONE("test_platform");
}
