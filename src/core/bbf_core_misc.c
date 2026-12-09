/* IDs, locale, build identity, capability/module state names. Owner: A-CORE. (Logging: bbf_log.c.) */
#include "bbf/bbf_core.h"
#include "bbf/bbf_caps.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_module.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include <stdio.h>
#include <string.h>

#ifndef BBF_SOURCE_SHA
#define BBF_SOURCE_SHA "unknown"
#endif

/* ------------------------------------------------------------------ IDs */
int bbf_uuid_v4(char out[37]) {
    static const char hx[] = "0123456789abcdef";
    uint8_t b[16];
    int i, j = 0, r;
    if (!out) return BBF_E_ARG;
    out[0] = 0;
    if ((r = bbf_random_bytes(b, sizeof b)) != BBF_OK) return r;   /* OS CSPRNG */
    b[6] = (uint8_t)((b[6] & 0x0f) | 0x40);                        /* version 4 */
    b[8] = (uint8_t)((b[8] & 0x3f) | 0x80);                        /* RFC 4122 variant */
    for (i = 0; i < 16; i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out[j++] = '-';
        out[j++] = hx[b[i] >> 4];
        out[j++] = hx[b[i] & 15];
    }
    out[j] = 0;
    return BBF_OK;
}
int bbf_uuid_is_canonical(const char *s) {
    int i;
    if (!s) return 0;
    for (i = 0; i < 36; i++) {
        char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (c != '-') return 0; }
        else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return s[36] == 0;
}

/* ------------------------------------------------------------------ locale */
const char *bbf_locale_tag(bbf_locale l) { return l == BBF_LOCALE_FA ? "fa" : "en"; }
int bbf_locale_is_rtl(bbf_locale l) { return l == BBF_LOCALE_FA; }

/* ------------------------------------------------------------------ build identity */
const bbf_build_info *bbf_build(void) {
    static bbf_build_info info;
    if (!info.abi) {
        info.size = (uint32_t)sizeof info;
        info.core_version = BBF_CORE_VERSION;
        info.contract_version = BBF_CONTRACT_VERSION;
        info.core_api = BBF_CORE_API_VERSION;
        info.module_abi = BBF_MODULE_ABI;
        info.source_sha = BBF_SOURCE_SHA;
        info.platform = bbf_platform_tag();
        info.channel = "engineering";
        info.abi = 1;
    }
    return &info;
}

/* ------------------------------------------------------------------ state names */
const char *bbf_cap_state_name(int s) {
    static const char *n[BBF_CAP_STATE_COUNT] = { "NOT_IMPLEMENTED", "NOT_INSTALLED", "INCOMPATIBLE", "INSTALLED",
                                                  "LOADING", "READY", "BUSY", "FAILED", "BLOCKED" };
    return (s >= 0 && s < BBF_CAP_STATE_COUNT) ? n[s] : "UNKNOWN";
}
const char *bbf_mod_state_name(int s) {
    static const char *n[] = { "UNAVAILABLE", "INSTALLED", "LOADING", "READY", "BUSY", "CANCELLING", "UNLOADING",
                               "FAILED", "NOT_IMPLEMENTED" };
    return (s >= 0 && s < (int)(sizeof n / sizeof n[0])) ? n[s] : "UNKNOWN";
}
