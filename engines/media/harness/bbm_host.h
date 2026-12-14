/* G-MEDIA engineering host: loads the media module exactly like the product host will (absolute-path load, runtime
 * package directory added to the DLL search, descriptor negotiation, create/query/destroy on the main thread) and
 * exposes small platform helpers for the harness and tests. Not product code; never shipped in the module package. */
#ifndef BBM_HOST_H
#define BBM_HOST_H
#include "bbf/bbf_module.h"
#include "bbf/bbf_interop.h"   /* native contract 1.5.0: frozen interop v1 + minor 1 */
#include <stdint.h>
#include <stdio.h>

typedef struct bbm_host {
    void *dll;
    const bbf_module_desc *desc;
    bbf_module_inst *inst;
    const bbf_media_v1 *media;
    bbf_host_api api;
    double load_ms, create_ms;
} bbm_host;

/* runtime_dir: directory holding the shared FFmpeg DLLs (runtime.ffmpeg-min payload/bin), NULL = beside the module */
int bbm_host_load(bbm_host *h, const char *module_path, const char *runtime_dir, char *err, size_t cap);
/* destroy (only when active_work()==0, else BBF_E_BUSY and nothing unloaded) + unload; returns BBF_OK/BBF_E_BUSY */
int bbm_host_unload(bbm_host *h, double *teardown_ms);
void bbm_host_set_log(FILE *f, int echo);   /* where module log lines go (also kept in a ring for tests) */
int bbm_host_log_contains(const char *needle);
/* copies the newest captured module log line containing needle; 1 if found */
int bbm_host_log_find(const char *needle, char *out, size_t cap);
void bbm_host_log_clear(void);

/* platform */
double bbm_now_ms(void);
void bbm_sleep_ms(int ms);
typedef struct bbm_mem { int64_t private_bytes, working_set, peak_working_set; } bbm_mem;
void bbm_mem_now(bbm_mem *m);
void bbm_heap_trim(void);          /* returns free heap pages to the OS where the CRT allows (diagnostics) */
double bbm_cpu_ms(void);           /* process user+kernel CPU time */
typedef struct bbm_thread bbm_thread;
bbm_thread *bbm_thread_start(void (*fn)(void *), void *arg);
void bbm_thread_join(bbm_thread *t);
int bbm_file_exists(const char *p);
int bbm_setenv(const char *k, const char *v);
void bbm_getenv(const char *k, char *out, size_t cap);   /* process environment, "" when unset */
/* loads the six runtime DLLs once and never frees them (soak diagnostics) */
void bbm_pin_runtime(const char *runtime_dir);
#endif
