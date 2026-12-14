/* Blueberry package manager contract — one signed transactional registry for modules, models, languages, templates,
 * assets and fonts (F11, D01–D05).
 *
 * Interface owner: A-CORE (this header). Implementation owner: D-PACKAGES (src/packages/, src/update/).
 * Contract v1.0.0; v1.2.0 trust gate (D-05); v1.3.0 storage binding, pin reconciliation, registry restore (D-09/D-10).
 * Conventions: bbf_contract.h.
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
#include "bbf_storage.h"   /* bbf_store_config (v1.3.0, REQ D-09); declarations only, no SQLite */
struct bbf_file;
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

/* ---- v1.4 additive (PH03 CR-D1/CR-D2/CR-D3; declared ahead of the coordinated BBF_CONTRACT_VERSION 1.4.0 bump) ---- */

/* CR-D3: like bbf_pkg_active, with the busy state made explicit: 1 installed + active, 0 not, BBF_E_BUSY when the
 * manager's single owner is held by another thread (the main thread never waits). Thread: any. */
BBF_API int bbf_pkg_active_ex(bbf_pkgmgr *pm, const char *id, char *version, size_t vcap, char *dir, size_t dcap, bbf_error *err);

/* CR-D2: verify_native_entry with the package's kind: *flags = BBF_PKG_ENTRY_ENGINE for a signed native engine package
 * (engine.manifest.json; every loadable native package at v1.4). A host that loads the binary MUST verify the module
 * descriptor and every capability table with the two checks below (bbf_pkg_trust_gate wires all three). Thread: any. */
#define BBF_PKG_ENTRY_ENGINE 1u
BBF_API int bbf_pkg_native_entry_ex(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, uint32_t *flags, bbf_error *err);
/* descriptor of the loaded module vs the signed binding: id == engine module_id == package id, version identical to the
 * installed version, core API range == signed range, provides / requires_caps == the signed sets (BBF_E_UNTRUSTED /
 * BBF_E_INCOMPATIBLE on mismatch). Re-derived from the signed package on every call, never cached. */
BBF_API int bbf_pkg_check_module_desc(bbf_pkgmgr *pm, const char *id, const bbf_module_desc *desc, bbf_error *err);
/* table of a declared capability: abi == signed table_abi, size >= signed table_min_size (== approved minimum);
 * undeclared capability -> BBF_E_UNTRUSTED. */
BBF_API int bbf_pkg_check_cap_table(bbf_pkgmgr *pm, const char *id, const char *cap_id, const void *table, bbf_error *err);
/* read-only: the verified binding as JSON (owned, bbf_free) for diagnostics */
BBF_API char *bbf_pkg_native_binding_json(bbf_pkgmgr *pm, const char *id, bbf_error *err);

/* CR-D1 (N-13): read-only diagnosis of a package root (and the updater state under app_root, may be NULL). Owned JSON,
 * schema "blueberry.pkg_diagnosis.v1": classification (fresh|current|older_supported|newer_unsupported|
 * foreign_prototype|corrupt|incomplete|stale_binding|unknown), blocks_open, action, set_aside_allowed, confirmation
 * (only when set_aside_allowed: "<class>:<sha256>" bound to the presence, size and SHA-256 of every file a set-aside
 * would move), registry_backend, findings[{artifact,class,blocks_open,detail,bytes,sha256}]. Never opens SQLite, never
 * writes or locks. Thread: any; no manager needed. */
BBF_API char *bbf_pkg_diagnose_json(const char *packages_root, const char *app_root, bbf_error *err);
/* CR-D1: explicit, user-confirmed recovery for foreign_prototype / corrupt / unknown registries. `confirmation` must be
 * the diagnosis' confirmation string the user was shown. Takes <packages_root>/packages.lock EXCLUSIVELY without
 * waiting (every open package manager and storage registry handle, in any process, holds it shared): no exclusivity ->
 * BBF_E_BUSY, nothing changed. Under the lock it re-diagnoses; another class or any change of the files ->
 * BBF_E_CONFLICT (stale confirmation), nothing changed; supported/newer registries -> BBF_E_STATE. The blocking files
 * are RENAMED (never deleted) into <packages_root>/recovered/<ms>-<class>/ beside RECOVERY.json (names, sizes,
 * SHA-256, diagnosis); a partial move is rolled back; store/ payloads and every other file stay. Nothing installed in
 * the set-aside registry is trusted or activated afterwards: the next open starts an empty registry and re-derives
 * trust from signed packages only. *report_json (owned) on success. Thread: owner of the root, no manager open. */
BBF_API int bbf_pkg_set_aside_registry(const char *packages_root, const char *confirmation, char **report_json, bbf_error *err);
/* PH03 A03 R4: the set-aside is a durable transaction (journal in the recovery folder, root marker
 * set-aside.pending.json, companions moved first and packages.db last, no-replace renames). While the marker exists every
 * open refuses the root (BBF_E_STATE) and the diagnosis reports classification "interrupted_recovery" with
 * recovery{dir, classification, moved, pending, resume_allowed, confirmation|reason}. This completes
 * (BBF_PKG_RESUME_COMPLETE) or rolls back (BBF_PKG_RESUME_ROLLBACK) such a recovery: confirmation must be
 * recovery.confirmation, bound to the marker and every file's location, size and SHA-256 (else BBF_E_CONFLICT); an
 * ambiguous/altered/damaged state is refused (BBF_E_STATE). Same exclusive lock as above. Nothing is deleted. */
#define BBF_PKG_RESUME_COMPLETE 1
#define BBF_PKG_RESUME_ROLLBACK 2
BBF_API int bbf_pkg_set_aside_resume(const char *packages_root, const char *confirmation, int action, char **report_json, bbf_error *err);
/* v1.2.0 (PH02-CR-002 D-05): fills *gate with the host trust gate bound to pm, for bbf_host_config.trust.
 * Implementation owner: A-CORE (src/app/bbf_pkg_gate.c), an adapter over the two functions above that D already
 * implements: verify_native_entry -> bbf_pkg_native_entry (re-verifies the entry binary against the signed inventory
 * of an installed native-class package under the CURRENT trust store, writes its absolute path; anything but BBF_OK
 * aborts the load), package_state -> bbf_pkg_active (BBF_CAP_INSTALLED when installed + active, else
 * BBF_CAP_NOT_INSTALLED). Fail-closed: NULL pm or gate -> BBF_E_ARG and *gate zeroed; the composition root then
 * passes trust = NULL (no native module can load). The gate borrows pm: valid until bbf_pkg_close. Thread: main. */
BBF_API int bbf_pkg_trust_gate(bbf_pkgmgr *pm, bbf_trust_gate *gate, bbf_error *err);

/* ---- native contract 1.5.0 (PH03-CR-002 I01): runtime and asset leases (cr002-design RUNTIME_TRUST, ASSET_RESOLUTION)
 * Implementation owner: D-PACKAGES (src/packages/pkg_lease.c). One trust authority: every lease is decided here, under the
 * N-12 owner, from the signed package (signature re-verified under the CURRENT trust store, signed inventory, signed
 * runtime/engine manifests, exact dependency binding); nothing is cached between leases. A lease holds every file it
 * verified open (Windows: FILE_SHARE_READ only - no write, delete or rename; Linux: O_RDONLY + identity) until
 * bbf_pkg_lease_release. While any lease (or an activation lease) names a package id, bbf_pkg_remove / rollback /
 * install / import of that id return BBF_E_BUSY and change nothing. Leases live in memory only (never persisted): after
 * a crash nothing is leased. Not a sandbox (Amendment C).
 * Kind "runtime" / "hw-accel" packages are runtime library packages: their `entry` must be "runtime.manifest.json"
 * (schema blueberry.runtime_manifest.v1); bbf_pkg_native_entry / _ex refuse them (BBF_E_INCOMPATIBLE) and they are never
 * loaded as modules. Install/import validate the runtime manifest and the dependency closure (PE imports incl. delay
 * imports / ELF DT_NEEDED) before the version enters the store.
 * Thread: any (owner rules of N-12: the main thread never waits, BBF_E_BUSY). */
typedef struct bbf_pkg_lease bbf_pkg_lease;
#define BBF_PKG_LEASE_LOADTIME 1u   /* every exact-bound runtime dependency of the consumer's active version */
#define BBF_PKG_LEASE_ONDEMAND 2u   /* one optional runtime listed in the consumer's signed engine manifest */
/* *manifest_json (owned, bbf_free): see bbf_trust_gate.lease_runtime. Statuses: CONTRACT_DELTA §11. */
BBF_API int bbf_pkg_lease_runtime(bbf_pkgmgr *pm, const char *consumer_id, const char *runtime_id, uint32_t flags,
                                  bbf_pkg_lease **out, char **manifest_json, bbf_error *err);
/* version NULL = active version; manifest_sha256 optional exact package identity. *info_json owned. */
BBF_API int bbf_pkg_lease_asset(bbf_pkgmgr *pm, const char *consumer_id, const char *package_id, const char *version,
                                const char *manifest_sha256, bbf_pkg_lease **out, char **info_json, bbf_error *err);
/* one inventory file of a lease through a NEW held handle (caller closes it); BBF_E_NOT_FOUND when not in the
 * inventory, BBF_E_VERIFY (version marked broken) on a size/SHA-256 mismatch */
BBF_API int bbf_pkg_lease_file(bbf_pkgmgr *pm, bbf_pkg_lease *lease, const char *rel_path, struct bbf_file **held,
                               char sha256[65], uint64_t *bytes, bbf_error *err);
/* owned JSON {"files":[{"path","bytes","sha256"}]} of the leased version's signed inventory */
BBF_API char *bbf_pkg_lease_inventory_json(bbf_pkgmgr *pm, bbf_pkg_lease *lease, bbf_error *err);
/* active verified packages whose kind is in `kinds` (comma list) - for asset_list; owned JSON */
BBF_API char *bbf_pkg_lease_list_json(bbf_pkgmgr *pm, const char *consumer_id, const char *kind_filter, bbf_error *err);
/* releases the lease and closes its handles; never waits (any thread; safe after bbf_pkg_close: then only frees) */
BBF_API void bbf_pkg_lease_release(bbf_pkgmgr *pm, bbf_pkg_lease *lease);
/* number of live leases naming id (diagnostics/tests) */
BBF_API int bbf_pkg_lease_count(bbf_pkgmgr *pm, const char *id);

/* ---------------------------------------------------------------- v1.3.0 (PH02-CR-003): REQ D-09 / D-10
 * Implementation owner: D-PACKAGES (src/packages/). Interface only in the core tree until D adopts. D never opens
 * SQLite: every database access below goes through C's public storage API (bbf_storage_ext.h, bbf_pkgreg.h).
 * Stub configuration (no real package manager): every function returns BBF_E_NOT_IMPLEMENTED; owned outputs NULL. */

/* REQ D-09: give the package manager the storage configuration that removal needs for the cross-workspace reference
 * count (bbf_store_package_referenced, D11-1). Copying: user_root, backups_root and temp_root are deep-copied into pm
 * (the caller's struct and strings may be freed after the call); the copy lives until bbf_pkg_close. Validation: abi 1,
 * size >= v1 size (else BBF_E_INCOMPATIBLE); every root non-empty and bbf_path_is_local (else BBF_E_ARG /
 * BBF_E_FORBIDDEN). Once per pm: a second call with identical roots is BBF_OK; with different roots BBF_E_STATE
 * (nothing changed). No I/O and no lock at bind time. Until bound, bbf_pkg_remove (and recovery that would delete a
 * version) fails closed with BBF_E_UNAVAILABLE and deletes nothing. Any error from the reference count is R2e (revert,
 * nothing deleted). Thread: owner of pm. Ordering: after bbf_pkg_open and after bbf_pkgreg_bind_storage. */
BBF_API int bbf_pkg_bind_storage(bbf_pkgmgr *pm, const bbf_store_config *cfg, bbf_error *err);

/* REQ D-10 (D11-6): classify the pins of one workspace after a workspace restore or import. pin_list_json is the
 * output of bbf_pin_list_json for that workspace (borrowed). *report_json (owned, bbf_free):
 *   {"stale":[{"pin_id","package_id","version","reason"}, ...], "ok":N}
 * where reason is "not_installed" (bbf_pkgreg_installed == 0, or an unreadable registry: fail closed), "fenced",
 * "broken", "invalid_identity", or (r2, CR3-02) "verification_pending" when the membership set is INVALID or the
 * version is INDETERMINATE: the pin is reported but must NOT be offered for release as stale until verification
 * decides. A pin's "installed" key is never used for this classification (CR3-03). An absent fence is never proof of installation. Pure
 * classification: nothing is released, installed, resurrected or deleted; the caller presents the stale pins and
 * releases only on the user's decision (bbf_pin_release). Unknown keys in the input are ignored; malformed JSON ->
 * BBF_E_FORMAT. Thread: owner of pm. */
BBF_API int bbf_pkg_reconcile_pins(bbf_pkgmgr *pm, const char *pin_list_json, char **report_json, bbf_error *err);

/* Verification outcomes (r2, CR3-02, normative for every inventory verification D runs to decide membership: adoption,
 * legacy migration, schema migration, post-restore, and any later re-verification). Each installed version gets
 * exactly one of three outcomes:
 *   VERIFIED              files present and complete, inventory hashes match, signature valid under a trust key that is
 *                         loaded, permitted for the package's class, unrevoked and within its validity window -> member;
 *   DEFINITIVELY INVALID  proven bad independently of trust readiness: missing or partial files, an inventory hash
 *                         mismatch, a malformed inventory/manifest, a signature that is invalid under a LOADED key, a
 *                         signer key that is revoked or not permitted for the class -> not installed (broken), never
 *                         active, membership removed;
 *   INDETERMINATE         cannot be decided now: no trust key for the signer is configured, the trust store is not yet
 *                         initialised or the (test-)trust library not loaded, a key's validity window cannot be
 *                         established, or a transient I/O / BUSY failure -> the version is NEITHER activated NOR marked
 *                         broken / not installed and its files are never touched; it is not added to membership; the
 *                         whole membership set stays INVALID and the verify-required marker stays.
 * Uninitialised or absent trust never marks a healthy package broken. Indeterminate versions are re-verified when trust
 * becomes available (after a successful bbf_pkg_trust_add, at the next bbf_pkg_open, and before any operation on that
 * version); only when no version remains INDETERMINATE does D commit mark_valid and remove the marker. While a version
 * is INDETERMINATE it is not loadable (bbf_pkg_native_entry / bbf_pkg_active refuse it) and install over it, remove,
 * rollback-to and pins of it are refused with BBF_E_STATE. Indeterminate is never treated as success. */

/* REQ D-10 (D11-7): restore <packages_root>/packages.db from a verified backup. Static: NO package manager may be open
 * in any process (storage's exclusive packages.lock: BBF_E_BUSY, nothing changed, without waiting). Order: (1) refuse
 * with BBF_E_STATE while the CURRENT registry has open journal entries or fences (or carry them forward: not in
 * v1.3.0); (2) durably write D's "verify-required" marker under packages_root; (3) bbf_pkgreg_restore (storage keeps
 * the replaced database; the restored membership set is INVALID); on failure the marker stays (the next open verifies
 * anyway: harmless). The next bbf_pkg_open sees the marker and re-verifies every installed version against its signed
 * inventory with the three outcomes above (r2, CR3-02; replaces the v1.3.0 r1 wording "failing versions become not
 * installed", which would have marked healthy versions broken while trust was not ready): VERIFIED -> member;
 * DEFINITIVELY INVALID -> not installed, membership removed; INDETERMINATE -> untouched, not active, not a member,
 * set INVALID, marker kept, retried as described. bbf_pkg_open DOES return a handle in that state (so trust can be
 * supplied), but no INDETERMINATE version is active, loadable, pinnable or removable, and the set stays INVALID until
 * every version is decided; then D commits mark_valid and removes the marker. A failure to record outcomes (registry
 * commit error) fails bbf_pkg_open with that status and keeps the marker. cfg as for bbf_pkg_open (copied for the call
 * only). Workspace databases are NOT touched (separate steps, bbf_store_restore, D's update plan). Also used for the
 * CR3-01 rollback: the compatible pre-update (pre-membership-schema) registry is restored with these semantics. */
BBF_API int bbf_pkg_registry_restore(const bbf_pkg_config *cfg, const char *backup_path, bbf_error *err);

/* archive safety policy (exposed for tests) */
typedef struct bbf_extract_limits {
    uint64_t max_total_bytes, max_file_bytes;
    uint32_t max_files, max_ratio;
} bbf_extract_limits;
BBF_API int bbf_extract_zip_safe(const char *zip_path, const char *dst, const bbf_extract_limits *lim, int allow_exec, bbf_error *err);
BBF_API int bbf_path_component_safe(const char *rel);   /* 1 if acceptable, else 0 (predicate, fails closed) */

BBF_EXTERN_C_END
#endif
