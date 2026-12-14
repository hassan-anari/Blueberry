/* Engineering host for the subtitle@1 module (I-SUBTITLE, PH06-I01): loads bb_subtitle.dll exactly as the product host
 * would (bbf_module_entry -> descriptor checks -> create -> query -> table checks), runs requests and accounts memory.
 * Never part of the module package. */
#ifndef BBSUB_HOST_H
#define BBSUB_HOST_H
#include "bbf/bbf_interop.h"   /* native contract 1.5.0: frozen v1 prefix + interop minor 1 (host services); PH06-IJ-ADOPT01 */
#include <stddef.h>
#include <stdint.h>

typedef struct bbsub_host {
    void *lib;
    const bbf_module_desc *desc;
    bbf_module_inst *inst;
    const bbf_engine_v1 *eng;
    bbf_host_api api;
    char packages_root[1024];
    char module_path[1024];
    int log_lines, log_errors;
} bbsub_host;

/* load + negotiate + create + query; returns BBF_OK or a status, err filled */
int bbsub_load(bbsub_host *h, const char *module_path, const char *packages_root, char *err, size_t cap);
int bbsub_unload(bbsub_host *h);   /* destroy (requires active_work == 0) + FreeLibrary; returns active_work seen */

typedef struct bbsub_res { int status; char *json; char err[512]; double ms; } bbsub_res;   /* json: harness copy (free) */
int bbsub_run(bbsub_host *h, const char *request, const char *const *paths, int npaths, const bbf_progress *pr, bbsub_res *r);
void bbsub_res_free(bbsub_res *r);

double bbsub_now(void);
void bbsub_sleep_ms(int ms);
uint64_t bbsub_private_bytes(void);
uint64_t bbsub_working_set(void);
char *bbsub_read(const char *path, size_t *len);
int bbsub_write(const char *path, const void *data, size_t len);
int bbsub_exists(const char *path);
int bbsub_mkdir(const char *path);
void bbsub_join(char *out, size_t cap, const char *a, const char *b);
int bbsub_remove(const char *path);
int bbsub_list_files(const char *dir, const char *prefix, char (*names)[256], int cap);

/* threads (concurrency test) */
typedef struct bbsub_thread bbsub_thread;
bbsub_thread *bbsub_thread_start(void (*fn)(void *), void *arg);
void bbsub_thread_join(bbsub_thread *t);
#endif
