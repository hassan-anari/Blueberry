#ifndef BBSEM_SHA256_H
#define BBSEM_SHA256_H
#include <stddef.h>
#include <stdint.h>
typedef struct { uint32_t s[8]; uint64_t n; uint8_t b[64]; size_t bl; } bbsem_sha256_ctx;
void bbsem_sha256_init(bbsem_sha256_ctx *c);
void bbsem_sha256_update(bbsem_sha256_ctx *c, const void *data, size_t len);
void bbsem_sha256_final(bbsem_sha256_ctx *c, uint8_t out[32]);
/* hex digest of a file; 0 on success, -1 I/O error, -2 cancelled (cancel != NULL and non-zero) */
void bbsem_sha256_hex(const void *data, size_t len, char hex[65]);
int bbsem_sha256_file(const char *path, char hex[65], volatile int *cancel);
#endif
