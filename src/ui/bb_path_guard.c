/* Local-path guidance (owner: B-UI). F-22 (owner disposition 2026-12-08, CR-001 r4): core refuses paths that are not
 * on this device (cloud placeholders, network shares, device namespaces, unsupported links) with BBF_E_FORBIDDEN and
 * never hydrates them. The UI turns that refusal into localized guidance with a retry.
 *
 * Since contract v1.2.0 (B REQ-7) the classification is A's structured reason from bbf_path_check_local: B maps the
 * stable bbf_path_reason value to guidance and nothing else. The core diagnostic (err->message) is never parsed and
 * never shown, and B reads no file attributes of its own any more (the 28ddfd8 Win32 attribute / reparse-tag
 * heuristic is removed): the reason is derived by core from metadata only and a placeholder is never opened. */
#include "bb_ui_core.h"
#include "bbf/bbf_platform.h"
#include <string.h>

/* (status, reason) -> verdict. Fails closed: any refusal whose reason is unknown, LOCAL (inconsistent) or
 * UNKNOWN_OR_UNSAFE is the generic "cannot be used here"; a non-FORBIDDEN error is never treated as local. */
int bb_path_verdict_from(int rc, int reason) {
    if (rc == BBF_OK) return reason == BBF_PATH_LOCAL ? BB_PATH_LOCAL : BB_PATH_REFUSED;
    if (rc == BBF_E_ARG) return BB_PATH_INVALID;
    if (rc != BBF_E_FORBIDDEN) return BB_PATH_REFUSED;
    switch (reason) {
    case BBF_PATH_ONLINE_ONLY: return BB_PATH_ONLINE_ONLY;
    case BBF_PATH_NETWORK: return BB_PATH_NETWORK;
    case BBF_PATH_DEVICE: return BB_PATH_DEVICE;
    case BBF_PATH_UNSUPPORTED_LINK: return BB_PATH_LINK;
    case BBF_PATH_INVALID: return BB_PATH_INVALID;
    case BBF_PATH_CLOUD_PROVIDER: return BB_PATH_CLOUD;
    default: return BB_PATH_REFUSED;   /* BBF_PATH_UNKNOWN_OR_UNSAFE, LOCAL with FORBIDDEN, future values */
    }
}

int bb_path_classify(const char *path, bbf_error *diag) {
    bbf_error e;
    int rc, reason = -1;
    if (!path || !*path) return BB_PATH_INVALID;
    memset(&e, 0, sizeof e);
    rc = bbf_path_check_local(path, &reason, &e);
    if (diag) *diag = e;
    return bb_path_verdict_from(rc, reason);
}

const char *bb_path_verdict_key(int verdict) {
    switch (verdict) {
    case BB_PATH_LOCAL: return "path.local";
    case BB_PATH_ONLINE_ONLY: return "path.online_only";
    case BB_PATH_INVALID: return "path.invalid";
    case BB_PATH_NETWORK: return "path.network";
    case BB_PATH_DEVICE: return "path.device";
    case BB_PATH_LINK: return "path.link";
    case BB_PATH_CLOUD: return "path.cloud";
    default: return "path.refused";
    }
}

/* explanatory body line under the title (NULL: none) */
const char *bb_path_verdict_body_key(int verdict) {
    switch (verdict) {
    case BB_PATH_ONLINE_ONLY: return "path.online_only_body";
    case BB_PATH_NETWORK: return "path.network_body";
    case BB_PATH_DEVICE: return "path.device_body";
    case BB_PATH_LINK: return "path.link_body";
    case BB_PATH_CLOUD: return "path.cloud_body";
    case BB_PATH_REFUSED: return "path.refused_body";
    default: return NULL;
    }
}
