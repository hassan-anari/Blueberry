/* Status names, structured errors.
 * Owner: A-CORE. Provenance: PR #9 spikes/unified_foundation/src/core/bbf_util.c @ e078bf7 (bbf_status_name, bbf_err,
 * bbf_err_clear); adapted: full BBF_-prefixed names, Phase 02 codes, bbf_verr, bbf_status_is_valid. */
#include "bbf/bbf_core.h"
#include <stdio.h>
#include <string.h>

typedef struct status_row { int code; const char *name; } status_row;
static const status_row STATUS_ROWS[] = {
    { BBF_OK, "BBF_OK" }, { BBF_CANCELLED, "BBF_CANCELLED" }, { BBF_E_ARG, "BBF_E_ARG" }, { BBF_E_IO, "BBF_E_IO" },
    { BBF_E_NOT_FOUND, "BBF_E_NOT_FOUND" }, { BBF_E_FORMAT, "BBF_E_FORMAT" }, { BBF_E_VERIFY, "BBF_E_VERIFY" },
    { BBF_E_UNTRUSTED, "BBF_E_UNTRUSTED" }, { BBF_E_INCOMPATIBLE, "BBF_E_INCOMPATIBLE" },
    { BBF_E_DEPENDENCY, "BBF_E_DEPENDENCY" }, { BBF_E_UNSAFE, "BBF_E_UNSAFE" }, { BBF_E_BUSY, "BBF_E_BUSY" },
    { BBF_E_STATE, "BBF_E_STATE" }, { BBF_E_NETWORK, "BBF_E_NETWORK" }, { BBF_E_INTERRUPTED, "BBF_E_INTERRUPTED" },
    { BBF_E_CONFLICT, "BBF_E_CONFLICT" }, { BBF_E_FORBIDDEN, "BBF_E_FORBIDDEN" }, { BBF_E_OFFLINE, "BBF_E_OFFLINE" },
    { BBF_E_UNKNOWN_OUTCOME, "BBF_E_UNKNOWN_OUTCOME" }, { BBF_E_DB, "BBF_E_DB" }, { BBF_E_MODULE, "BBF_E_MODULE" },
    { BBF_E_UNSUPPORTED, "BBF_E_UNSUPPORTED" }, { BBF_E_TIMEOUT, "BBF_E_TIMEOUT" },
    { BBF_E_DISK_FULL, "BBF_E_DISK_FULL" }, { BBF_E_NOT_IMPLEMENTED, "BBF_E_NOT_IMPLEMENTED" },
    { BBF_E_UNAVAILABLE, "BBF_E_UNAVAILABLE" }, { BBF_E_INTERNAL, "BBF_E_INTERNAL" }
};

const char *bbf_status_name(int code) {
    size_t i;
    for (i = 0; i < sizeof STATUS_ROWS / sizeof STATUS_ROWS[0]; i++)
        if (STATUS_ROWS[i].code == code) return STATUS_ROWS[i].name;
    return "BBF_STATUS_UNKNOWN";
}

int bbf_status_is_valid(int code) { return strcmp(bbf_status_name(code), "BBF_STATUS_UNKNOWN") != 0; }

int bbf_verr(bbf_error *err, int code, const char *domain, const char *fmt, va_list ap) {
    if (err) {
        err->code = code;
        bbf_strlcpy(err->domain, domain ? domain : "", sizeof err->domain);
        if (fmt) vsnprintf(err->message, sizeof err->message, fmt, ap);
        else err->message[0] = 0;
    }
    return code;
}

int bbf_err(bbf_error *err, int code, const char *domain, const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = bbf_verr(err, code, domain, fmt, ap);
    va_end(ap);
    return r;
}

void bbf_err_clear(bbf_error *err) {
    if (err) { err->code = BBF_OK; err->domain[0] = 0; err->message[0] = 0; }
}
