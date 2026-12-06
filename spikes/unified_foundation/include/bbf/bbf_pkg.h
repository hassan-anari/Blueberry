/* Package manager (Phase 01R-E prototype). One package format for runtimes, models, templates, fonts, assets,
 * engines and approved native modules. See docs/phase01r/agent-e/PACKAGE_MANIFEST_SPECIFICATION.md.
 *
 * Threading: a bbf_pkgmgr is used by one thread at a time (the UI thread or one host job). Long operations
 * (install/update/import) take a bbf_progress whose report() is called on the calling thread.
 */
#ifndef BBF_PKG_H
#define BBF_PKG_H
#include "bbf_core.h"
#include "bbf_module.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum bbf_pkg_class {          /* privilege class, derived from "kind" */
    BBF_PKG_DATA = 0,                  /* templates, fonts, emoji, catalogues: no code */
    BBF_PKG_MODEL = 1,                 /* weights + config consumed by an engine: no code */
    BBF_PKG_ASSET = 2,                 /* 3D assets, images, audio: no code */
    BBF_PKG_NATIVE = 3,                /* approved native module / engine / runtime DLLs */
    BBF_PKG_PLACEHOLDER = 4            /* capability declaration only (future modules), no payload */
} bbf_pkg_class;

typedef struct bbf_pkgmgr bbf_pkgmgr;

bbf_pkg_class bbf_pkg_class_of(const char *kind);
/* After a module unload: activate an update that was installed while the module was loaded. Returns 1 if done. */
int bbf_pkg_activate_pending(bbf_pkgmgr *pm, const char *id);

/* Platform tag of this build: "windows-x64", "linux-x64", ... */
const char *bbf_pkg_platform(void);

bbf_pkgmgr *bbf_pkg_open(const char *packages_root, bbf_error *err);   /* runs crash recovery */
void bbf_pkg_close(bbf_pkgmgr *pm);
/* recovery report of the last open (what was rolled back / completed) */
const char *bbf_pkg_recovery_report(bbf_pkgmgr *pm);

/* Trust store. The production root is compiled in (BBF_TRUST_ROOT_PUB); development builds add keys given at
 * build time. allow = comma list of classes the key may sign: "native,model,data,asset,placeholder,catalog". */
int bbf_pkg_trust_add(bbf_pkgmgr *pm, const char *key_id, const char *pub_hex, const char *allow);
int bbf_pkg_trust_count(bbf_pkgmgr *pm);

/* Catalogue: http:// URL or local file path of catalog.json (catalog.json.sig beside it). Verified, then cached
 * under packages/catalog-cache so the installed/catalogue views work offline. */
int bbf_pkg_catalog_fetch(bbf_pkgmgr *pm, const char *url, bbf_error *err);
int bbf_pkg_catalog_load_cached(bbf_pkgmgr *pm, bbf_error *err);
int bbf_pkg_catalog_count(bbf_pkgmgr *pm);
/* id, version, kind, title_en, title_fa, download bytes of entry i; returns 0 */
int bbf_pkg_catalog_entry(bbf_pkgmgr *pm, int i, char *id, char *version, char *kind, char *title, size_t tcap, uint64_t *bytes);

/* Dependency resolution against the catalogue + installed set. Writes the ordered install plan as JSON
 * ["id@version", ...] (dependencies first). Detects cycles, missing and incompatible dependencies. */
int bbf_pkg_plan(bbf_pkgmgr *pm, const char *id, const char *constraint, char **plan_json, bbf_error *err);

/* Download (resumable) + verify + stage + transactional install of `id` and its dependencies. An already
 * installed satisfying version is kept. A newer version of an installed package is an update: the new version
 * is installed side by side and activated; the previous version stays for rollback (and for pinned projects). */
int bbf_pkg_install(bbf_pkgmgr *pm, const char *id, const char *constraint, const bbf_progress *pr, bbf_error *err);
/* Offline import: a directory with <id>-<version>.manifest.json(+.sig) and the payload file(s). */
int bbf_pkg_import(bbf_pkgmgr *pm, const char *dir, const char *id, const char *version, const bbf_progress *pr, bbf_error *err);
/* Remove one version (NULL: all). Refuses when the package is loaded, required by another installed package
 * (unless force) or pinned by a project (unless force). Returns the removal-impact text in impact if given. */
int bbf_pkg_remove(bbf_pkgmgr *pm, const char *id, const char *version, int force, char *impact, size_t icap, bbf_error *err);
/* Activate the previous installed version. */
int bbf_pkg_rollback(bbf_pkgmgr *pm, const char *id, bbf_error *err);
/* Re-hash the installed inventory of the active version. */
int bbf_pkg_verify(bbf_pkgmgr *pm, const char *id, bbf_error *err);

/* Queries. Returns 1 if installed+active and fills version/dir. */
int bbf_pkg_active(bbf_pkgmgr *pm, const char *id, char *version, size_t vcap, char *dir, size_t dcap);
/* specific installed version (pinned use) */
int bbf_pkg_installed_version(bbf_pkgmgr *pm, const char *id, const char *version, char *dir, size_t dcap);
/* manifest JSON of the active version (caller frees) */
char *bbf_pkg_manifest(bbf_pkgmgr *pm, const char *id);
/* JSON array of installed packages with state, class, size, active flag, pins */
char *bbf_pkg_list_json(bbf_pkgmgr *pm);
/* the installed package that provides capability cap ("media@1"), NULL if none */
int bbf_pkg_provider(bbf_pkgmgr *pm, const char *cap, char *id, size_t icap);

/* Project pins: a project keeps the exact template/asset version it was made with. */
int bbf_pkg_pin(bbf_pkgmgr *pm, const char *project_id, const char *id, const char *version);
int bbf_pkg_unpin_project(bbf_pkgmgr *pm, const char *project_id);

/* Loaded-binary protection: the registry tells the package manager which packages are mapped. */
void bbf_pkg_set_loaded_query(bbf_pkgmgr *pm, int (*is_loaded)(void *user, const char *id), void *user);

/* Native entry verification right before LoadLibrary: re-hashes the entry DLL(s) against the signed inventory. */
int bbf_pkg_native_entry(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, bbf_error *err);

/* Archive safety policy (exposed for tests). */
typedef struct bbf_extract_limits {
    uint64_t max_total_bytes;     /* sum of uncompressed sizes actually written */
    uint64_t max_file_bytes;
    uint32_t max_files;
    uint32_t max_ratio;           /* uncompressed/compressed per entry (bomb heuristic), applied above 1 MiB */
} bbf_extract_limits;
/* Extracts zip `zip_path` into empty directory `dst` after validating every entry (traversal, absolute paths,
 * drive letters, symlinks, duplicates incl. case folding, reserved/invalid Windows names, size and ratio limits,
 * executable content when allow_exec==0). Streams with byte counting; never trusts header sizes alone. */
int bbf_extract_zip_safe(const char *zip_path, const char *dst, const bbf_extract_limits *lim, int allow_exec, bbf_error *err);
int bbf_path_component_safe(const char *rel);      /* 1 if a manifest/archive relative path is acceptable */
int bbf_is_executable_content(const char *name, const uint8_t *head, size_t n);

/* Network boundary (known limitation 5).
 *   http://  : plain HTTP is accepted ONLY for loopback hosts (127.0.0.1, ::1, localhost) - the controlled local
 *              fixture source. Any other http:// host is refused with BBF_E_FORBIDDEN (no downgrade, no redirect).
 *   https:// : delegated to a registered production transport. None is linked into this prototype; without one the
 *              call fails with BBF_E_UNSUPPORTED. The production transport (Phase 02) is the OS stack - WinHTTP with
 *              TLS 1.2+, system certificate validation, proxy settings and Range support - implementing exactly this
 *              table, so the package manager above it does not change. Integrity never depends on TLS: every file is
 *              checked against the signed manifest/catalogue hashes regardless of transport.
 *   other    : local file paths only (offline import / catalogue files); other URL schemes are refused. */
typedef struct bbf_transport {
    uint32_t abi, size;            /* abi = 1, size = sizeof(bbf_transport) */
    const char *name;              /* "winhttp" ... */
    /* same contract as bbf_http_download: resume => send Range from the current size of dst_part, verify 206 and
     * Content-Range, fall back to a full transfer on 200; report progress; honour pr->cancel */
    int (*download)(void *user, const char *url, const char *dst_part, int resume, const bbf_progress *pr, uint64_t *total, bbf_error *err);
    void *user;
} bbf_transport;
void bbf_net_set_transport(const bbf_transport *t);   /* NULL removes; not thread-safe vs. running downloads */
/* 0 = allowed; BBF_E_FORBIDDEN / BBF_E_UNSUPPORTED / BBF_E_ARG with err filled (exposed for tests) */
int bbf_net_url_policy(const char *url, bbf_error *err);
/* HTTP download for the controlled loopback source (see policy above). */
int bbf_http_download(const char *url, const char *dst_part, int resume, const bbf_progress *pr, uint64_t *total, bbf_error *err);
char *bbf_http_get_small(const char *url, size_t max_bytes, size_t *len, bbf_error *err);
/* Tiny static file server for fixtures: serves `dir` on 127.0.0.1:port. drop_after > 0 closes each response
 * after that many body bytes once (simulated network interruption); throttle_kbps > 0 slows the body. */
int bbf_http_serve(const char *dir, int port, uint64_t drop_after, int throttle_kbps, volatile int *stop);

#ifdef __cplusplus
}
#endif
#endif
