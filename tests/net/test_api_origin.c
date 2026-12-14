/* PH03-A02 R-2 (QA-PH03-02) regression: bbf_api_new validates api_origin and storage origins as an exact
 * "scheme://authority". Plaintext http only to an exact loopback authority (127.0.0.1, localhost, [::1]) with an
 * optional valid port; deceptive loopback-prefixed hosts, malformed authorities and invalid ports are refused.
 * No network. Owner: A-CORE. Marker: api_origin=checked */
#include "bbf/bbf_api.h"
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

#define DEVICE "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"

static int try_new(const char *api_origin, const char *storage_origin) {
    bbf_api_config c;
    bbf_api *a = NULL;
    const char *st[1];
    int rc;
    memset(&c, 0, sizeof c);
    c.abi = BBF_API_CLIENT_ABI; c.size = sizeof c;
    c.api_origin = api_origin; c.api_base_path = "/api/v1";
    c.device_id = DEVICE; c.user_agent = "Blueberry/test";
    if (storage_origin) { st[0] = storage_origin; c.storage_origins = st; c.storage_origin_count = 1; }
    rc = bbf_api_new(&c, &a, NULL);
    if (a) bbf_api_free(a);
    return rc;
}

int main(void) {
    static const char *const ok[] = {
        "http://127.0.0.1", "http://127.0.0.1:1", "http://127.0.0.1:8080", "http://127.0.0.1:65535",
        "http://localhost", "http://localhost:8080", "http://[::1]", "http://[::1]:49152",
        "https://api.example.invalid", "https://api.example.invalid:8443", "https://127.0.0.1:8443", "https://[::1]:443",
    };
    static const char *const bad[] = {
        "http://127.0.0.1.evil.invalid",            /* ORG-07 */
        "http://localhost.evil.invalid:8080",       /* ORG-08 */
        "http://localhost.evil.invalid", "http://127.0.0.1evil", "http://localhostx", "http://[::1]x", "http://[::1].evil",
        "http://127.0.0.10", "http://127.0.0.1-evil.invalid", "http://localhost.", "http://evil.invalid", "http://LOCALHOST",
        "http://127.0.0.1@evil.invalid", "http://user@localhost", "http://localhost/", "http://localhost/x", "http://localhost?x",
        "http://localhost#x", "http://", "http://:8080", "http://[::1", "http://[]", "http://[::1]:",
        "http://localhost:", "http://localhost:0", "http://localhost:00080", "http://localhost:08080", "http://localhost:65536",
        "http://localhost:99999", "http://localhost:123456", "http://localhost:-1", "http://localhost:+80", "http://localhost:8a",
        "http://localhost:80:80", "http://localhost: 80", "http://127.0.0.1:8080.evil.invalid",
        "https://", "https://:443", "https://api.example.invalid:", "https://api.example.invalid:0", "https://api.example.invalid:70000",
        "https://api.example.invalid:44a", "https://api.example.invalid:443:443", "https://api.example.invalid/x",
        "https://user@api.example.invalid", "https://.api.example.invalid", "https://api.example.invalid.", "https://[::1",
        "ftp://localhost", "HTTP://localhost", "localhost:8080",
    };
    size_t i;
    for (i = 0; i < sizeof ok / sizeof ok[0]; i++) {
        int rc = try_new(ok[i], NULL);
        if (rc != BBF_OK) printf("expected accept: %s (%s)\n", ok[i], bbf_status_name(rc));
        CHECK_EQ_INT(rc, BBF_OK);
    }
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        int rc = try_new(bad[i], NULL);
        if (rc != BBF_E_ARG) printf("expected refuse: %s (%s)\n", bad[i], bbf_status_name(rc));
        CHECK_EQ_INT(rc, BBF_E_ARG);
    }
    /* the same exact-authority rule applies to configured storage origins */
    CHECK_EQ_INT(try_new("https://api.example.invalid", "http://127.0.0.1:9000"), BBF_OK);
    CHECK_EQ_INT(try_new("https://api.example.invalid", "https://storage.example.invalid"), BBF_OK);
    CHECK_EQ_INT(try_new("https://api.example.invalid", "http://127.0.0.1.evil.invalid"), BBF_E_ARG);
    CHECK_EQ_INT(try_new("https://api.example.invalid", "http://localhost.evil.invalid:8080"), BBF_E_ARG);
    CHECK_EQ_INT(try_new("https://api.example.invalid", "http://localhost:65536"), BBF_E_ARG);
    printf("api_origin=checked accepted=%u refused=%u\n", (unsigned)(sizeof ok / sizeof ok[0]), (unsigned)(sizeof bad / sizeof bad[0]));
    return CHECK_DONE("test_api_origin");
}
