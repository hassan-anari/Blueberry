/* PH06-G-QA01 independent QA host: platform layer (Windows x64 primary; POSIX only for local logic checks).
 * Independent of engines/media/harness: written from bbf_module.h / bbf_interop_v1.h and the product host rules in
 * MEDIA_ENGINE.md section 6 (absolute-path load, runtime bin on the DLL search path, unload only at active_work()==0). */
#ifndef QA_PLAT_H
#define QA_PLAT_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct qa_lib qa_lib;
/* loads module_path (absolute) with runtime_dir added to the DLL search path (Windows: AddDllDirectory +
 * LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS). Returns NULL and fills err on failure. */
qa_lib *qa_lib_load(const char *module_path, const char *runtime_dir, char *err, size_t cap);
void *qa_lib_sym(qa_lib *l, const char *name);
void qa_lib_unload(qa_lib *l);
/* load the runtime DLLs by name from runtime_dir (no module); pin=1 never frees them */
int qa_runtime_load_all(const char *runtime_dir, int pin, void *handles[8], char *err, size_t cap);
void qa_runtime_free_all(void *handles[8]);
void qa_set_default_dll_dirs(void);

double qa_now_ms(void);
void qa_sleep_ms(int ms);
int64_t qa_private_bytes(void);      /* process private bytes (Windows) / VmRSS (POSIX, approximation) */
int64_t qa_peak_ws(void);
int64_t qa_ws(void);                 /* current working set */
void qa_heap_trim(void);

typedef struct qa_thread qa_thread;
qa_thread *qa_thread_start(void (*fn)(void *), void *arg);
void qa_thread_join(qa_thread *t);

typedef struct qa_mutex qa_mutex;
qa_mutex *qa_mutex_new(void);
void qa_mutex_lock(qa_mutex *m);
void qa_mutex_unlock(qa_mutex *m);

int qa_setenv(const char *k, const char *v);   /* v NULL: unset */
int qa_file_exists(const char *utf8);
int qa_copy_file(const char *from_utf8, const char *to_utf8);
int qa_mkdirs(const char *utf8);
FILE *qa_fopen(const char *utf8, const char *mode);
int qa_abs_path(const char *in, char *out, size_t cap);
#endif
