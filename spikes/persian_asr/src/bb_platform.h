/* Small platform layer (Windows / POSIX) for the Phase 01R-A spike: dynamic libraries, threads, time,
 * memory counters, directories, child processes. */
#ifndef BB_PLATFORM_H
#define BB_PLATFORM_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define BB_DLL_EXT ".dll"
#define BB_SEP '\\'
#else
#define BB_DLL_EXT ".so"
#define BB_SEP '/'
#endif

void *bb_dl_open(const char *path, char *err, size_t err_len);
void *bb_dl_sym(void *lib, const char *name);
void bb_dl_close(void *lib);

typedef struct bb_thread bb_thread;
bb_thread *bb_thread_start(void (*fn)(void *), void *arg);
void bb_thread_join(bb_thread *t);
typedef struct bb_mutex bb_mutex;
bb_mutex *bb_mutex_new(void);
void bb_mutex_lock(bb_mutex *m);
void bb_mutex_unlock(bb_mutex *m);
void bb_mutex_free(bb_mutex *m);
void bb_sleep_ms(int ms);

double bb_now(void);
void bb_proc_memory(uint64_t *peak_ws, uint64_t *peak_private, uint64_t *cur_ws, uint64_t *cur_private);

/* directory listing: calls fn(name, is_dir, user) for each entry except . and .. */
int bb_dir_list(const char *dir, void (*fn)(const char *name, int is_dir, void *user), void *user);
int bb_mkdirs(const char *path);
int bb_rmtree(const char *path);
int bb_file_exists(const char *path);
int bb_is_dir(const char *path);
int64_t bb_file_size(const char *path);
int bb_copy_file(const char *src, const char *dst);
int bb_rename(const char *src, const char *dst);
uint64_t bb_tree_bytes(const char *dir);
FILE *bb_fopen(const char *path, const char *mode); /* UTF-8 path */
char *bb_read_file(const char *path, size_t *len); /* malloc'd, NUL-terminated */
int bb_write_file_atomic(const char *path, const void *data, size_t len);
void bb_path_join(char *out, size_t cap, const char *a, const char *b);
const char *bb_exe_dir(void);

/* run a command line (argv NULL-terminated, UTF-8), optionally killable; returns exit code or -1 */
typedef struct bb_proc bb_proc;
bb_proc *bb_proc_spawn(const char *const *argv, const char *stdout_path);
int bb_proc_wait(bb_proc *p, int timeout_ms, int *exit_code); /* 1 finished, 0 timeout */
void bb_proc_kill(bb_proc *p);
void bb_proc_free(bb_proc *p);
int bb_run(const char *const *argv, const char *stdout_path); /* blocking */

#endif
