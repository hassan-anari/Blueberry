/* bbf_pack - DEVELOPMENT-ONLY signing tool (never shipped in a user runtime).
 *   bbf_pack keygen <seed_out_file>          32-byte random Ed25519 seed (hex) -> file; prints the public key
 *   bbf_pack pub <seed_file>                 prints the public key
 *   bbf_pack sign <seed_file> <key_id> <file> writes <file>.sig  {"key_id":..,"alg":"ed25519","sig":..}
 *   bbf_pack verify <pub_hex> <file>          verifies <file>.sig
 *   bbf_pack sha256 <file>
 * Private seeds live only in the CI workspace / developer machine; they are never committed. */
#include "bbf/bbf_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_seed(const char *path, char seed[65]) {
    char *s = bbf_read_file(path, NULL); size_t n;
    if (!s) return -1;
    n = strspn(s, "0123456789abcdef");
    if (n < 64) { free(s); return -1; }
    memcpy(seed, s, 64); seed[64] = 0; free(s);
    return 0;
}
int main(int argc, char **argv) {
    char seed[65], pub[65], sig[129];
    if (argc >= 3 && !strcmp(argv[1], "keygen")) {
        uint8_t b[32]; bbf_random_bytes(b, 32); bbf_hex_encode(b, 32, seed);
        if (bbf_write_file(argv[2], seed, 64)) return 1;
        bbf_ed25519_pub_from_seed(seed, pub); printf("%s\n", pub); return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "pub")) {
        if (read_seed(argv[2], seed)) return 1;
        bbf_ed25519_pub_from_seed(seed, pub); printf("%s\n", pub); return 0;
    }
    if (argc >= 5 && !strcmp(argv[1], "sign")) {
        size_t n; char *d = bbf_read_file(argv[4], &n); char out[512], sp[1100];
        if (!d || read_seed(argv[2], seed)) return 1;
        bbf_ed25519_sign(seed, d, n, sig);
        snprintf(out, sizeof out, "{\"key_id\":\"%s\",\"alg\":\"ed25519\",\"sig\":\"%s\"}", argv[3], sig);
        snprintf(sp, sizeof sp, "%s.sig", argv[4]);
        free(d);
        return bbf_write_file(sp, out, strlen(out)) ? 1 : 0;
    }
    if (argc >= 4 && !strcmp(argv[1], "verify")) {
        size_t n; char *d = bbf_read_file(argv[3], &n), sp[1100], *s, *p;
        snprintf(sp, sizeof sp, "%s.sig", argv[3]); s = bbf_read_file(sp, NULL);
        if (!d || !s || !(p = strstr(s, "\"sig\":\""))) return 2;
        memcpy(sig, p + 7, 128); sig[128] = 0;
        printf("%s\n", bbf_ed25519_verify(argv[2], d, n, sig) ? "BAD" : "OK");
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "sha256")) {
        char h[65]; uint64_t b;
        if (bbf_sha256_file(argv[2], h, &b)) return 1;
        printf("%s %llu\n", h, (unsigned long long)b); return 0;
    }
    fprintf(stderr, "usage: bbf_pack keygen|pub|sign|verify|sha256 ...\n");
    return 2;
}
