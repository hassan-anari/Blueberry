#ifndef BB_SHA256_H
#define BB_SHA256_H
#include <stddef.h>
#include <stdint.h>
typedef struct { uint32_t s[8]; uint64_t n; uint8_t b[64]; size_t bl; } bb_sha256_ctx;
void bb_sha256_init(bb_sha256_ctx *c);
void bb_sha256_update(bb_sha256_ctx *c, const void *data, size_t len);
void bb_sha256_final(bb_sha256_ctx *c, uint8_t out[32]);
/* hex digest of a file; returns 0 on success. progress(user, bytes_done) may be NULL; cancel non-zero aborts (-2) */
int bb_sha256_file(const char *path, char hex[65], void (*progress)(void *, uint64_t), void *user, volatile int *cancel);
#endif
