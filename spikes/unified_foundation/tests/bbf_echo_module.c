/* Test fixture native module (bbf_echo.dll): exercises the real LoadLibrary / ABI / lifecycle path with a module
 * that owns a worker thread, so the registry's refusal to unload while work is active is tested for real. */
#include "bbf/bbf_module.h"
#include "bbf/bbf_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct bbf_echo_v1 {
    uint32_t abi, size;
    int (*start_worker)(bbf_module_inst *m);   /* thread that runs until stop_worker or cancel_all */
    void (*stop_worker)(bbf_module_inst *m);
    char *(*echo)(bbf_module_inst *m, const char *s);
    void (*free_mem)(void *p);
} bbf_echo_v1;
struct bbf_module_inst { const bbf_host_api *host; bbf_thread *t; volatile int run, alive; int ticks; void *blob; };
static void worker(void *u) { bbf_module_inst *m = (bbf_module_inst *)u; m->alive = 1; while (m->run) { m->ticks++; bbf_sleep_ms(5); } m->alive = 0; }
static int start_worker(bbf_module_inst *m) { if (m->t) return -10; m->run = 1; m->t = bbf_thread_start(worker, m); return m->t ? 0 : -99; }
static void stop_worker(bbf_module_inst *m) { if (!m->t) return; m->run = 0; bbf_thread_join(m->t); m->t = NULL; }
static char *echo(bbf_module_inst *m, const char *s) { char *o = (char *)malloc(strlen(s) + 16); (void)m; sprintf(o, "echo:%s", s); return o; }
static void free_mem(void *p) { free(p); }
static const bbf_echo_v1 ECHO = { 1, sizeof(bbf_echo_v1), start_worker, stop_worker, echo, free_mem };
static int create(const bbf_host_api *h, const char *dir, bbf_module_inst **out, char *err, size_t el) {
    (void)dir; (void)err; (void)el;
    *out = (bbf_module_inst *)calloc(1, sizeof **out); (*out)->host = h;
    (*out)->blob = malloc(8u << 20); memset((*out)->blob, 1, 8u << 20);   /* 8 MiB the module must give back on destroy */
    return 0;
}
static void destroy(bbf_module_inst *m) { stop_worker(m); free(m->blob); free(m); }
static const void *query(bbf_module_inst *m, const char *cap) { (void)m; return !strcmp(cap, "echo@1") ? &ECHO : NULL; }
static int active_work(bbf_module_inst *m) { return m->alive || m->t ? 1 : 0; }
static void cancel_all(bbf_module_inst *m) { (void)m; /* deliberately does NOT stop the worker: the host must wait / refuse */ }
static void resources(bbf_module_inst *m, bbf_mod_resources *r) { r->worker_threads = m->t ? 1 : 0; r->open_handles = 0; r->bytes_reserved = 8u << 20; r->rendering = m->run; }
static const bbf_module_desc DESC = { BBF_MODULE_ABI, sizeof(bbf_module_desc), "echo", "1.0.0", 1, 1, "echo@1", "", create, destroy, query, active_work, cancel_all, resources };
BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi) { return host_abi == BBF_MODULE_ABI ? &DESC : NULL; }
