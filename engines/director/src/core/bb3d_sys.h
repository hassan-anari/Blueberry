/* Small platform helpers: files, clocks, memory counters, SHA-256. */
#ifndef BB3D_SYS_H
#define BB3D_SYS_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#ifdef _WIN32
#include <wchar.h>
wchar_t *bb3d_utf8_to_wide(const char *s);   /* strict UTF-8 -> UTF-16, malloc'd; NULL if invalid */
char *bb3d_wide_to_utf8(const wchar_t *w);   /* UTF-16 -> UTF-8, malloc'd; NULL if invalid */
#endif
/* UTF-8 path wrappers (Windows: wide API; POSIX: bytes). Invalid UTF-8 behaves like a missing/unwritable path. */
FILE *bb3d_fopen(const char *path, const char *mode);
int bb3d_remove(const char *path);                      /* 0 ok */
int bb3d_replace_file(const char *from, const char *to);/* atomic rename over an existing file, 0 ok */
int bb3d_mkdir1(const char *path);                      /* one level, 0 ok */
void *bb3d_dl_open(const char *path);                   /* Windows: LoadLibraryExW (altered search path); POSIX: NULL */

char *bb3d_read_file(const char *path, size_t *len, size_t max_bytes); /* NUL-terminated, caller frees; NULL on error/too big */
int bb3d_write_file(const char *path, const void *data, size_t len);   /* atomic: writes path.part then renames */
long long bb3d_file_size(const char *path);                            /* -1 if missing */
int bb3d_mkdirs(const char *path);
double bb3d_now_ms(void);
double bb3d_cpu_ms(void);              /* process user+kernel CPU time */
double bb3d_rss_mb(int peak);          /* working set / VmRSS, peak if requested */
void bb3d_sha256(const void *data, size_t n, char hex_out[65]);
int bb3d_sha256_file(const char *path, char hex_out[65]);
/* Path safety for untrusted relative references: [A-Za-z0-9_.-/] only, no "..", no leading '/', no drive. */
int bb3d_safe_relpath(const char *rel);
void bb3d_join(char *out, size_t cap, const char *dir, const char *rel);
void bb3d_dirname(char *out, size_t cap, const char *path);

/* ---- PH05-M-ADOPT01: verified-bytes mounts (CR-002 asset services, ASSET_RESOLUTION principle 3).
 * A mount is a virtual pack root "bbf-lease:<n>" whose files are served by a provider (the engine's host asset lease:
 * asset_file_open -> verified view, copied). bb3d_read_file / bb3d_file_size / bb3d_sha256_file resolve
 * "bbf-lease:<n>/<rel>" through the provider and never touch the file system for it; <rel> must be a safe relative path.
 * A mount root never names a real directory, so file-system paths cannot alias it. Mounts are owned by the caller that
 * created them (one request or one session) and are removed with bb3d_vfs_unmount before the provider is released. */
#define BB3D_VFS_PREFIX "bbf-lease:"
typedef int (*bb3d_vfs_read_fn)(void *ctx, const char *rel, size_t max_bytes, char **data, size_t *len);  /* 0 ok, *data malloc'd (+NUL) */
int bb3d_vfs_mount(bb3d_vfs_read_fn fn, void *ctx, char *root_out, size_t cap);   /* 0 ok */
void bb3d_vfs_unmount(const char *root);
int bb3d_vfs_count(void);                                                         /* live mounts (lifecycle checks) */
int bb3d_vfs_is_path(const char *path);
#endif
