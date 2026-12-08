/* Core unit test: SHA-256 against FIPS 180-4 / NIST CAVP vectors; hex helpers. Owner: A-CORE. */
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <string.h>

int main(void) {
    char h[65];
    static char million[1000000];
    bbf_sha256_ctx c;
    uint8_t d[32];
    size_t i;
    uint8_t raw[4] = { 0xde, 0xad, 0xbe, 0xef }, back[4];
    char hx[9];
    CHECK(bbf_sha256_hex("", 0, h) == BBF_OK);
    CHECK(strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
    bbf_sha256_hex("abc", 3, h);
    CHECK(strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
    bbf_sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, h);
    CHECK(strcmp(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0);
    memset(million, 'a', sizeof million);
    bbf_sha256_hex(million, sizeof million, h);
    CHECK(strcmp(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0") == 0);
    /* streaming in odd chunk sizes gives the same digest */
    bbf_sha256_init(&c);
    for (i = 0; i < sizeof million; i += 997) bbf_sha256_update(&c, million + i, (sizeof million - i) < 997 ? sizeof million - i : 997);
    bbf_sha256_final(&c, d);
    bbf_hex_encode(d, 32, h);
    CHECK(strcmp(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0") == 0);
    /* 55/56/64-byte padding boundaries */
    bbf_sha256_hex(million, 55, h);
    CHECK(strcmp(h, "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318") == 0);
    bbf_sha256_hex(million, 64, h);
    CHECK(strcmp(h, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb") == 0);
    /* hex */
    bbf_hex_encode(raw, 4, hx);
    CHECK(strcmp(hx, "deadbeef") == 0);
    CHECK(bbf_hex_decode("DEADbeef", back, 4) == BBF_OK && memcmp(raw, back, 4) == 0);
    CHECK(bbf_hex_decode("deadbee", back, 4) == BBF_E_FORMAT && bbf_hex_decode("deadbeeg", back, 4) == BBF_E_FORMAT);
    CHECK(bbf_sha256_hex(NULL, 1, h) == BBF_E_ARG);
    /* file hashing streams through the UTF-8 file layer: 1,000,000 x 'a' (NIST long vector) */
    {
        char path[1100];
        uint64_t nbytes = 0;
        static char big[1000000];
        memset(big, 'a', sizeof big);
        bbf_path_join(path, sizeof path, BB_TEST_WORK_DIR, "sha-million-a.bin");
        CHECK(bbf_write_file_atomic(path, big, sizeof big) == BBF_OK);
        CHECK(bbf_sha256_file(path, h, &nbytes) == BBF_OK && nbytes == 1000000);
        CHECK(strcmp(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0") == 0);
        bbf_remove(path);
        CHECK(bbf_sha256_file(path, h, &nbytes) == BBF_E_NOT_FOUND && h[0] == 0);
    }
    return CHECK_DONE("test_crypto");
}
