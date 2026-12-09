/* E-QA crypto acceptance: SHA-256 (FIPS 180-4 vectors, streaming boundaries, file hashing), Ed25519 verify
 * (RFC 8032 section 7.1 vectors + tamper/non-canonical/malformed), OS CSPRNG, UUID v4, hex. Contract: bbf_crypto.h. */
#include "qa.h"
#include "bbf/bbf_crypto.h"

static int sha_eq(const void *d, size_t n, const char *hex) {
    char out[65]; if (bbf_sha256_hex(d, n, out) != BBF_OK) return 0; return strcmp(out, hex) == 0;
}

int main(void) {
    char hx[65]; int i; bbf_sha256_ctx c; uint8_t dg[32], dg2[32];
    static char million[1000000];
    qa_begin("crypto");

    qa_expect("SHA-01", sha_eq("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), "SHA-256 empty");
    qa_expect("SHA-02", sha_eq("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "SHA-256 abc");
    qa_expect("SHA-03", sha_eq("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56,
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"), "SHA-256 448-bit message (padding boundary)");
    memset(million, 'a', sizeof million);
    qa_expect("SHA-04", sha_eq(million, sizeof million, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"),
              "SHA-256 one million 'a'");
    {   /* streaming in every chunk size 1..130 must equal one-shot for lengths around block boundaries */
        int ok = 1, len, ch;
        for (len = 0; len <= 200 && ok; len += 1) {
            bbf_sha256_init(&c); bbf_sha256_update(&c, million, (size_t)len); bbf_sha256_final(&c, dg);
            for (ch = 1; ch <= 130 && ok; ch += 7) {
                int off = 0;
                bbf_sha256_init(&c);
                while (off < len) { int k = (len - off < ch) ? len - off : ch; bbf_sha256_update(&c, million + off, (size_t)k); off += k; }
                bbf_sha256_final(&c, dg2);
                if (memcmp(dg, dg2, 32) != 0) { ok = 0; printf("   mismatch len=%d chunk=%d\n", len, ch); }
            }
        }
        qa_expect("SHA-05", ok, "streaming update equals one-shot for lengths 0..200 and chunk sizes 1..130");
    }
    {
        char dir[512], path[600]; uint64_t bytes = 0; int st;
        if (qa_tmpdir(dir, sizeof dir, "sha") == 0) {
            snprintf(path, sizeof path, "%s/\xd9\x81\xd8\xa7\xdb\x8c\xd9\x84.bin", dir);   /* Persian UTF-8 name */
            qa_write(path, "abc", 3);
            st = bbf_sha256_file(path, hx, &bytes);
            if (qa_expect_status("SHA-06", st, BBF_OK, "bbf_sha256_file on a UTF-8 path"))
                qa_expect("SHA-07", strcmp(hx, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0 && bytes == 3,
                          "file digest and byte count");
            snprintf(path, sizeof path, "%s/missing.bin", dir);
            st = bbf_sha256_file(path, hx, &bytes);
            if (st == BBF_E_NOT_IMPLEMENTED) qa_blocked("SHA-08", "bbf_sha256_file not implemented");
            else qa_expect("SHA-08", st == BBF_E_NOT_FOUND || st == BBF_E_IO, "missing file -> NOT_FOUND/IO (%s)", bbf_status_name(st));
        } else qa_fail("SHA-06", "could not create temp dir");
    }

    /* Ed25519 RFC 8032 7.1 TEST 1 (empty message) and TEST 2 (one byte 0x72) */
    {
        const char *pk1 = "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a";
        const char *sg1 = "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b";
        const char *pk2 = "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c";
        const char *sg2 = "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00";
        const unsigned char m2[1] = { 0x72 };
        char bad[129];
        int st = bbf_ed25519_verify(pk1, "", 0, sg1);
#if defined(QA_ED25519_STUB)
        /* E-REQ-A2-01: stub configuration (no Monocypher compiled in, known from CMake). Ed25519 must be exactly
         * NOT_IMPLEMENTED for every input (never valid, never a different error); the vectors are reported
         * UNAVAILABLE-BY-CONFIG, which strict mode does not convert and which keeps the suite a CTest skip. */
        printf("   config: ed25519=stub (BB_FETCH_DEPS=OFF)\n");
        qa_expect("ED-S1", st == BBF_E_NOT_IMPLEMENTED && bbf_ed25519_verify(pk2, m2, 1, sg2) == BBF_E_NOT_IMPLEMENTED &&
                  bbf_ed25519_verify(NULL, m2, 1, sg2) != BBF_OK,
                  "stub build: Ed25519 returns exactly BBF_E_NOT_IMPLEMENTED, never valid (%s)", bbf_status_name(st));
        qa_unavailable("ED-01..ED-10", "RFC 8032 vectors and negative cases not executed: stub configuration has no Ed25519");
        (void)bad; (void)pk1;
        if (1) {
            /* stub configuration: nothing further to run */
#else
        printf("   config: ed25519=real (Monocypher compiled in; NOT_IMPLEMENTED is a FAIL)\n");
        if (st == BBF_E_NOT_IMPLEMENTED) {
            qa_fail("ED-01", "real build (Monocypher target present) but Ed25519 verify returned BBF_E_NOT_IMPLEMENTED");
#endif
        } else {   /* real configuration only (unreachable in the stub configuration) */
            qa_expect_status("ED-01", st, BBF_OK, "RFC 8032 TEST 1 valid");
            qa_expect_status("ED-02", bbf_ed25519_verify(pk2, m2, 1, sg2), BBF_OK, "RFC 8032 TEST 2 valid");
            qa_expect_status("ED-03", bbf_ed25519_verify(pk2, "s", 1, sg2), BBF_E_VERIFY, "tampered message");
            strcpy(bad, sg2); bad[10] = bad[10] == '0' ? '1' : '0';
            qa_expect_status("ED-04", bbf_ed25519_verify(pk2, m2, 1, bad), BBF_E_VERIFY, "tampered signature R");
            qa_expect_status("ED-05", bbf_ed25519_verify(pk1, m2, 1, sg2), BBF_E_VERIFY, "wrong public key (key substitution)");
            strcpy(bad, sg2); bad[126] = 'f'; bad[127] = 'f';   /* S >= L: non-canonical, must be rejected */
            qa_expect_status("ED-06", bbf_ed25519_verify(pk2, m2, 1, bad), BBF_E_VERIFY, "non-canonical S (malleability)");
            st = bbf_ed25519_verify("zz", m2, 1, sg2);
            qa_expect("ED-07", st != BBF_OK, "malformed public key hex rejected (%s)", bbf_status_name(st));
            st = bbf_ed25519_verify(pk2, m2, 1, "00");
            qa_expect("ED-08", st != BBF_OK, "short signature rejected (%s)", bbf_status_name(st));
            st = bbf_ed25519_verify(NULL, m2, 1, sg2);
            qa_expect("ED-09", st != BBF_OK, "NULL key rejected (%s)", bbf_status_name(st));
            for (i = 0, bad[0] = 0; i < 64; i++) strcat(bad, "0");
            st = bbf_ed25519_verify(bad, m2, 1, sg2);
            qa_expect("ED-10", st != BBF_OK, "all-zero (small-order) public key rejected (%s)", bbf_status_name(st));
        }
    }
    /* CSPRNG and UUID */
    {
        uint8_t a[32], b[32]; int st = bbf_random_bytes(a, sizeof a);
        if (st == BBF_E_NOT_IMPLEMENTED) qa_blocked("RNG-01", "bbf_random_bytes not implemented (A1)");
        else if (qa_expect_status("RNG-01", st, BBF_OK, "OS CSPRNG 32 bytes")) {
            bbf_random_bytes(b, sizeof b);
            qa_expect("RNG-02", memcmp(a, b, 32) != 0, "two draws differ");
        }
    }
    {
        char u1[37], u2[37]; int st = bbf_uuid_v4(u1);
        if (st == BBF_E_NOT_IMPLEMENTED) qa_blocked("UUID-01", "bbf_uuid_v4 not implemented (needs RNG, A1)");
        else if (qa_expect_status("UUID-01", st, BBF_OK, "uuid v4")) {
            bbf_uuid_v4(u2);
            qa_expect("UUID-02", bbf_uuid_is_canonical(u1) && u1[14] == '4' && strchr("89ab", u1[19]) && strcmp(u1, u2) != 0,
                      "canonical lowercase, version 4, RFC 4122 variant, unique (%s)", u1);
        }
    }
    qa_expect("UUID-03", bbf_uuid_is_canonical("00000000-0000-4000-8000-000000000000") && !bbf_uuid_is_canonical("00000000-0000-4000-8000-00000000000") &&
              !bbf_uuid_is_canonical("00000000000040008000000000000000") && !bbf_uuid_is_canonical(NULL) &&
              !bbf_uuid_is_canonical("{00000000-0000-4000-8000-000000000000}"), "canonical UUID predicate");
    {
        uint8_t raw[3] = { 0x00, 0xab, 0xff }, back[3]; char h7[7];
        bbf_hex_encode(raw, 3, h7);
        qa_expect("HEX-01", strcmp(h7, "00abff") == 0, "hex encode lowercase");
        qa_expect("HEX-02", bbf_hex_decode("00abff", back, 3) == BBF_OK && memcmp(raw, back, 3) == 0, "hex decode round trip");
        qa_expect("HEX-03", bbf_hex_decode("00abf", back, 3) != BBF_OK && bbf_hex_decode("00abzz", back, 3) != BBF_OK,
                  "hex decode rejects odd length and non-hex");
    }
    return qa_end();
}
