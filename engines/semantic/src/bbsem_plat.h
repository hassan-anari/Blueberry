/* J-SEMANTIC component-private platform layer (Windows x64 / POSIX): dynamic libraries, threads, mutex/condition,
 * atomics, monotonic time, process memory counters, UTF-8 file I/O. Adapted from PR #8 bb_platform (62cd866) and
 * reduced to what engines/semantic needs. Not a shared Core service. */
#ifndef BBSEM_PLAT_H
#define BBSEM_PLAT_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define BBSEM_DLL_EXT ".dll"
#else
#define BBSEM_DLL_EXT ".so"
#endif

void *bbsem_dl_open(const char *path, char *err, size_t err_len);
void *bbsem_dl_sym(void *lib, const char *name);
void bbsem_dl_close(void *lib);
/* PH06-J02 R3: after a load, verify that the module behind `lib` is the file at `path` and that the process resolves
 * the module's base name to this same module (no same-named module loaded earlier from elsewhere). Returns 1 verified,
 * 0 mismatch (got = the path actually used), -1 not checkable on this platform. */
int bbsem_dl_verify(void *lib, const char *path, char *got, size_t got_len);
/* read a whole file into memory, hashing the SAME bytes (no verify-then-reopen window). cancel polled per 1 MiB.
 * 0 ok, -1 io, -2 cancelled, -3 too big/no memory. *buf malloc'd (caller frees). */
int bbsem_read_hash(const char *path, size_t max_len, char **buf, size_t *len, char hex[65], volatile int *cancel);

typedef struct bbsem_thread bbsem_thread;
bbsem_thread *bbsem_thread_start(void (*fn)(void *), void *arg);
void bbsem_thread_join(bbsem_thread *t);
uint64_t bbsem_thread_self_id(void);

typedef struct bbsem_mutex bbsem_mutex;
bbsem_mutex *bbsem_mutex_new(void);
void bbsem_mutex_lock(bbsem_mutex *m);
void bbsem_mutex_unlock(bbsem_mutex *m);
void bbsem_mutex_free(bbsem_mutex *m);

typedef struct bbsem_cond bbsem_cond;
bbsem_cond *bbsem_cond_new(void);
/* returns 0 when signalled (or spurious), 1 on timeout; timeout_ms < 0 waits forever */
int bbsem_cond_wait(bbsem_cond *c, bbsem_mutex *m, int timeout_ms);
void bbsem_cond_broadcast(bbsem_cond *c);
void bbsem_cond_free(bbsem_cond *c);

int bbsem_atomic_load(const volatile int *p);
void bbsem_atomic_store(volatile int *p, int v);
int bbsem_atomic_add(volatile int *p, int d); /* returns new value */

void bbsem_sleep_ms(int ms);
double bbsem_now(void); /* seconds, monotonic */

typedef struct { uint64_t ws, private_bytes, peak_ws, peak_private; } bbsem_mem;
void bbsem_proc_memory(bbsem_mem *m);

FILE *bbsem_fopen(const char *path, const char *mode); /* UTF-8 path */
char *bbsem_read_file(const char *path, size_t *len, size_t max_len); /* malloc'd, NUL-terminated; NULL on error/too big */
int64_t bbsem_file_size(const char *path);
int bbsem_is_file(const char *path);
#endif
