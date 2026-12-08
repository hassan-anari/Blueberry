/* Stub configuration (BB_FETCH_DEPS=OFF, BB_PACKAGES_REAL=OFF): the package contract links and fails closed; the
 * kind->class map is real; nothing opens, installs, extracts or verifies. Owner: D-PACKAGES. */
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_update.h"
#include "bbf_check.h"
#include <string.h>
int main(void) {
    bbf_error e;
    bbf_pkg_config c;
    bbf_trust_gate g;
    BBF_STRUCT_INIT_HEADER(c, bbf_pkg_config, 1);
    CHECK(bbf_pkg_open(&c, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
    CHECK(bbf_pkg_install(NULL, "x", "*", NULL, &e) == BBF_E_ARG && bbf_pkg_trust_count(NULL) == BBF_E_ARG);
    CHECK(bbf_pkg_class_of("native_module") == BBF_PKG_NATIVE && bbf_pkg_class_of("totally-new-kind") == BBF_PKG_UNKNOWN);
    CHECK(bbf_pkg_class_of(NULL) == BBF_PKG_UNKNOWN && strcmp(bbf_pkg_class_name(BBF_PKG_NATIVE), "native") == 0);
    CHECK(bbf_pkg_active(NULL, "x", NULL, 0, NULL, 0) == 0 && bbf_path_component_safe("a") == 0);
    CHECK(bbf_extract_zip_safe("a.zip", "d", NULL, 0, &e) != BBF_OK);
    CHECK(bbf_pkg_trust_gate(NULL, &g, &e) == BBF_E_ARG);
    CHECK(bbf_update_open(NULL, NULL, NULL, &e) == NULL && bbf_update_state_get(NULL) == BBF_E_ARG);
    return CHECK_DONE("test_pkg_stub");
}
