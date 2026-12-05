/* Small platform helpers: files, clocks, memory counters, SHA-256. */
#ifndef BB3D_SYS_H
#define BB3D_SYS_H
#include <stddef.h>
#include <stdint.h>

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
#endif
