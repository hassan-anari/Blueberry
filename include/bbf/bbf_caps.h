/* Blueberry capability discovery — truthful capability states for UI and modules (F02, D02, D05).
 *
 * Owner: A-CORE (src/core/). Consumers: B (route/view model), D (install actions), all modules.
 * Contract v1.0.0. Conventions: bbf_contract.h.
 * Provenance: new in Phase 02; replaces the PR #9 bbf_caps.h feature tables (old Director/ASS fixture, DEFERRED, see
 * SOURCE_TRANSFER_MAP.md). Capability ids follow "<name>@<major>"; final feature tables (media@1, asr@1, ...) are
 * published by their phases as separate headers.
 * G0 status: bbf_cap_state_name implemented; queries return BBF_E_NOT_IMPLEMENTED.
 *
 * Phase 02 must work without optional engines: every optional capability is BBF_CAP_NOT_INSTALLED until the user
 * explicitly installs it. "Installed" never implies "loaded".
 */
#ifndef BBF_CAPS_H
#define BBF_CAPS_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

typedef struct bbf_host bbf_host;   /* defined in bbf_host.h */

typedef enum bbf_cap_state {
    BBF_CAP_NOT_IMPLEMENTED = 0,    /* contract only in this build: UI shows "not available in this version" */
    BBF_CAP_NOT_INSTALLED = 1,      /* optional package absent: UI offers explicit Install (D02) */
    BBF_CAP_INCOMPATIBLE = 2,       /* installed but ABI/core/arch mismatch: UI offers update, never force */
    BBF_CAP_INSTALLED = 3,          /* package present and verified, binary not loaded */
    BBF_CAP_LOADING = 4,
    BBF_CAP_READY = 5,
    BBF_CAP_BUSY = 6,               /* jobs or module work in flight */
    BBF_CAP_FAILED = 7,             /* load/initialise failed; message kept; retry allowed */
    BBF_CAP_BLOCKED = 8             /* external gate (provider eligibility, offline, policy) */
} bbf_cap_state;
#define BBF_CAP_STATE_COUNT 9

typedef struct bbf_cap_info {
    uint32_t abi, size;             /* abi = 1 */
    char cap_id[64];                /* "media@1" */
    char provider_module[64];       /* module id, "" when none */
    char package_id[128];           /* providing package, "" when none */
    char version[64];               /* provider version, "" when not installed */
    int state;                      /* bbf_cap_state */
    int status;                     /* last bbf_status explaining the state (BBF_OK when ready) */
    char message[256];              /* UTF-8 diagnostic, not localised UI text */
    uint64_t install_bytes;         /* incremental download size when NOT_INSTALLED (deduplicated), else 0 */
} bbf_cap_info;

BBF_API const char *bbf_cap_state_name(int state);       /* "NOT_IMPLEMENTED", ... ; implemented at G0 */
BBF_API int bbf_caps_count(bbf_host *h);
BBF_API int bbf_caps_get(bbf_host *h, int index, bbf_cap_info *out);
BBF_API int bbf_caps_find(bbf_host *h, const char *cap_id, bbf_cap_info *out);
/* change notification (thread: main). Called after any state transition. */
BBF_API int bbf_caps_subscribe(bbf_host *h, void (*fn)(void *user, const char *cap_id, int state), void *user);

BBF_EXTERN_C_END
#endif
