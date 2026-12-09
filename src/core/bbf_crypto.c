/* SHA-256 (FIPS 180-4) and hex helpers; Ed25519 and CSPRNG are A1 (Monocypher 4.0.2 / BCryptGenRandom).
 * Owner: A-CORE. Provenance: SHA-256 written for Phase 02 from the FIPS 180-4 specification (the PR #7 bb_sha256.c
 * used by PR #9 is replaced so the core has no cross-spike source dependency); verified by tests/core/test_crypto.c
 * against FIPS/NIST vectors. bbf_hex_* behaviour as PR #9 src/core/bbf_util.c @ e078bf7. */
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include "../platform/bbf_platform_internal.h"
#include <stdio.h>
#include <string.h>

static const uint32_t K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void block(uint32_t s[8], const uint8_t *p) {
    uint32_t w[64], a, b, c, d, e, f, g, h;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) | p[4 * i + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s[0]; b = s[1]; c = s[2]; d = s[3]; e = s[4]; f = s[5]; g = s[6]; h = s[7];
    for (i = 0; i < 64; i++) {
        uint32_t t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s[0] += a; s[1] += b; s[2] += c; s[3] += d; s[4] += e; s[5] += f; s[6] += g; s[7] += h;
}

void bbf_sha256_init(bbf_sha256_ctx *c) {
    static const uint32_t iv[8] = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                                    0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };
    if (!c) return;
    memcpy(c->s, iv, sizeof iv);
    c->n = 0;
    c->bl = 0;
}

void bbf_sha256_update(bbf_sha256_ctx *c, const void *data, size_t n) {
    const uint8_t *p = (const uint8_t *)data;
    if (!c || (!p && n)) return;
    c->n += n;
    while (n) {
        size_t take = 64 - c->bl;
        if (take > n) take = n;
        memcpy(c->buf + c->bl, p, take);
        c->bl += take; p += take; n -= take;
        if (c->bl == 64) { block(c->s, c->buf); c->bl = 0; }
    }
}

void bbf_sha256_final(bbf_sha256_ctx *c, uint8_t out[32]) {
    uint64_t bits;
    int i;
    if (!c || !out) return;
    bits = c->n * 8u;
    c->buf[c->bl++] = 0x80;
    if (c->bl > 56) { while (c->bl < 64) c->buf[c->bl++] = 0; block(c->s, c->buf); c->bl = 0; }
    while (c->bl < 56) c->buf[c->bl++] = 0;
    for (i = 7; i >= 0; i--) c->buf[c->bl++] = (uint8_t)(bits >> (8 * i));
    block(c->s, c->buf);
    for (i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)(c->s[i] >> 24); out[4 * i + 1] = (uint8_t)(c->s[i] >> 16);
        out[4 * i + 2] = (uint8_t)(c->s[i] >> 8); out[4 * i + 3] = (uint8_t)c->s[i];
    }
}

int bbf_sha256_hex(const void *d, size_t n, char out[65]) {
    bbf_sha256_ctx c;
    uint8_t h[32];
    if (!out || (!d && n)) return BBF_E_ARG;
    bbf_sha256_init(&c);
    bbf_sha256_update(&c, d, n);
    bbf_sha256_final(&c, h);
    bbf_hex_encode(h, 32, out);
    return BBF_OK;
}

typedef struct sha_acc { bbf_sha256_ctx c; uint64_t total; } sha_acc;
static int sha_take(void *u, const void *d, size_t n) {
    sha_acc *a = (sha_acc *)u;
    bbf_sha256_update(&a->c, d, n);
    a->total += n;
    return BBF_OK;
}
/* CR-C-05: long paths and BBF_E_BUSY for a sharing violation come from the platform reader (bbf__read_chunks) */
int bbf_sha256_file(const char *path, char out[65], uint64_t *bytes) {
    sha_acc a;
    uint8_t h[32];
    int r;
    if (out) out[0] = 0;
    if (bytes) *bytes = 0;
    if (!path || !out) return BBF_E_ARG;
    bbf_sha256_init(&a.c);
    a.total = 0;
    if ((r = bbf__read_chunks(path, sha_take, &a)) != BBF_OK) return r;
    bbf_sha256_final(&a.c, h);
    bbf_hex_encode(h, 32, out);
    if (bytes) *bytes = a.total;
    return BBF_OK;
}

#if defined(BBF_HAVE_MONOCYPHER)
#include "monocypher-ed25519.h"
/* RFC 8032 Ed25519 (SHA-512) via Monocypher 4.0.2 crypto_ed25519_check — the variant PR #7/#9 used. Strict hex:
 * exactly 64 hex chars of public key and 128 of signature. Never returns BBF_OK for anything but a valid signature. */
int bbf_ed25519_verify(const char *pub_hex, const void *msg, size_t n, const char *sig_hex) {
    uint8_t pub[32], sig[64];
    if (!pub_hex || !sig_hex || (!msg && n)) return BBF_E_ARG;
    if (strlen(pub_hex) != 64 || strlen(sig_hex) != 128) return BBF_E_FORMAT;
    if (bbf_hex_decode(pub_hex, pub, 32) != BBF_OK || bbf_hex_decode(sig_hex, sig, 64) != BBF_OK) return BBF_E_FORMAT;
    return crypto_ed25519_check(sig, pub, (const uint8_t *)(msg ? msg : ""), n) == 0 ? BBF_OK : BBF_E_VERIFY;
}
int bbf__ed25519_available(void);
int bbf__ed25519_available(void) { return 1; }
#else
int bbf_ed25519_verify(const char *pub_hex, const void *msg, size_t n, const char *sig_hex) {
    (void)pub_hex; (void)msg; (void)n; (void)sig_hex;
    return BBF_E_NOT_IMPLEMENTED;   /* built without BB_FETCH_DEPS: never reports a signature as valid */
}
int bbf__ed25519_available(void);
int bbf__ed25519_available(void) { return 0; }
#endif

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int bbf_hex_decode(const char *hex, uint8_t *out, size_t n) {
    size_t i;
    if (!hex || !out || strlen(hex) != 2 * n) return BBF_E_FORMAT;
    for (i = 0; i < n; i++) {
        int hi = hexval(hex[2 * i]), lo = hexval(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return BBF_E_FORMAT;
        out[i] = (uint8_t)(hi << 4 | lo);
    }
    return BBF_OK;
}

void bbf_hex_encode(const uint8_t *in, size_t n, char *out) {
    static const char d[] = "0123456789abcdef";
    size_t i;
    if (!out) return;
    for (i = 0; in && i < n; i++) { out[2 * i] = d[in[i] >> 4]; out[2 * i + 1] = d[in[i] & 15]; }
    out[2 * (in ? n : 0)] = 0;
}
