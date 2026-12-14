/* D-PACKAGES private header (not public ABI; only src/packages, src/update and tests/packages include it).
 * Owner: D-PACKAGES. Contract consumed: include/bbf/bbf_pkg.h v1.0.0 (A-owned, unchanged by D).
 *
 * Layout under packages_root (one registry, PH02-DEC-011 interim persistence, see HANDOFF.md):
 *   registry.json                 installed versions, active/previous version, downgrade floor, pins, catalog serial
 *   journal.json                  open transactions (write-ahead: every directory move is journaled before it happens)
 *   store/<id>/<version>/         immutable installed version: manifest.json, manifest.sig, payload/...
 *   .staging/<txid>/              staging on the same volume as store (atomic rename)
 *   cache/                        verified catalogue (catalog.json + .sig) for offline views
 * temp_root/pkg-dl/<sha256>       verified-on-arrival download cache (content addressed, reused when valid)
 */
#ifndef BB_PKG_INTERNAL_H
#define BB_PKG_INTERNAL_H
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include "cJSON.h"

#define PKG_ID_MAX 128
#define PKG_VER_MAX 64
#define PKG_PATH_MAX 1024
#define PKG_MAX_DEPS 32
#define PKG_MAX_CAPS 32
#define PKG_MAX_FILES 4096
#define PKG_MAX_KEYS 32
#define PKG_MAX_MANIFEST_BYTES (256u * 1024u)
#define PKG_MAX_CATALOG_BYTES (4u * 1024u * 1024u)
#define PKG_MAX_SIG_BYTES (16u * 1024u)
#define PKG_DISK_MARGIN_BYTES (16u * 1024u * 1024u)   /* headroom kept free after an install (preflight) */

/* signature domains: a signature for one document type never verifies as another (cross-protocol replay) */
#define PKG_DOMAIN_MANIFEST "blueberry.package-manifest.v1"
#define PKG_DOMAIN_CATALOG  "blueberry.package-catalog.v1"
#define PKG_DOMAIN_UPDATE   "blueberry.core-update-manifest.v1"

/* trust permission bits (what a key may sign). Executable (native) and data-only classes are disjoint permissions:
 * a key allowed "data" can never sign native code and vice versa unless both are explicitly granted. */
enum {
    PKG_ALLOW_DATA = 1u << 0, PKG_ALLOW_MODEL = 1u << 1, PKG_ALLOW_ASSET = 1u << 2, PKG_ALLOW_NATIVE = 1u << 3,
    PKG_ALLOW_PLACEHOLDER = 1u << 4, PKG_ALLOW_CATALOG = 1u << 5, PKG_ALLOW_UPDATE = 1u << 6
};
unsigned pkg_allow_bit_for_class(int cls);
int pkg_allow_parse(const char *allow, unsigned *bits);

/* Versions (contract v1.1.0, F-08/F-13/F-15/F-17): package/manifest/catalogue/pin versions are validated with
 * bbf_version_package_valid, compared for identity with bbf_version_identical (never bbf_version_cmp()==0), ranges
 * validated with bbf_version_range_valid before use. D-local SemVer validators were removed (one implementation). */

/* ------------------------------------------------------------------ manifest */
typedef struct pkg_dep { char id[PKG_ID_MAX]; char constraint[128]; } pkg_dep;
typedef struct pkg_file { char *path; char sha256[65]; uint64_t bytes; } pkg_file;
typedef struct pkg_manifest {
    int schema;
    char id[PKG_ID_MAX], version[PKG_VER_MAX], kind[48], license[64], signing_class[16];
    int cls;
    char platforms[8][32]; int nplatforms;
    uint32_t core_api_min, core_api_max, module_abi;
    pkg_dep deps[PKG_MAX_DEPS]; int ndeps;
    char caps[PKG_MAX_CAPS][64]; int ncaps;
    char archive_url[PKG_PATH_MAX], archive_sha256[65];
    uint64_t archive_bytes, unpacked_bytes;
    pkg_file *files; int nfiles;
    char entry[256];
} pkg_manifest;
int pkg_id_valid(const char *id);
int pkg_sha256_hex_valid(const char *h);
int pkg_manifest_parse(const char *bytes, size_t n, pkg_manifest *m, bbf_error *err);
void pkg_manifest_free(pkg_manifest *m);
/* platform / core API / module ABI compatibility (BBF_E_INCOMPATIBLE) */
int pkg_manifest_compatible(const pkg_manifest *m, const char *platform, uint32_t core_api, bbf_error *err);

/* ------------------------------------------------------------------ trust */
typedef struct pkg_key {
    char id[64], pub[65];
    unsigned allow;
    int test;                   /* fixture key: only ever present in a BBF_PKG_TEST_TRUST build */
    int revoked;
    int64_t not_before_ms, not_after_ms;   /* 0 = open */
} pkg_key;
typedef struct pkg_trust {
    pkg_key keys[PKG_MAX_KEYS]; int nkeys;
    char revoked[PKG_MAX_KEYS][64]; int nrevoked;
} pkg_trust;
void pkg_trust_init_production(pkg_trust *t);   /* compiled-in production roots: EMPTY in Phase 02 (PH02-DEC-009) */
int pkg_trust_is_test_build(void);              /* 1 only in the BBF_PKG_TEST_TRUST test library */
int pkg_trust_revoke(pkg_trust *t, const char *key_id);   /* revocations only accumulate */
/* verifies sig_json (one envelope or {"signatures":[...]}) over domain||"\n"||data with a key permitted for need_bit.
 * BBF_E_UNTRUSTED: no trusted key / wrong class / revoked / expired / test key in production;
 * BBF_E_VERIFY: a trusted key's signature does not verify; BBF_E_FORMAT: malformed envelope. */
int pkg_trust_verify(const pkg_trust *t, const char *domain, const void *data, size_t n, const char *sig_json,
                     unsigned need_bit, char *signer, size_t scap, bbf_error *err);
/* same, plus the CR3-02 class of a failure: PKG_V_VERIFIED on success, PKG_V_INVALID when proven bad (invalid signature
 * under a loaded key, malformed envelope, revoked / class-unpermitted key, fixture key in production) and
 * PKG_V_INDETERMINATE when it cannot be decided now (no trust key for the signer, empty or uninitialised trust store,
 * validity window, no Ed25519 in the build) */
int pkg_trust_verify3(const pkg_trust *t, const char *domain, const void *data, size_t n, const char *sig_json,
                      unsigned need_bit, char *signer, size_t scap, int *outcome, bbf_error *err);

/* ------------------------------------------------------------------ archive */
int pkg_is_executable_content(const char *name, const uint8_t *head, size_t n);
/* bbf_extract_zip_safe with cooperative cancel/progress; dst must not exist; on failure nothing is left at dst */
int pkg_extract(const char *zip_path, const char *dst, const bbf_extract_limits *lim, int allow_exec,
                const bbf_progress *pr, uint32_t *files_out, uint64_t *bytes_out, bbf_error *err);

/* ------------------------------------------------------------------ manager */
#if defined(BBF_PKG_REGISTRY_PKGREG) && BBF_PKG_REGISTRY_PKGREG
#define PKG_BACKEND_PKGREG 1
#else
#define PKG_BACKEND_PKGREG 0
#endif
/* v1.3.0 (PH02-CR-003): installed-version membership (bbf_pkgreg_commit_ex) is maintained only when the storage
 * implementation in the tree provides it (BBF_PKG_MEMBERSHIP=1, detected at build time like the backend). A pkgreg build
 * against a v1.2.0 storage (no membership) is a documented interim configuration ("pkgreg-v1.2"), never a fallback. */
#if PKG_BACKEND_PKGREG && defined(BBF_PKG_MEMBERSHIP) && BBF_PKG_MEMBERSHIP
#define PKG_MEMBERSHIP 1
#else
#define PKG_MEMBERSHIP 0
#endif
/* DEC-011 / CR3-01 registry format of THIS build: 1 registry.json era, 2 packages.db (v1.2.0 storage), 3 packages.db
 * with the installed-version membership schema increment (v1.3.0). Signed into update manifests as "registry_format". */
#define PKG_REGISTRY_FORMAT (PKG_MEMBERSHIP ? 3 : PKG_BACKEND_PKGREG ? 2 : 1)
/* three-valued verification outcome (bbf_pkg.h "Verification outcomes", CR3-02) */
enum { PKG_V_VERIFIED = 0, PKG_V_INVALID = 1, PKG_V_INDETERMINATE = 2 };
typedef struct pkg_tx { char txid[40]; char op[16]; char id[PKG_ID_MAX]; char version[PKG_VER_MAX]; char state[24];
                        char stage[PKG_PATH_MAX]; char target[PKG_PATH_MAX]; const cJSON *undo; } pkg_tx;
/* one atomic registry change (PKGREG: one bbf_pkgreg_commit) */
typedef struct pkg_commit {
    int doc;                                   /* 1: write the in-memory document */
    const pkg_tx *jput;                        /* journal upsert */
    const char *jretire;                       /* journal retire */
    const char *fset_id, *fset_ver, *fset_txid;
    const char *fclear_id, *fclear_ver;
    /* membership change (applied only in PKG_MEMBERSHIP builds, same transaction: bbf_pkgreg_commit_ex) */
    int m_reset, m_valid;
    const char *mrem_id, *mrem_ver, *madd_id, *madd_ver;
} pkg_commit;
struct bbf_pkgreg;

/* Reference provider (GC guard). Removal of a version consults the registry-local pins AND, when set, an external
 * provider; an external error refuses the removal (fail-closed: never collect on uncertainty). The production provider
 * is C's bbf_store_package_referenced (bbf_storage_ext.h, v1.1.0) once C ships it (pkg_refs_store.c, compiled only when
 * the storage sources define it); tests inject fixtures. */
typedef struct pkg_refs {
    void *user;
    int (*referenced)(void *user, const char *package_id, const char *version, int *count, bbf_error *err);
} pkg_refs;

struct bbf_file_lock;
struct bbf_file;
/* PH03 A03 R1/R2: activation lease. Created by bbf_pkg_native_entry_ex (under the owner) for one package id: the binary
 * files of the active version stay open (read handles; Windows: FILE_SHARE_READ only, so they cannot be written, deleted,
 * renamed or replaced) until the host has mapped them (released at the descriptor check). While the host reports the
 * module loaded - LOADING counts - the lease reserves the id: remove, rollback, import and install of that id are BUSY.
 * Swept (released) as soon as the host reports the module not loaded (failure, cancellation, unload). */
#define PKG_LEASE_MAX 8
#define PKG_LEASE_FILES 64   /* 1.5.0: every binary of the module package stays held for the whole load generation */
typedef struct pkg_lease { char id[128], version[PKG_VER_MAX]; struct bbf_file *h[PKG_LEASE_FILES]; int nh; } pkg_lease;
struct bbf_pkgmgr {
    struct bbf_file_lock *root_lock;   /* CR-D1: <root>/packages.lock held SHARED for the handle's lifetime */
    const void *own_tok;   /* N-12 single owner: thread token of the current owner (guarded by the owner lock) */
    int own_depth;
    uint32_t core_api;
    char platform[32];
    char root[PKG_PATH_MAX], temp[PKG_PATH_MAX], store[PKG_PATH_MAX], staging[PKG_PATH_MAX], cache[PKG_PATH_MAX],
         dl[PKG_PATH_MAX], reg_path[PKG_PATH_MAX], journal_path[PKG_PATH_MAX];
    pkg_trust trust;
    cJSON *reg;                 /* registry document (owned) */
    struct bbf_pkgreg *rg;      /* PKGREG backend handle (NULL in the interim JSON build) */
    int64_t rev;                /* PKGREG CAS revision of the document in memory */
    int legacy_imported_now;    /* this open imported registry.json into packages.db */
    cJSON *catalog;             /* verified catalogue (owned) or NULL */
    char catalog_base[PKG_PATH_MAX];
    int64_t catalog_serial;
    int catalog_stale;          /* verified but expired: viewable offline, never installed from */
    const bbf_transport *transport;   /* test-trust library only: loopback fixture; production: always NULL -> bbf_net */
    pkg_refs refs;              /* external reference provider (optional) */
    int (*is_loaded)(void *user, const char *id);
    void *loaded_user;
    int64_t test_free_bytes;    /* test library only: -1 = query the volume */
    void (*test_after_fence)(void *user, const char *id, const char *ver);   /* test library only: race injection */
    void *test_user;
    int test_fail_delete;       /* test library only: > 0 simulates that many failed deletions (sharing violation) */
    /* REQ D-09: deep copy of the storage configuration (bbf_pkg_bind_storage) */
    int storage_bound;
    char s_user[PKG_PATH_MAX], s_backups[PKG_PATH_MAX], s_temp[PKG_PATH_MAX];
    bbf_store_config scfg;
    int schema_version;         /* packages.db schema reported by storage at open (0 interim) */
    cJSON *indet;               /* {"id@ver": "reason"}: INDETERMINATE versions (never active/loadable/pinnable/removable) */
    int membership_valid;       /* 1 when this manager last saw (or committed) a VALID membership set */
    char report[2048];
    pkg_lease leases[PKG_LEASE_MAX];   /* PH03 A03 R1/R2 (owner-guarded) */
};
int pkg_lease_busy(bbf_pkgmgr *pm, const char *id, bbf_error *err);   /* BUSY while an activation of id is reserved */
void pkg_lease_release_files(bbf_pkgmgr *pm, const char *id);
void pkg_lease_drop_all(bbf_pkgmgr *pm);
void pkg_lease_sweep(bbf_pkgmgr *pm);
int pkg_u_native_entry_lease(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, bbf_error *err);

/* registry helpers (pkg_registry.c) */
int pkg_reg_load(bbf_pkgmgr *pm, bbf_error *err);
int pkg_reg_save(bbf_pkgmgr *pm, bbf_error *err);
cJSON *pkg_reg_pkg(bbf_pkgmgr *pm, const char *id, int create);
cJSON *pkg_reg_ver(bbf_pkgmgr *pm, const char *id, const char *ver);
const char *pkg_reg_active(bbf_pkgmgr *pm, const char *id);
int pkg_reg_pinned(bbf_pkgmgr *pm, const char *id, const char *ver, char *who, size_t cap);
int pkg_journal_put(bbf_pkgmgr *pm, const pkg_tx *tx, bbf_error *err);
int pkg_journal_del(bbf_pkgmgr *pm, const char *txid);
int pkg_recover(bbf_pkgmgr *pm);
int pkg_reg_commit(bbf_pkgmgr *pm, const pkg_commit *c, bbf_error *err);
int pkg_reg_fenced(bbf_pkgmgr *pm, const char *id, const char *ver);   /* 1 / 0 / <0 (= fenced, fail closed) */
char *pkg_reg_fences_json(bbf_pkgmgr *pm, bbf_error *err);
void pkg_reg_close(bbf_pkgmgr *pm);
const char *pkg_reg_backend_name(void);
int pkg_removal_revert(bbf_pkgmgr *pm, const pkg_tx *tx, const cJSON *undo, bbf_error *err);
int pkg_removal_finish(bbf_pkgmgr *pm, const pkg_tx *tx, bbf_error *err);
int pkg_verify_version(bbf_pkgmgr *pm, const char *id, const char *ver, bbf_error *err);   /* signed inventory */
/* three-valued signed-inventory verification (CR3-02): PKG_V_VERIFIED / PKG_V_INVALID / PKG_V_INDETERMINATE */
int pkg_verify3(bbf_pkgmgr *pm, const char *id, const char *ver, bbf_error *err);
/* membership verification pass (adoption, legacy/schema migration, post-restore, re-verification): decides every
 * installed version, commits the outcomes, mark_valid + marker removal only when nothing is INDETERMINATE.
 * force_reset: reset the set first (D11-8 divergence). Returns BBF_OK or the commit error (open then fails). */
int pkg_membership_pass(bbf_pkgmgr *pm, int force_reset, bbf_error *err);
int pkg_is_indet(const bbf_pkgmgr *pm, const char *id, const char *ver);
/* before any operation on an INDETERMINATE version: retry its verification; BBF_OK when usable now, else BBF_E_STATE
 * (still indeterminate) / BBF_E_VERIFY (proven invalid, now broken) */
int pkg_indet_gate(bbf_pkgmgr *pm, const char *id, const char *ver, bbf_error *err);
/* 1 member, 0 not a member, < 0 unknown (presence in the set regardless of its validity) */
int pkg_member(bbf_pkgmgr *pm, const char *id, const char *ver);
int pkg_trust_changed(bbf_pkgmgr *pm);   /* after bbf_pkg_trust_add: re-verify INDETERMINATE versions */
void pkg_store_dir(const bbf_pkgmgr *pm, const char *id, const char *ver, char *out, size_t cap);
int pkg_handle_live(const bbf_pkgmgr *pm);   /* 1 only for an open manager (rejects closed/foreign/fake pointers) */
int pkg_live_on_root(const char *packages_root);   /* 1 when a manager of this process is open on that root */
int pkg_live_any(void);
/* bbf_pkg_registry_restore semantics for one packages_root (also the updater's packages.db restore step) */
int pkg_registry_restore_root(const char *packages_root, const char *backup_path, bbf_error *err);
void pkg_report(bbf_pkgmgr *pm, const char *fmt, ...) BBF_PRINTF(2, 3);
int pkg_free_bytes(bbf_pkgmgr *pm, const char *path, uint64_t *out);
int pkg_new_txid(char out[40]);
/* bbf_path_is_local wrapper with a D error message; called before every security-sensitive open (v1.1.0) */
int pkg_path_local(const char *path, const char *what, bbf_error *err);

/* network seam (pkg_net.c): URL policy + transport; the only place CR-002 changes */
int pkg_net_get_small(const bbf_transport *t, const char *url, size_t max_bytes, char **data, size_t *len, bbf_error *err);
int pkg_net_download(const bbf_transport *t, const char *url, const char *dst_part, int resume, volatile int *cancel,
                     uint64_t exact_bytes, bbf_error *err);

/* resolution (pkg_resolve.c): plan = ordered install list (dependencies first), deduplicated */
typedef struct pkg_plan_item { char id[PKG_ID_MAX], version[PKG_VER_MAX]; int installed; uint64_t download, disk;
                               const cJSON *entry; } pkg_plan_item;
typedef struct pkg_plan { pkg_plan_item items[64]; int n; uint64_t download, disk; } pkg_plan;
int pkg_resolve(bbf_pkgmgr *pm, const char *id, const char *constraint, pkg_plan *p, bbf_error *err);
const cJSON *pkg_catalog_best(bbf_pkgmgr *pm, const char *id, const char *constraint);

/* catalogue (pkg_catalog.c) */
int pkg_catalog_accept(bbf_pkgmgr *pm, const char *data, size_t n, const char *sig, int from_cache, bbf_error *err);
int pkg_url_join(const char *base, const char *rel, char *out, size_t cap);

/* install engine (pkg_install.c) */
int pkg_install_verified(bbf_pkgmgr *pm, const char *mbytes, size_t mlen, const char *sig, const char *archive_src,
                         const char *source, const bbf_progress *pr, bbf_error *err);
int pkg_verify_inventory(const pkg_manifest *m, const char *payload_dir, int exact, bbf_error *err);
int pkg_cancelled(const bbf_progress *pr);
/* reads store/<id>/<ver>/manifest.json, re-verifies its signature against the CURRENT trust store (revocation) */
int pkg_load_installed(bbf_pkgmgr *pm, const char *id, const char *ver, pkg_manifest *m, char *dir, size_t dcap, bbf_error *err);
int pkg_set_state(bbf_pkgmgr *pm, const char *id, const char *ver, const char *state);   /* + membership */
void pkg_progress(const bbf_progress *pr, double f, const char *stage);

/* D-internal hooks (not public contract). Production code path: no transport is ever set here by the composition root
 * until A publishes a transport accessor (REQ D-01); bbf_pkg_catalog_fetch/install then report BBF_E_UNAVAILABLE. */
#ifdef BBF_PKG_TEST_TRUST
int bbf_pkg__set_transport(bbf_pkgmgr *pm, const bbf_transport *t);   /* test-trust library only */
/* test-trust library only: called between the fence commit (R1) and the reference count (R2) */
int bbf_pkg__test_after_fence(bbf_pkgmgr *pm, void (*fn)(void *user, const char *id, const char *ver), void *user);
int bbf_pkg__test_fail_delete(bbf_pkgmgr *pm, int times);
#endif
/* D11-6 / D11-9: reconcile a workspace's pins (bbf_pin_list_json array, after a workspace restore/import) against the
 * registry: *stale_json = [ {"pin_id","package_id","version","reason":"not_installed"|"fenced"|"broken"|"invalid"} ]
 * for every UNRELEASED pin that does not name an installed, unfenced version. Nothing is released or resurrected here;
 * the caller (composition root) reports them and releases them through storage on the user's decision. */
int bbf_pkg__reconcile_pins(bbf_pkgmgr *pm, const char *pins_json, char **stale_json, int *nstale, bbf_error *err);
/* D11-7: packages.db restore as one resumable step: refuses while removals are open (journal entries or fences in the
 * current database), writes a durable verify marker, restores through storage, and the next bbf_pkg_open re-verifies
 * every installed version against its signed inventory (missing/partial -> broken, never activated). */
int bbf_pkg__registry_restore(const char *packages_root, const char *backup_path, bbf_error *err);
int bbf_pkg__registry_backup(bbf_pkgmgr *pm, const char *dest_path, bbf_error *err);
int bbf_pkg__set_refs(bbf_pkgmgr *pm, const pkg_refs *refs);   /* NULL clears (the bound storage provider stays) */
/* classification shared by bbf_pkg_reconcile_pins and the legacy internal entry: "ok" or a reason token */
const char *pkg_pin_reason(bbf_pkgmgr *pm, const char *package_id, const char *version, int fresh_ok);
#if defined(BBF_PKG_HAVE_STORAGE_EXT) && BBF_PKG_HAVE_STORAGE_EXT
/* CR-003 D-3: the holder path through D for a workspace pin of an INSTALLED version: bbf_pin_add_verified only (the
 * interim post-pin re-check over bbf_pin_add was dropped after verification against C @707ef64; a storage without
 * bbf_pin_add_verified gets BBF_E_UNAVAILABLE, never a weaker pin). */
struct bbf_store;
int bbf_pkg__pin_installed(bbf_pkgmgr *pm, struct bbf_store *s, const bbf_scope *sc, const char *holder_kind,
                           const char *holder_id, const char *id, const char *ver, char out_pin_id[37], bbf_error *err);
#endif
#if defined(BBF_PKG_HAVE_STORAGE_EXT) && BBF_PKG_HAVE_STORAGE_EXT
struct bbf_store_config;
int bbf_pkg__use_store_refs(bbf_pkgmgr *pm, const struct bbf_store_config *cfg);
void bbf_pkg__bound_refs(bbf_pkgmgr *pm, pkg_refs *out);   /* C's count over the bbf_pkg_bind_storage copy */
#endif
/* releases one project's pins (interim until C's package_pin release API) */
int bbf_pkg__unpin_project(bbf_pkgmgr *pm, const char *project_id);
#ifdef BBF_PKG_TEST_TRUST
int bbf_pkg__test_trust_add_ex(bbf_pkgmgr *pm, const char *key_id, const char *pub_hex, const char *allow,
                               int64_t not_before_ms, int64_t not_after_ms, bbf_error *err);
int bbf_pkg__test_revoke(bbf_pkgmgr *pm, const char *key_id);
void bbf_pkg__test_set_free_bytes(bbf_pkgmgr *pm, int64_t free_bytes);
const pkg_trust *bbf_pkg__trust(bbf_pkgmgr *pm);
#endif

/* ------------------------------------------------------------------ N-13 diagnosis / explicit set-aside (pkg_diagnose.c)
 * Read-only classification of a package root from file contents (never through SQLite, never writing). */
const char *pkg_diag_class_name(int cls);
int pkg_diag_classify(const char *packages_root, const char *app_root, cJSON **out_json, int *cls);
void pkg_diag_annotate(const char *packages_root, bbf_error *err);   /* appends the class to a failed open's message */
void pkg_log_set_aside(const char *root, const char *dir, int n);
/* D-internal until the proposed public API is adopted (CR_PROPOSALS.md, PH03-D CR-D1). Owned JSON (bbf_free). */
char *bbf_pkg__diagnose_json(const char *packages_root, const char *app_root, bbf_error *err);
#define PKG_ROOT_LOCK_NAME "packages.lock"   /* shared with storage (BB_STG_PKGREG_LOCK) */
/* CR-D1: the diagnosed state's confirmation token "<class>:<sha256 hex>" (bound to every set-aside candidate file's
 * presence, size and SHA-256); cap >= 96 */
int pkg_diag_confirmation(const char *packages_root, int cls, char *out, size_t cap);
/* PH03 A03 R4/R6: 1 (+err) when the root must not be opened: blocking diagnosis, unfinished set-aside, orphan companions */
int pkg_diag_open_gate(const char *packages_root, bbf_error *err);
int bbf_pkg__set_aside_registry(const char *packages_root, const char *confirm_class, char **report_json, bbf_error *err);
void bbf_pkg__test_fail_set_aside_move(int n);

/* ------------------------------------------------------------------ N-12 single package-manager owner (pkg_owner.c)
 * Every public bbf_pkg_* entry point that takes a manager runs under that manager's owner: re-entrant on the owning
 * thread, other threads wait their turn, the MAIN thread never waits (BBF_E_BUSY / "not active"). The host trust gate
 * therefore serialises with UI/job package operations without any change to the gate, host or UI. */
void pkg_owner_init(void);
int pkg_owner_enter(bbf_pkgmgr *pm, bbf_error *err);           /* BBF_OK or BBF_E_BUSY (main thread, contended) */
int pkg_owner_enter_wait(bbf_pkgmgr *pm, bbf_error *err);      /* waits on every thread (open/close/configuration) */
void pkg_owner_leave(bbf_pkgmgr *pm);
int pkg_owner_close(bbf_pkgmgr *pm);                          /* takes ownership, retires the handle, wakes waiters */
void pkg_live_del(bbf_pkgmgr *pm);
#ifdef BBF_PKG_TEST_TRUST
void bbf_pkg__test_hold_owner(bbf_pkgmgr *pm, volatile int *release, volatile int *held);   /* blocks until *release */
#endif
int pkg_u_trust_add(bbf_pkgmgr *pm, const char *key_id, const char *pub_hex, const char *allow, bbf_error *err);
int pkg_u_trust_count(bbf_pkgmgr *pm);
int pkg_u_catalog_fetch(bbf_pkgmgr *pm, const char *url, bbf_error *err);
int pkg_u_catalog_load_cached(bbf_pkgmgr *pm, bbf_error *err);
char *pkg_u_catalog_json(bbf_pkgmgr *pm, bbf_error *err);
int pkg_u_plan(bbf_pkgmgr *pm, const char *id, const char *constraint, char **plan_json, bbf_error *err);
int pkg_u_install(bbf_pkgmgr *pm, const char *id, const char *constraint, const bbf_progress *pr, bbf_error *err);
int pkg_u_import(bbf_pkgmgr *pm, const char *dir, const char *id, const char *version, const bbf_progress *pr, bbf_error *err);
int pkg_u_remove(bbf_pkgmgr *pm, const char *id, const char *version, int force, char *impact, size_t icap, bbf_error *err);
int pkg_u_rollback(bbf_pkgmgr *pm, const char *id, bbf_error *err);
int pkg_u_verify(bbf_pkgmgr *pm, const char *id, bbf_error *err);
int pkg_u_active(bbf_pkgmgr *pm, const char *id, char *version, size_t vcap, char *dir, size_t dcap);
char *pkg_u_list_json(bbf_pkgmgr *pm, bbf_error *err);
int pkg_u_provider(bbf_pkgmgr *pm, const char *cap_id, char *package_id, size_t cap);
int pkg_u_pin(bbf_pkgmgr *pm, const char *project_id, const char *id, const char *version, bbf_error *err);
void pkg_u_set_loaded_query(bbf_pkgmgr *pm, int (*is_loaded)(void *user, const char *id), void *user);
int pkg_u_native_entry(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, bbf_error *err);
int pkg_u_bind_storage(bbf_pkgmgr *pm, const bbf_store_config *cfg, bbf_error *err);
int pkg_u_reconcile_pins(bbf_pkgmgr *pm, const char *pin_list_json, char **report_json, bbf_error *err);

/* ------------------------------------------------------------------ N-12 native activation (pkg_engine.c) */
#define PKG_ENGINE_MANIFEST "engine.manifest.json"
#define PKG_ENGINE_MAX_CAPS 16
#define PKG_ENGINE_MAX_NAMES 16
#define PKG_ENGINE_MAX_OPT 32
typedef struct pkg_engine_cap {
    char id[64]; uint32_t table_abi, min_size; int nops;
    char ops[PKG_ENGINE_MAX_NAMES][48];             /* 1.5.0: names kept for host dispatch (binding JSON) */
    char feats[PKG_ENGINE_MAX_NAMES][48]; int nfeats;
} pkg_engine_cap;
typedef struct pkg_engine_opt { char package_id[PKG_ID_MAX]; char purpose[24]; char version[PKG_VER_MAX]; } pkg_engine_opt;
typedef struct pkg_engine {
    char module_id[PKG_ID_MAX];
    uint32_t core_min, core_max;
    pkg_engine_cap provides[PKG_ENGINE_MAX_CAPS]; int nprov;
    char requires[PKG_ENGINE_MAX_CAPS][64]; int nreq;
    pkg_engine_opt opt[PKG_ENGINE_MAX_OPT]; int nopt;      /* 1.5.0: optional_packages (+ optional exact version) */
    char consumes[PKG_ENGINE_MAX_NAMES][48]; int nconsumes;   /* 1.5.0: asset kinds this module may lease */
    int max_concurrent_jobs, uses_gpu;                       /* BB-CORE-RA01: signed threading (binding JSON -> host) */
} pkg_engine;
uint32_t pkg_cap_min_size(const char *cap_id);       /* 0 when not approved */
int pkg_cap_approved_count(void);
const char *pkg_cap_approved_id(int i);
int pkg_cap_has(const char *cap_id, int ops, const char *name);   /* ops 1: operation, 0: feature */
int pkg_engine_parse(const char *bytes, size_t n, const pkg_manifest *m, pkg_engine *out, bbf_error *err);
int pkg_engine_load(const pkg_manifest *m, const char *payload_dir, pkg_engine *out, bbf_error *err);
int pkg_engine_resolve(bbf_pkgmgr *pm, const pkg_manifest *m, const pkg_engine *eng, bbf_error *err);
/* proposed host-side checks (CR-D2) and binding, D-internal until adopted */
int bbf_pkg__check_module_desc(bbf_pkgmgr *pm, const char *package_id, const bbf_module_desc *d, bbf_error *err);
int bbf_pkg__check_cap_table(bbf_pkgmgr *pm, const char *package_id, const char *cap_id, const void *table, bbf_error *err);
char *bbf_pkg__native_binding_json(bbf_pkgmgr *pm, const char *package_id, bbf_error *err);
/* ------------------------------------------------------------------ 1.5.0 runtime/asset leases (pkg_lease.c, pkg_runtime.c) */
#define PKG_RUNTIME_MANIFEST "runtime.manifest.json"
typedef struct pkg_rt_lib { char path[256]; char base[128]; } pkg_rt_lib;
typedef struct pkg_runtime {
    char runtime_id[PKG_ID_MAX], version[PKG_VER_MAX], platform[32], unload_policy[16];
    pkg_rt_lib libs[64]; int nlibs;
    char iface_lib[128], iface_symbol[128], iface_abi[64];
    char sys_imports[64][64]; int nsys;
} pkg_runtime;
int pkg_is_runtime_kind(const char *kind);
/* parse + validate runtime.manifest.json (bytes already verified against the inventory) */
int pkg_runtime_parse(const char *bytes, size_t n, const pkg_manifest *m, pkg_runtime *out, bbf_error *err);
/* reads + hash-checks + parses runtime.manifest.json, then checks the closure of every library (install + lease) */
int pkg_runtime_load(bbf_pkgmgr *pm, const pkg_manifest *m, const char *payload_dir, pkg_runtime *out, bbf_error *err);
/* imports of a PE (incl. delay imports) or ELF (DT_NEEDED) image; names written to out (cap entries); count or <0 */
int pkg_image_imports(const uint8_t *img, size_t n, char (*out)[128], int cap);
int pkg_leases_busy(bbf_pkgmgr *pm, const char *id);   /* 1 when a runtime/asset lease names id */
void pkg_leases_drop_all(bbf_pkgmgr *pm);             /* bbf_pkg_close */
void pkg_leases_init(void);                            /* pkg_owner_init */
int pkg_owner_enter_bounded(bbf_pkgmgr *pm, int max_ms, bbf_error *err);
#define PKG_SERVICE_WAIT_MS 2000
#endif
