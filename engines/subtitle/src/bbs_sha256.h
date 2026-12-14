/* SHA-256 (from PR #8 bb_sha256.h). */
#ifndef BBS_SHA256_H
#define BBS_SHA256_H
#include <stddef.h>
#include <stdint.h>
typedef struct { uint32_t s[8]; uint64_t n; uint8_t b[64]; size_t bl; } bb_sha256_ctx;
void bb_sha256_init(bb_sha256_ctx *c);
void bb_sha256_update(bb_sha256_ctx *c, const void *data, size_t len);
void bb_sha256_final(bb_sha256_ctx *c, uint8_t out[32]);
void bb_sha256_hex(const void *data, size_t len, char hex[65]);
#endif
