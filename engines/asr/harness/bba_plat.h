/* Minimal platform layer for the ASR harness (test/bench host only; never part of the engine).
 * Windows x64 (MinGW-w64 UCRT) is the product target; Linux is supported for development runs. */
#ifndef BBA_PLAT_H
#define BBA_PLAT_H
#include <stdint.h>
#include <stddef.h>

typedef struct bba_lib bba_lib;
bba_lib *bba_lib_open(const char *path, char *err, size_t cap);
void *bba_lib_sym(bba_lib *l, const char *name);
int bba_lib_close(bba_lib *l);          /* 0 ok */
int bba_lib_is_loaded(const char *path); /* 1 if the module image is still mapped in this process */

typedef struct bba_thread bba_thread;
bba_thread *bba_thread_start(void (*fn)(void *), void *arg);
void bba_thread_join(bba_thread *t);
uint64_t bba_thread_id(void);

double bba_now_ms(void);
int bba_setenv(const char *name, const char *value); /* value NULL: unset (process environment the module reads) */
void bba_sleep_ms(int ms);

typedef struct bba_mem {
    double ws_mb, peak_ws_mb, private_mb, peak_private_mb; /* decimal MB; peak_private 0 when unavailable */
    int threads, handles;                                  /* process thread / handle count (-1 unavailable) */
} bba_mem;
void bba_mem_now(bba_mem *m);
void bba_mem_reset_peak(void);  /* Windows: trims the WS so the next peak reflects new work (best effort) */

int bba_mkdirs(const char *path);
int bba_write_file(const char *path, const void *data, size_t n);
char *bba_read_file(const char *path, size_t *n);  /* malloc'd, NUL-terminated */
int bba_copy_file(const char *from, const char *to);
int bba_rmtree(const char *path);
#endif
