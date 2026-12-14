/* Blueberry model preparation service (PRV-R09, Issue #136 PRV-002). Owner: PRV-R09. ENGINEERING / TEST TRUST.
 *
 * COMPOSITION-INTERNAL (PRV-R09-D01 B): this header is NOT part of the accepted Native contract in include/bbf (which
 * changes only through a CR). It is visible only to targets that link bb_prep / bb_prep_testseam (the SET-02 panel and
 * the prep tests); the bbf_prep_* names are kept for continuity and carry no ABI promise.
 *
 * Application-controlled acquisition and LOCAL preparation of EXISTING accepted model packages whose weights may not be
 * redistributed (G11): the pinned upstream files are downloaded on this device and the package is constructed by the
 * unchanged repository tooling inside an app-owned, hash-pinned CPython runtime (and, for the Semantic FP32 model, an
 * isolated hash-pinned conversion toolchain). The finished package is installed through the EXISTING package manager
 * (bbf_pkg_import): signature, archive and every file digest are verified there exactly as for any other package.
 *
 * This is NOT a package manager and NOT a catalogue: it owns no registry, no trust and no lifecycle. Engine, module and
 * runtime packages come from the shared catalogue/acquisition service (R03); removal, repair and activation stay with
 * the package manager and its UI (R02). Recipes are generated from committed pins (tools/prep/gen_prep_recipes.py) and
 * compiled in; nothing is substituted: a recipe names one exact package id + version and its exact identity
 * (issued manifest SHA-256 for ASR models, content pins for the Semantic FP32 model).
 *
 * Network: every byte is fetched through bbf_net (https only, URL policy on every hop, exact signed/pinned size bound,
 * cancellation, resume). The service never authorizes the network: the caller holds a grant obtained on the user's
 * explicit action (bbf_net_grant_acquire) for the duration of bbf_prep_run, else the run stops with BBF_E_FORBIDDEN.
 * Nothing runs at startup; bbf_prep_open reads only the compiled-in recipes.
 *
 * Threads: bbf_prep_open/close/list/plan on any thread; bbf_prep_run blocks (a Job Center worker). One run at a time per
 * handle (BBF_E_BUSY otherwise). */
#ifndef BBF_PREP_H
#define BBF_PREP_H
#include "bbf/bbf_core.h"
#include "bbf/bbf_module.h"
#include "bbf/bbf_pkg.h"
BBF_EXTERN_C_BEGIN

typedef struct bbf_prep bbf_prep;

typedef struct bbf_prep_config {
    uint32_t abi, size;            /* abi = 1 */
    bbf_pkgmgr *pm;                /* the shared package manager (required) */
    const char *work_root;         /* app-owned preparation area, e.g. <BBF_ROOT_CACHE>/prep (required, local) */
    int keep_toolchain;            /* 1: keep a conversion toolchain after success (repair/re-run); 0: remove it */
    /* TEST builds only (BBF_PREP_TEST_SEAMS): fixture recipes/sources and a host interpreter for non-Windows CI.
     * Production builds refuse a non-NULL value with BBF_E_FORBIDDEN. */
    const char *test_recipes_json;
    const char *test_sources_dir;
    const char *test_interpreter;
} bbf_prep_config;

BBF_API bbf_prep *bbf_prep_open(const bbf_prep_config *cfg, bbf_error *err);
BBF_API void bbf_prep_close(bbf_prep *p);

/* the recipes with their live state, owned JSON (bbf_free):
 *   {"platform_supported":bool, "items":[{"id","version","kind","consumer","role","title","languages","license_declared",
 *    "redistribution","download_bytes","disk_peak_bytes","installed_bytes","state","detail","resumable_bytes",
 *    "requires_missing":[{"id","version"}], "toolchain_present":bool}]}
 * state: "installed" (the exact identity is the active version), "other_version" (another version is active),
 *        "partial" (an interrupted preparation can resume), "available", "blocked" (requires_missing or unsupported
 *        platform; detail says why). Never touches the network. */
BBF_API char *bbf_prep_list_json(bbf_prep *p, bbf_error *err);

typedef struct bbf_prep_plan {
    uint32_t abi, size;            /* abi = 1 */
    uint64_t download_bytes;       /* still to download (pinned sizes minus what is already verified/resumable) */
    uint64_t download_total_bytes; /* full download for this recipe (runtime/toolchain included when not present) */
    uint64_t disk_peak_bytes;      /* free space required on the work-root volume before starting */
    uint64_t disk_free_bytes;      /* measured now */
    uint64_t installed_bytes;      /* installed size of the resulting package */
    int requires_missing;          /* number of required packages not active (install them first, R03 catalogue) */
    int platform_supported;
    char missing[256];             /* "id version, ..." */
} bbf_prep_plan;
/* BBF_E_NOT_FOUND: no such recipe (exact id + version) */
BBF_API int bbf_prep_plan_get(bbf_prep *p, const char *id, const char *version, bbf_prep_plan *out, bbf_error *err);

/* Runs the whole preparation: preflight (platform, requirements, disk), runtime/toolchain, pinned downloads (resume),
 * the unchanged preparation step, output identity check, bbf_pkg_import, cleanup. Progress stages: "runtime",
 * "toolchain", "download", "prepare", "verify", "install", "cleanup". Returns BBF_OK once the exact identity is
 * installed (or already was). BBF_CANCELLED keeps verified/partial downloads for an explicit retry. A digest mismatch
 * deletes the offending file and fails with BBF_E_VERIFY; nothing is ever substituted. */
BBF_API int bbf_prep_run(bbf_prep *p, const char *id, const char *version, const bbf_progress *pr, bbf_error *err);

#define BBF_PREP_CLEAN_PARTIAL   1u   /* this recipe's interrupted downloads and work files */
#define BBF_PREP_CLEAN_TOOLCHAIN 2u   /* the app-owned runtime/toolchain environments and the download cache */
/* id/version NULL with BBF_PREP_CLEAN_PARTIAL: every recipe. Refused (BBF_E_BUSY) while a run is active. */
BBF_API int bbf_prep_cleanup(bbf_prep *p, const char *id, const char *version, uint32_t what, bbf_error *err);

/* ---- PRV-R09-D02 A: composition-bound data root (composition-internal; NOT include/bbf, no ABI promise) ----
 * The composition root (src/app/bbf_app.c) publishes the roots it bound for this run (bbf_paths of the default per-user
 * or portable root, or of --data-root) once the package manager is opened on the same roots, and withdraws them at
 * shutdown. Consumers never resolve a root on their own: while nothing is published, bb_prep_bound_work_root answers
 * BBF_E_UNAVAILABLE and preparation does not start (it is never redirected to another root). Main thread only. */
void bb_prep_publish_roots(const char *const *root_paths);   /* BBF_ROOT_COUNT entries (bbf_paths.root); NULL withdraws */
int bb_prep_bound_work_root(char *out, size_t cap, bbf_error *err);       /* <BBF_ROOT_CACHE>/prep */
int bb_prep_bound_packages_root(char *out, size_t cap, bbf_error *err);   /* <BBF_ROOT_PACKAGES> (registry) */

/* ---- PRV-R09-D02 B/C: operating-system preflight, run before any download (bbf_prep_run, bbf_prep_list_json) ----
 * Windows paths: the deepest path a recipe creates (toolchain wheel files, job files) must fit MAX_PATH (259) unless
 * Windows long paths are enabled (LongPathsEnabled = 1; the pinned python.exe is longPathAware). Two limits hold even
 * then and are refused with BBF_E_INCOMPATIBLE: the interpreter path (CreateProcessW from a non-longPathAware host)
 * and the step's working folder (lpCurrentDirectory, 258). The refusal names the data folder and the length it may have.
 * Microsoft runtime: a toolchain's "system_requirements" (Microsoft Visual C++ Redistributable x64, minimum version,
 * DLL names) are checked in the system folder; missing or older -> BBF_E_DEPENDENCY naming Microsoft's official
 * permalink. The service never installs or elevates anything. */
#ifdef BBF_PREP_TEST_SEAMS_API
/* TEST library only: simulate the operating system for the preflight. long_paths/enforce: -1 = real. redist: NULL = real,
 * "" = not installed, else the installed version ("14.44"). */
void bbf_prep__test_os_policy(int long_paths_enabled, int enforce_windows_paths, const char *redist_version);
#endif

BBF_EXTERN_C_END
#endif
