/* Blueberry crypto helpers — SHA-256 and Ed25519 verification (one implementation, A-owned).
 *
 * Owner: A-CORE (src/core/). Consumers: D (trust/manifest verification), C (fingerprints). Contract v1.0.0.
 * Provenance: PR #9 bbf_core.h hashing/signature section @ e078bf7 (Monocypher 4.0.2 ed25519 variant, PR #7
 * bb_sha256.c). Signing functions are NOT part of the production API: test signing lives in D's test fixtures.
 * G0 status: declarations only -> BBF_E_NOT_IMPLEMENTED (A1 links Monocypher behind cmake/BBDepsLock.cmake).
 */
#ifndef BBF_CRYPTO_H
#define BBF_CRYPTO_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

typedef struct bbf_sha256_ctx { uint32_t s[8]; uint64_t n; uint8_t buf[64]; size_t bl; } bbf_sha256_ctx;
BBF_API void bbf_sha256_init(bbf_sha256_ctx *c);
BBF_API void bbf_sha256_update(bbf_sha256_ctx *c, const void *d, size_t n);
BBF_API void bbf_sha256_final(bbf_sha256_ctx *c, uint8_t out[32]);
BBF_API int bbf_sha256_hex(const void *d, size_t n, char out[65]);
BBF_API int bbf_sha256_file(const char *path, char out[65], uint64_t *bytes);
/* RFC 8032 Ed25519; keys and signatures lowercase hex. BBF_OK when valid, BBF_E_VERIFY when not. */
BBF_API int bbf_ed25519_verify(const char *pub_hex, const void *msg, size_t n, const char *sig_hex);
BBF_API int bbf_random_bytes(void *buf, size_t n);       /* OS CSPRNG (BCryptGenRandom) */
BBF_API int bbf_hex_decode(const char *hex, uint8_t *out, size_t n);
BBF_API void bbf_hex_encode(const uint8_t *in, size_t n, char *out);

BBF_EXTERN_C_END
#endif
