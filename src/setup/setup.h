/* Blueberry setup (PH09-REL-I01) — per-user installer, uninstaller and recovery tool. Owner: PH09 release engineering.
 * Internal header (not public ABI). Links only bbf_core + bbf_platform, like the launcher. Reuses Core's versioned
 * activation (bbf_activation.h), SHA-256 (bbf_crypto.h), strict JSON (src/net/bbf_json.h), atomic file writes and the
 * existing crash-injection hook (bbf_crash_point / BBF_CRASH_AT) for interruption tests. */
#ifndef BB_SETUP_H
#define BB_SETUP_H
#include "bbf/bbf_core.h"
#include <stddef.h>
#include <stdint.h>

#define ST_MAX_FILES 4096
#define ST_PATH 1100

/* exit codes (stable; CI and docs rely on them) */
enum { ST_EXIT_OK = 0, ST_EXIT_USAGE = 2, ST_EXIT_VERIFY = 3, ST_EXIT_IO = 4, ST_EXIT_REFUSED = 5, ST_EXIT_PARTIAL = 6 };

typedef struct st_file { char *path; char sha[65]; uint64_t bytes; } st_file;

/* update-manifest.v1 (packaging/manifests/update-manifest.v1.md) — the same document the in-app updater verifies */
typedef struct st_manifest {
    char version[64], platform[32], channel[16], entry[64], build_id[64], source_sha[64], payload_name[256], payload_sha[65];
    char trust[32];          /* PH09-REL-INT01 (R4): "engineering-unsigned" | "engineering-test-trust"; "" when absent */
    int lock_aware;          /* PH09-REL-INT01 (R1/R2): manifest declares "coordination":"install.lock/1" */
    int registry_format;
    uint32_t core_api;
    uint64_t unpacked, payload_bytes;
    int nfiles;
    st_file *files;
} st_manifest;

/* setup_manifest.c */
int st_rel_path_safe(const char *rel);   /* 1 = safe relative path ('/' separated, no traversal/drive/device names) */
int st_manifest_parse(const char *buf, size_t n, st_manifest *m, bbf_error *err);
int st_manifest_load(const char *path, st_manifest *m, bbf_error *err);
/* PH09-REL-I02 (N5): reads the manifest ONCE; *bytes (owned, bbf_free) are exactly the bytes that were parsed, so the
 * persisted copy is the verified document, never a second read of the source */
int st_manifest_load_bytes(const char *path, st_manifest *m, char **bytes, size_t *n, bbf_error *err);
void st_manifest_free(st_manifest *m);
/* exact inventory: every manifest file present with size + SHA-256, no extra file, no link/reparse point */
int st_verify_tree(const char *dir, const st_manifest *m, bbf_error *err);
/* the same, tolerating exactly the listed top-level metadata files (NULL-terminated) beside the inventory */
int st_verify_tree_ex(const char *dir, const st_manifest *m, const char *const *extra, bbf_error *err);

/* setup_verify.c (PH09-REL-I02, B1): ONE verifier for every installed version, whoever installed it.
 *   origin "setup":  <prefix>/manifests/<v>.json (the exact bundle manifest bytes setup verified) + exact inventory;
 *   origin "update": versions/<v>/update-manifest.json + update-manifest.json.sig persisted by bbf_update after its
 *                    signature verification; the inventory is checked exactly, the two metadata files are the only
 *                    tolerated extras. Setup holds no trust roots, so it never re-decides authenticity (that decision
 *                    belongs to the update manager's trust store); it never calls a version damaged because its
 *                    metadata came from bbf_update.
 * DAMAGED = integrity failure (inventory/hash/size mismatch, malformed or mismatching metadata, missing signature
 * document for an update-origin version). NOMETA = no verification metadata at all (cannot be verified). */
enum { ST_V_INTACT = 0, ST_V_DAMAGED = 1, ST_V_NOMETA = 2 };
/* stale_record: a setup record exists for this version but the directory is a verified in-app installation (R5);
 * lock_aware: the verified metadata declares install.lock coordination (absent = legacy, lock-unaware build) */
typedef struct st_vinfo { int state; char origin[16]; char channel[16]; char trust[32]; char why[320]; int stale_record; int lock_aware; } st_vinfo;
#define ST_COORDINATION "install.lock/1"
int st_version_verify(const char *prefix, const char *ver, st_vinfo *vi);
/* 1 when both inventories list the same paths with the same sizes and SHA-256 */
int st_inventory_equal(const st_manifest *a, const st_manifest *b);

/* setup_fs.c */
typedef int (*st_walk_fn)(void *user, const char *rel, int is_dir, bbf_error *err);
int st_walk(const char *root, st_walk_fn fn, void *user, bbf_error *err);   /* recursive, rel uses '/'; links refused */
int st_list(const char *dir, st_walk_fn fn, void *user, bbf_error *err);    /* top level only */
int st_copy_file(const char *src, const char *dst, bbf_error *err);         /* atomic write of dst */
int st_files_equal(const char *a, const char *b);                           /* 1 when both exist with identical bytes */
int st_rename_dir(const char *src, const char *dst);                        /* never replaces dst */
int st_dir_empty(const char *dir);
/* in-use fence (N2, fail-closed): 1 when a process image or a mapped .exe/.dll lives below dir, AND whenever the probe
 * itself cannot decide (snapshot/path canonicalisation/listing failure, a process whose image cannot be queried but is
 * named like a Blueberry binary, an unexpected open error). why receives the reason. */
int st_tree_in_use(const char *dir, char *why, size_t cap);
/* 1 when any Blueberry process (blueberry.exe / blueberry-launcher.exe, any location) runs, or it cannot be decided */
int st_any_product_running(char *why, size_t cap);
/* canonical comparison of two existing-or-not paths (Windows: full + long path, case-insensitive; POSIX: lexical after
 * realpath of the longest existing ancestor). 1 = same location. */
int st_same_path(const char *a, const char *b);
/* 1 when child lies strictly below parent (canonical, component boundary) */
int st_path_below(const char *child, const char *parent);
int st_self_path(char *out, size_t cap);                                    /* this executable's full path */
int st_temp_dir(char *out, size_t cap);

/* setup_reg.c — HKCU "Apps & features" entry (Windows); no-op elsewhere */
#define ST_REG_KEY "Blueberry"
int st_reg_write(const char *prefix, const char *version, uint64_t size_kb, bbf_error *err);
int st_reg_read_version(char *out, size_t cap);   /* BBF_OK + version, BBF_E_NOT_FOUND */
int st_reg_delete(void);
/* InstallLocation of the per-user entry: BBF_OK + path, BBF_E_NOT_FOUND */
int st_reg_read_location(char *out, size_t cap);
/* B2: deletes the entry ONLY when its InstallLocation is the given prefix: BBF_OK (deleted or absent),
 * BBF_E_CONFLICT (an entry for another location: kept). */
int st_reg_delete_if_location(const char *prefix);

/* PH09-REL-I02 (N1): the one cross-process coordination lock of an installation, <prefix>/install.lock, shared by
 * setup (exclusive for every mutation), the launcher (shared while it selects and starts a version) and the in-app
 * update manager (exclusive while it stages, activates or prunes versions). bbf_file_lock semantics. */
#define ST_LOCK_NAME "install.lock"
#endif
