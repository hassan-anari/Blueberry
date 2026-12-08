/* B-UI: local-path guidance classification (F-22). Owner: B-UI. Portable: runs in every configuration.
 * bbf_path_is_local is the only authority; B only maps its refusal to user guidance. The attribute and tag helpers are
 * checked with the documented Win32 values; the live cloud-placeholder case needs OneDrive on a real Windows
 * session and is a manual acceptance test (M-CLOUD-01), not claimed here. */
#include "bb_ui_core.h"
#include "bbf_check.h"
#include <string.h>

int main(void) {
    bbf_error e;
    /* Win32 attributes of a Files On-Demand placeholder (no I/O) */
    CHECK(bb_path_attrs_online_only(0x00400000u));          /* RECALL_ON_DATA_ACCESS */
    CHECK(bb_path_attrs_online_only(0x00040000u | 0x20u));  /* RECALL_ON_OPEN + ARCHIVE */
    CHECK(bb_path_attrs_online_only(0x00001000u));          /* OFFLINE */
    CHECK(!bb_path_attrs_online_only(0x20u));               /* plain local file */
    CHECK(!bb_path_attrs_online_only(0x00000400u));         /* reparse point alone (symlink/junction) */
    CHECK(!bb_path_attrs_online_only(0xFFFFFFFFu));         /* INVALID_FILE_ATTRIBUTES */
    /* core diagnostic: IO_REPARSE_TAG_CLOUD .. CLOUD_F only */
    CHECK(bb_path_diag_cloud_tag("unsupported reparse point (tag 0x9000001a)"));
    CHECK(bb_path_diag_cloud_tag("unsupported reparse point (tag 0x9000F01A) at C:\\x"));
    CHECK(!bb_path_diag_cloud_tag("unsupported reparse point (tag 0x8000001b)"));   /* AppExecLink */
    CHECK(!bb_path_diag_cloud_tag("unsupported reparse point (tag 0xA000000C)"));   /* symlink */
    CHECK(!bb_path_diag_cloud_tag("network share refused"));
    CHECK(!bb_path_diag_cloud_tag(NULL));
    /* classification through the real policy */
    CHECK_EQ_INT(bb_path_classify("", &e), BB_PATH_INVALID);
    CHECK_EQ_INT(bb_path_classify(NULL, &e), BB_PATH_INVALID);
    CHECK_EQ_INT(bb_path_classify("pkgs/a.zip", &e), BB_PATH_LOCAL);   /* relative local path, not created */
#if defined(_WIN32)
    CHECK_EQ_INT(bb_path_classify("\\\\attacker\\share\\clip.mp4", &e), BB_PATH_REFUSED);
    CHECK_EQ_INT(e.code, BBF_E_FORBIDDEN);
    CHECK_EQ_INT(bb_path_classify("C:\\Windows\\win.ini", &e), BB_PATH_LOCAL);
#endif
    CHECK(!strcmp(bb_path_verdict_key(BB_PATH_ONLINE_ONLY), "path.online_only"));
    CHECK(!strcmp(bb_path_verdict_key(BB_PATH_REFUSED), "path.refused"));
    return CHECK_DONE("test_ui_paths");
}
