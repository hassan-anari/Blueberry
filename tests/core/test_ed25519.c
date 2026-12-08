/* Core unit test: Ed25519 verification (RFC 8032 section 7.1 TEST 1-3) through Monocypher 4.0.2. Without
 * BB_FETCH_DEPS the function must report NOT_IMPLEMENTED for everything (never a valid signature). Owner: A-CORE. */
#include "bbf/bbf_crypto.h"
#include "../contract/bbf_check.h"
#include <string.h>

int bbf__ed25519_available(void);

static const struct { const char *pub, *msg_hex, *sig; } V[] = {
    { "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
      "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b" },
    { "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
      "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00" },
    { "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82",
      "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a" },
};

int main(void) {
    size_t i;
    if (!bbf__ed25519_available()) {
        printf("ed25519=unavailable (NOT RUN: RFC 8032 vectors; build without BB_FETCH_DEPS)\n");
        CHECK_EQ_INT(bbf_ed25519_verify(V[0].pub, "", 0, V[0].sig), BBF_E_NOT_IMPLEMENTED);
        return CHECK_DONE("test_ed25519");
    }
    printf("ed25519=monocypher-4.0.2\n");
    for (i = 0; i < sizeof V / sizeof V[0]; i++) {
        uint8_t msg[8];
        size_t n = strlen(V[i].msg_hex) / 2;
        char bad[129];
        if (n) CHECK(bbf_hex_decode(V[i].msg_hex, msg, n) == BBF_OK);
        CHECK_EQ_INT(bbf_ed25519_verify(V[i].pub, msg, n, V[i].sig), BBF_OK);
        memcpy(bad, V[i].sig, 129);
        bad[10] = bad[10] == '0' ? '1' : '0';                                   /* flipped signature bit */
        CHECK_EQ_INT(bbf_ed25519_verify(V[i].pub, msg, n, bad), BBF_E_VERIFY);
        CHECK_EQ_INT(bbf_ed25519_verify(V[(i + 1) % 3].pub, msg, n, V[i].sig), BBF_E_VERIFY);   /* wrong key */
    }
    CHECK_EQ_INT(bbf_ed25519_verify(V[1].pub, "s", 1, V[1].sig), BBF_E_VERIFY);   /* wrong message */
    CHECK_EQ_INT(bbf_ed25519_verify("00", "", 0, V[0].sig), BBF_E_FORMAT);
    CHECK_EQ_INT(bbf_ed25519_verify(V[0].pub, "", 0, "zz"), BBF_E_FORMAT);
    CHECK_EQ_INT(bbf_ed25519_verify(NULL, "", 0, V[0].sig), BBF_E_ARG);
    return CHECK_DONE("test_ed25519");
}
