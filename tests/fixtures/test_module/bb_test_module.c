/* Injectable lightweight test module (never shipped, never staged into an artifact). Owner: A-CORE.
 * Provenance: PR #9 spikes/unified_foundation/tests/bbf_echo_module.c @ e078bf7 — same capability shape (echo@1) and
 * deliberately non-cooperative cancel_all(); adapted: no platform threads at G0 (worker arrives with A1 platform),
 * variant descriptors for negotiation tests (incompatible ABI, core API range, truncated descriptor, missing entry).
 * Built twice: as a static library linked into contract tests (G0 negotiation seam) and as a shared library to prove
 * the DLL export seam compiles and links (loading via bbf_host is A1). */
#include "bbf/bbf_module.h"
#include <stdlib.h>
#include <string.h>

BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi);
BBF_MODULE_EXPORT const bbf_module_desc *bb_test_module_variant(const char *name);

typedef struct bb_echo_v1 {
    uint32_t abi, size;
    char *(*echo)(bbf_module_inst *m, const char *s);
    void (*free_mem)(void *p);
} bb_echo_v1;

/* bb.test.work@1: lets tests hold "module work" in flight (no threads needed). cooperative=0 makes cancel_all()
 * ignore the request (PR #9's deliberately non-cooperative behaviour), so cancel-and-unload must TIME OUT. */
typedef struct bb_work_v1 {
    uint32_t abi, size;
    void (*set_busy)(bbf_module_inst *m, int n);
    void (*set_cooperative)(bbf_module_inst *m, int on);
    int (*cancel_calls)(bbf_module_inst *m);
} bb_work_v1;

struct bbf_module_inst { const bbf_host_api *host; int creates; volatile int busy; int cooperative; int cancels; };

static char *echo(bbf_module_inst *m, const char *s) {
    size_t n = s ? strlen(s) : 0;
    char *o = (char *)malloc(n + 6);
    (void)m;
    if (!o) return NULL;
    memcpy(o, "echo:", 5);
    if (n) memcpy(o + 5, s, n);
    o[5 + n] = 0;
    return o;
}
static void free_mem(void *p) { free(p); }
static const bb_echo_v1 ECHO = { 1, (uint32_t)sizeof(bb_echo_v1), echo, free_mem };
static void set_busy(bbf_module_inst *m, int n) { if (m) m->busy = n; }
static void set_cooperative(bbf_module_inst *m, int on) { if (m) m->cooperative = on; }
static int cancel_calls(bbf_module_inst *m) { return m ? m->cancels : 0; }
static const bb_work_v1 WORK = { 1, (uint32_t)sizeof(bb_work_v1), set_busy, set_cooperative, cancel_calls };

static int create(const bbf_host_api *h, const char *dir, bbf_module_inst **out, char *err, size_t el) {
    (void)dir; (void)err; (void)el;
    *out = (bbf_module_inst *)calloc(1, sizeof **out);
    if (!*out) return BBF_E_INTERNAL;
    (*out)->host = h;
    return BBF_OK;
}
static void destroy(bbf_module_inst *m) { free(m); }
/* PH03 CR-D2 host tests: entry variants built as separate DLLs (BB_TEST_MODULE_ENTRY), never staged.
 *   1 small : echo@1 table declares 16 bytes (below the signed minimum 24)
 *   2 extra : descriptor provides a capability the signed engine manifest does not declare
 *   3 swap  : echo@1 table is valid at load, query() later hands out the undersized one */
#ifndef BB_TEST_MODULE_ENTRY
#define BB_TEST_MODULE_ENTRY 0
#endif
static const bb_echo_v1 ECHO_SMALL = { 1, 16u, echo, free_mem };
static int g_queries;
static const void *query(bbf_module_inst *m, const char *cap) {
    (void)m;
    if (cap && !strcmp(cap, "echo@1")) {
        g_queries++;
        if (BB_TEST_MODULE_ENTRY == 1 || (BB_TEST_MODULE_ENTRY == 3 && g_queries > 1)) return &ECHO_SMALL;
        return &ECHO;
    }
    if (cap && !strcmp(cap, "bb.test.work@1")) return &WORK;
    return NULL;
}
static int active_work(bbf_module_inst *m) { return m ? m->busy : 0; }
static void cancel_all(bbf_module_inst *m) {
    if (!m) return;
    m->cancels++;
    if (m->cooperative) m->busy = 0;   /* default: non-cooperative, as PR #9 */
}
static void resources(bbf_module_inst *m, bbf_mod_resources *r) {
    (void)m;
    if (r) { r->worker_threads = 0; r->open_handles = 0; r->bytes_reserved = 0; r->rendering = 0; }
}

#define DESC_FIELDS(abi_, size_, cmin, cmax) { abi_, size_, "bb.test.echo", "1.0.0", cmin, cmax, "echo@1,bb.test.work@1", "", \
    create, destroy, query, active_work, cancel_all, resources }
static const bbf_module_desc DESC_OK = DESC_FIELDS(BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), 1, 1);
static const bbf_module_desc DESC_ABI2 = DESC_FIELDS(2, (uint32_t)sizeof(bbf_module_desc), 1, 1);
static const bbf_module_desc DESC_CORE_FUTURE = DESC_FIELDS(BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), 2, 3);
static const bbf_module_desc DESC_CORE_INVERTED = DESC_FIELDS(BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), 1, 0);
static const bbf_module_desc DESC_TRUNCATED = DESC_FIELDS(BBF_MODULE_ABI, 16u, 1, 1);
static const bbf_module_desc DESC_NO_DESTROY = { BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), "bb.test.echo",
    "1.0.0", 1, 1, "echo@1", "", create, NULL, query, active_work, cancel_all, resources };
static const bbf_module_desc DESC_BAD_VERSION = { BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), "bb.test.echo",
    "one", 1, 1, "echo@1", "", create, destroy, query, active_work, cancel_all, resources };

static const bbf_module_desc DESC_EXTRA = { BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), "bb.test.echo", "1.0.0", 1, 1,
    "echo@1,bb.test.work@1,asr@1", "", create, destroy, query, active_work, cancel_all, resources };

/* The real entry point: serves only BBF_MODULE_ABI. */
BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi) {
    if (host_abi != BBF_MODULE_ABI) return NULL;
    return BB_TEST_MODULE_ENTRY == 2 ? &DESC_EXTRA : &DESC_OK;
}

/* Test-only variant selector (not part of the module ABI). */
BBF_MODULE_EXPORT const bbf_module_desc *bb_test_module_variant(const char *name) {
    if (!name || !strcmp(name, "ok")) return &DESC_OK;
    if (!strcmp(name, "abi2")) return &DESC_ABI2;
    if (!strcmp(name, "core-future")) return &DESC_CORE_FUTURE;
    if (!strcmp(name, "core-inverted")) return &DESC_CORE_INVERTED;
    if (!strcmp(name, "truncated")) return &DESC_TRUNCATED;
    if (!strcmp(name, "no-destroy")) return &DESC_NO_DESTROY;
    if (!strcmp(name, "bad-version")) return &DESC_BAD_VERSION;
    return NULL;
}
