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
void st_manifest_free(st_manifest *m);
/* exact inventory: every manifest file present with size + SHA-256, no extra file, no link/reparse point */
int st_verify_tree(const char *dir, const st_manifest *m, bbf_error *err);

/* setup_fs.c */
typedef int (*st_walk_fn)(void *user, const char *rel, int is_dir, bbf_error *err);
int st_walk(const char *root, st_walk_fn fn, void *user, bbf_error *err);   /* recursive, rel uses '/'; links refused */
int st_list(const char *dir, st_walk_fn fn, void *user, bbf_error *err);    /* top level only */
int st_copy_file(const char *src, const char *dst, bbf_error *err);         /* atomic write of dst */
int st_files_equal(const char *a, const char *b);                           /* 1 when both exist with identical bytes */
int st_rename_dir(const char *src, const char *dst);                        /* never replaces dst */
int st_dir_empty(const char *dir);
int st_tree_in_use(const char *dir);   /* 1 when a process image or a mapped .exe/.dll lives below dir (Windows) */                                          /* 1 when it exists and has no entries */
int st_self_path(char *out, size_t cap);                                    /* this executable's full path */
int st_temp_dir(char *out, size_t cap);

/* setup_reg.c — HKCU "Apps & features" entry (Windows); no-op elsewhere */
#define ST_REG_KEY "Blueberry"
int st_reg_write(const char *prefix, const char *version, uint64_t size_kb, bbf_error *err);
int st_reg_read_version(char *out, size_t cap);   /* BBF_OK + version, BBF_E_NOT_FOUND */
int st_reg_delete(void);
#endif
