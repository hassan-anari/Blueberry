/* Seed test (D-PACKAGES owns after G0 GO): package contract links; kind->class is fail-closed; nothing installs. */
#include "bbf/bbf_pkg.h"
#include "bbf_check.h"
#include <string.h>
int main(void) {
    bbf_error e;
    bbf_pkg_config c;
    BBF_STRUCT_INIT_HEADER(c, bbf_pkg_config, 1);
    CHECK(bbf_pkg_open(&c, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
    CHECK(bbf_pkg_class_of("native_module") == BBF_PKG_NATIVE);
    CHECK(bbf_pkg_class_of("asr-model") == BBF_PKG_MODEL && bbf_pkg_class_of("language-pack") == BBF_PKG_MODEL);
    CHECK(bbf_pkg_class_of("3d-asset") == BBF_PKG_ASSET);
    CHECK(bbf_pkg_class_of("subtitle-template") == BBF_PKG_DATA && bbf_pkg_class_of("catalog") == BBF_PKG_DATA);
    CHECK(bbf_pkg_class_of("placeholder") == BBF_PKG_PLACEHOLDER);
    CHECK(bbf_pkg_class_of("totally-new-kind") == BBF_PKG_UNKNOWN);   /* PH02-DEC-014 */
    CHECK(bbf_pkg_class_of(NULL) == BBF_PKG_UNKNOWN);
    CHECK(strcmp(bbf_pkg_class_name(BBF_PKG_NATIVE), "native") == 0 && strcmp(bbf_pkg_class_name(42), "unknown") == 0);
    CHECK(bbf_pkg_active(NULL, "x", NULL, 0, NULL, 0) == 0 && bbf_path_component_safe("a") == 0);
    return CHECK_DONE("test_packages_seed");
}
