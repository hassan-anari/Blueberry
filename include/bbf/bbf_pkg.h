/* Blueberry package manager contract — one signed transactional registry for modules, models, languages, templates,
 * assets and fonts (F11, D01–D05).
 *
 * Interface owner: A-CORE (this header). Implementation owner: D-PACKAGES (src/packages/, src/update/).
 * Contract v1.0.0. Conventions: bbf_contract.h.
 * Provenance: PR #9 include/bbf/bbf_pkg.h @ e078bf7 — privilege classes, plan/install/import/remove/rollback/verify,
 * pins, loaded-binary protection, safe-extract limits. Network functions moved to bbf_platform.h (A transport).
 * G0 status: bbf_pkg_class_of/bbf_pkg_class_name implemented (pure); everything else BBF_E_NOT_IMPLEMENTED.
 *
 * Trust: production trust store is EMPTY at Phase 02 (no real keys; PH02-DEC-009) and therefore fail-closed. Test
 * keys exist only inside tests and are never trusted by a production build. Verification never depends on TLS.
 * No download without explicit user action; no startup prefetch; installed != loaded.
 * Thread: a bbf_pkgmgr is used by one thread at a time (main, or one host job).
 */
#ifndef BBF_PKG_H
#define BBF_PKG_H
#include "bbf_core.h"
#include "bbf_module.h"
#include "bbf_host.h"   /* bbf_trust_gate (v1.2.0, D-05) */
BBF_EXTERN_C_BEGIN

typedef enum bbf_pkg_class {    /* privilege class, derived from manifest "kind" */
    BBF_PKG_DATA = 0,           /* templates, fonts, catalogues: no code */
    BBF_PKG_MODEL = 1,          /* weights + config consumed by an engine: no code */
    BBF_PKG_ASSET = 2,          /* 3D assets, images, audio: no code */
    BBF_PKG_NATIVE = 3,         /* approved native module / engine / runtime DLLs */
    BBF_PKG_PLACEHOLDER = 4,    /* capability declaration only, no payload */
    BBF_PKG_UNKNOWN = -1        /* unrecognised kind: rejected */
} bbf_pkg_class;

typedef struct bbf_pkgmgr bbf_pkgmgr;

/* manifest kind -> class (PR #9 vocabulary): native_module|asr-runtime|media-component|director-engine|hw-accel|runtime
 * -> NATIVE; asr-model|language-pack|semantic-model|segmentation-model|visual-model -> MODEL; 3d-asset|asset-pack|emoji
 * -> ASSET; subtitle-template|font|template-pack|catalog -> DATA; placeholder -> PLACEHOLDER; anything else -> UNKNOWN
 * (rejected; PR #9 defaulted to DATA — PH02-DEC-014). */
BBF_API int bbf_pkg_class_of(const char *kind);
BBF_API const char *bbf_pkg_class_name(int cls);

typedef struct bbf_pkg_config {
    uint32_t abi, size;         /* abi = 1 */
    const char *packages_root;  /* BBF_ROOT_PACKAGES */
    const char *temp_root;      /* staging */
    const char *platform;       /* bbf_platform_tag() */
    uint32_t core_api;          /* BBF_CORE_API_VERSION */
} bbf_pkg_config;

BBF_API bbf_pkgmgr *bbf_pkg_open(const bbf_pkg_config *cfg, bbf_error *err);  /* runs crash recovery */
BBF_API void bbf_pkg_close(bbf_pkgmgr *pm);
BBF_API const char *bbf_pkg_recovery_report(bbf_pkgmgr *pm);                 /* borrowed */

/* trust store: allow = comma list of classes the key may sign ("native,model,data,asset,placeholder,catalog") */
BBF_API int bbf_pkg_trust_add(bbf_pkgmgr *pm, const char *key_id, const char *pub_hex, const char *allow, bbf_error *err);
BBF_API int bbf_pkg_trust_count(bbf_pkgmgr *pm);

/* catalogue: signed catalog.json (+ .sig), fetched only on explicit request; cached for offline views */
BBF_API int bbf_pkg_catalog_fetch(bbf_pkgmgr *pm, const char *url, bbf_error *err);
BBF_API int bbf_pkg_catalog_load_cached(bbf_pkgmgr *pm, bbf_error *err);
BBF_API char *bbf_pkg_catalog_json(bbf_pkgmgr *pm, bbf_error *err);                       /* owned */

/* plan / install / import / remove / rollback / verify (long operations: run on a host job, honour pr->cancel) */
BBF_API int bbf_pkg_plan(bbf_pkgmgr *pm, const char *id, const char *constraint, char **plan_json, bbf_error *err);
BBF_API int bbf_pkg_install(bbf_pkgmgr *pm, const char *id, const char *constraint, const bbf_progress *pr, bbf_error *err);
BBF_API int bbf_pkg_import(bbf_pkgmgr *pm, const char *dir, const char *id, const char *version, const bbf_progress *pr, bbf_error *err);
BBF_API int bbf_pkg_remove(bbf_pkgmgr *pm, const char *id, const char *version, int force, char *impact, size_t icap, bbf_error *err);
BBF_API int bbf_pkg_rollback(bbf_pkgmgr *pm, const char *id, bbf_error *err);
BBF_API int bbf_pkg_verify(bbf_pkgmgr *pm, const char *id, bbf_error *err);

/* queries. bbf_pkg_active: 1 if installed + active (fills version/dir), else 0 — a predicate, fails closed. */
BBF_API int bbf_pkg_active(bbf_pkgmgr *pm, const char *id, char *version, size_t vcap, char *dir, size_t dcap);
BBF_API char *bbf_pkg_list_json(bbf_pkgmgr *pm, bbf_error *err);                          /* owned */
BBF_API int bbf_pkg_provider(bbf_pkgmgr *pm, const char *cap_id, char *package_id, size_t cap);
BBF_API int bbf_pkg_pin(bbf_pkgmgr *pm, const char *project_id, const char *id, const char *version, bbf_error *err);

/* host integration: loaded-binary protection + native entry verification (implements bbf_trust_gate) */
BBF_API void bbf_pkg_set_loaded_query(bbf_pkgmgr *pm, int (*is_loaded)(void *user, const char *id), void *user);
BBF_API int bbf_pkg_native_entry(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, bbf_error *err);
/* v1.2.0 (PH02-CR-002 D-05): fills *gate with the host trust gate bound to pm, for bbf_host_config.trust.
 * Implementation owner: A-CORE (src/app/bbf_pkg_gate.c), an adapter over the two functions above that D already
 * implements: verify_native_entry -> bbf_pkg_native_entry (re-verifies the entry binary against the signed inventory
 * of an installed native-class package under the CURRENT trust store, writes its absolute path; anything but BBF_OK
 * aborts the load), package_state -> bbf_pkg_active (BBF_CAP_INSTALLED when installed + active, else
 * BBF_CAP_NOT_INSTALLED). Fail-closed: NULL pm or gate -> BBF_E_ARG and *gate zeroed; the composition root then
 * passes trust = NULL (no native module can load). The gate borrows pm: valid until bbf_pkg_close. Thread: main. */
BBF_API int bbf_pkg_trust_gate(bbf_pkgmgr *pm, bbf_trust_gate *gate, bbf_error *err);

/* archive safety policy (exposed for tests) */
typedef struct bbf_extract_limits {
    uint64_t max_total_bytes, max_file_bytes;
    uint32_t max_files, max_ratio;
} bbf_extract_limits;
BBF_API int bbf_extract_zip_safe(const char *zip_path, const char *dst, const bbf_extract_limits *lim, int allow_exec, bbf_error *err);
BBF_API int bbf_path_component_safe(const char *rel);   /* 1 if acceptable, else 0 (predicate, fails closed) */

BBF_EXTERN_C_END
#endif
