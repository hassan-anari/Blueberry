/* Native host internals shared by bbf_host.c and bbf_host_interop.c (native contract 1.5.0, PH03-CR-002 I01).
 * Owner: A-CORE. Not public ABI. */
#ifndef BBF_HOST_INTERNAL_H
#define BBF_HOST_INTERNAL_H
#include "bbf/bbf_host.h"
#include "bbf/bbf_interop.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_file.h"

#define MAX_MODULES 64
#define MAX_CAPS 128
#define MAX_SUBS 16

struct host_rtset;
struct bbf_asset_lease;
struct bbf_runtime_lease;
/* 1.5.0: per-module-load-generation context; its address is the module_ctx given to the module (stable: it lives in
 * the module slot for the host's lifetime), `live` and `gen` refuse services outside the generation */
typedef struct host_modctx {
    uint32_t magic;
    struct bbf_host *h;
    int mi;
    unsigned gen;
    volatile int live;
    void *handle;                         /* final I01: the module_ctx the module sees is a generation-unique handle from
                                           * the host's handle registry (never this address), so a context of an ended
                                           * generation, a forged or a garbage value is refused without dereferencing it */
    bbf_host_api api;                     /* this generation's copy of the host API */
} host_modctx;
struct host_call;

typedef struct module {
    char id[64], package_id[128], version[64], provides[512], message[480], binary[64];
    const bbf_module_desc *builtin;
    const bbf_module_desc *desc;          /* valid while loaded */
    bbf_module_inst *inst;
    void *lib;
    bbf_file *held;                       /* PH03 A03 R1: the verified entry, open across LoadLibrary */
    int state, last_status, incompatible;
    int loads, unloads;
    double last_load_ms, last_unload_ms;
    unsigned char depends_on[MAX_MODULES];   /* edges recorded by require(): this module uses module j */
    int gate_checked;                     /* CR-D2: tables of this load are verified by the gate */
    int nverified;                        /* CR-D2: tables verified in this load generation */
    struct { char cap_id[64]; const void *table; } verified[16];
    /* ---- 1.5.0 (CR-002 I01) lifecycle accounts (Amendment A) and binding */
    host_modctx ctx;
    int engine_pkg;                       /* signed engine package (gate flag): path(BBF_ROOT_PACKAGES) is withheld */
    int calls;                            /* account 1: host-dispatched calls in flight (host mutex) */
    int quarantined;                      /* invalid result seen: new work refused, idle unload pending */
    int inst_assets, inst_runtimes;       /* account 3: instance-owned references (host mutex) */
    struct bbf_asset_lease *assets;       /* live asset leases of this generation (host mutex) */
    struct bbf_runtime_lease *runtimes;   /* live on-demand runtime leases of this generation (host mutex) */
    struct host_rtset *rt_load;           /* account 4: load-time runtime set */
    char *binding;                        /* verified binding JSON of this generation (gate binding_json) */
    struct host_call *call_free;          /* final I01: call records of this generation (call-scoped authority), pooled;
                                           * freed only after the module's FreeLibrary (host_release_generation_maps) */
    struct host_call *call_all;
} module;

typedef struct cap_entry { char cap_id[64]; int module; } cap_entry;

struct bbf_host {
    bbf_mutex *mu;
    bbf_jobs *jobs;
    bbf_trust_gate trust;
    int has_trust;
    char roots[BBF_ROOT_COUNT][1024];
    char locale[8];
    module mods[MAX_MODULES];
    int nmods;
    cap_entry caps[MAX_CAPS];
    int ncaps;
    struct { void (*fn)(void *, const char *, int); void *user; } subs[MAX_SUBS];
    int nsubs;
    bbf_host_api api;
    /* ---- 1.5.0 (CR-002 I01): runtime images, reaper, process-pinned sets */
    bbf_mutex *mapmu;                     /* serialises every native mapping (modules + runtimes) and the image registry */
    struct host_img *imgs;                /* mapped runtime images (base name registry) */
    int nimgs, cimgs;
    struct host_rtset *reap;              /* released sets waiting for the main-thread reaper (host mutex) */
    struct host_rtset *pinned;            /* sets holding process-pinned images until bbf_host_free */
    int tainted;                          /* an unexpected image could not be unmapped: no further runtime leases */
    /* ---- final I01: handle registry (module_ctx, asset/file/runtime lease handles given to modules) */
    bbf_mutex *tokmu;
    struct host_hent *hent;
    int nhent, chent;
    uint64_t hseq;
    /* ---- BB-CORE-RA01: shared heavy-job admission + per-module running slots (bbf_admission.c) */
    struct bbf_adm *adm;
};
typedef struct host_hent { uint64_t tok; int kind; int busy; int dead; void *p; } host_hent;


typedef struct host_img { char base[128], sha[65], runtime_id[128], version[64]; void *lib; int refs; int process; } host_img;
typedef struct host_rtset {
    struct host_rtset *next;
    void *pm_lease;                       /* bbf_trust_gate lease (released after its images are unmapped) */
    int img[160];                         /* indexes into h->imgs, in load order */
    int nimg;
    int process;                          /* holds at least one process-pinned image */
    char runtime_id[128], version[64], msha[65], iface_lib[128], iface_symbol[128], iface_abi[64];
} host_rtset;

#define HOST_CTX_MAGIC 0x42424358u
extern struct bbf_host *g_host;
int host_find_mod(struct bbf_host *h, const char *id);
int host_is_loaded_state(int s);
void host_set_state(struct bbf_host *h, int mi, int st);
/* bbf_host_interop.c */
void host_interop_init(struct bbf_host *h);                 /* bbf_host_new (main thread) */
void host_interop_free(struct bbf_host *h);                 /* bbf_host_free, after every module is unloaded */
void host_generation_begin(struct bbf_host *h, int mi);     /* before create(): ctx + api copy for this generation */
int host_load_runtimes(struct bbf_host *h, int mi, char *msg, size_t cap);   /* load-time runtime set, before LoadLibrary */
void *host_map_module(struct bbf_host *h, const char *load_path, char *msg, size_t cap, int *status);   /* audited */
void host_generation_end(struct bbf_host *h, int mi);       /* after destroy(): leftovers, ctx dead, rt_load queued */
void host_release_generation_maps(struct bbf_host *h, int mi);   /* after FreeLibrary of the module */
void host_reap(struct bbf_host *h);                         /* main thread: unmap released sets */
/* final I01 (CAN-02, ABI-06 host side): reader cancel through media@1 minor 1 only when the provider's table is at least
 * BBF_MEDIA_V1_1_SIZE, its signed manifest declares table_min_size 72 and feature reader_cancel; else BBF_E_UNSUPPORTED
 * (the caller then cancels by its job flag only) */
int host_media_cancel_allowed(struct bbf_host *h, int mi, const void *media_table);
int bbf_host__media_reader_cancel(struct bbf_host *h, const void *media_table, void *reader, bbf_error *err);
/* final I01 diagnostics (internal, read-only; used by the CR-002 mechanism suites) */
int bbf_host__diag_live_handles(struct bbf_host *h);        /* registry objects not yet freed */
int bbf_host__diag_violations(void);                         /* contract violations refused and logged so far */
int bbf_host__diag_quarantine_refusals(void);                /* new acquisitions refused because the module is quarantined */
/* TMP-03 harness: called between the package manager's verified runtime lease and the host's mapping (NULL: none) */
void bbf_host__set_premap_hook(void (*fn)(void *user, const char *runtime_id), void *user);
/* BB-CORE-RA01: signed threading of a verified binding (pkg binding_json "threading"); 0 = found, -1 = absent */
int host_binding_threading(const char *binding, int *max_concurrent_jobs, int *uses_gpu);
int bbf_adm__diag(struct bbf_host *h, char *out, size_t cap);
int bbf_host__diag_gate(const char *binding, const char *cap, const char *op, const char *where, const char *obj_json);
#endif
