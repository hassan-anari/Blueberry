/* B-UI: local-path guidance classification (F-22). Owner: B-UI. Portable: runs in every configuration.
 * Since contract v1.2.0 (REQ-7) A's bbf_path_check_local reason is the only authority: B maps each bbf_path_reason to
 * guidance and fails closed for anything else. The diagnostic text is never parsed. The live cloud-placeholder case
 * needs OneDrive on a real Windows session and stays a manual acceptance test (M-CLOUD-01), not claimed here. */
#include "bb_ui_core.h"
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include <string.h>

int main(void) {
    bbf_error e;
    int r;
    /* every structured reason -> its own verdict (FORBIDDEN refusals) */
    CHECK_EQ_INT(bb_path_verdict_from(BBF_OK, BBF_PATH_LOCAL), BB_PATH_LOCAL);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_FORBIDDEN, BBF_PATH_ONLINE_ONLY), BB_PATH_ONLINE_ONLY);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_FORBIDDEN, BBF_PATH_NETWORK), BB_PATH_NETWORK);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_FORBIDDEN, BBF_PATH_DEVICE), BB_PATH_DEVICE);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_FORBIDDEN, BBF_PATH_UNSUPPORTED_LINK), BB_PATH_LINK);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_FORBIDDEN, BBF_PATH_INVALID), BB_PATH_INVALID);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_FORBIDDEN, BBF_PATH_UNKNOWN_OR_UNSAFE), BB_PATH_REFUSED);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_FORBIDDEN, BBF_PATH_CLOUD_PROVIDER), BB_PATH_CLOUD);
    /* fail closed: inconsistent or unknown answers are never "local" */
    CHECK_EQ_INT(bb_path_verdict_from(BBF_OK, BBF_PATH_NETWORK), BB_PATH_REFUSED);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_FORBIDDEN, BBF_PATH_LOCAL), BB_PATH_REFUSED);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_FORBIDDEN, 99), BB_PATH_REFUSED);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_FORBIDDEN, -1), BB_PATH_REFUSED);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_IO, BBF_PATH_LOCAL), BB_PATH_REFUSED);
    CHECK_EQ_INT(bb_path_verdict_from(BBF_E_ARG, BBF_PATH_INVALID), BB_PATH_INVALID);
    /* every refusal has a title and (except INVALID) an explanation */
    for (r = BB_PATH_LOCAL; r <= BB_PATH_CLOUD; r++) {
        CHECK(bb_path_verdict_key(r) != NULL);
        if (r != BB_PATH_LOCAL && r != BB_PATH_INVALID) CHECK(bb_path_verdict_body_key(r) != NULL);
    }
    CHECK(!strcmp(bb_path_verdict_key(BB_PATH_ONLINE_ONLY), "path.online_only"));
    CHECK(!strcmp(bb_path_verdict_key(BB_PATH_NETWORK), "path.network"));
    CHECK(!strcmp(bb_path_verdict_key(BB_PATH_CLOUD), "path.cloud"));
    CHECK(!strcmp(bb_path_verdict_key(BB_PATH_REFUSED), "path.refused"));
    /* classification through the real core check */
    CHECK_EQ_INT(bb_path_classify("", &e), BB_PATH_INVALID);
    CHECK_EQ_INT(bb_path_classify(NULL, &e), BB_PATH_INVALID);
    CHECK_EQ_INT(bb_path_classify("pkgs/a.zip", &e), BB_PATH_LOCAL);   /* relative local path, not created */
#if defined(_WIN32)
    CHECK_EQ_INT(bb_path_classify("\\\\attacker\\share\\clip.mp4", &e), BB_PATH_NETWORK);
    CHECK_EQ_INT(e.code, BBF_E_FORBIDDEN);
    CHECK_EQ_INT(bb_path_classify("\\\\.\\PhysicalDrive0", &e), BB_PATH_DEVICE);
    CHECK_EQ_INT(bb_path_classify("C:\\Windows\\win.ini", &e), BB_PATH_LOCAL);
#endif
    return CHECK_DONE("test_ui_paths");
}
