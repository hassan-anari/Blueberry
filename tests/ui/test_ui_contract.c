/* B-UI: bbf_ui.h contract behaviour of this build. Owner: B-UI. */
#include "bbf/bbf_ui.h"
#include "bb_shell.h"
#include "bbf_check.h"
#include <string.h>

int main(void) {
    bbf_error e;
    bbf_ui_services s;
    bbf_route_info r;
    bbf_ui *ui;
    BBF_STRUCT_INIT_HEADER(s, bbf_ui_services, 1);
    BBF_STRUCT_INIT_HEADER(r, bbf_route_info, 1);
    CHECK(bbf_ui_route_count(NULL) == BBF_E_ARG);
    CHECK(bbf_ui_route_get(NULL, 0, &r) == BBF_E_ARG);
    CHECK(bbf_ui_navigate(NULL, "HOME-01", &e) == BBF_E_ARG);
    CHECK(bbf_ui_run(NULL, &e) == BBF_E_ARG);
    CHECK(BBF_ROUTE_NOT_IMPLEMENTED == 0);
    {
        bbf_ui_services bad = s;
        bad.size = 4;
        CHECK(bbf_ui_new(&bad, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);
        CHECK(bbf_ui_new(NULL, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);
    }
    ui = bbf_ui_new(&s, &e);
    if (!bb_shell_available()) {
        /* no CUI in this build: the UI never claims to exist */
        CHECK(ui == NULL && e.code == BBF_E_NOT_IMPLEMENTED && strstr(e.message, "BB_UI_NATIVE") != NULL);
    } else {
        int i, n;
        CHECK(ui != NULL);
        n = bbf_ui_route_count(ui);
        CHECK_EQ_INT(n, 57);
        for (i = 0; i < n; i++) CHECK_EQ_INT(bbf_ui_route_get(ui, i, &r), BBF_OK);
        CHECK_EQ_INT(bbf_ui_route_get(ui, n, &r), BBF_E_NOT_FOUND);
        CHECK_EQ_INT(bbf_ui_navigate(ui, "SET-01", &e), BBF_OK);
        CHECK_EQ_INT(bbf_ui_navigate(ui, "settings/packages", &e), BBF_OK);
        CHECK_EQ_INT(bbf_ui_navigate(ui, "nope/x", &e), BBF_E_NOT_FOUND);
        bbf_ui_free(ui);
    }
    return CHECK_DONE("test_ui_contract");
}
